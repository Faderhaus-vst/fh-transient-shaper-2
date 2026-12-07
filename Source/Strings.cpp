// FH Transient Shaper 2: Wörterbuch Englisch/Deutsch (Schlüssel, Englisch, Deutsch). Anleitung: PB Kit\I18N.md.
// Preset-Namen: Schlüssel = bisheriger deutscher Name (steht so in gespeicherten Projekten), nie ändern.
#include "PbI18n.h"

const pb::i18n::Table& pb::i18n::pluginStrings()
{
    static const Table table {
        // Parameter (Host und Editor). Band-Parameter "Attack 1", "Solo 1" ... sind in beiden Sprachen gleich.
        { "param.bands",    "Bands",       "Bänder" },
        { "param.x1",       "Crossover 1", "Trennung 1" },
        { "param.x2",       "Crossover 2", "Trennung 2" },
        { "param.x3",       "Crossover 3", "Trennung 3" },
        { "param.time",     "Time",        "Zeit" },
        { "param.sync",     "Sync",        "Sync" },
        { "param.division", "Division",    "Takt" },
        { "param.amount",   "Amount",      "Amount" },
        { "param.autogain", "Auto Gain",   "Auto-Gain" },
        { "param.clip",     "Clip",        "Clip" },
        { "param.output",   "Output",      "Output" },

        // Auswahl
        { "choice.bands.1", "1 Band",  "1 Band" },
        { "choice.bands.2", "2 Bands", "2 Bänder" },
        { "choice.bands.3", "3 Bands", "3 Bänder" },
        { "choice.bands.4", "4 Bands", "4 Bänder" },

        // Anzeige (Profi-Linie, ProEditor.h)
        { "label.band",     "Band",      "Band" },
        { "label.attack",   "Attack",    "Attack" },
        { "label.sustain",  "Sustain",   "Sustain" },
        { "label.solo",     "Solo",      "Solo" },
        { "label.bypass",   "Bypass",    "Bypass" },
        { "label.sync",     "Sync",      "Sync" },
        { "label.autoGain", "Auto Gain", "Auto-Gain" },
        { "label.clip",     "Clip",      "Clip" },
        { "label.n1",       "1",         "1" },
        { "label.n2",       "2",         "2" },
        { "label.n3",       "3",         "3" },
        { "label.n4",       "4",         "4" },
        { "hint.strip",     "Gain change per band over time · drag the crossovers in the strip",
                            "Verstärkung je Band über die Zeit · Trennfrequenzen in der Leiste ziehen" },
        { "tip.attack",     "Attack: + emphasises the hit, − softens it", "Attack: + betont den Anschlag, − glättet ihn" },
        { "tip.sustain",    "Sustain: + brings out the tail, − shortens it", "Sustain: + hebt den Ausklang, − kürzt ihn" },
        { "tip.bands",      "Number of bands", "Anzahl der Bänder" },
        { "tip.time",       "Envelope time 10–500 ms", "Hüllkurvenzeit 10–500 ms" },
        { "tip.sync",       "Envelope time as a note value at the host tempo", "Hüllkurvenzeit als Notenwert im Tempo des Hosts" },
        { "tip.division",   "Note value for the envelope time (with Sync)", "Notenwert der Hüllkurvenzeit (mit Sync)" },
        { "tip.autoGain",   "Holds the loudness: compensates the average gain change", "Hält die Lautheit: gleicht die mittlere Verstärkung aus" },
        { "tip.clip",       "Soft clipper at the output, never above 0 dBFS", "Weicher Clipper am Ausgang, nie über 0 dBFS" },
        { "tip.amount",     "Scales all attack and sustain settings", "Skaliert alle Attack- und Sustain-Einstellungen" },
        { "tip.strip",   "Bands: drag a crossover (Shift = fine), double-click = default, mouse wheel = in steps",
                         "Bänder: Trennfrequenz ziehen (Shift fein), Doppelklick = Standard, Mausrad = in Schritten" },
        { "tip.history", "History: band level (area) and gain – up = louder, down = quieter (±12 dB)",
                         "Verlauf: Bandpegel (Fläche) und Verstärkung – nach oben lauter, nach unten leiser (±12 dB)" },
        { "tip.solo",    "Listen to this band only", "Nur dieses Band hören" },
        { "tip.bypass",  "Leave this band unprocessed", "Band unbearbeitet lassen" },

        // Werks-Presets (Kategorie Kreativ steht im Kit)
        { "Master sanft öffnen",      "Gently Open Master",   "Master sanft öffnen" },
        { "Master mit Punch",         "Punchy Master",        "Master mit Punch" },
        { "Master Tiefen straffen",   "Tighten Master Lows",  "Master Tiefen straffen" },
        { "Drumbus knackig",          "Crisp Drum Bus",       "Drumbus knackig" },
        { "Kick und Snare nach vorn", "Kick and Snare Forward", "Kick und Snare nach vorn" },
        { "Overheads mit Raum",       "Roomy Overheads",      "Overheads mit Raum" },
        { "Drums zerquetscht",        "Crushed Drums",        "Drums zerquetscht" },
        { "Gitarrenbus weicher",      "Softer Guitar Bus",    "Gitarrenbus weicher" },
        { "Synthbus im Takt",         "Synth Bus in Time",    "Synthbus im Takt" },
        { "Bass Anschlag zeichnen",   "Define Bass Attack",   "Bass Anschlag zeichnen" },
        { "808 länger",               "Longer 808",           "808 länger" },
        { "Raum aufblasen",           "Inflate Room",         "Raum aufblasen" },
        { "Nur Anschläge",            "Attacks Only",         "Nur Anschläge" },
    };
    return table;
}
