#include "engine/Envelope.h"
#include <algorithm>
#include <cmath>

namespace dd {

void Envelope::prepare(double sampleRate)
{
    sr_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    stage_ = Stage::Idle;
    level_ = 0.0;
    remaining_ = 0;
}

void Envelope::setParams(const EnvParams& p)
{
    p_.attack = std::max(0.0f, p.attack);
    p_.hold = std::max(0.0f, p.hold);
    p_.decay = std::max(0.0f, p.decay);
    p_.sustain = std::clamp(p.sustain, 0.0f, 1.0f);
    p_.release = std::max(0.0f, p.release);
}

int Envelope::toSamples(float seconds) const
{
    return static_cast<int>(std::lround(static_cast<double>(seconds) * sr_));
}

void Envelope::startRamp(double target, int samples)
{
    target_ = target;
    remaining_ = samples;
}

// Lineare Rampe: erreicht das Ziel exakt nach 'remaining_' Schritten,
// auch wenn sie mitten im Pegelbereich startet.
void Envelope::stepRamp()
{
    level_ += (target_ - level_) / static_cast<double>(remaining_);
    if (--remaining_ <= 0)
    {
        level_ = target_;
        remaining_ = 0;
    }
}

void Envelope::enterAttack(double fraction)
{
    stage_ = Stage::Attack;
    const int n = static_cast<int>(std::lround(static_cast<double>(toSamples(p_.attack)) * fraction));
    if (n <= 0)
    {
        // Attack-Zeit 0: sofort auf 1, der Hold-Zweig in process() uebernimmt.
        level_ = 1.0;
        stage_ = Stage::Hold;
        remaining_ = toSamples(p_.hold);
        return;
    }
    startRamp(1.0, n);
}

void Envelope::enterDecay()
{
    const int n = toSamples(p_.decay);
    if (n <= 0)
    {
        level_ = p_.sustain;
        stage_ = Stage::Sustain;
        return;
    }
    stage_ = Stage::Decay;
    startRamp(p_.sustain, n);
}

void Envelope::enterRelease()
{
    const int n = toSamples(p_.release);
    if (n <= 0 || level_ <= 0.0)
    {
        level_ = 0.0;
        stage_ = Stage::Idle;
        return;
    }
    stage_ = Stage::Release;
    startRamp(0.0, n);
}

void Envelope::gateOn()
{
    switch (stage_)
    {
    case Stage::Idle:
        level_ = 0.0;
        enterAttack(1.0);
        break;
    case Stage::Release:
    case Stage::Kill:
        enterAttack(1.0 - level_);
        break;
    default:
        break; // laeuft bereits: Legato, kein Neustart
    }
}

void Envelope::gateOff()
{
    if (stage_ == Stage::Idle || stage_ == Stage::Release || stage_ == Stage::Kill)
        return;
    enterRelease();
}

void Envelope::kill()
{
    if (stage_ == Stage::Idle)
        return;
    stage_ = Stage::Kill;
    startRamp(0.0, std::max(1, static_cast<int>(std::lround(0.005 * sr_))));
}

// Uebergaenge geschehen "lazy" im jeweils naechsten Aufruf, damit der Spitzenwert 1.0
// auch bei Hold = 0 und Decay = 0 genau ein Sample lang ausgegeben wird.
float Envelope::process()
{
    switch (stage_)
    {
    case Stage::Idle:
        return 0.0f;
    case Stage::Attack:
        stepRamp();
        if (remaining_ == 0)
        {
            stage_ = Stage::Hold;
            remaining_ = toSamples(p_.hold);
        }
        break;
    case Stage::Hold:
        if (remaining_ <= 0)
        {
            enterDecay();
            return process();
        }
        --remaining_;
        break;
    case Stage::Decay:
        stepRamp();
        if (remaining_ == 0)
            stage_ = Stage::Sustain;
        break;
    case Stage::Sustain:
        level_ = p_.sustain;
        break;
    case Stage::Release:
    case Stage::Kill:
        stepRamp();
        if (remaining_ == 0)
            stage_ = Stage::Idle;
        break;
    }
    return static_cast<float>(level_);
}

} // namespace dd
