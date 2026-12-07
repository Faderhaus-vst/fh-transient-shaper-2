#pragma once

// FH Transient Shaper 2 im Look der FH Profi-Linie (kit/FhPro.h). Vorlage: profi-linie-handoff, Abschnitt
// "FH Transient Shaper 2" (Anzeigen wie im heutigen Plugin, im FH-Look), mockups/quelle/TransientShaper2.dc.html
// (Maße in Design-Pixeln des Inhalts 960 x 520).
//
//   oben    Bandleiste 20 Hz..20 kHz, Trennfrequenzen als Chips (waagerecht ziehen, Shift fein, Doppelklick = Standard,
//           Mausrad = in Schritten)
//   Mitte   je Band eine Karte: Verlauf der Verstärkung (+-12 dB, Linie mit Fläche zur Null) über dem Bandpegel
//           (blasse Fläche), aktueller Wert oben links, Bereich oben rechts; darunter Attack und Sustain, SOLO, BYPASS
//   unten   Konsole: Bands als Pillen, Amount als Ring, Time, SYNC mit Division, AUTO GAIN, CLIP, Output

#include "FhPro.h"
#include "TransientShaper2Dsp.h"
#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace ts2
{
    namespace pro = pb::pro;
    using juce::Colour;
    using juce::Point;
    using juce::Rectangle;

    constexpr int maxBands = TransientShaper2Dsp::maxBands;
    constexpr float defaultHz[] = { 120.0f, 1000.0f, 6000.0f };

    inline juce::String id (const char* what, int band) { return juce::String (what) + juce::String (band + 1); }

    inline float get (juce::AudioProcessorValueTreeState& p, const juce::String& pid)
    {
        auto* v = p.getRawParameterValue (pid);
        return v != nullptr ? v->load() : 0.0f;
    }

    inline int numBands (juce::AudioProcessorValueTreeState& p)   { return juce::jlimit (1, maxBands, juce::roundToInt (get (p, "bands")) + 1); }

    inline TransientShaper2Dsp::Crossovers crossovers (juce::AudioProcessorValueTreeState& p)
    {
        TransientShaper2Dsp::Crossovers hz;
        for (int i = 0; i < TransientShaper2Dsp::numCrossovers; ++i)
            hz[(size_t) i] = get (p, id ("x", i));
        return TransientShaper2Dsp::orderedCrossovers (hz);
    }

    /** "+40 %", "−20 %", "0 %" */
    inline juce::String signedPercent (float v)
    {
        const int i = juce::roundToInt (v);
        return (i > 0 ? "+" : i < 0 ? pro::fmt::realMinus ("-") : juce::String()) + pro::fmt::percent ((float) std::abs (i));
    }

    /** "+0.4 dB", "−1.0 dB", "0.0 dB" (Wert in den Karten) */
    inline juce::String signedDb (float v)
    {
        if (std::abs (v) < 0.05f)
            return pro::fmt::number (0.0, 1) + " dB";
        return (v > 0.0f ? "+" : pro::fmt::realMinus ("-")) + pro::fmt::number (std::abs (v), 1) + " dB";
    }

    /** Bereich in den Karten: "120 Hz", "1.0 kHz", "20 kHz" (wie im Mockup, eine Stelle unter 10 kHz). */
    inline juce::String rangeHz (float hz)
    {
        if (hz >= 999.5f)
            return pro::fmt::number (hz / 1000.0f, hz >= 9999.5f ? 0 : 1) + " kHz";
        return juce::String (juce::roundToInt (hz)) + " Hz";
    }

    /** Ein Bild im Verlauf eines Bandes. */
    struct Frame { float levelDb = -180.0f, gainDb = 0.0f; };

    /** Verlauf eines Bandes (6 s bei 30 Bildern/s). */
    struct BandHistory
    {
        static constexpr int length = 180;
        BandHistory() { frames.resize (length); }
        void push (Frame f)                     { frames[(size_t) write] = f; write = (write + 1) % length; }
        void fill (const std::vector<Frame>& l) { for (auto& f : l) push (f); }
        const Frame& at (int k) const           { return frames[(size_t) ((write + k) % length)]; }
        const Frame& latest() const             { return at (length - 1); }
        std::vector<Frame> frames;
        int write = 0;
    };

    //==============================================================================
    /** Bandleiste und Karten (Inhalt 0..960 x 0..258). Die Regler der Karten liegen eigenständig darüber. */
    class Display : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit Display (juce::AudioProcessorValueTreeState& p) : params (p) {}

        std::array<BandHistory, maxBands> history;

        static float bx (float hz)   { return 22.0f + std::log (juce::jmax (1.0f, hz) / 20.0f) / std::log (1000.0f) * 916.0f; }
        static float hzAt (float x)  { return 20.0f * std::pow (1000.0f, juce::jlimit (0.0f, 1.0f, (x - 22.0f) / 916.0f)); }

        /** Karte eines Bandes (Breite nach Bandzahl, Abstand 10). */
        static Rectangle<float> card (int band, int n)
        {
            const float cw = (932.0f - (float) (n - 1) * 10.0f) / (float) n;
            return { 14.0f + (float) band * (cw + 10.0f), 58.0f, cw, 196.0f };
        }

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const auto acc = look.acc();
            const int n = numBands (params);
            const auto xs = crossovers (params);
            const auto edge = [&] (int i) { return i <= 0 ? 20.0f : i >= n ? 20000.0f : xs[(size_t) i - 1]; };

            //--- Bandleiste ----------------------------------------------------------
            g.setColour (look.dark ? juce::Colours::white.withAlpha (0.03f) : juce::Colours::black.withAlpha (0.03f));
            g.fillRoundedRectangle ({ 14.0f, 8.0f, 932.0f, 40.0f }, 8.0f);
            for (int i = 0; i < n; ++i)
            {
                const float x0 = bx (edge (i)) + 2.0f, x1 = bx (edge (i + 1)) - 2.0f;
                g.setColour (acc.withAlpha ((look.dark ? 0.08f : 0.07f) + (i % 2 != 0 ? 0.0f : 0.04f)));
                g.fillRoundedRectangle ({ x0, 10.0f, juce::jmax (1.0f, x1 - x0), 36.0f }, 6.0f);
                pro::drawText (g, juce::String (i + 1), { 0.5f * (x0 + x1) - 20.0f, 14.0f, 40.0f, pro::lineHeight (11.0f) },
                               pro::font (11.0f, pro::Weight::bold, 0.0f, true), T.muted);
            }
            const std::pair<float, const char*> marks[] { { 50.0f, "50" }, { 100.0f, "100" }, { 500.0f, "500" }, { 1000.0f, "1k" },
                                                          { 5000.0f, "5k" }, { 10000.0f, "10k" } };
            for (auto& [hz, label] : marks)
                pro::drawText (g, label, { bx (hz) + 3.0f, 34.0f, 30.0f, pro::lineHeight (9.0f) }, pro::font (9.0f, pro::Weight::semiBold, 0.0f, true),
                               T.faint, juce::Justification::centredLeft);
            for (int j = 0; j < n - 1; ++j)
            {
                g.setColour (acc);
                g.fillRect (Rectangle<float> (bx (xs[(size_t) j]) - 0.8f, 8.0f, 1.6f, 40.0f));
            }
            for (int j = 0; j < n - 1; ++j)
            {
                const auto r = chip (j);
                const bool hot = j == hovered || j == dragging;
                if (hot)
                {
                    g.setColour (acc.withAlpha (0.25f));
                    g.fillRoundedRectangle (r.expanded (2.0f), 12.0f);
                }
                g.setColour (look.dark ? Colour (0xff16181b) : juce::Colours::white);
                g.fillRoundedRectangle (r, 10.0f);
                g.setColour (acc);
                g.drawRoundedRectangle (r.reduced (0.5f), 9.5f, 1.0f);
                pro::drawText (g, pro::fmt::hz (xs[(size_t) j]), r, chipFont(), j == dragging ? look.accText() : T.text);
            }

            //--- Karten ----------------------------------------------------------------
            const auto lineC = look.dark ? pro::mix (juce::Colours::white, acc, 0.4f) : acc;
            for (int i = 0; i < n; ++i)
            {
                const auto c = card (i, n);
                const bool solo = get (params, id ("solo", i)) > 0.5f, byp = get (params, id ("byp", i)) > 0.5f;
                g.setColour (look.dark ? Colour (12, 14, 16).withAlpha (0.55f) : juce::Colours::white.withAlpha (0.7f));
                g.fillRoundedRectangle (c, 10.0f);
                g.setColour (solo ? acc : T.line2);
                g.drawRoundedRectangle (c.reduced (solo ? 0.8f : 0.5f), 10.0f, solo ? 1.6f : 1.0f);

                const float x1 = c.getX() + 16.0f, x2 = c.getRight() - 16.0f, w = x2 - x1;
                const auto gy = [] (float db) { return 172.0f - juce::jlimit (-12.0f, 12.0f, db) / 12.0f * 64.0f; };
                g.setColour (T.grid);
                g.fillRect (Rectangle<float> (x1, gy (12.0f) - 0.5f, w, 1.0f));
                g.fillRect (Rectangle<float> (x1, gy (-12.0f) - 0.5f, w, 1.0f));
                g.setColour (T.grid2);
                g.fillRect (Rectangle<float> (x1, gy (0.0f) - 0.5f, w, 1.0f));

                // Bandpegel (blasse Fläche von unten, -60..0 dBFS über die Höhe +12..-12)
                const auto& h = history[(size_t) i];
                const float dx = w / (float) (BandHistory::length - 1);
                juce::Path level;
                level.startNewSubPath (x1, gy (-12.0f));
                for (int k = 0; k < BandHistory::length; ++k)
                {
                    const float norm = juce::jlimit (0.0f, 1.0f, (h.at (k).levelDb + 60.0f) / 60.0f);
                    level.lineTo (x1 + (float) k * dx, gy (-12.0f) - norm * 128.0f);
                }
                level.lineTo (x2, gy (-12.0f));
                level.closeSubPath();
                g.setColour (look.dark ? juce::Colours::white.withAlpha (0.035f) : juce::Colours::black.withAlpha (0.035f));
                g.fillPath (level);

                // Verstärkung als Linie mit Fläche zur Null
                juce::Path env;
                for (int k = 0; k < BandHistory::length; ++k)
                {
                    const Point<float> pt (x1 + (float) k * dx, gy (byp ? 0.0f : h.at (k).gainDb));
                    if (k == 0) env.startNewSubPath (pt); else env.lineTo (pt);
                }
                juce::Path fill (env);
                fill.lineTo (x2, gy (0.0f));
                fill.lineTo (x1, gy (0.0f));
                fill.closeSubPath();
                if (! byp)
                {
                    g.setColour (acc.withAlpha (look.dark ? 0.16f : 0.12f));
                    g.fillPath (fill);
                }
                g.setColour (acc.withAlpha (0.16f));
                g.strokePath (env, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.setColour (byp ? T.faint : lineC);
                g.strokePath (env, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

                // Skala rechts
                const auto sf = pro::font (9.0f, pro::Weight::semiBold, 0.0f, true);
                for (float db : { 12.0f, 0.0f, -12.0f })
                    pro::drawText (g, db > 0.0f ? juce::String ("+12") : db < 0.0f ? pro::fmt::realMinus ("-12") : juce::String ("0"),
                                   { x2 - 40.0f, gy (db) - 14.0f, 40.0f, pro::lineHeight (9.0f) }, sf, T.faint, juce::Justification::centredRight);

                // Kopf: BAND n, Bereich, aktueller Wert
                pro::drawText (g, pro::upper (pb::tr ("label.band")) + " " + juce::String (i + 1), { c.getX() + 14.0f, 66.0f, 120.0f, pro::lineHeight (11.0f) },
                               pro::font (11.0f, pro::Weight::bold, 0.12f), byp ? T.faint : T.text, juce::Justification::centredLeft);
                pro::drawText (g, rangeHz (edge (i)) + juce::String::fromUTF8 (" \xe2\x80\x93 ") + rangeHz (edge (i + 1)),
                               { c.getRight() - 14.0f - 150.0f, 67.0f, 150.0f, pro::lineHeight (9.5f) },
                               pro::font (9.5f, pro::Weight::semiBold, 0.0f, true), T.faint, juce::Justification::centredRight);
                pro::drawText (g, signedDb (byp ? 0.0f : h.latest().gainDb), { c.getX() + 14.0f, 84.0f, 120.0f, pro::lineHeight (13.0f) },
                               pro::font (13.0f, pro::Weight::bold, 0.0f, true), T.text, juce::Justification::centredLeft);
            }
        }

        //--- Maus: Trennfrequenzen in der Leiste ---------------------------------------
        void mouseMove (const juce::MouseEvent& e) override
        {
            const int h = hit (e.position);
            setMouseCursor (h >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
            if (h != hovered)
            {
                hovered = h;
                repaint (0, 0, 960, 56);
            }
        }

        void mouseExit (const juce::MouseEvent&) override   { hovered = -1; repaint (0, 0, 960, 56); }

        void mouseDown (const juce::MouseEvent& e) override
        {
            dragging = hit (e.position);
            if (dragging < 0)
                return;
            startX = e.position.x;
            startHz = crossovers (params)[(size_t) dragging];
            params.getParameter (id ("x", dragging))->beginChangeGesture();
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (dragging < 0)
                return;
            const float fine = e.mods.isShiftDown() ? pro::interact::fineFactor : 1.0f;
            const float octaves = (e.position.x - startX) * fine / 916.0f * std::log2 (1000.0f);
            setCrossover (dragging, startHz * std::pow (2.0f, octaves));
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (dragging >= 0)
                params.getParameter (id ("x", dragging))->endChangeGesture();
            dragging = -1;
            repaint (0, 0, 960, 56);
        }

        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            const int h = hit (e.position);
            if (h < 0)
                return;
            auto* p = params.getParameter (id ("x", h));
            p->beginChangeGesture();
            setCrossover (h, defaultHz[h]);
            p->endChangeGesture();
        }

        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
        {
            const int h = hit (e.position);
            if (h < 0)
                return;
            const float delta = std::abs (wheel.deltaY) > std::abs (wheel.deltaX) ? wheel.deltaY : -wheel.deltaX;
            const float step = (delta > 0.0f ? 1.0f : -1.0f) * (e.mods.isShiftDown() ? 1.0f / 24.0f : 1.0f / 6.0f);
            auto* p = params.getParameter (id ("x", h));
            p->beginChangeGesture();
            setCrossover (h, crossovers (params)[(size_t) h] * std::pow (2.0f, step));
            p->endChangeGesture();
        }

        juce::String getTooltip() override
        {
            const auto p = getMouseXYRelative().toFloat();
            if (p.y < 52.0f)   return pb::tr ("tip.strip");
            if (p.y < 256.0f)  return pb::tr ("tip.history");
            return {};
        }

        bool hitTest (int, int y) override   { return y < 256; }

    private:
        static juce::Font chipFont()   { return pro::font (10.5f, pro::Weight::bold, 0.0f, true); }

        Rectangle<float> chip (int j) const
        {
            const auto text = pro::fmt::hz (crossovers (params)[(size_t) j]);
            const float w = std::ceil (pro::textWidth (chipFont(), text)) + 18.0f;
            return { bx (crossovers (params)[(size_t) j]) - w * 0.5f, 16.0f, w, 20.0f };
        }

        int hit (Point<float> p) const
        {
            if (p.y < 4.0f || p.y > 52.0f)
                return -1;
            const int n = numBands (params);
            for (int j = 0; j < n - 1; ++j)
                if (chip (j).expanded (3.0f).contains (p))
                    return j;
            const auto xs = crossovers (params);
            int best = -1;
            float bestDist = 6.0f;
            for (int j = 0; j < n - 1; ++j)
            {
                const float d = std::abs (bx (xs[(size_t) j]) - p.x);
                if (d < bestDist) { bestDist = d; best = j; }
            }
            return best;
        }

        /** Mit Abstand zu den Nachbarn (1/4 Oktave), unbenutzte Weichen darüber mitschieben. */
        void setCrossover (int i, float hz)
        {
            const auto xs = crossovers (params);
            const int n = numBands (params);
            const float r = TransientShaper2Dsp::minCrossoverRatio * 1.001f;
            float lo = 20.0f, hi = 20000.0f;
            if (i > 0) lo = xs[(size_t) i - 1] * r;
            if (i < TransientShaper2Dsp::numCrossovers - 1 && i + 1 < n - 1) hi = xs[(size_t) i + 1] / r;
            else hi = 20000.0f / std::pow (r, (float) (TransientShaper2Dsp::numCrossovers - 1 - i));
            hz = juce::jlimit (lo, juce::jmax (lo, hi), hz);
            if (auto* p = params.getParameter (id ("x", i)))
                p->setValueNotifyingHost (p->convertTo0to1 (hz));
            for (int j = i + 1; j < TransientShaper2Dsp::numCrossovers; ++j)
                if (j >= n - 1 && xs[(size_t) j] < hz * r)
                    if (auto* p = params.getParameter (id ("x", j)))
                        p->setValueNotifyingHost (p->convertTo0to1 (juce::jmin (20000.0f, hz * std::pow (r, (float) (j - i)))));
            repaint();
        }

        juce::AudioProcessorValueTreeState& params;
        int hovered = -1, dragging = -1;
        float startX = 0.0f, startHz = 1000.0f;
    };

    //==============================================================================
    /** Division: Beschriftung oben, darunter ‹ Wert › (Klick auf den Wert öffnet die Liste). */
    class DivisionField : public juce::Component,
                          public juce::SettableTooltipClient,
                          private juce::AudioProcessorParameter::Listener,
                          private juce::AsyncUpdater
    {
    public:
        explicit DivisionField (juce::AudioProcessorValueTreeState& p) : param (p, "division")
        {
            if (param.get() != nullptr)
                param.get()->addListener (this);
        }

        ~DivisionField() override
        {
            cancelPendingUpdate();
            if (param.get() != nullptr)
                param.get()->removeListener (this);
        }

        static constexpr int width = 100, height = 40;

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const float w = (float) getWidth();
            pro::drawText (g, pro::upper (pb::tr ("param.division")), { 0.0f, 0.0f, w, pro::lineHeight (9.5f) },
                           pro::font (9.5f, pro::Weight::bold, 0.14f), T.muted);
            const auto v = value();
            g.setColour (T.ctrl);
            g.fillRoundedRectangle (v, 11.0f);
            g.setColour (T.line2);
            g.drawRoundedRectangle (v.reduced (0.5f), 10.5f, 1.0f);
            pro::drawText (g, param.text(), v, pro::font (11.5f, pro::Weight::bold, 0.0f, true), T.text);
            const auto af = pro::font (14.0f, pro::Weight::regular);
            pro::drawText (g, juce::String::fromUTF8 ("\xe2\x80\xb9"), arrow (false), af, T.muted);
            pro::drawText (g, juce::String::fromUTF8 ("\xe2\x80\xba"), arrow (true), af, T.muted);
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (! e.mouseWasClicked())
                return;
            const int n = param.numChoices(), cur = juce::roundToInt (param.plain());
            if (arrow (false).contains (e.position))      param.setOncePlain ((float) ((cur + n - 1) % n));
            else if (arrow (true).contains (e.position))  param.setOncePlain ((float) ((cur + 1) % n));
            else if (value().contains (e.position))       showList();
        }

        void showList()
        {
            juce::PopupMenu menu;
            const auto items = param.choices();
            const int cur = juce::roundToInt (param.plain());
            for (int i = 0; i < items.size(); ++i)
                menu.addItem (i + 1, items[i], true, i == cur);
            auto options = juce::PopupMenu::Options().withTargetComponent (this);
            if (auto* lf = dynamic_cast<pro::LookAndFeel*> (&getLookAndFeel()))
                options = lf->menuOptions (*this);
            juce::Component::SafePointer<DivisionField> safe (this);
            menu.showMenuAsync (options, [safe] (int r)
            {
                if (safe != nullptr && r > 0)
                    safe->param.setOncePlain ((float) (r - 1));
            });
        }

    private:
        Rectangle<float> value() const       { return { (float) getWidth() * 0.5f - 30.0f, 18.0f, 60.0f, 22.0f }; }
        Rectangle<float> arrow (bool right) const
        {
            const auto v = value();
            return right ? Rectangle<float> (v.getRight() + 2.0f, v.getY(), 14.0f, 22.0f) : Rectangle<float> (v.getX() - 16.0f, v.getY(), 14.0f, 22.0f);
        }

        void parameterValueChanged (int, float) override  { triggerAsyncUpdate(); }
        void parameterGestureChanged (int, bool) override {}
        void handleAsyncUpdate() override                  { repaint(); }
        pro::ParamRef param;
    };

    //==============================================================================
    /** Beschriftung in Großbuchstaben (10,5/700, muted), z.B. "BANDS" über den Pillen. */
    class Caption : public juce::Component
    {
    public:
        explicit Caption (const juce::String& k) : key (k)   { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics& g) override
        {
            pro::drawText (g, pro::upper (pb::tr (key)), getLocalBounds().toFloat(), pro::font (10.5f, pro::Weight::bold, 0.13f),
                           pro::lookOf (*this).tokens().muted, juce::Justification::centredLeft);
        }
    private:
        juce::String key;
    };

    //==============================================================================
    class Editor : public pro::Editor
    {
    public:
        Editor (pb::Processor& p, std::function<Frame (int)> pollFrame, const std::array<std::vector<Frame>, maxBands>& demo)
            : pro::Editor (p, pro::accentFor ("Transient Shaper 2")), poll (std::move (pollFrame)), params (p.params), display (p.params),
              bands (p.params, "bands", 22, 9, 11.0f), amount (p.params, "amount"), time (p.params, "time", 56), output (p.params, "output", 52),
              sync (p.params, "sync", "label.sync"), autoGain (p.params, "autogain", "label.autoGain"), clip (p.params, "clip", "label.clip"),
              division (p.params), bandsCaption ("param.bands")
        {
            bool hasDemo = false;
            for (int b = 0; b < maxBands; ++b)
            {
                display.history[(size_t) b].fill (demo[(size_t) b]);
                hasDemo = hasDemo || ! demo[(size_t) b].empty();
            }
            frozen = hasDemo;

            auto& c = content();
            c.addAndMakeVisible (display);
            c.addAndMakeVisible (shade);
            for (int b = 0; b < maxBands; ++b)
            {
                auto& k = cards[(size_t) b];
                k.attack = std::make_unique<pro::Knob> (p.params, id ("att", b), 52);
                k.sustain = std::make_unique<pro::Knob> (p.params, id ("sus", b), 52);
                k.solo = std::make_unique<pro::GlowTag> (p.params, id ("solo", b), "label.solo");
                k.bypass = std::make_unique<pro::GlowTag> (p.params, id ("byp", b), "label.bypass");
                k.attack->setCaptionKey ("label.attack");
                k.sustain->setCaptionKey ("label.sustain");
                k.attack->setFormatter (signedPercent);
                k.sustain->setFormatter (signedPercent);
                k.attack->setTooltipKey ("tip.attack");
                k.sustain->setTooltipKey ("tip.sustain");
                k.solo->setTooltipKey ("tip.solo");
                k.bypass->setTooltipKey ("tip.bypass");
                for (juce::Component* comp : std::initializer_list<juce::Component*> { k.attack.get(), k.sustain.get(), k.solo.get(), k.bypass.get() })
                    c.addAndMakeVisible (comp);
            }
            for (juce::Component* comp : std::initializer_list<juce::Component*> { &bands, &amount, &time, &output, &sync, &autoGain, &clip, &division, &bandsCaption })
                c.addAndMakeVisible (comp);

            bands.setItemKeys ({ "label.n1", "label.n2", "label.n3", "label.n4" });
            bands.setTooltipKey ("tip.bands");
            time.setTooltipKey ("tip.time");
            sync.setTooltipKey ("tip.sync");
            autoGain.setTooltipKey ("tip.autoGain");
            clip.setTooltipKey ("tip.clip");
            amount.setTooltipKey ("tip.amount");
            pb::setTooltipKey (division, "tip.division");

            setHintKey ("hint.strip");
            layoutContent();
            tick();
        }

    protected:
        void layoutContent() override
        {
            // Konsole: 150 hoch am unteren Rand (Oberkante 370), Maße aus TransientShaper2.dc.html
            constexpr int top = contentH - 150;
            display.setBounds (0, 0, designW, contentH);
            shade.setBounds (0, top, designW, 150);

            const int n = numBands (params);
            for (int b = 0; b < maxBands; ++b)
            {
                auto& k = cards[(size_t) b];
                const bool used = b < n;
                for (juce::Component* comp : std::initializer_list<juce::Component*> { k.attack.get(), k.sustain.get(), k.solo.get(), k.bypass.get() })
                    comp->setVisible (used);
                if (! used)
                    continue;
                const auto r = Display::card (b, n);
                const int size = r.getWidth() > 220.0f ? 52 : 46;
                k.attack->setKnobSize (size);
                k.sustain->setKnobSize (size);
                const int xa = juce::roundToInt (r.getX() + r.getWidth() * 0.27f), xs = juce::roundToInt (r.getX() + r.getWidth() * 0.73f);
                k.attack->setTopCentre (xa, 288 - (size + 12) / 2);
                k.sustain->setTopCentre (xs, 288 - (size + 12) / 2);
                k.solo->setTopCentre (xa, 348);
                k.bypass->setTopCentre (xs, 348);
            }
            shownBands = n;

            const auto pw = bands.preferredSize();
            bandsCaption.setBounds (24, top + 28, 120, juce::roundToInt (pro::lineHeight (10.5f)));
            bands.setBounds (24, top + 28 + juce::roundToInt (pro::lineHeight (10.5f)) + 6, pw.x, pw.y);
            amount.setTopCentre (200, top + 2);
            time.setTopCentre (330, top + 60 - 34);
            output.setTopCentre (890, top + 60 - 32);
            sync.setTopCentre (430, top + 18);
            division.setBounds (430 - DivisionField::width / 2, top + 56, DivisionField::width, DivisionField::height);
            autoGain.setTopCentre (650, top + 38);
            clip.setTopCentre (770, top + 38);
        }

        void tick() override
        {
            if (poll && ! frozen)
                for (int b = 0; b < maxBands; ++b)
                    display.history[(size_t) b].push (poll (b));

            if (numBands (params) != shownBands)
                layoutContent();

            const bool synced = get (params, "sync") > 0.5f;
            time.setAlpha (synced ? 0.4f : 1.0f);
            division.setAlpha (synced ? 1.0f : 0.4f);
            for (int b = 0; b < maxBands; ++b)
            {
                const float a = get (params, id ("byp", b)) > 0.5f ? 0.45f : 1.0f;
                cards[(size_t) b].attack->setAlpha (a);
                cards[(size_t) b].sustain->setAlpha (a);
            }
            display.repaint (0, 0, designW, 258);
        }

    private:
        struct Card
        {
            std::unique_ptr<pro::Knob> attack, sustain;
            std::unique_ptr<pro::GlowTag> solo, bypass;
        };

        std::function<Frame (int)> poll;
        juce::AudioProcessorValueTreeState& params;
        Display display;
        pro::ConsoleShade shade;
        std::array<Card, maxBands> cards;
        pro::Pills bands;
        pro::RingKnob amount;
        pro::Knob time, output;
        pro::GlowTag sync, autoGain, clip;
        DivisionField division;
        Caption bandsCaption;
        int shownBands = 0;
        bool frozen = false;
    };
}
