#pragma once

#include "DynCore.h"
#include <array>

/**
    DSP von FH Transient Shaper 2: Anschlag und Ausklang in bis zu 4 Bändern getrennt formen, ohne Latenz.

    Bandtrennung: drei Linkwitz-Riley-Weichen 4. Ordnung (je zwei Butterworth-SVF, TPT, double), hintereinander:
        x -> LP(f1) = L1 | HP(f1) -> LP(f2) = L2 | HP(f2) -> LP(f3) = T3 | HP(f3) = T4
        T1 = AP(f3) AP(f2) L1,  T2 = AP(f3) L2       (Allpässe gleichen die Phase der übrigen Weichen an)
    Die Summe der vier Teile ist AP(f1) AP(f2) AP(f3) x: Betrag exakt flach, nur die Phase dreht. Mit weniger als
    vier Bändern werden die oberen Teile zusammengelegt (Band n = alles über der letzten benutzten Weiche) - der
    Signalweg bleibt derselbe, ein Wechsel der Bandzahl knackt also nicht.

    Je Band (Pegel = lauteste Kanal-Spitze, gleitendes Maximum, Fenster nach der tiefsten Frequenz im Band):
      Anschlag A = dB(schnell: Attack 1 ms) - dB(träge: Attack T/2), beide Release T        -> > 0 beim Einsatz
      Ausklang S = dB(lang: Release 5 T)    - dB(kurz: Release T/2), beide Attack 1 ms      -> > 0 im Ausklingen
      T = Hüllkurvenzeit 10..500 ms (oder Notenwert bei Tempo-Sync).
      Verstärkung (dB) = Amount * (Attack * A + Sustain * S), höchstens +/-24 dB. Positiver Ausklang wird zwischen
      -80 und -60 dBFS ausgeblendet (kein Hochziehen des Rauschteppichs).
      Attack -100 % glättet den Einsatz auf die träge Hüllkurve, +100 % verdoppelt ihn (in dB); Sustain ebenso.

    Danach Auto-Gain (Leistung vor/nach, 1,5 s gemittelt, +/-12 dB), Output, optional Clip (weich, nie über 0 dBFS).

    Bitgenau: Ist nichts wirksam (Amount 0 oder alle benutzten Bänder auf 0/umgangen, kein Solo), läuft das Signal
    unverändert durch (Output 0 dB, Clip aus). Der Wechsel zwischen unverändert und Bandweg wird in 20 ms überblendet.
*/
class TransientShaper2Dsp
{
public:
    static constexpr int maxBands = 4;
    static constexpr int numCrossovers = maxBands - 1;
    static constexpr float maxGainDb = 24.0f;
    static constexpr float minTimeMs = 10.0f, maxTimeMs = 500.0f;
    static constexpr float autoGainLimitDb = 12.0f;
    using Crossovers = std::array<float, numCrossovers>;

    struct Band
    {
        float attack = 0.0f;    // -1..+1
        float sustain = 0.0f;   // -1..+1
        bool solo = false;
        bool bypass = false;
    };

    struct Settings
    {
        int bands = 4;                                    // 1..4
        Crossovers crossoverHz { 120.0f, 1000.0f, 6000.0f };
        std::array<Band, maxBands> band {};
        float timeMs = 80.0f;                             // Hüllkurvenzeit (bei Sync schon umgerechnet)
        float amount = 1.0f;                              // 0..1
        bool autoGain = false;
        bool clip = false;
        float outputDb = 0.0f;
    };

    /** Notenwerte für Tempo-Sync (Viertel = 1). */
    static juce::StringArray divisionNames();
    static double divisionBeats (int index);
    static constexpr int defaultDivision = 5;   // 1/16
    static float syncedTimeMs (int division, double bpm);

    /** Trennfrequenzen aufsteigend mit mindestens 1/4 Oktave Abstand, 20 Hz..20 kHz. */
    static Crossovers orderedCrossovers (Crossovers);
    static constexpr float minCrossoverRatio = 1.19f;   // 1/4 Oktave

    static float softClip (float x) noexcept
    {
        const float a = std::abs (x);
        if (a <= 0.8f)
            return x;
        const float y = 0.8f + 0.2f * std::tanh ((a - 0.8f) / 0.2f);
        return x < 0.0f ? -y : y;
    }

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset();
    void process (juce::AudioBuffer<float>&, const Settings&);

    /** Nur die Bandtrennung (ein Kanal, feste Frequenzen): zerlegt in die vier Teile. Für den Test. */
    static void split (const float* in, int n, double sampleRate, Crossovers hz, std::array<std::vector<float>, maxBands>& out);

