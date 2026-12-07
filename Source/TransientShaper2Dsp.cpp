#include "TransientShaper2Dsp.h"

namespace
{
    struct Division { const char* name; double beats; };
    constexpr Division divisions[] = {
        { "1/64", 1.0 / 16.0 }, { "1/32T", 1.0 / 12.0 }, { "1/32", 0.125 }, { "1/32.", 0.1875 },
        { "1/16T", 1.0 / 6.0 }, { "1/16", 0.25 },        { "1/16.", 0.375 }, { "1/8T", 1.0 / 3.0 },
        { "1/8", 0.5 },         { "1/8.", 0.75 },        { "1/4T", 2.0 / 3.0 }, { "1/4", 1.0 },
        { "1/4.", 1.5 },        { "1/2", 2.0 },
    };

    constexpr int chunk = 32;                 // Teilblock: Weichen-Koeffizienten und Auto-Gain neu
    constexpr double crossoverSmoothMs = 30.0;
    constexpr double autoGainMs = 1500.0;
}

juce::StringArray TransientShaper2Dsp::divisionNames()
{
    juce::StringArray names;
    for (auto& d : divisions)
        names.add (d.name);
    return names;
}

double TransientShaper2Dsp::divisionBeats (int index)
{
    return divisions[juce::jlimit (0, (int) std::size (divisions) - 1, index)].beats;
}

float TransientShaper2Dsp::syncedTimeMs (int division, double bpm)
{
    if (! (bpm > 1.0 && bpm < 1000.0))
        bpm = 120.0;
    return juce::jlimit (minTimeMs, maxTimeMs, (float) (divisionBeats (division) * 60000.0 / bpm));
}

TransientShaper2Dsp::Crossovers TransientShaper2Dsp::orderedCrossovers (Crossovers hz)
{
    for (auto& f : hz)
        f = juce::jlimit (20.0f, 20000.0f, std::isfinite (f) ? f : 1000.0f);
    for (int i = 1; i < numCrossovers; ++i)
        hz[(size_t) i] = juce::jmax (hz[(size_t) i], hz[(size_t) i - 1] * minCrossoverRatio);
    if (hz.back() > 20000.0f)
    {
        hz.back() = 20000.0f;
        for (int i = numCrossovers - 2; i >= 0; --i)
            hz[(size_t) i] = juce::jmin (hz[(size_t) i], hz[(size_t) i + 1] / minCrossoverRatio);
    }
    return hz;
}

TransientShaper2Dsp::Coeffs TransientShaper2Dsp::coeffsFor (double hz, double sr)
{
    Coeffs c;
    const double g = std::tan (juce::MathConstants<double>::pi * juce::jlimit (10.0, 0.49 * sr, hz) / sr);
    c.k = juce::MathConstants<double>::sqrt2;
    c.a1 = 1.0 / (1.0 + g * (g + c.k));
    c.a2 = g * c.a1;
    c.a3 = g * c.a2;
    return c;
}

bool TransientShaper2Dsp::isEffective (const Settings& s)
{
    const int bands = juce::jlimit (1, maxBands, s.bands);
    bool any = false;
    for (int b = 0; b < bands; ++b)
    {
        const auto& band = s.band[(size_t) b];
        if (band.solo)
            return true;
        if (! band.bypass && (band.attack != 0.0f || band.sustain != 0.0f))
            any = true;
    }
    return any && s.amount > 0.0f;
}

void TransientShaper2Dsp::split (const float* in, int n, double sr, Crossovers hz, std::array<std::vector<float>, maxBands>& out)
{
    hz = orderedCrossovers (hz);
    std::array<Coeffs, numCrossovers> c;
    for (int i = 0; i < numCrossovers; ++i)
        c[(size_t) i] = coeffsFor (hz[(size_t) i], sr);
    ChannelFilters f;
    for (auto& o : out)
        o.assign ((size_t) n, 0.0f);
    double parts[maxBands];
    for (int i = 0; i < n; ++i)
    {
        f.split (in[i], c, parts);
        for (int b = 0; b < maxBands; ++b)
            out[(size_t) b][(size_t) i] = (float) parts[b];
    }
}

void TransientShaper2Dsp::prepare (double sr, int, int)
{
    sampleRate = sr;
    const int maxWindow = (int) std::ceil (0.020 * sr) + 1;
    for (auto& d : detectors)
        d.peak.prepare (maxWindow);
    active.reset (sr, 0.02);
    for (auto* v : { &attackAmt, &sustainAmt, &bandOut })
        for (auto& x : *v)
            x.reset (sr, 0.03);
    output.reset (sr, 0.05);
    autoGain.reset (sr, 0.05);
    reset();
}

void TransientShaper2Dsp::reset()
{
    for (auto& f : filters)
        f.reset();
    for (auto& d : detectors)
        d.reset();
    lastGainDb.fill (0.0f);
    powerIn = powerOut = 0.0;
    first = true;
}

