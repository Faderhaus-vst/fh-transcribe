// FH Transcribe: Wörterbuch Englisch/Deutsch (Schlüssel, Englisch, Deutsch). Anleitung: PB Kit\I18N.md.
#include "PbI18n.h"

const pb::i18n::Table& pb::i18n::pluginStrings()
{
    static const Table table {
        // Parameter
        { "param.sensitivity",        "Sensitivity",        "Sensibilität" },
        { "param.minLength",          "Min Length",         "Mindestlänge" },
        { "param.lowNote",            "Lowest Note",        "Tiefste Note" },
        { "param.highNote",           "Highest Note",       "Höchste Note" },
        { "param.key",                "Key",                "Tonart" },
        { "param.scale",              "Scale",              "Skala" },
        { "param.quantize",           "Quantize",           "Quantisieren" },
        { "param.pitchBend",          "Pitch Bend",         "Pitch Bend" },
        { "param.previewMix",         "Preview Mix",        "Vorhör-Mix" },

        { "choice.key.auto",          "Auto",               "Auto" },
        { "choice.scale.off",         "Off",                "Aus" },
        { "choice.scale.major",       "Major",              "Dur" },
        { "choice.scale.minor",       "Minor",              "Moll" },
        { "choice.scale.majorPent",   "Major Pent.",        "Dur-Pent." },
        { "choice.scale.minorPent",   "Minor Pent.",        "Moll-Pent." },
        { "choice.quantize.off",      "Off",                "Aus" },

        // Presets
        { "preset.cat.instruments",   "Instruments",        "Instrumente" },
        { "preset.cat.workflow",      "Workflow",           "Arbeitsweise" },
        { "preset.piano",             "Piano",              "Klavier" },
        { "preset.chordsPads",        "Chords and Pads",    "Akkorde und Flächen" },
        { "preset.guitar",            "Guitar",             "Gitarre" },
        { "preset.guitarBends",       "Guitar with Bends",  "Gitarre mit Bends" },
        { "preset.bass",              "Bass",               "Bass" },
        { "preset.vocals",            "Vocals with Bends",  "Gesang mit Bends" },
        { "preset.humming",           "Humming to Melody",  "Summen zur Melodie" },
        { "preset.fastLines",         "Fast Lines",         "Schnelle Läufe" },
        { "preset.cleanIdea",         "Clean Idea (1/16, Scale)", "Saubere Idee (1/16, Skala)" },
        { "preset.everything",        "Catch Everything",   "Alles erfassen" },

        // Werkzeugleiste
        { "label.record",             "Record",             "Aufnehmen" },
        { "label.stop",               "Stop",               "Stopp" },
        { "label.open",               "Open",               "Öffnen" },
        { "label.play",               "Play",               "Abspielen" },

        { "tip.record",               "Record the input of this mixer track (up to 10 minutes). Stop starts the note detection.",
                                      "Nimmt den Eingang dieser Mixer-Spur auf (bis 10 Minuten). Stopp startet die Notenerkennung." },
        { "tip.open",                 "Open an audio file (WAV, MP3, FLAC, AIFF, Ogg) - or drop it on the piano roll",
                                      "Audiodatei öffnen (WAV, MP3, FLAC, AIFF, Ogg) - oder auf die Piano-Roll ziehen" },
        { "tip.play",                 "Play the detected notes with the built-in synth, mixed with the original (Preview Mix).",
                                      "Erkannte Noten mit dem eingebauten Synth abspielen, gemischt mit dem Original (Vorhör-Mix)." },
        { "tip.clear",                "Remove audio and notes",
                                      "Audio und Noten entfernen" },

        // Profi-Linie (Ui/ProEditor.h)
        { "label.clear",              "Clear",              "Leeren" },
        { "label.audioIn",            "Audio in",           "Audio rein" },
        { "label.midiOut",            "MIDI out",           "MIDI raus" },
        { "label.now",                "Now",                "Jetzt" },
        { "label.viewPrism",          "Prism",              "Prisma" },
        { "label.viewEdit",           "Edit",               "Bearbeiten" },
        { "label.noteRange",          "Note range",         "Tonumfang" },
        { "label.midiClip",           "MIDI clip",          "MIDI-Clip" },
        { "label.dragIntoDaw",        "Drag into your DAW", "In die DAW ziehen" },
        { "label.noClip",             "No notes yet",       "Noch keine Noten" },
        { "hint.prism",               "Audio flows in from the left · the prism turns it into MIDI notes · drag the clip into your DAW",
                                      "Audio fließt von links hinein · das Prisma macht MIDI-Noten daraus · Clip in die DAW ziehen" },
        { "tip.prism",                "Left: the audio that comes next, right: the detected notes. Drag sideways or use the mouse wheel to move; drop an audio file here.",
                                      "Links: das Audio, das gleich kommt, rechts: die erkannten Noten. Seitlich ziehen oder Mausrad = Position; Audiodatei hierher ziehen." },
        { "tip.viewPrism",            "Prism view", "Prisma-Ansicht" },
        { "tip.viewEdit",             "Edit the notes in the piano roll", "Noten in der Piano-Roll bearbeiten" },
        { "tip.range",                "Lowest and highest note: drag the handles, double-click = full range",
                                      "Tiefste und höchste Note: Griffe ziehen, Doppelklick = voller Umfang" },
        { "tip.clip",                 "Drag into the FL Studio playlist or channel rack to drop the notes as MIDI - click to save as a MIDI file",
                                      "In die Playlist oder das Channel Rack von FL Studio ziehen, um die Noten als MIDI abzulegen - Klick speichert eine MIDI-Datei" },
        { "tip.sensitivity",          "How quiet a note may be and still be detected", "Wie leise ein Ton sein darf, damit er noch erkannt wird" },
        { "tip.minLength",            "Notes shorter than this are dropped", "Kürzere Noten fallen weg" },
        { "tip.previewMix",           "Preview: original and built-in synth", "Vorhören: Original und eingebauter Synth" },
        { "tip.pitchBend",            "Writes pitch bends for slides and vibrato", "Schreibt Pitch Bends für Slides und Vibrato" },

        // Anzeige
        { "status.recording",         "Recording  {0}",     "Aufnahme  {0}" },
        { "status.analysing",         "Detecting notes … {0} %", "Noten werden erkannt … {0} %" },
        { "status.empty",             "Drop an audio file here or press Record",
                                      "Audiodatei hierher ziehen oder Aufnehmen drücken" },
        { "status.emptyHint",         "Polyphonic: chords, piano, guitar, vocals, bass - WAV, MP3, FLAC, AIFF",
                                      "Mehrstimmig: Akkorde, Klavier, Gitarre, Gesang, Bass - WAV, MP3, FLAC, AIFF" },
        { "status.noNotes",           "No notes found - raise the sensitivity or lower the minimum length",
                                      "Keine Noten gefunden - Empfindlichkeit erhöhen oder Mindestlänge senken" },
        { "status.failed",            "Note detection failed",
                                      "Notenerkennung fehlgeschlagen" },
        { "status.notes",             "{0} notes",          "{0} Noten" },
        { "status.keyMajor",          "{0} major",          "{0}-Dur" },
        { "status.keyMinor",          "{0} minor",          "{0}-Moll" },
        { "status.edited",            "edited",             "bearbeitet" },
        { "status.analysisTime",      "analysed in {0} s",  "erkannt in {0} s" },
        { "status.noteInfo",          "{0}  ·  {1}  ·  {2} s  ·  Vel {3}", "{0}  ·  {1}  ·  {2} s  ·  Vel {3}" },
        { "status.editHint",          "Drag: move · edge: length · double-click: add/delete · right-click: delete · Ctrl+wheel: zoom",
                                      "Ziehen: verschieben · Rand: Länge · Doppelklick: neu/löschen · Rechtsklick: löschen · Strg+Rad: Zoom" },
        { "status.cannotRead",        "The file could not be read",
                                      "Die Datei konnte nicht gelesen werden" },
        { "status.exportFailed",      "The MIDI file could not be saved",
                                      "Die MIDI-Datei konnte nicht gespeichert werden" },

        { "dialog.open",              "Open audio file",    "Audiodatei öffnen" },
        { "dialog.export",            "Export MIDI",        "MIDI exportieren" },
    };
    return table;
}
