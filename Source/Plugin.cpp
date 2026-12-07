#include "PbPlugin.h"
#include "TransientShaper2Dsp.h"
#include "ProEditor.h"

using namespace juce;

/** FH Transient Shaper 2: Anschlag und Ausklang in bis zu 4 Bändern, Hüllkurvenzeit frei oder im Takt,
    Amount, Auto-Gain, Clip, Output - ohne Latenz. */
class TransientShaper2Processor : public pb::Processor
{
public:
    TransientShaper2Processor() : pb::Processor (createLayout()) {}

    static pb::Layout createLayout()
    {
        pb::Layout layout;
        layout.add (pb::choiceParam ("bands", "param.bands", { "choice.bands.1", "choice.bands.2", "choice.bands.3", "choice.bands.4" }, 3));
        for (int i = 0; i < TransientShaper2Dsp::numCrossovers; ++i)
            layout.add (pb::hzParam (ts2::id ("x", i), "param." + ts2::id ("x", i), 20.0f, 20000.0f, ts2::defaultHz[i]));
        for (int b = 0; b < TransientShaper2Dsp::maxBands; ++b)
        {
            const auto n = String (b + 1);   // "Attack 1" ... ist in beiden Sprachen gleich
            layout.add (pb::floatParam (ts2::id ("att", b), "Attack " + n, -100.0f, 100.0f, 0.0f, "%", 0.0f, 0));
            layout.add (pb::floatParam (ts2::id ("sus", b), "Sustain " + n, -100.0f, 100.0f, 0.0f, "%", 0.0f, 0));
            layout.add (pb::boolParam (ts2::id ("solo", b), "Solo " + n, false));
            layout.add (pb::boolParam (ts2::id ("byp", b), "Bypass " + n, false));
        }
        layout.add (pb::msParam ("time", "param.time", TransientShaper2Dsp::minTimeMs, TransientShaper2Dsp::maxTimeMs, 80.0f));
        layout.add (pb::boolParam ("sync", "param.sync", false));
        layout.add (pb::choiceParam ("division", "param.division", TransientShaper2Dsp::divisionNames(), TransientShaper2Dsp::defaultDivision));
        layout.add (pb::percentParam ("amount", "param.amount", 1.0f));
        layout.add (pb::boolParam ("autogain", "param.autogain", false));
        layout.add (pb::boolParam ("clip", "param.clip", false));
        layout.add (pb::dbParam ("output", "param.output", -24.0f, 24.0f, 0.0f));
        return layout;
    }

    // Akzent der Profi-Linie (palette.json): FH Transient Shaper 2
    Colour getPluginColour() const override { return pb::pro::accentFor ("Transient Shaper 2").dark; }

    StringArray getEditorParameters() const override { return {}; }   // eigener Editor (createEditor)