int TransientShaper2Dsp::detectorWindow (int group, int) const
{
    // Fenster = eine Periode der tiefsten Frequenz im Band (Spitzenwert flattert nicht), 2,5..20 ms
    const double lowest = group == 0 ? 20.0 : smoothedHz[(size_t) group - 1];
    const double ms = juce::jlimit (2.5, 20.0, 1000.0 / lowest);
    return juce::jmax (1, (int) std::lround (ms * 0.001 * sampleRate));
}

void TransientShaper2Dsp::process (juce::AudioBuffer<float>& buffer, const Settings& s)
{
    const int numChannels = juce::jmin (2, buffer.getNumChannels());
    const int n = buffer.getNumSamples();
    if (numChannels <= 0 || n <= 0)
        return;

    const int bands = juce::jlimit (1, maxBands, s.bands);
    const auto hz = orderedCrossovers (s.crossoverHz);
    const float amount = juce::jlimit (0.0f, 1.0f, s.amount);
    const bool effective = isEffective (s);

    bool anySolo = false;
    for (int b = 0; b < bands; ++b)
        anySolo = anySolo || s.band[(size_t) b].solo;

    std::array<float, maxBands> att {}, sus {}, outGain {};
    for (int b = 0; b < maxBands; ++b)
    {
        const auto& band = s.band[(size_t) b];
        const bool on = b < bands && ! band.bypass;
        att[(size_t) b] = on ? amount * juce::jlimit (-1.0f, 1.0f, band.attack) : 0.0f;
        sus[(size_t) b] = on ? amount * juce::jlimit (-1.0f, 1.0f, band.sustain) : 0.0f;
        outGain[(size_t) b] = anySolo ? (b < bands && band.solo ? 1.0f : 0.0f) : 1.0f;
    }
    const float out = juce::Decibels::decibelsToGain (s.outputDb);

    if (first)
    {
        for (int b = 0; b < maxBands; ++b)
        {
            attackAmt[(size_t) b].setCurrentAndTargetValue (att[(size_t) b]);
            sustainAmt[(size_t) b].setCurrentAndTargetValue (sus[(size_t) b]);
            bandOut[(size_t) b].setCurrentAndTargetValue (outGain[(size_t) b]);
        }
        active.setCurrentAndTargetValue (effective ? 1.0f : 0.0f);
        output.setCurrentAndTargetValue (out);
        autoGain.setCurrentAndTargetValue (1.0f);
        for (int i = 0; i < numCrossovers; ++i)
            smoothedHz[(size_t) i] = hz[(size_t) i];
        first = false;
    }
    for (int b = 0; b < maxBands; ++b)
    {
        attackAmt[(size_t) b].setTargetValue (att[(size_t) b]);
        sustainAmt[(size_t) b].setTargetValue (sus[(size_t) b]);
        bandOut[(size_t) b].setTargetValue (outGain[(size_t) b]);
    }
    active.setTargetValue (effective ? 1.0f : 0.0f);
    output.setTargetValue (out);

    // Hüllkurven aus der Hüllkurvenzeit T
    const double T = juce::jlimit ((double) minTimeMs, (double) maxTimeMs, (double) s.timeMs);
    const float c1 = dyn::coefficient (1.0, sampleRate);
    const float cHalf = dyn::coefficient (0.5 * T, sampleRate);
    const float cT = dyn::coefficient (T, sampleRate);
    const float cLong = dyn::coefficient (5.0 * T, sampleRate);
    const double hzAlpha = 1.0 - std::exp (-(double) chunk / (crossoverSmoothMs * 0.001 * sampleRate));
    const double powerAlpha = 1.0 - std::exp (-1.0 / (autoGainMs * 0.001 * sampleRate));

    const auto follow = [] (float& env, float x, float attack, float release)
    {
        env = x + (x > env ? attack : release) * (env - x);
        if (env < 1.0e-12f)
            env = 0.0f;
    };

    auto* l = buffer.getWritePointer (0);
    auto* r = numChannels > 1 ? buffer.getWritePointer (1) : nullptr;
    std::array<float, maxBands> levelMax {}, boost {}, cut {};

    for (int start = 0; start < n; start += chunk)
    {
        const int end = juce::jmin (n, start + chunk);

        // Weichen gleiten (logarithmisch) zum Ziel, Fenster der Detektoren folgen
        bool moved = false;
        for (int i = 0; i < numCrossovers; ++i)
        {
            auto& f = smoothedHz[(size_t) i];
            const double target = hz[(size_t) i];
            if (std::abs (f - target) > 1.0e-6 * target)
            {
                f = std::exp (std::log (f) + hzAlpha * (std::log (target) - std::log (f)));
                if (std::abs (f - target) < 1.0e-4 * target)
                    f = target;
                moved = true;
            }
        }
        if (moved || start == 0)
        {
            for (int i = 0; i < numCrossovers; ++i)
                coeffs[(size_t) i] = coeffsFor (smoothedHz[(size_t) i], sampleRate);
            for (int g = 0; g < maxBands; ++g)
                detectors[(size_t) g].peak.setWindow (detectorWindow (g, bands));
        }

        for (int i = start; i < end; ++i)
        {
            const float xl = l[i], xr = r != nullptr ? r[i] : 0.0f;
            double pl[maxBands], pr[maxBands] {};
            filters[0].split (xl, coeffs, pl);
            if (r != nullptr)
                filters[1].split (xr, coeffs, pr);

            // obere Teile zum letzten Band zusammenlegen
            for (int b = bands; b < maxBands; ++b)
            {
                pl[bands - 1] += pl[b];
                pr[bands - 1] += pr[b];
            }

            double wl = 0.0, wr = 0.0;
            for (int g = 0; g < bands; ++g)
            {
                auto& d = detectors[(size_t) g];
                const float x = (float) juce::jmax (std::abs (pl[g]), std::abs (pr[g]));
                levelMax[(size_t) g] = juce::jmax (levelMax[(size_t) g], x);
                const float level = d.peak.push (x);
                follow (d.fast, level, c1, cT);
                follow (d.slow, level, cHalf, cT);
                follow (d.longEnv, level, c1, cLong);
                follow (d.shortEnv, level, c1, cHalf);

                const float am = attackAmt[(size_t) g].getNextValue();
                const float sm = sustainAmt[(size_t) g].getNextValue();
                const float bo = bandOut[(size_t) g].getNextValue();

                float gainDb = 0.0f;
                if (am != 0.0f && d.slow > 1.0e-7f)
                    gainDb += am * juce::jlimit (0.0f, maxGainDb, dyn::toDb (d.fast) - dyn::toDb (d.slow));
                if (sm != 0.0f && d.shortEnv > 1.0e-7f)
                {
                    float tail = juce::jlimit (0.0f, maxGainDb, dyn::toDb (d.longEnv) - dyn::toDb (d.shortEnv));
                    if (sm > 0.0f)   // Rauschteppich nicht hochziehen
                        tail *= juce::jlimit (0.0f, 1.0f, (dyn::toDb (d.shortEnv) + 80.0f) / 20.0f);
                    gainDb += sm * tail;
                }
                gainDb = juce::jlimit (-maxGainDb, maxGainDb, gainDb);
                lastGainDb[(size_t) g] = gainDb;
                boost[(size_t) g] = juce::jmax (boost[(size_t) g], gainDb);
                cut[(size_t) g] = juce::jmax (cut[(size_t) g], -gainDb);

                const double gain = (double) dyn::fromDb (gainDb) * bo;
                wl += gain * pl[g];
                wr += gain * pr[g];
            }
            // nicht benutzte Bänder: Glättung weiterlaufen lassen
            for (int g = bands; g < maxBands; ++g)
            {
                attackAmt[(size_t) g].skip (1);
                sustainAmt[(size_t) g].skip (1);
                bandOut[(size_t) g].skip (1);
                lastGainDb[(size_t) g] = 0.0f;
            }

            float yl = xl, yr = xr;
            const float a = active.getNextValue();
            if (a > 0.0f)
            {
                yl = a >= 1.0f ? (float) wl : xl + a * ((float) wl - xl);
                yr = a >= 1.0f ? (float) wr : xr + a * ((float) wr - xr);
            }

            const double pin = r != nullptr ? 0.5 * ((double) xl * xl + (double) xr * xr) : (double) xl * xl;
            const double pout = r != nullptr ? 0.5 * ((double) yl * yl + (double) yr * yr) : (double) yl * yl;
            powerIn += powerAlpha * (pin - powerIn);
            powerOut += powerAlpha * (pout - powerOut);

            const float g = autoGain.getNextValue() * output.getNextValue();
            if (g != 1.0f)
            {
                yl *= g;
                yr *= g;
            }
            if (s.clip)
            {
                yl = softClip (yl);
                yr = softClip (yr);
            }
            l[i] = yl;
            if (r != nullptr)
                r[i] = yr;
        }

        // Auto-Gain: Leistung vorher/nachher angleichen; bei Stille halten, ohne Wirkung zurück auf 0 dB
        if (s.autoGain && effective)
        {
            if (powerIn > 1.0e-7 && powerOut > 1.0e-12)
            {
                const float lim = juce::Decibels::decibelsToGain (autoGainLimitDb);
                autoGain.setTargetValue (juce::jlimit (1.0f / lim, lim, (float) std::sqrt (powerIn / powerOut)));
            }
        }
        else if (autoGain.getTargetValue() != 1.0f)
        {
            autoGain.setTargetValue (1.0f);
        }
    }

    for (int g = 0; g < maxBands; ++g)
    {
        dyn::Meter::raise (meter[(size_t) g].level, levelMax[(size_t) g]);
        dyn::Meter::raise (meter[(size_t) g].boost, boost[(size_t) g]);
        dyn::Meter::raise (meter[(size_t) g].cut, cut[(size_t) g]);
    }
    meterAutoGainDb.store (dyn::toDb (autoGain.getCurrentValue()));
}
