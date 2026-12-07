// Messprogramm für FH Transient Shaper 2 - läuft im Release-CI, Release nur wenn alles grün ist.
#include "TransientShaper2Dsp.h"
#include "PbTest.h"

using Dsp = TransientShaper2Dsp;
using pbtest::Buffer;

namespace
{
    constexpr double sr = 48000.0;

    float gainDb (float a, float b) { return pbtest::toDb (a) - pbtest::toDb (b); }

    /** Sinus, der bei onset (s) hart einsetzt (im Nulldurchgang) und bis zum Ende läuft. */
    Buffer toneFrom (double hz, double onset, double seconds, float amp)
    {
        Buffer b (2, (int) (seconds * sr));
        b.clear();
        const int start = (int) (onset * sr);
        for (int i = start; i < b.getNumSamples(); ++i)
            for (int ch = 0; ch < 2; ++ch)
                b.setSample (ch, i, amp * (float) std::sin (juce::MathConstants<double>::twoPi * hz * (i - start) / sr));
        return b;
    }

    /** Schläge: abklingendes Rauschen + Ton, alle period Sekunden. */
    Buffer hits (double seconds, double period, double tau)
    {
        Buffer b (2, (int) (seconds * sr));
        juce::Random rng (11);
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / sr, ph = std::fmod (t, period);
            const double env = std::exp (-ph / tau);
            const float x = (float) (env * (0.3 * (rng.nextFloat() * 2.0f - 1.0f) + 0.4 * std::sin (juce::MathConstants<double>::twoPi * 90.0 * ph)));
            b.setSample (0, i, x);
            b.setSample (1, i, x);
        }
        return b;
    }

    Buffer run (Dsp::Settings s, Buffer x, int block = 512)
    {
        Dsp d;
        d.prepare (sr, block, 2);
        for (int start = 0; start < x.getNumSamples(); start += block)
        {
            const int n = juce::jmin (block, x.getNumSamples() - start);
            Buffer view (x.getArrayOfWritePointers(), x.getNumChannels(), start, n);
            d.process (view, s);
        }
        return x;
    }

    int differingSamples (const Buffer& a, const Buffer& b, int from = 0)
    {
        int diff = 0;
        for (int ch = 0; ch < a.getNumChannels(); ++ch)
            for (int i = from; i < a.getNumSamples(); ++i)
                if (a.getSample (ch, i) != b.getSample (ch, i))
                    ++diff;
        return diff;
    }

    float windowRms (const Buffer& b, double from, double to)
    {
        return pbtest::rms (b, (int) (from * sr), (int) ((to - from) * sr));
    }
}