    // Werks-Presets: je Kategorie von zurückhaltend bis extrem. Nur Abweichungen vom Standard
    // (4 Bänder bei 120 Hz / 1 kHz / 6 kHz, alles 0 %, Zeit 80 ms, Sync aus, Takt 1/16, Amount 100 %,
    // Auto-Gain aus, Clip aus, Output 0 dB). "bands" ist ein Index: 0 = 1 Band ... 3 = 4 Bänder.
    std::vector<pb::Preset> getFactoryPresets() const override
    {
        return {
            { "Master", "Master sanft öffnen",     { { "bands", 2 }, { "x1", 150 }, { "x2", 3000 }, { "att1", 10 }, { "att2", 15 }, { "att3", 20 },
                                                 { "time", 60 }, { "autogain", 1 } } },
            { "Master", "Master mit Punch",     { { "att1", 25 }, { "att2", 20 }, { "att3", 15 }, { "att4", 10 }, { "sus1", -10 },
                                                 { "time", 50 }, { "autogain", 1 }, { "clip", 1 } } },
            { "Master", "Master Tiefen straffen", { { "bands", 1 }, { "x1", 150 }, { "att1", 20 }, { "sus1", -30 }, { "autogain", 1 } } },

            { "Drums", "Drumbus knackig",      { { "bands", 2 }, { "x1", 120 }, { "x2", 2500 }, { "att1", 40 }, { "att2", 30 }, { "att3", 20 },
                                                 { "sus2", -20 }, { "time", 40 }, { "autogain", 1 }, { "clip", 1 } } },
            { "Drums", "Kick und Snare nach vorn", { { "bands", 2 }, { "x1", 100 }, { "x2", 1500 }, { "att1", 60 }, { "att2", 50 },
                                                 { "sus1", -20 }, { "sus2", -20 }, { "time", 30 }, { "autogain", 1 } } },
            { "Drums", "Overheads mit Raum",   { { "bands", 1 }, { "x1", 4000 }, { "att2", -20 }, { "sus1", 40 }, { "sus2", 30 },
                                                 { "time", 120 }, { "autogain", 1 } } },
            { "Drums", "Drums zerquetscht",    { { "att1", 80 }, { "att2", 70 }, { "att3", 60 }, { "att4", 50 },
                                                 { "sus1", -60 }, { "sus2", -60 }, { "sus3", -60 }, { "sus4", -60 },
                                                 { "time", 20 }, { "clip", 1 }, { "output", -2 } } },

            { "Bus", "Gitarrenbus weicher",     { { "bands", 2 }, { "x1", 250 }, { "x2", 3000 }, { "att2", -30 }, { "att3", -40 },
                                                 { "sus2", 10 }, { "time", 60 } } },
            { "Bus", "Synthbus im Takt",       { { "bands", 2 }, { "x1", 200 }, { "x2", 2000 }, { "att2", 25 }, { "att3", 40 },
                                                 { "sus3", -15 }, { "sync", 1 }, { "division", 5 } } },

            { "Bass", "Bass Anschlag zeichnen", { { "bands", 1 }, { "x1", 250 }, { "att2", 50 }, { "sus1", -10 }, { "time", 50 } } },
            { "Bass", "808 länger",            { { "bands", 1 }, { "x1", 120 }, { "sus1", 60 }, { "att2", 20 }, { "time", 150 },
                                                 { "autogain", 1 } } },

            { "Kreativ", "Raum aufblasen",     { { "att1", -30 }, { "att2", -30 }, { "att3", -30 }, { "att4", -30 },
                                                 { "sus1", 80 }, { "sus2", 100 }, { "sus3", 100 }, { "sus4", 80 },
                                                 { "time", 200 }, { "autogain", 1 } } },
            { "Kreativ", "Nur Anschläge",      { { "att1", 100 }, { "att2", 100 }, { "att3", 100 }, { "att4", 100 },
                                                 { "sus1", -100 }, { "sus2", -100 }, { "sus3", -100 }, { "sus4", -100 },
                                                 { "sync", 1 }, { "division", 5 }, { "autogain", 1 } } },
        };
    }

    static ts2::Frame take (TransientShaper2Dsp& d, int b)
    {
        ts2::Frame f;
        auto& m = d.meter[(size_t) b];
        f.levelDb = dyn::toDb (m.level.exchange (0.0f));
        const float up = m.boost.exchange (0.0f), down = m.cut.exchange (0.0f);
        f.gainDb = up >= down ? up : -down;
        return f;
    }

    // Editor der FH Profi-Linie (Source/ProEditor.h). Editor-Bild ohne Host (PB_DEMO): Drum-Loop durch eine eigene DSP-Instanz.
    AudioProcessorEditor* createEditor() override
    {
        std::array<std::vector<ts2::Frame>, ts2::maxBands> demo;
        if (SystemStats::getEnvironmentVariable ("PB_DEMO", {}).isNotEmpty())
            demo = demoFrames();
        return new ts2::Editor (*this, [this] (int b) { return take (dsp, b); }, demo);
    }

    void prepareDsp (double newSampleRate, int maxBlockSize, int numChannels) override
    {
        dsp.prepare (newSampleRate, maxBlockSize, numChannels);
    }

    void resetDsp() override { dsp.reset(); }

