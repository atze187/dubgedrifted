#pragma once
#include <vector>

namespace dd {

// Resonator: Feedback-Kammfilter (ein Kanal). y[n] = x[n] + fb * y[n - D], D = sr / freq mit
// linear interpoliertem Bruchteil. Der Ausgang wird mit (1 - fb) normiert: Spitzenverstärkung
// bei der Resonanz 1, der Pegel bleibt durch den Eingang beschränkt (|out| <= max|x|), auch bei
// fb = 0,98. fb = 0 ist bit-genau transparent. Die lineare Interpolation dämpft hohe Frequenzen
// leicht in der Schleife; das ist als natürliche Dämpfung gewollt.
// Frequenzänderungen werden vom Aufrufer pro Sample geglättet (Rampe); die Interpolation
// des Bruchteils macht die Delay-Änderung stetig, es gibt kein Knacken.
class Resonator
{
public:
    void prepare(double sampleRate);
    void reset();
    // delaySamples wird auf [2, maxDelay] geklemmt, feedback 0..0,98.
    float process(float x, float delaySamples, float feedback);

    static constexpr float kMinFreqHz = 20.0f;

private:
    std::vector<float> buf_;
    int mask_ = 0;
    int w_ = 0;
    float maxDelay_ = 2.0f;
};

} // namespace dd