    // Für Tests
    float getBandGainDb (int b) const noexcept     { return lastGainDb[(size_t) b]; }
    float getAutoGainDb() const noexcept           { return dyn::toDb (autoGain.getCurrentValue()); }
    bool isPassingThrough() const noexcept         { return active.getCurrentValue() == 0.0f && ! active.isSmoothing(); }

    // Anzeige: je Band Pegel (Spitze), stärkste Verstärkung/Absenkung seit dem letzten Abholen
    struct BandMeter { std::atomic<float> level { 0.0f }, boost { 0.0f }, cut { 0.0f }; };
    std::array<BandMeter, maxBands> meter;
    std::atomic<float> meterAutoGainDb { 0.0f };

private:
    /** Butterworth-SVF 2. Ordnung (TPT). */
    struct Coeffs { double a1 = 1, a2 = 0, a3 = 0, k = juce::MathConstants<double>::sqrt2; };
    struct Svf
    {
        double ic1 = 0, ic2 = 0;
        void reset() noexcept { ic1 = ic2 = 0; }
        inline void tick (double x, const Coeffs& c, double& lp, double& bp) noexcept
        {
            const double v3 = x - ic2;
            const double v1 = c.a1 * ic1 + c.a2 * v3;
            const double v2 = ic2 + c.a2 * ic1 + c.a3 * v3;
            ic1 = 2.0 * v1 - ic1;
            ic2 = 2.0 * v2 - ic2;
            bp = v1;
            lp = v2;
        }
        inline double lowpass (double x, const Coeffs& c) noexcept  { double lp, bp; tick (x, c, lp, bp); return lp; }
        inline double highpass (double x, const Coeffs& c) noexcept { double lp, bp; tick (x, c, lp, bp); return x - c.k * bp - lp; }
        inline double allpass (double x, const Coeffs& c) noexcept  { double lp, bp; tick (x, c, lp, bp); return x - 2.0 * c.k * bp; }
    };

    /** Drei LR4-Weichen und die Allpässe für die tieferen Teile, ein Kanal. */
    struct ChannelFilters
    {
        std::array<std::array<Svf, 4>, numCrossovers> cross;   // je Weiche: LP, LP, HP, HP
        Svf ap2for1, ap3for1, ap3for2;

        void reset() noexcept
        {
            for (auto& c : cross)
                for (auto& f : c)
                    f.reset();
            ap2for1.reset();
            ap3for1.reset();
            ap3for2.reset();
        }

        inline void split (double x, const std::array<Coeffs, numCrossovers>& c, double out[maxBands]) noexcept
        {
            const double l1 = cross[0][1].lowpass (cross[0][0].lowpass (x, c[0]), c[0]);
            const double r1 = cross[0][3].highpass (cross[0][2].highpass (x, c[0]), c[0]);
            const double l2 = cross[1][1].lowpass (cross[1][0].lowpass (r1, c[1]), c[1]);
            const double r2 = cross[1][3].highpass (cross[1][2].highpass (r1, c[1]), c[1]);
            out[2] = cross[2][1].lowpass (cross[2][0].lowpass (r2, c[2]), c[2]);
            out[3] = cross[2][3].highpass (cross[2][2].highpass (r2, c[2]), c[2]);
            out[0] = ap3for1.allpass (ap2for1.allpass (l1, c[1]), c[2]);
            out[1] = ap3for2.allpass (l2, c[2]);
        }
    };

    struct Detector
    {
        dyn::SlidingMax peak;
        float fast = 0, slow = 0, longEnv = 0, shortEnv = 0;
        void reset() { peak.reset(); fast = slow = longEnv = shortEnv = 0; }
    };

    static Coeffs coeffsFor (double hz, double sampleRate);
    static bool isEffective (const Settings&);
    int detectorWindow (int group, int bands) const;

    double sampleRate = 44100.0;
    std::array<ChannelFilters, 2> filters;
    std::array<Coeffs, numCrossovers> coeffs;
    std::array<double, numCrossovers> smoothedHz { 120.0, 1000.0, 6000.0 };
    std::array<Detector, maxBands> detectors;
    std::array<float, maxBands> lastGainDb { 0, 0, 0, 0 };
    juce::SmoothedValue<float> active { 0.0f };   // 0 = unverändert, 1 = Bandweg
    std::array<juce::SmoothedValue<float>, maxBands> attackAmt, sustainAmt, bandOut;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> output { 1.0f }, autoGain { 1.0f };
    double powerIn = 0.0, powerOut = 0.0;
    bool first = true;
};