    void processDsp (AudioBuffer<float>& buffer) override
    {
        double bpm = 120.0;
        if (auto* head = getPlayHead())
            if (auto pos = head->getPosition())
                if (auto b = pos->getBpm())
                    bpm = *b;
        dsp.process (buffer, settings (bpm));
    }

private:
    TransientShaper2Dsp::Settings settings (double bpm) const
    {
        TransientShaper2Dsp::Settings s;
        s.bands = roundToInt (param ("bands")) + 1;
        for (int i = 0; i < TransientShaper2Dsp::numCrossovers; ++i)
            s.crossoverHz[(size_t) i] = param (ts2::id ("x", i));
        for (int b = 0; b < TransientShaper2Dsp::maxBands; ++b)
        {
            auto& band = s.band[(size_t) b];
            band.attack = param (ts2::id ("att", b)) / 100.0f;
            band.sustain = param (ts2::id ("sus", b)) / 100.0f;
            band.solo = param (ts2::id ("solo", b)) > 0.5f;
            band.bypass = param (ts2::id ("byp", b)) > 0.5f;
        }
        s.timeMs = param ("sync") > 0.5f ? TransientShaper2Dsp::syncedTimeMs (roundToInt (param ("division")), bpm) : param ("time");
        s.amount = param ("amount");
        s.autoGain = param ("autogain") > 0.5f;
        s.clip = param ("clip") > 0.5f;
        s.outputDb = param ("output");
        return s;
    }

    /** Nur für Vorschaubilder (PB_DEMO): Beispielwerte und ein Drum-Loop durch eine eigene DSP-Instanz. */
    std::array<std::vector<ts2::Frame>, ts2::maxBands> demoFrames()
    {
        const auto set = [this] (const String& pid, float v)
        {
            if (auto* p = params.getParameter (pid))
                p->setValueNotifyingHost (p->convertTo0to1 (v));
        };
        bool untouched = true;   // mit geladenem Preset dessen Werte zeigen
        for (int b = 0; b < 4; ++b)
            untouched = untouched && param (ts2::id ("att", b)) == 0.0f && param (ts2::id ("sus", b)) == 0.0f;
        if (untouched)
        {
            const float att[] = { 45.0f, 30.0f, -20.0f, 15.0f }, sus[] = { -25.0f, 10.0f, 35.0f, -40.0f };
            for (int b = 0; b < 4; ++b)
            {
                set (ts2::id ("att", b), att[b]);
                set (ts2::id ("sus", b), sus[b]);
            }
            set ("time", 60.0f);
        }

        constexpr double sr = 48000.0;
        TransientShaper2Dsp demo;
        demo.prepare (sr, 1600, 2);
        const auto s = settings (120.0);
        const int hop = (int) (sr / 30.0);
        AudioBuffer<float> block (2, hop);
        Random rng (5);
        float hp = 0.0f, prev = 0.0f;
        std::array<std::vector<ts2::Frame>, ts2::maxBands> frames;
        for (int frame = 0; frame < ts2::BandHistory::length; ++frame)
        {
            for (int i = 0; i < hop; ++i)
            {
                const double t = (frame * hop + i) / sr;
                const double beat = std::fmod (t, 0.5), half = std::fmod (t + 0.25, 0.5), eighth = std::fmod (t, 0.125);
                double x = 0.8 * std::exp (-beat / 0.12) * std::sin (MathConstants<double>::twoPi * (50.0 + 80.0 * std::exp (-beat / 0.02)) * beat);
                const float white = rng.nextFloat() * 2.0f - 1.0f;
                hp = 0.6f * (hp + white - prev);   // grober Hochpass für die Hi-Hats
                prev = white;
                if (std::fmod (t, 1.0) > 0.5)
                    x += 0.45 * std::exp (-half / 0.09) * (0.6 * white + 0.4 * std::sin (MathConstants<double>::twoPi * 190.0 * half));
                x += 0.18 * std::exp (-eighth / 0.025) * hp;
                x += 0.08 * std::sin (MathConstants<double>::twoPi * 330.0 * t) * (0.6 + 0.4 * std::sin (t * 2.0));
                block.setSample (0, i, (float) x);
                block.setSample (1, i, (float) x);
            }
            demo.process (block, s);
            for (int b = 0; b < 4; ++b)
                frames[(size_t) b].push_back (take (demo, b));
        }
        return frames;
    }

    TransientShaper2Dsp dsp;
};

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TransientShaper2Processor(); }