int main()
{
    pbtest::Report r ("FH Transient Shaper 2");
    const Dsp::Settings def;

    //==========================================================================
    // Grundlagen
    {
        auto x = pbtest::silence (0.5, sr);
        Dsp::Settings s;
        for (auto& b : s.band) { b.attack = 1.0f; b.sustain = 1.0f; }
        x = run (s, x);
        r.check (pbtest::peak (x) < 1.0e-6f, "Stille bleibt still (alle Regler voll)");

        auto n = pbtest::noise (1.0, sr, 1.0f);
        for (int k = 0; k < 4; ++k) { s.band[(size_t) k].attack = k % 2 ? -1.0f : 1.0f; s.band[(size_t) k].sustain = k % 2 ? 1.0f : -1.0f; }
        s.timeMs = 10.0f;
        n = run (s, n);
        r.check (pbtest::allFinite (n), "lautes Rauschen, extreme Regler: keine ungültigen Werte");

        const auto o = Dsp::orderedCrossovers ({ 5000.0f, 1000.0f, 100.0f });
        r.check (o[0] < o[1] && o[1] < o[2] && o[1] >= o[0] * Dsp::minCrossoverRatio * 0.999f, "Trennfrequenzen werden aufsteigend geordnet");
        r.check (pbtest::near (Dsp::syncedTimeMs (5, 120.0), 125.0f, 0.01f), "Tempo-Sync: 1/16 bei 120 BPM = 125 ms");
        r.check (pbtest::near (Dsp::syncedTimeMs (13, 60.0), Dsp::maxTimeMs, 0.01f), "Tempo-Sync: begrenzt auf 500 ms");
    }

    //==========================================================================
    // Bandtrennung: Summe flach, Bänder trennen
    {
        const Dsp::Crossovers hz { 120.0f, 1000.0f, 6000.0f };
        float worst = 0.0f;
        for (double f : { 25.0, 60.0, 120.0, 300.0, 700.0, 1000.0, 2000.0, 4500.0, 6000.0, 9000.0, 15000.0, 20000.0 })
        {
            const auto x = pbtest::sine (f, 1.0, sr, 0.5f, 1);
            std::array<std::vector<float>, Dsp::maxBands> parts;
            Dsp::split (x.getReadPointer (0), x.getNumSamples(), sr, hz, parts);
            Buffer sum (1, x.getNumSamples());
            for (int i = 0; i < x.getNumSamples(); ++i)
                sum.setSample (0, i, parts[0][(size_t) i] + parts[1][(size_t) i] + parts[2][(size_t) i] + parts[3][(size_t) i]);
            const int from = (int) (0.5 * sr), len = (int) (0.5 * sr);
            worst = juce::jmax (worst, std::abs (gainDb (pbtest::magnitudeAt (sum, f, sr, 0, from, len), pbtest::magnitudeAt (x, f, sr, 0, from, len))));
        }
        r.check (worst < 0.01f, "Bandtrennung: Summe der 4 Teile flach (25 Hz..20 kHz), Abweichung " + pbtest::fmt (worst, 4) + " dB");

        const auto bandLevels = [&] (double f)
        {
            const auto x = pbtest::sine (f, 1.0, sr, 0.5f, 1);
            std::array<std::vector<float>, Dsp::maxBands> parts;
            Dsp::split (x.getReadPointer (0), x.getNumSamples(), sr, hz, parts);
            std::array<float, 4> db {};
            for (int b = 0; b < 4; ++b)
            {
                Buffer p (1, x.getNumSamples());
                p.copyFrom (0, 0, parts[(size_t) b].data(), x.getNumSamples());
                db[(size_t) b] = gainDb (pbtest::magnitudeAt (p, f, sr, 0, (int) (0.5 * sr), (int) (0.5 * sr)), 0.5f);
            }
            return db;
        };
        const auto low = bandLevels (40.0), high = bandLevels (16000.0), mid = bandLevels (2500.0), cross = bandLevels (1000.0);
        r.check (low[0] > -0.3f && low[2] < -60.0f && low[3] < -80.0f, "40 Hz liegt in Band 1 (" + pbtest::fmt (low[0]) + " dB, Band 3 " + pbtest::fmt (low[2], 0) + " dB)");
        r.check (high[3] > -0.3f && high[0] < -80.0f && high[1] < -60.0f, "16 kHz liegt in Band 4 (" + pbtest::fmt (high[3]) + " dB, Band 1 " + pbtest::fmt (high[0], 0) + " dB)");
        r.check (mid[2] > -1.0f && mid[0] < -60.0f && mid[3] < -15.0f, "2,5 kHz liegt in Band 3 (" + pbtest::fmt (mid[2]) + " dB)");
        r.check (pbtest::near (cross[1], -6.02f, 0.3f) && pbtest::near (cross[2], -6.02f, 0.3f),
                 "an der Trennfrequenz 1 kHz je Band -6 dB (LR4): " + pbtest::fmt (cross[1]) + " / " + pbtest::fmt (cross[2]) + " dB");

        // ganzer Signalweg mit allen Bändern solo (Bandweg aktiv, Verstärkung 0 dB): ebenfalls flach
        Dsp::Settings s;
        for (auto& b : s.band) b.solo = true;
        float worstPath = 0.0f;
        for (double f : { 50.0, 120.0, 1000.0, 3000.0, 6000.0, 12000.0 })
        {
            const auto x = pbtest::sine (f, 1.0, sr, 0.3f);
            const auto y = run (s, x);
            const int from = (int) (0.5 * sr), len = (int) (0.5 * sr);
            worstPath = juce::jmax (worstPath, std::abs (gainDb (pbtest::magnitudeAt (y, f, sr, 0, from, len), pbtest::magnitudeAt (x, f, sr, 0, from, len))));
        }
        r.check (worstPath < 0.05f, "Bandweg mit 0 dB je Band: Frequenzgang flach, Abweichung " + pbtest::fmt (worstPath, 4) + " dB");

        // Solo eines Bandes: nur dieses Band zu hören
        Dsp::Settings solo;
        solo.band[3].solo = true;
        const auto bass = run (solo, pbtest::sine (60.0, 1.0, sr, 0.5f));
        r.check (pbtest::rmsDb (bass, (int) (0.5 * sr)) < -70.0f, "Solo Band 4: 60 Hz verschwindet (" + pbtest::fmt (pbtest::rmsDb (bass, (int) (0.5 * sr)), 0) + " dBFS)");
    }

    //==========================================================================
    // Bitgenau bei 0 %
    {
        const auto x = pbtest::noise (1.0, sr, 0.7f, 2, 3);
        r.check (differingSamples (run (def, x), x) == 0, "Standard (alle Bänder 0 %): bitgenau");

        Dsp::Settings s;
        for (auto& b : s.band) { b.attack = 0.8f; b.sustain = -0.6f; }
        s.amount = 0.0f;
        s.autoGain = true;
        r.check (differingSamples (run (s, x), x) == 0, "Amount 0 % (Bänder verstellt, Auto-Gain an): bitgenau");

        s.amount = 1.0f;
        for (auto& b : s.band) b.bypass = true;
        r.check (differingSamples (run (s, x), x) == 0, "alle Bänder auf Bypass: bitgenau");

        Dsp::Settings three;
        three.bands = 3;
        three.band[3].attack = 1.0f;   // Band 4 nicht benutzt
        r.check (differingSamples (run (three, x), x) == 0, "3 Bänder, nur das unbenutzte 4. verstellt: bitgenau");

        // erst wirksam, dann zurück auf 0: nach der Überblendung wieder bitgenau
        Dsp d;
        d.prepare (sr, 512, 2);
        auto y = x;
        Dsp::Settings on;
        on.band[1].attack = 0.5f;
        on.autoGain = true;
        for (int start = 0; start < y.getNumSamples(); start += 512)
        {
            Buffer view (y.getArrayOfWritePointers(), 2, start, juce::jmin (512, y.getNumSamples() - start));
            d.process (view, start < y.getNumSamples() / 2 ? on : def);
        }
        r.check (differingSamples (y, x, (int) (0.7 * sr)) == 0 && d.isPassingThrough(), "nach Zurückdrehen auf 0 %: wieder bitgenau (nach 20 ms Überblendung)");
    }

    //==========================================================================
    // Attack je Band: betont / dämpft den Einsatz nur im eigenen Band, Dauerton unverändert
    {
        const double bandHz[] = { 60.0, 400.0, 2500.0, 11000.0 };
        const double onset = 0.2;
        for (int b = 0; b < 4; ++b)
        {
            const auto x = toneFrom (bandHz[b], onset, 0.9, 0.3f);
            Dsp::Settings up, down, other;
            up.band[(size_t) b].attack = 1.0f;
            down.band[(size_t) b].attack = -1.0f;
            other.band[(size_t) ((b + 2) % 4)].attack = 1.0f;
            const auto yu = run (up, x), yd = run (down, x), yo = run (other, x);

            const float ref = windowRms (x, onset + 0.003, onset + 0.020);
            const float boost = gainDb (windowRms (yu, onset + 0.003, onset + 0.020), ref);
            const float damp = gainDb (windowRms (yd, onset + 0.003, onset + 0.020), ref);
            const float otherDb = gainDb (windowRms (yo, onset + 0.003, onset + 0.020), ref);
            const float steady = gainDb (windowRms (yu, onset + 0.55, onset + 0.65), windowRms (x, onset + 0.55, onset + 0.65));
            const auto name = "Band " + juce::String (b + 1) + " (" + juce::String ((int) bandHz[b]) + " Hz)";
            r.check (boost > 4.0f, name + ": Attack +100 % betont den Einsatz um " + pbtest::fmt (boost, 1) + " dB");
            r.check (damp < -3.0f, name + ": Attack -100 % dämpft den Einsatz um " + pbtest::fmt (damp, 1) + " dB");
            r.check (std::abs (otherDb) < 0.5f, name + ": Attack in einem anderen Band lässt es unverändert (" + pbtest::fmt (otherDb) + " dB)");
            r.check (std::abs (steady) < 0.3f, name + ": Dauerton danach unverändert (" + pbtest::fmt (steady) + " dB)");
        }

        // Amount skaliert: 50 % gibt (in dB) etwa die Hälfte
        const auto x = toneFrom (2500.0, onset, 0.6, 0.3f);
        Dsp::Settings full, half;
        full.band[2].attack = half.band[2].attack = 1.0f;
        half.amount = 0.5f;
        const float ref = windowRms (x, onset + 0.003, onset + 0.020);
        const float gf = gainDb (windowRms (run (full, x), onset + 0.003, onset + 0.020), ref);
        const float gh = gainDb (windowRms (run (half, x), onset + 0.003, onset + 0.020), ref);
        r.check (gh > 0.35f * gf && gh < 0.65f * gf, "Amount 50 %: halbe Wirkung (" + pbtest::fmt (gh, 1) + " von " + pbtest::fmt (gf, 1) + " dB)");

        // weniger Bänder: Band 2 von 2 umfasst alles über der 1. Trennung
        Dsp::Settings two;
        two.bands = 2;
        two.band[1].attack = 1.0f;
        const auto y = run (two, toneFrom (9000.0, onset, 0.6, 0.3f));
        const auto x9 = toneFrom (9000.0, onset, 0.6, 0.3f);
        r.check (gainDb (windowRms (y, onset + 0.003, onset + 0.020), windowRms (x9, onset + 0.003, onset + 0.020)) > 4.0f,
                 "2 Bänder: Band 2 formt auch 9 kHz");
    }

    //==========================================================================
    // Sustain und Hüllkurvenzeit: Dauer der Ausklang-Anhebung wächst mit der Zeit
    {
        // Ton 0,5 springt auf 0,05 (-20 dB) und bleibt: Sustain hebt den Ausklang an, bis die lange Hüllkurve folgt
        const auto stepDown = []
        {
            Buffer b (2, (int) (4.0 * sr));
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const float amp = i < (int) (0.5 * sr) ? 0.5f : 0.05f;
                const float v = amp * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / sr);
                b.setSample (0, i, v);
                b.setSample (1, i, v);
            }
            return b;
        }();

        const auto measure = [&] (float timeMs, float sustain, float& durationMs, float& extremeDb)
        {
            Dsp d;
            d.prepare (sr, 48, 2);
            Dsp::Settings s;
            s.bands = 1;
            s.band[0].sustain = sustain;
            s.timeMs = timeMs;
            auto x = stepDown;
            int last = -1;
            extremeDb = 0.0f;
            for (int start = 0, k = 0; start < x.getNumSamples(); start += 48, ++k)
            {
                Buffer view (x.getArrayOfWritePointers(), 2, start, 48);
                d.process (view, s);
                if (start >= (int) (0.5 * sr))
                {
                    const float gdb = d.getBandGainDb (0);
                    if (std::abs (gdb) > std::abs (extremeDb)) extremeDb = gdb;
                    if (std::abs (gdb) > 3.0f) last = start;
                }
            }
            durationMs = last < 0 ? 0.0f : (float) ((last - 0.5 * sr) * 1000.0 / sr);
        };

        float d40, d160, e40, e160, dNeg, eNeg;
        measure (40.0f, 1.0f, d40, e40);
        measure (160.0f, 1.0f, d160, e160);
        measure (80.0f, -1.0f, dNeg, eNeg);
        r.check (e40 > 10.0f && e160 > 10.0f, "Sustain +100 %: Ausklang angehoben (" + pbtest::fmt (e40, 1) + " / " + pbtest::fmt (e160, 1) + " dB)");
        r.check (d40 > 200.0f && d160 > 3.0f * d40 && d160 < 5.0f * d40,
                 "Sustain-Dauer wächst mit der Hüllkurvenzeit: 40 ms -> " + pbtest::fmt (d40, 0) + " ms, 160 ms -> " + pbtest::fmt (d160, 0)
                     + " ms (Verhältnis " + pbtest::fmt (d160 / juce::jmax (1.0f, d40), 2) + ", erwartet etwa 4)");
        r.check (eNeg < -10.0f, "Sustain -100 %: Ausklang abgesenkt (" + pbtest::fmt (eNeg, 1) + " dB)");

        // Sustain wirkt nicht auf den Einsatz
        const auto x = toneFrom (1000.0, 0.2, 0.6, 0.3f);
        Dsp::Settings s;
        s.bands = 1;
        s.band[0].sustain = 1.0f;
        const float onsetDb = gainDb (windowRms (run (s, x), 0.203, 0.220), windowRms (x, 0.203, 0.220));
        r.check (std::abs (onsetDb) < 1.0f, "Sustain lässt den Einsatz unverändert (" + pbtest::fmt (onsetDb) + " dB)");
    }

    //==========================================================================
    // Auto-Gain
    {
        const auto x = hits (8.0, 0.25, 0.05);
        Dsp::Settings s;
        for (auto& b : s.band) b.sustain = 1.0f;
        const auto off = run (s, x);
        s.autoGain = true;
        const auto on = run (s, x);
        const int from = (int) (4.0 * sr), len = (int) (4.0 * sr);
        const float in = pbtest::rmsDb (x, from, len);
        const float dOff = pbtest::rmsDb (off, from, len) - in, dOn = pbtest::rmsDb (on, from, len) - in;
        r.check (dOff > 1.0f, "ohne Auto-Gain: Sustain +100 % macht lauter (" + pbtest::fmt (dOff, 1) + " dB)");
        r.check (std::abs (dOn) < 1.0f, "mit Auto-Gain: Lautheit wie am Eingang (" + pbtest::fmt (dOn, 2) + " dB)");

        Dsp::Settings a;
        for (auto& b : a.band) b.attack = -1.0f;
        const auto offA = run (a, x);
        a.autoGain = true;
        const auto onA = run (a, x);
        const float dOffA = pbtest::rmsDb (offA, from, len) - in, dOnA = pbtest::rmsDb (onA, from, len) - in;
        r.check (dOffA < -1.0f && std::abs (dOnA) < 1.0f, "Attack -100 %: ohne Auto-Gain " + pbtest::fmt (dOffA, 1) + " dB, mit " + pbtest::fmt (dOnA, 2) + " dB");
    }

    //==========================================================================
    // Output, Clip, Mono, Knackser
    {
        Dsp::Settings s;
        s.outputDb = 6.0f;
        const auto x = pbtest::sine (1000.0, 0.5, sr, 0.1f);
        const float g = pbtest::rmsDb (run (s, x), (int) (0.2 * sr)) - pbtest::rmsDb (x, (int) (0.2 * sr));
        r.check (pbtest::near (g, 6.0f, 0.05f), "Output +6 dB: " + pbtest::fmt (g) + " dB");

        Dsp::Settings c;
        c.clip = true;
        c.outputDb = 12.0f;
        for (auto& b : c.band) b.attack = 1.0f;
        const auto y = run (c, hits (1.0, 0.25, 0.05));
        r.check (pbtest::peak (y) <= 1.0f, "Clip: Ausgang nie über 0 dBFS (" + pbtest::fmt (pbtest::peakDb (y)) + " dBFS)");

        auto mono = pbtest::noise (0.5, sr, 0.5f, 1);
        const auto monoRef = mono;
        Dsp d;
        d.prepare (sr, 512, 1);
        d.process (mono, def);
        r.check (differingSamples (mono, monoRef) == 0, "Mono: Standard bitgenau");
        Dsp::Settings m;
        m.band[0].attack = 1.0f;
        d.process (mono, m);
        r.check (pbtest::allFinite (mono), "Mono: verarbeitet ohne ungültige Werte");

        // Regler und Trennfrequenzen springen im laufenden Ton: keine Sprünge im Ausgang
        Dsp k;
        k.prepare (sr, 256, 2);
        auto tone = pbtest::sine (300.0, 2.0, sr, 0.4f);
        const float inStep = pbtest::maxStep (tone);
        for (int start = 0, blk = 0; start < tone.getNumSamples(); start += 256, ++blk)
        {
            Dsp::Settings v;
            const int phase = (blk / 40) % 4;   // alle ~0,2 s anders
            v.band[1].attack = phase == 1 ? 0.6f : phase == 3 ? -0.6f : 0.0f;
            v.band[1].sustain = phase == 2 ? 0.5f : 0.0f;
            v.crossoverHz = phase >= 2 ? Dsp::Crossovers { 200.0f, 2000.0f, 8000.0f } : Dsp::Crossovers { 120.0f, 1000.0f, 6000.0f };
            v.bands = phase == 3 ? 2 : 4;
            Buffer view (tone.getArrayOfWritePointers(), 2, start, juce::jmin (256, tone.getNumSamples() - start));
            k.process (view, v);
        }
        const float outStep = pbtest::maxStep (tone);
        r.check (pbtest::allFinite (tone) && outStep < 1.5f * inStep,
                 "Regler, Weichen und Bandzahl ändern im Ton: keine Sprünge (" + pbtest::fmt (outStep, 4) + " / " + pbtest::fmt (inStep, 4) + ")");
    }

    return r.finish();
}
