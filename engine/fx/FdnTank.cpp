#include "engine/fx/FdnTank.h"
#include <algorithm>
#include <cmath>
#include "engine/DspMath.h"
#include "engine/Rng.h"

namespace dd {

namespace {
// Klangkonstanten des Tanks. Hier nachjustieren, nicht im Code verteilt.
// Basislängen in ms bei Skala 1 (logarithmisch verteilt, Verhältnis ca. 1:2,6); die tatsächlichen
// Längen werden auf paarweise verschiedene Primzahlen gerundet und sind damit teilerfremd.
constexpr std::array<float, FdnTank::kLines> kBaseMs { 30.0f, 34.7f, 40.1f, 46.3f, 51.9f, 59.3f, 67.9f, 79.1f };
constexpr float kMinScale = 0.25f;  // size 0: 7,5 .. 20 ms
constexpr float kMaxScale = 2.0f;   // size 1: 60 .. 158 ms
constexpr float kGlideSec = 0.1f;   // Gleitzeit der Linienlängen
constexpr float kModSec = 0.00025f; // Modulationstiefe der Linien (sehr gering)
constexpr float kModMinHz = 0.07f;
constexpr float kModMaxHz = 0.5f;
constexpr float kFreezeSec = 0.05f; // Überblendzeit Freeze an/aus
constexpr float kLimit = 16.0f;     // Sicherheitsnetz für den Linienzustand (normal nie erreicht)
constexpr float kDenormal = 1e-20f;
constexpr std::array<float, 4> kDiffMs { 4.77f, 3.59f, 4.31f, 3.17f }; // L1, L2, R1, R2
constexpr float kHadamardNorm = 0.35355339059327373f;                 // 1 / sqrt(8)
// Abgriffe: zwei orthogonale Hadamard-Zeilen.
constexpr std::array<float, FdnTank::kLines> kTapL { 1, -1, 1, -1, 1, -1, 1, -1 };
constexpr std::array<float, FdnTank::kLines> kTapR { 1, 1, -1, -1, 1, 1, -1, -1 };

float flush(float x) { return std::fabs(x) < kDenormal ? 0.0f : x; }

bool isPrime(int v)
{
    if (v < 2)
        return false;
    for (int d = 2; d * d <= v; ++d)
        if (v % d == 0)
            return false;
    return true;
}

int nextPrime(int v)
{
    while (!isPrime(v))
        ++v;
    return v;
}

// Schneller Hadamard 8x8 (drei Butterfly-Stufen), danach Normierung -> orthogonal.
void hadamard8(std::array<float, FdnTank::kLines>& x)
{
    for (int len = 1; len < FdnTank::kLines; len <<= 1)
        for (int i = 0; i < FdnTank::kLines; i += 2 * len)
            for (int j = i; j < i + len; ++j)
            {
                const float a = x[static_cast<std::size_t>(j)];
                const float b = x[static_cast<std::size_t>(j + len)];
                x[static_cast<std::size_t>(j)] = a + b;
                x[static_cast<std::size_t>(j + len)] = a - b;
            }
    for (auto& v : x)
        v *= kHadamardNorm;
}
} // namespace

void FdnTank::prepare(double sampleRate, std::uint32_t seed, std::uint32_t stream)
{
    sampleRate_ = sampleRate;
    const float sr = static_cast<float>(sampleRate);
    modDepth_ = kModSec * sr;
    // Größte Linie bei maximaler Skala, plus Primzahl-Aufrundung, Modulation und Interpolation.
    const auto maxLen = static_cast<std::size_t>(std::ceil(kBaseMs.back() * kMaxScale * 0.001f * sr + modDepth_)) + 256;
    std::size_t size = 1;
    while (size < maxLen)
        size <<= 1;
    mask_ = size - 1;
    for (auto& line : lines_)
        line.assign(size, 0.0f);
    for (std::size_t i = 0; i < diff_.size(); ++i)
        diff_[i].buf.assign(static_cast<std::size_t>(std::max(1.0f, std::round(kDiffMs[i] * 0.001f * sr))), 0.0f);
    glideCoeff_ = onePoleCoeff(kGlideSec, sampleRate);
    freezeStep_ = 1.0f / (kFreezeSec * sr);

    // Feste Modulation aus dem Seed: Rate und Startphase je Linie.
    Rng rng(Rng::derive(seed, stream));
    for (std::size_t i = 0; i < kLines; ++i)
    {
        const float hz = kModMinHz + (kModMaxHz - kModMinHz) * rng.next01();
        const float phase = kTwoPi * rng.next01();
        lfoK_[i] = 2.0f * std::sin(kPi * hz / sr);
        lfoS0_[i] = std::sin(phase);
        lfoC0_[i] = std::cos(phase);
    }
    lastSize_ = -1.0f;
    setSize(0.5f);
    reset();
}

void FdnTank::reset()
{
    for (auto& line : lines_)
        std::fill(line.begin(), line.end(), 0.0f);
    for (auto& d : diff_)
    {
        std::fill(d.buf.begin(), d.buf.end(), 0.0f);
        d.pos = 0;
    }
    write_ = 0;
    apY_.fill(0.0f);
    lp_.fill(0.0f);
    lfoS_ = lfoS0_;
    lfoC_ = lfoC0_;
    cur_ = target_;
    freezeAmt_ = freezeTarget_; // Freeze-Zustand bleibt Parameter, springt aber ohne Überblendung
    snapped_ = false;           // nächster setSize springt
}

void FdnTank::setSize(float size01)
{
    const float size = std::clamp(size01, 0.0f, 1.0f);
    if (size != lastSize_)
    {
        lastSize_ = size;
        const float scale = kMinScale + (kMaxScale - kMinScale) * size;
        const float sr = static_cast<float>(sampleRate_);
        int prev = 0;
        float sum = 0.0f;
        for (std::size_t i = 0; i < kLines; ++i)
        {
            const int want = std::max(static_cast<int>(std::lround(kBaseMs[i] * scale * 0.001f * sr)), prev + 1);
            const int p = nextPrime(std::max(want, 3));
            target_[i] = static_cast<float>(p);
            prev = p;
            sum += target_[i];
        }
        meanTarget_ = sum / static_cast<float>(kLines);
    }
    if (!snapped_)
    {
        cur_ = target_;
        snapped_ = true;
    }
}

float FdnTank::diffuse(Diffuser& d, float x, float g)
{
    // Schroeder-Allpass: v = x + g * v[n-M], y = v[n-M] - g * v
    const float delayed = d.buf[d.pos];
    const float v = flush(x + g * delayed);
    d.buf[d.pos] = v;
    if (++d.pos >= d.buf.size())
        d.pos = 0;
    return delayed - g * v;
}

void FdnTank::process(float inL, float inR, float decayK, float dampA, float diffusion, float& outL, float& outR)
{
    // Freeze-Überblendung (linear, 50 ms)
    if (freezeAmt_ < freezeTarget_)
        freezeAmt_ = std::min(freezeTarget_, freezeAmt_ + freezeStep_);
    else if (freezeAmt_ > freezeTarget_)
        freezeAmt_ = std::max(freezeTarget_, freezeAmt_ - freezeStep_);
    const float fz = freezeAmt_;
    const float open = 1.0f - fz;

    float xl = inL * open;
    float xr = inR * open;
    xl = diffuse(diff_[1], diffuse(diff_[0], xl, diffusion), diffusion);
    xr = diffuse(diff_[3], diffuse(diff_[2], xr, diffusion), diffusion);

    std::array<float, kLines> d {};
    std::array<float, kLines> o {};
    const float a = dampA * open + fz; // Freeze: Tiefpass flach
    for (std::size_t i = 0; i < kLines; ++i)
    {
        cur_[i] += (target_[i] - cur_[i]) * glideCoeff_;
        // Gekoppelter Sinus-Oszillator (amplitudenstabil, deterministisch)
        lfoS_[i] += lfoK_[i] * lfoC_[i];
        lfoC_[i] -= lfoK_[i] * lfoS_[i];
        const float delay = cur_[i] + modDepth_ * lfoS_[i];

        // Allpass-Interpolation erster Ordnung, Bruchteil in [0,5; 1,5): verlustfrei und stabil.
        const int ip = static_cast<int>(delay - 0.5f);
        const float frac = delay - static_cast<float>(ip);
        const float eta = (1.0f - frac) / (1.0f + frac);
        const auto& line = lines_[i];
        const float x0 = line[(write_ - static_cast<std::size_t>(ip)) & mask_];
        const float x1 = line[(write_ - static_cast<std::size_t>(ip) - 1) & mask_];
        const float y = flush(eta * (x0 - apY_[i]) + x1);
        apY_[i] = y;
        d[i] = y;

        lp_[i] = flush(lp_[i] + a * (y - lp_[i]));
        if (decayK != gainK_ || cur_[i] != gainLen_[i])
        {
            gainLen_[i] = cur_[i];
            gain_[i] = std::exp(decayK * cur_[i]);
        }
        const float g = gain_[i] * open + fz; // Freeze: g = 1
        o[i] = g * lp_[i];
    }
    gainK_ = decayK;
    hadamard8(o);
    for (std::size_t i = 0; i < kLines; ++i)
    {
        const float v = o[i] + ((i & 1u) == 0 ? xl : xr);
        lines_[i][write_] = flush(std::clamp(v, -kLimit, kLimit));
    }
    write_ = (write_ + 1) & mask_;

    float sl = 0.0f, sr = 0.0f;
    for (std::size_t i = 0; i < kLines; ++i)
    {
        sl += kTapL[i] * d[i];
        sr += kTapR[i] * d[i];
    }
    outL = sl;
    outR = sr;
}

float FdnTank::normGain(float meanLength, float decayK, float dampA)
{
    // Leistungsverstärkung einer Linie y = x + g * TP(y verzögert) für weißes Rauschen (Formel wie
    // dubcycling-Reverb): H = 1 + c / sqrt((1 + d^2 - c)^2 - 4 d^2), c = (g * a)^2, d = 1 - a;
    // bei a = 1 ist das 1 / (1 - g^2). Jede Linie trägt dann H * sigma^2, die Abgriffe summieren
    // 8 (nahezu unkorrelierte) Linien: Gain = 1 / sqrt(8 H).
    const double g = std::exp(static_cast<double>(decayK) * meanLength);
    const double a = dampA;
    const double d = 1.0 - a;
    const double c = (g * a) * (g * a);
    const double k = 1.0 + d * d - c;
    const double denom = std::sqrt(std::max(k * k - 4.0 * d * d, 1e-12));
    const double h = 1.0 + c / denom;
    return static_cast<float>(1.0 / std::sqrt(8.0 * h));
}

float FdnTank::onePoleA(float hz, double sampleRate)
{
    const float f = std::clamp(hz, 1.0f, 0.45f * static_cast<float>(sampleRate));
    return 1.0f - std::exp(-kTwoPi * f / static_cast<float>(sampleRate));
}

} // namespace dd
