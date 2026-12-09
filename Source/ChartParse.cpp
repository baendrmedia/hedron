#include "ChartParse.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace sl::chart
{

juce::String Mode::title() const
{
    const int n = (int) channels.size();
    juce::String t = juce::String (n) + (n == 1 ? " channel" : " channels");
    if (label.isNotEmpty()) t << " (" << label << ")";
    return t;
}

namespace
{
//==============================================================================
// Words

/** Lower case, umlauts and ß spelled out, "colour" as "color", everything but letters, digits and '/' a space. */
juce::String fold (const juce::String& s)
{
    auto t = s.toLowerCase()
                  .replace (juce::String::fromUTF8 ("\xc3\xa4"), "ae").replace (juce::String::fromUTF8 ("\xc3\xb6"), "oe")
                  .replace (juce::String::fromUTF8 ("\xc3\xbc"), "ue").replace (juce::String::fromUTF8 ("\xc3\x9f"), "ss")
                  .replace ("colour", "color");
    juce::String out;
    bool space = true;
    for (auto p = t.getCharPointer(); ! p.isEmpty(); ++p)
    {
        const auto c = *p;
        if (juce::CharacterFunctions::isLetterOrDigit (c) || c == '/') { out << juce::String::charToString (c); space = false; }
        else if (! space) { out << " "; space = true; }
    }
    return out.trim();
}

struct Words
{
    explicit Words (const juce::String& raw) : text (fold (raw))
    {
        tokens.addTokens (text, " /", "");
        tokens.removeEmptyStrings();
    }
    bool word (std::initializer_list<const char*> list) const
    {
        for (auto* w : list) if (tokens.contains (w)) return true;
        return false;
    }
    bool part (std::initializer_list<const char*> list) const
    {
        for (auto* w : list) if (text.contains (w)) return true;
        return false;
    }
    bool only (std::initializer_list<const char*> list) const { return tokens.size() == 1 && word (list); }
    juce::String text;
    juce::StringArray tokens;
};

bool isNoFunction (const juce::String& raw)
{
    const Words w (raw);
    return w.text.isEmpty() || w.part ({ "no function", "keine funktion", "ohne funktion", "not used", "unused", "nicht belegt",
                                         "nicht verwendet", "reserved", "reserviert", "no use", "blank" })
           || w.text == "n/a" || w.text == "off" || w.text == "aus" || w.text == "open" || w.text == "offen" || w.text == "none";
}

/** The colours Hedron's looks know, for a colour wheel's slots ("Hellblau" -> teal). Empty: not one colour. */
juce::String wheelColour (const juce::String& raw)
{
    const Words w (raw);
    if (w.part ({ "rainbow", "regenbogen", "rotat", "scroll", "auto", "slow", "fast", "langsam", "schnell", "half", "halb", "split" }) || w.text.contains ("/"))
        return {};
    juce::StringArray found;
    auto add = [&found] (const char* c) { found.addIfNotAlreadyThere (c); };
    if (w.word ({ "white", "weiss", "open", "offen" })) add ("white");
    if (w.word ({ "red", "rot" })) add ("red");
    if (w.word ({ "orange" })) add ("orange");
    if (w.word ({ "yellow", "gelb" })) add ("yellow");
    if (w.word ({ "green", "gruen", "grun" })) add ("green");
    if (w.word ({ "cyan", "turquoise", "tuerkis", "hellblau", "teal" }) || w.part ({ "light blue" })) add ("teal");
    else if (w.word ({ "blue", "blau", "dunkelblau" })) add ("blue");
    if (w.word ({ "pink", "magenta", "purple", "violet", "violett", "lila", "rosa" })) add ("purple");
    if (w.word ({ "cto", "warm" })) add ("warm");
    return found.size() == 1 ? found[0] : juce::String();
}

//==============================================================================
// The chart as pieces: a channel number, a range of values, or words

struct Seg
{
    enum Type { Number, Range, Text } type = Text;
    juce::String text;
    int value = 0, from = 0, to = 0;
    bool count = false;      // "8CH": a number with CH after it (a mode's heading, or a channel)
    float x0 = 0, x1 = 0;
    float conf = 1.0f;
    juce::Rectangle<float> box;   // the piece in the picture
    float cx() const { return (x0 + x1) * 0.5f; }
};

struct Row
{
    float y = 0;
    std::vector<Seg> segs;   // left to right
    std::vector<int> lines;
};

bool isDash (juce::juce_wchar c)
{
    return c == '-' || c == '~' || c == 0x2013 || c == 0x2014 || c == 0x2012 || c == 0x2212 || c == 0xff5e || c == 0x301c || c == 0xff0d;
}

/** "0 – 255" and "0...255" as "0-255" (dashes of every kind, dots, spaces around them between digits). */
juce::String tidyRanges (const juce::String& s)
{
    juce::Array<juce::juce_wchar> c;
    for (auto p = s.getCharPointer(); ! p.isEmpty(); ++p) c.add (*p);
    juce::String out;
    for (int i = 0; i < c.size(); ++i)
    {
        // "0...255", "0\u2026255": dots (two or more, or an ellipsis) between numbers are a dash too
        int dots = i;
        while (dots < c.size() && (c[dots] == '.' || c[dots] == 0x2026)) ++dots;
        const bool dotted = dots > i && (dots - i >= 2 || c[i] == 0x2026);
        if (isDash (c[i]) || dotted)
        {
            int a = out.length() - 1;
            while (a >= 0 && out[a] == ' ') --a;
            int b = dotted ? dots : i + 1;
            while (b < c.size() && c[b] == ' ') ++b;
            auto numberish = [] (juce::juce_wchar ch) { return juce::CharacterFunctions::isDigit (ch) || ch == 'O' || ch == 'o'; };
            if (a >= 0 && b < c.size() && numberish (out[a]) && numberish (c[b]))
            {
                out = out.substring (0, a + 1) + "-";
                i = b - 1;
                continue;
            }
        }
        out << juce::String::charToString (c[i]);
    }
    return out;
}

/** A word that is mostly digits with the OCR's usual letters for them fixed: O for 0, l and I for 1, a Cyrillic Ze
    for 3 (Vision's older recogniser reads a lone 3 so). A word of one such letter alone counts too. */
juce::String digitsFixed (const juce::String& raw)
{
    const auto w = raw.replace (juce::String::fromUTF8 ("\xd0\x97"), "3").replace (juce::String::fromUTF8 ("\xd0\xb7"), "3");
    if (! w.containsAnyOf ("0123456789") && w != "3") return w;
    if (! w.containsOnly ("0123456789-OoIl|.,:()")) return w;
    return w.replaceCharacters ("OoIl|", "00111");
}

bool parseRange (const juce::String& raw, int& from, int& to)
{
    auto w = digitsFixed (raw).trimCharactersAtStart ("(").trimCharactersAtEnd ("):.,;");
    const int dash = w.indexOfChar ('-');
    if (dash <= 0 || dash >= w.length() - 1) return false;
    const auto a = w.substring (0, dash), b = w.substring (dash + 1);
    if (! a.containsOnly ("0123456789") || ! b.containsOnly ("0123456789") || a.length() > 3 || b.length() > 3) return false;
    from = a.getIntValue();
    to = b.getIntValue();
    return from <= 255 && to <= 255 && from <= to;
}

/** "1", "CH1", "Ch.3", "CH-4", "1.", "#2", "8CH". prefix: the word before was "CH", "Kanal"... */
bool parseNumber (const juce::String& raw, bool prefix, int& value, bool& count)
{
    auto w = raw.toLowerCase().trimCharactersAtEnd (".:)");
    count = false;
    if (! prefix)
        for (auto* p : { "channel", "kanal", "chan", "dmx", "ch", "kan", "k", "#" })
            if (w.startsWith (p) && w.length() > (int) strlen (p)) { w = w.substring ((int) strlen (p)).trimCharactersAtStart (".:#- "); break; }
    if (w.endsWith ("ch") && w.length() > 2) { w = w.dropLastCharacters (2); count = true; }
    w = digitsFixed (w);
    if (w.isEmpty() || w.length() > 2 || ! w.containsOnly ("0123456789")) return false;
    value = w.getIntValue();
    return value >= 1 && value <= 99;
}

bool isNumberPrefix (const juce::String& w)
{
    const auto t = w.toLowerCase().trimCharactersAtEnd (".:#-");
    return t == "ch" || t == "kanal" || t == "channel" || t == "chan" || t == "dmx" || t == "k" || t == "kan";
}

/** One OCR line as pieces, each with where it is across (the letters share the line's width). */
std::vector<Seg> segmentsOf (const OcrLine& line, float dx)
{
    std::vector<Seg> out;
    const auto text = tidyRanges (line.text.trim());
    const int len = juce::jmax (1, text.length());
    auto xAt = [&] (int i) { return line.box.getX() + dx + line.box.getWidth() * (float) i / (float) len; };

    struct W { juce::String s; int a, b; };
    std::vector<W> words;
    for (int i = 0; i < text.length();)
    {
        while (i < text.length() && text[i] == ' ') ++i;
        const int a = i;
        while (i < text.length() && text[i] != ' ') ++i;
        if (i > a) words.push_back ({ text.substring (a, i), a, i });
    }

    bool leading = true;   // numbers count only at the start of a line (not "Auto 1")
    for (size_t k = 0; k < words.size(); ++k)
    {
        Seg s;
        s.conf = line.confidence;
        s.text = words[k].s;
        s.x0 = xAt (words[k].a);
        s.x1 = xAt (words[k].b);
        int v = 0, from = 0, to = 0;
        bool count = false;
        if (leading && isNumberPrefix (words[k].s) && k + 1 < words.size() && parseNumber (words[k + 1].s, true, v, count))
        {
            s.type = Seg::Number; s.value = v; s.count = count;
            s.text = words[k].s + " " + words[k + 1].s;
            s.x1 = xAt (words[k + 1].b);
            ++k;
        }
        else if (leading && parseNumber (words[k].s, false, v, count))
        {
            s.type = Seg::Number; s.value = v; s.count = count;
        }
        else if (parseRange (words[k].s, from, to))
        {
            s.type = Seg::Range; s.from = from; s.to = to;
            leading = false;
        }
        else
        {
            leading = false;
            if (! out.empty() && out.back().type == Seg::Text)
            {
                out.back().text << " " << words[k].s;
                out.back().x1 = s.x1;
                continue;
            }
        }
        out.push_back (s);
    }
    for (auto& s : out)
        s.box = { s.x0 - dx, line.box.getY(), s.x1 - s.x0, line.box.getHeight() };
    return out;
}

/** A long function text, short enough to read in a row, the words that matter kept: "Intensity (0%...100%) of the
    red LEDs in segment 1" -> "red LEDs, segment 1". */
juce::String shortWords (const juce::String& raw)
{
    auto t = raw.trim();
    if (t.length() <= 28) return t;
    juce::String out;   // without (...)
    int depth = 0;
    for (auto p = t.getCharPointer(); ! p.isEmpty(); ++p)
    {
        if (*p == '(') { ++depth; continue; }
        if (*p == ')') { depth = juce::jmax (0, depth - 1); continue; }
        if (depth == 0) out << juce::String::charToString (*p);
    }
    auto words = juce::StringArray::fromTokens (out, " ", "");
    words.removeEmptyStrings();
    juce::StringArray kept;
    for (const auto& w : words)
    {
        const auto l = w.toLowerCase();
        if (l == "of" || l == "the" || l == "a" || l == "an" || l == "der" || l == "die" || l == "das" || l == "des" || l == "von" || l == "for")
            continue;
        if (l == "in" || l == "im") { if (! kept.isEmpty()) kept.getReference (kept.size() - 1) << ","; continue; }
        kept.add (w);
    }
    // "Intensity red LEDs, segment 1": the general word first goes when the rest says what it is
    if (kept.size() > 2)
    {
        const auto first = kept[0].toLowerCase();
        if (first.startsWith ("intensit") || first == "helligkeit" || first == "brightness" || first == "control" || first == "steuerung")
            kept.remove (0);
    }
    const auto s = kept.joinIntoString (" ");
    return s.isNotEmpty() ? s : t;
}

bool rowsHaveRange (const Row& r)
{
    for (const auto& s : r.segs) if (s.type == Seg::Range) return true;
    return false;
}

float median (std::vector<float> v, float fallback)
{
    if (v.empty()) return fallback;
    std::sort (v.begin(), v.end());
    return v[v.size() / 2];
}

//==============================================================================
// Runs of channel numbers down a column: the modes

struct Cand { int row, seg; float x; int value; };

struct Run
{
    std::vector<int> rows;          // the numbered row of each channel
    std::vector<int> segs;          // its number's piece in that row (-1: filled in)
    std::vector<int> values;
    float x = 0;                    // the column (middle of the numbers)
    float textX = 0;                // where the channels' words start
    float stopX = 1.0e9f;           // the next table's column, if one stands to the right
};

/** A heading over a column or a section: "12CH", "8-Kanal-Modus", "13 channel mode". */
int countIn (const juce::String& raw)
{
    const Words w (raw);
    for (int i = 0; i < w.tokens.size(); ++i)
    {
        const auto& t = w.tokens[i];
        auto num = [] (const juce::String& s) { return s.isNotEmpty() && s.containsOnly ("0123456789") && s.length() <= 2; };
        if ((t.endsWith ("ch") || t.endsWith ("chs")) && num (t.upToFirstOccurrenceOf ("ch", false, false))) return t.getIntValue();
        if (num (t) && i + 1 < w.tokens.size())
        {
            const auto& n = w.tokens[i + 1];
            if (n == "ch" || n == "chs" || n.startsWith ("channel") || n.startsWith ("kanal") || n.startsWith ("kanael") || n == "dmx") return t.getIntValue();
        }
    }
    return 0;
}

bool isHeaderWords (const juce::String& raw)
{
    const Words w (raw);
    return w.word ({ "function", "funktion", "channel", "channels", "kanal", "value", "values", "wert", "werte", "description",
                     "beschreibung", "dmx", "ch", "mode", "modus", "setting", "einstellung", "chart", "belegung", "kanalbelegung" });
}

//==============================================================================
/** The meaning of a channel from its words; `strong`: from its own name (else from what its values do). */
struct Guess { ChannelKind kind = ChannelKind::Generic; bool sure = false; juce::String note; };

Guess guessFor (const juce::String& givenLabel, const std::vector<Range>& ranges)
{
    Guess g;
    auto label = givenLabel;
    bool fromValues = false;
    if (label.isEmpty() || isNoFunction (label))
    {
        // no name column ("Channel | Value | Function"): a list of colours is a wheel, else the first thing its
        // values do names it ("0-9 no function, 10-255 strobe slow to fast")
        juce::StringArray colours;
        for (const auto& r : ranges) if (const auto c = wheelColour (r.text); c.isNotEmpty()) colours.addIfNotAlreadyThere (c);
        if (colours.size() < 3)
            for (const auto& r : ranges)
                if (! isNoFunction (r.text) && Words (r.text).tokens.size() > 0) { label = r.text; fromValues = true; break; }
    }
    const bool hasLabel = label.isNotEmpty() && ! isNoFunction (label);
    if (hasLabel)
    {
        g.kind = kindForWords (label, g.sure, &g.note);
        if (g.sure && fromValues && ranges.size() > 1)
        {
            // more than one thing done by the values: sure only if none of the others means something else
            for (const auto& r : ranges)
            {
                bool s = false;
                const auto k = kindForWords (r.text, s);
                if (r.text != label && k != ChannelKind::Generic && k != g.kind && ! (g.kind == ChannelKind::Program && k == ChannelKind::Speed)) g.sure = false;
            }
        }
        if (g.sure) return g;
    }
    // the values' words: what most of them say; a list of colours means a colour wheel
    std::map<ChannelKind, int> votes;
    juce::StringArray colours;
    for (const auto& r : ranges)
    {
        if (isNoFunction (r.text)) continue;
        if (const auto c = wheelColour (r.text); c.isNotEmpty()) colours.addIfNotAlreadyThere (c);
        bool s = false;
        const auto k = kindForWords (r.text, s);
        if (k != ChannelKind::Generic || s) ++votes[k];
    }
    if (colours.size() >= 3 && (! hasLabel || g.kind == ChannelKind::ColorWheel || g.kind == ChannelKind::Generic))
    {
        g.sure = hasLabel && g.kind == ChannelKind::ColorWheel;   // "Color" and a list of colours: a wheel
        g.kind = ChannelKind::ColorWheel;
        return g;
    }
    if (hasLabel && g.kind != ChannelKind::Generic) return g;   // the name's weak guess beats the values' words
    if (votes.empty()) return g;
    auto best = std::max_element (votes.begin(), votes.end(), [] (auto& a, auto& b) { return a.second < b.second; });
    g.kind = best->first;
    g.sure = false;
    g.note = "Hedron went by what the values do.";
    return g;
}
} // namespace

//==============================================================================
namespace
{
    /** The words the meanings are made of, to match a misread word against ("Tit" for "Tilt"). */
    const juce::StringArray& keywords()
    {
        static const juce::StringArray k { "dimmer", "pan", "tilt", "fine", "fein", "speed", "strobe", "stroboskop", "shutter", "red", "green",
                                           "blue", "white", "amber", "gobo", "prism", "prisma", "color", "colour", "wheel", "farbrad", "program",
                                           "programm", "macro", "makro", "reset", "schwenk", "neigung", "helligkeit", "geschwindigkeit", "blau",
                                           "gruen", "weiss", "bernstein", "sound", "auto", "focus", "zoom", "intensity", "master" };
        return k;
    }

    int editDistance (const juce::String& a, const juce::String& b)
    {
        std::vector<int> prev ((size_t) b.length() + 1), cur ((size_t) b.length() + 1);
        for (int j = 0; j <= b.length(); ++j) prev[(size_t) j] = j;
        for (int i = 1; i <= a.length(); ++i)
        {
            cur[0] = i;
            for (int j = 1; j <= b.length(); ++j)
                cur[(size_t) j] = juce::jmin (prev[(size_t) j] + 1, cur[(size_t) j - 1] + 1, prev[(size_t) j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1));
            std::swap (prev, cur);
        }
        return prev[(size_t) b.length()];
    }
}

ChannelKind kindForWords (const juce::String& raw, bool& sure, juce::String* note)
{
    const auto k = kindForExactWords (raw, sure, note);
    if (k != ChannelKind::Generic || sure) return k;
    // a word the OCR got a letter wrong in ("Tit fine", "Dimrner"): the nearest known word, and not sure
    const Words w (raw);
    juce::StringArray fixed;
    bool changed = false;
    for (const auto& t : w.tokens)
    {
        juce::String best = t;
        if (t.length() >= 3 && ! keywords().contains (t))
            for (const auto& kw : keywords())
                if (std::abs (kw.length() - t.length()) <= 1 && kw.length() >= 4 && editDistance (t, kw) == 1) { best = kw; changed = true; break; }
        fixed.add (best);
    }
    if (! changed) return k;
    bool s = false;
    const auto k2 = kindForExactWords (fixed.joinIntoString (" "), s, note);
    sure = false;
    return k2;
}

ChannelKind kindForExactWords (const juce::String& raw, bool& sure, juce::String* note)
{
    using K = ChannelKind;
    const Words w (raw);
    sure = false;
    auto say = [note] (const char* n) { if (note != nullptr) *note = n; };
    if (w.text.isEmpty() || isNoFunction (raw)) return K::Generic;

    const bool fine = w.word ({ "fine", "fein", "lsb", "16bit" }) || w.part ({ "16 bit", "panfine", "tiltfine", "feinpos" });
    const bool pan = w.word ({ "pan", "x", "schwenk", "schwenken", "schwenkung", "horizontal", "panfine" }) || w.part ({ "x axis", "x achse", "schwenk" });
    const bool tilt = w.word ({ "tilt", "y", "neigung", "neigen", "kippen", "vertical", "vertikal", "tiltfine" }) || w.part ({ "y axis", "y achse", "neigung" });
    const bool speed = w.word ({ "speed", "tempo", "schnelligkeit" }) || w.part ({ "speed", "geschwindigkeit" });
    const bool strobe = w.part ({ "strob", "shutter", "blitz" }) || w.word ({ "flash" });
    const bool dimmer = w.part ({ "dimm", "helligkeit", "intensit", "brightness" }) || w.word ({ "master", "dim", "intensity" });
    const bool program = w.word ({ "auto", "automatic", "automatik", "sound", "music", "mode", "modus", "function", "funktion", "funktionen",
                                   "show", "chase", "jump", "fade", "gradual", "pulse", "preset", "presets", "special", "change", "changing",
                                   "mix", "mixing" })
                         || w.part ({ "program", "makro", "macro", "musik", "sound", "effekt", "effect", "automat", "wechsel", "voreinstell", "lauflicht" });
    const bool reset = w.part ({ "reset", "zuruecksetz" }) || w.word ({ "lamp", "lampe", "control", "steuerung", "maintenance", "wartung" });
    const bool otherOptics = w.part ({ "focus", "fokus", "zoom", "frost", "iris", "farbtemperatur", "color temperature", "kelvin", "cmy" })
                             || w.word ({ "cto", "cyan", "magenta", "yellow", "gelb", "lime", "indigo", "cct" });
    const bool fan = w.word ({ "fan", "luefter", "ventilator", "geblaese" }) || w.part ({ "luefter", "ventilat" });
    const bool haze = w.part ({ "fog", "nebel", "haze", "dunst", "smoke", "rauch" });
    const bool gobo = w.part ({ "gobo" });
    const bool prism = w.part ({ "prism" });
    const bool rotation = w.part ({ "rotat", "drehung", "rotier", "spin", "drehen", "index" });
    const bool wheel = w.part ({ "color wheel", "colorwheel", "farbrad", "farbscheibe", "farb rad", "color disc" });
    const bool colourWord = w.word ({ "color", "colors", "farbe", "farben" });

    int colours = 0;
    K colour = K::Generic;
    auto col = [&] (bool hit, K k) { if (hit) { ++colours; colour = k; } };
    col (w.word ({ "red", "rot" }) || w.only ({ "r" }), K::Red);
    col (w.word ({ "green", "gruen", "grun" }) || w.only ({ "g" }), K::Green);
    col (w.word ({ "blue", "blau" }) || w.only ({ "b" }), K::Blue);
    col (w.word ({ "white", "weiss", "weis", "weib", "ww", "cw", "warmweiss", "kaltweiss", "kaltweis", "warmweis" }) || w.part ({ "white" }) || w.only ({ "w" }), K::White);
    col (w.word ({ "amber", "bernstein" }) || w.only ({ "a" }), K::Amber);
    col (w.word ({ "uv", "ultraviolet", "ultraviolett", "uvlicht" }) || w.part ({ "ultravio" }), K::UV);

    sure = true;
    if (reset) return K::Generic;
    if (gobo) { if (rotation) { say ("Gobo turning: Hedron leaves it at 0."); return K::Generic; } return K::Gobo; }
    if (prism) { if (rotation && ! w.word ({ "prism", "prisma" })) { say ("Prism turning: Hedron leaves it at 0."); return K::Generic; } return K::Prism; }
    if (strobe)
    {
        if (dimmer) { sure = false; say ("Dimmer and strobe in one: check which values strobe."); return K::Dimmer; }
        return K::Strobe;
    }
    if (fine)
    {
        if (pan && ! tilt) return K::PanFine;
        if (tilt && ! pan) return K::TiltFine;
        if (dimmer) { say ("Fine dimmer: Hedron leaves it at 0."); return K::Generic; }
        sure = false;
        return K::Generic;
    }
    if (speed) return K::Speed;
    if (pan && tilt) { if (program) return K::Program; sure = false; return K::Pan; }
    if (pan) return K::Pan;
    if (tilt) return K::Tilt;
    if (wheel) return K::ColorWheel;
    if (colours > 0 || colourWord)
    {
        if (program) return K::Program;                 // colour macros, colour change programs
        if (colours == 1 && ! colourWord) return colour;
        if (colours == 1 && dimmer) return colour;
        sure = false;
        return colours == 0 ? K::ColorWheel : colours == 1 ? colour : K::Generic;
    }
    if (dimmer)
    {
        if (w.word ({ "curve", "kurve" })) { say ("Dimmer curve: a setting, Hedron leaves it at 0."); return K::Generic; }
        return K::Dimmer;
    }
    if (program) return K::Program;
    if (otherOptics) return K::Generic;
    if (fan) return K::Fan;
    if (haze) return K::Haze;
    sure = false;
    return K::Generic;
}

FixtureShape shapeFor (const std::vector<ChannelKind>& kinds, const juce::String& name)
{
    using K = ChannelKind;
    auto has = [&kinds] (K k) { return std::find (kinds.begin(), kinds.end(), k) != kinds.end(); };
    const Words n (name);
    if (has (K::Pan) || has (K::Tilt) || n.part ({ "moving", "spot", "beam" })) return FixtureShape::MovingHead;
    if (has (K::Haze) || n.part ({ "hazer", "fog", "nebel" })) return FixtureShape::Haze;
    if (n.part ({ "bar", "leiste", "batten", "pixel" }) || std::count (kinds.begin(), kinds.end(), K::Red) >= 2) return FixtureShape::Bar;
    bool colour = false;
    for (auto k : kinds) colour = colour || isColourKind (k);
    if (n.part ({ "strobe", "stroboskop", "blinder" }) || (has (K::Strobe) && ! colour && ! has (K::ColorWheel))) return FixtureShape::Strobe;
    if (n.part ({ "wash" })) return FixtureShape::Wash;
    return FixtureShape::Par;
}

//==============================================================================
Reading read (const std::vector<OcrLine>& lines)
{
    Reading result;
    if (lines.empty())
    {
        result.problem = "Hedron found no text in this picture. Take the photo closer and straight on, in good light, so the chart fills the picture.";
        return result;
    }

    // --- the photo's slope taken out. Vision gives short pieces no slope, so it is measured: the angle at which
    // the most pieces in different columns line up in rows
    std::vector<float> heights;
    for (const auto& l : lines) heights.push_back (l.box.getHeight());
    float h = juce::jmax (1.0f, median (heights, 16.0f));
    auto lineUps = [&] (float a)
    {
        const float c = std::cos (a), s = std::sin (a);
        std::vector<std::pair<float, float>> yx;
        for (const auto& l : lines) { const auto p = l.box.getCentre(); yx.push_back ({ -p.x * s + p.y * c, p.x * c + p.y * s }); }
        std::sort (yx.begin(), yx.end());
        int pairs = 0;
        for (size_t i = 0; i < yx.size(); ++i)
            for (size_t j = i + 1; j < yx.size() && yx[j].first - yx[i].first < 0.18f * h; ++j)
                if (std::abs (yx[j].second - yx[i].second) > 2.0f * h) ++pairs;
        return pairs;
    };
    float angle = 0.0f;
    {
        int best = lineUps (0.0f);
        for (int step = -80; step <= 80; ++step)
        {
            const float a = juce::degreesToRadians ((float) step * 0.1f);
            const int n = lineUps (a);
            if (n > best || (n == best && std::abs (a) < std::abs (angle))) { best = n; angle = a; }
        }
    }
    const float cosA = std::cos (angle), sinA = std::sin (angle);
    {
        // the letters' height: a turned line's box is taller than its letters
        std::vector<float> letters;
        for (const auto& l : lines) letters.push_back (juce::jmax (0.5f * l.box.getHeight(), l.box.getHeight() - l.box.getWidth() * std::abs (sinA)));
        h = juce::jmax (1.0f, median (letters, h));
    }
    std::vector<juce::Point<float>> centre;
    for (const auto& l : lines)
    {
        const auto c = l.box.getCentre();
        centre.push_back ({ c.x * cosA + c.y * sinA, -c.x * sinA + c.y * cosA });
    }

    // --- rows: lines at the same height
    std::vector<int> order ((size_t) lines.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = (int) i;
    std::sort (order.begin(), order.end(), [&] (int a, int b) { return centre[(size_t) a].y < centre[(size_t) b].y; });
    std::vector<Row> rows;
    for (int i : order)
    {
        const float y = centre[(size_t) i].y;
        if (rows.empty() || std::abs (y - rows.back().y) > 0.45f * h)
            rows.push_back ({ y, {}, {} });
        auto& r = rows.back();
        r.y = (r.y * (float) r.lines.size() + y) / (float) (r.lines.size() + 1);
        r.lines.push_back (i);
        for (auto& s : segmentsOf (lines[(size_t) i], centre[(size_t) i].x - lines[(size_t) i].box.getCentreX()))
            r.segs.push_back (s);
    }
    for (auto& r : rows) std::sort (r.segs.begin(), r.segs.end(), [] (const Seg& a, const Seg& b) { return a.x0 < b.x0; });

    // --- channel numbers running down a column (1, 2, 3...), each run a mode
    std::vector<Cand> cands;
    for (int r = 0; r < (int) rows.size(); ++r)
        for (int s = 0; s < (int) rows[(size_t) r].segs.size(); ++s)
            if (rows[(size_t) r].segs[(size_t) s].type == Seg::Number)
                cands.push_back ({ r, s, rows[(size_t) r].segs[(size_t) s].cx(), rows[(size_t) r].segs[(size_t) s].value });
    std::set<std::pair<int, int>> used;
    const float tolX = 1.8f * h;
    // a channel's row without its number (the OCR missed it), told by what its row starts with beside the column:
    // the channel's name (not the table's header) where the numbered rows start with names; where they start with
    // values ("Channel | Value | Function"), a range from 0 (the next values of a channel go on from where the
    // last ended)
    auto firstBeside = [&rows] (int r, float x, float hh) -> const Seg*
    {
        for (const auto& s : rows[(size_t) r].segs)
            if (s.cx() > x + 0.5f * hh && s.type != Seg::Number) return &s;
        return nullptr;
    };
    auto valuesFirstAt = [&] (float x)   // (what most numbered rows of this column start with)
    {
        int values = 0, names = 0;
        for (const auto& c : cands)
            if (std::abs (c.x - x) < tolX)
                if (const auto* s = firstBeside (c.row, x, h)) (s->type == Seg::Range ? values : names) += 1;
        return values > names;
    };
    auto labelRow = [&] (int r, float x, float hh, bool valuesFirst)
    {
        const auto* s = firstBeside (r, x, hh);
        if (s == nullptr) return false;
        if (valuesFirst) return s->type == Seg::Range && s->from == 0;
        return s->type == Seg::Text && ! isNoFunction (s->text) && ! isHeaderWords (s->text);
    };
    auto numberNear = [&] (int r, float x)
    {
        for (const auto& c : cands) if (c.row == r && std::abs (c.x - x) < tolX) return true;
        return false;
    };
    auto fill = [&] (Run& run, int r, int value) { run.rows.push_back (r); run.segs.push_back (-1); run.values.push_back (value); };

    /** Down the column from the run's last number: the next number below must be the next value; numbers the OCR
        missed are filled in when there are as many rows with words between as numbers missing. */
    auto grow = [&] (Run& run, float x)
    {
        for (;;)
        {
            const Cand* next = nullptr;
            for (const auto& n : cands)
            {
                if (n.row <= run.rows.back() || std::abs (n.x - x) > tolX || used.count ({ n.row, n.seg })) continue;
                if (next == nullptr || n.row < next->row || (n.row == next->row && std::abs (n.x - x) < std::abs (next->x - x))) next = &n;
            }
            if (next == nullptr) break;
            const int want = run.values.back() + 1;
            /** The table goes on after a page break: further down the same column the next number, under the table's
                header again, with nothing but bigger numbers (a page number) on the way. */
            auto continued = [&]() -> const Cand*
            {
                const Cand* cont = nullptr;
                for (const auto& n : cands)
                    if (n.row > run.rows.back() && std::abs (n.x - x) < tolX && n.value == want && ! used.count ({ n.row, n.seg })
                        && (cont == nullptr || n.row < cont->row)) cont = &n;
                if (cont == nullptr) return nullptr;
                bool header = false;
                for (int r = run.rows.back() + 1; r < cont->row; ++r)
                {
                    for (const auto& c : cands) if (c.row == r && std::abs (c.x - x) < tolX && c.value <= want) return nullptr;
                    for (const auto& seg : rows[(size_t) r].segs) header = header || (seg.type == Seg::Text && isHeaderWords (seg.text));
                }
                return header ? cont : nullptr;
            };
            bool fits = next->value == want;
            if (next->value > want && next->value <= want + 40)
            {
                std::vector<int> between;
                const bool valuesFirst = valuesFirstAt (x);
                for (int r = run.rows.back() + 1; r < next->row; ++r) if (labelRow (r, x, h, valuesFirst)) between.push_back (r);
                // a number alone in its row stands in the middle of its channel's values: the row of its first
                // value, above it, is its own
                if (valuesFirst && firstBeside (next->row, x, h) == nullptr && ! between.empty()) between.pop_back();
                if ((int) between.size() == next->value - want)
                {
                    for (size_t k = 0; k < between.size(); ++k) fill (run, between[k], want + (int) k);
                    fits = true;
                }
            }
            if (! fits)
            {
                next = continued();
                if (next == nullptr) break;
            }
            run.rows.push_back (next->row); run.segs.push_back (next->seg); run.values.push_back (next->value);
            used.insert ({ next->row, next->seg });
            x = next->x;
        }
    };

    std::vector<Run> runs;
    for (int startValue = 1; startValue <= 16; ++startValue)
        for (const auto& c : cands)
        {
            if (c.value != startValue || used.count ({ c.row, c.seg })) continue;
            Run run;
            if (startValue > 1)
            {
                // the first numbers missed: as many rows with words straight above (sub-rows of ranges between them
                // are fine; the table's header or another number ends the search)
                std::vector<int> above;
                const bool valuesFirst = valuesFirstAt (c.x);
                bool ownRowSkipped = ! valuesFirst || firstBeside (c.row, c.x, h) != nullptr;
                for (int r = c.row - 1; r >= 0 && (int) above.size() < startValue - 1; --r)
                {
                    if (! ownRowSkipped && labelRow (r, c.x, h, true)) { ownRowSkipped = true; continue; }   // (as above)
                    if (numberNear (r, c.x)) break;
                    if (labelRow (r, c.x, h, valuesFirst)) above.insert (above.begin(), r);
                    else if (! rowsHaveRange (rows[(size_t) r])) break;
                }
                if ((int) above.size() != startValue - 1) continue;
                for (size_t k = 0; k < above.size(); ++k) fill (run, above[k], (int) k + 1);
            }
            run.rows.push_back (c.row); run.segs.push_back (c.seg); run.values.push_back (c.value);
            used.insert ({ c.row, c.seg });
            grow (run, c.x);
            int read = 0;
            for (auto sg : run.segs) if (sg >= 0) ++read;
            if (run.rows.size() < 2 || read < 2)
            {
                for (size_t i = 0; i < run.rows.size(); ++i) if (run.segs[i] >= 0) used.erase ({ run.rows[i], run.segs[i] });
                if (startValue == 1) used.insert ({ c.row, c.seg });   // (a lone 1: not a start for anything else either)
                continue;
            }
            std::vector<float> xs;
            for (size_t i = 0; i < run.rows.size(); ++i)
                if (run.segs[i] >= 0) xs.push_back (rows[(size_t) run.rows[i]].segs[(size_t) run.segs[i]].cx());
            run.x = median (xs, c.x);
            runs.push_back (run);
        }
    // lone 1s aren't numbers of any run
    for (auto it = used.begin(); it != used.end();)
    {
        bool inRun = false;
        for (const auto& run : runs)
            for (size_t i = 0; i < run.rows.size() && ! inRun; ++i) inRun = run.rows[i] == it->first && run.segs[i] == it->second;
        it = inRun ? std::next (it) : used.erase (it);
    }
    std::sort (runs.begin(), runs.end(), [] (const Run& a, const Run& b) { return a.rows.front() != b.rows.front() ? a.rows.front() < b.rows.front() : a.x < b.x; });
    // the heading over the column, or over the section: "12CH", "7-Kanal-Modus"
    struct Heading { int count = 0; juce::String label; };
    auto headingOf = [&] (const Run& run)
    {
        Heading best;
        float bestDist = 1.0e9f;
        for (int r = run.rows.front() - 1; r >= 0 && r >= run.rows.front() - 4 && best.count == 0; --r)
        {
            bool anotherRun = false;
            for (const auto& other : runs)
                if (&other != &run && std::find (other.rows.begin(), other.rows.end(), r) != other.rows.end() && std::abs (other.x - run.x) < tolX) anotherRun = true;
            if (anotherRun) break;
            for (const auto& seg : rows[(size_t) r].segs)
                if (const int c = countIn (seg.text); c > 0 && std::abs (seg.cx() - run.x) < bestDist)
                {
                    bestDist = std::abs (seg.cx() - run.x);
                    best.count = c;
                    // a heading, not a sentence that mentions the mode ("Set the fixture to 11CH in its menu")
                    best.label = seg.text.trim().length() <= 24 ? seg.text.trim().trimCharactersAtEnd (":") : juce::String (c) + "CH";
                }
        }
        return best;
    };

    // the last channels' numbers missed: rows with a channel's name below the last one, where the table goes on
    // (as many as the heading says; without one, only names Hedron knows, as close as the channels above)
    for (auto& run : runs)
    {
        const int wanted = headingOf (run).count;
        if (wanted > 0 && (int) run.rows.size() >= wanted) continue;
        const bool valuesFirst = valuesFirstAt (run.x);
        std::vector<float> gaps, labelXs;
        for (size_t i = 0; i + 1 < run.rows.size(); ++i) gaps.push_back (rows[(size_t) run.rows[i + 1]].y - rows[(size_t) run.rows[i]].y);
        for (size_t i = 0; i < run.rows.size(); ++i)
            if (run.segs[i] >= 0) if (const auto* f = firstBeside (run.rows[i], run.x, h)) labelXs.push_back (f->x0);
        const float gap = median (gaps, 2.0f * h), labelX = median (labelXs, run.x + 2.0f * h);
        for (int r = run.rows.back() + 1; r < (int) rows.size(); ++r)
        {
            if (wanted > 0 && (int) run.rows.size() >= wanted) break;
            if (numberNear (r, run.x)) break;
            const float since = rows[(size_t) r].y - rows[(size_t) run.rows.back()].y;
            if (labelRow (r, run.x, h, valuesFirst))
            {
                const auto* f = firstBeside (r, run.x, h);
                bool sure = false;
                kindForWords (f->text, sure);
                const bool ok = std::abs (f->x0 - labelX) < 2.0f * h
                                && (wanted > 0 ? since < 3.0f * gap : (since <= 1.8f * gap && sure && ! valuesFirst));
                if (! ok) break;
                fill (run, r, run.values.back() + 1);
                continue;
            }
            if (! rowsHaveRange (rows[(size_t) r]) || since > 3.0f * gap) break;   // (more values of the last channel go on)
        }
    }

    auto isRunNumber = [&used] (int r, int s) { return used.count ({ r, s }) > 0; };

    // --- what stands beside a channel's number: its words (before any value range), then its ranges
    struct Found { juce::String label; float labelX = -1; float conf = 1.0f; };
    auto labelIn = [&] (int r, const Run& run, float stopX) -> Found
    {
        Found f;
        const auto& segs = rows[(size_t) r].segs;
        bool started = false;
        for (int s = 0; s < (int) segs.size(); ++s)
        {
            const auto& seg = segs[(size_t) s];
            if (seg.cx() <= run.x + 0.5f * h || seg.x0 >= stopX) continue;
            if (seg.type == Seg::Number) { if (started) break; continue; }   // the other modes' numbers on the way
            if (seg.type == Seg::Range) break;
            if (isNoFunction (seg.text)) { if (started) break; continue; }
            f.label << (started ? " " : "") << seg.text;
            if (! started) f.labelX = seg.x0;
            f.conf = juce::jmin (f.conf, seg.conf);
            started = true;
        }
        if (! started)
        {
            // the words on the left of the numbers ("Function | 3CH | 4CH")
            int leftmost = -1;
            for (int s = 0; s < (int) segs.size(); ++s) if (segs[(size_t) s].type == Seg::Number && isRunNumber (r, s)) { leftmost = s; break; }
            for (int s = 0; s < leftmost; ++s)
                if (segs[(size_t) s].type == Seg::Text && ! isNoFunction (segs[(size_t) s].text))
                {
                    f.label << (f.label.isEmpty() ? "" : " ") << segs[(size_t) s].text;
                    f.conf = juce::jmin (f.conf, segs[(size_t) s].conf);
                }
        }
        return f;
    };
    for (auto& run : runs)
    {
        std::vector<float> xs;
        for (int r : run.rows) if (auto f = labelIn (r, run, 1.0e9f); f.labelX >= 0) xs.push_back (f.labelX);
        run.textX = median (xs, run.x + 2.0f * h);
    }
    for (auto& run : runs)
        for (const auto& other : runs)
            if (&other != &run && other.x > run.textX + h && other.x < run.stopX
                && other.rows.front() <= run.rows.back() && other.rows.back() >= run.rows.front())
                run.stopX = other.x - tolX * 0.5f;

    // a range of values and the words after it, in a row, within the run's columns
    struct RangeAt { Range range; int row; };
    auto rangesIn = [&] (int r, const Run& run)
    {
        std::vector<RangeAt> out;
        const auto& segs = rows[(size_t) r].segs;
        for (size_t s = 0; s < segs.size(); ++s)
        {
            const auto& seg = segs[s];
            if (seg.type != Seg::Range || seg.cx() <= run.x || seg.x0 >= run.stopX) continue;
            Range rg { seg.from, seg.to, {} };
            for (size_t t = s + 1; t < segs.size() && segs[t].type == Seg::Text && segs[t].x0 < run.stopX; ++t)
                rg.text << (rg.text.isEmpty() ? "" : " ") << segs[t].text;
            out.push_back ({ rg, r });
        }
        return out;
    };
    auto hasNumberNear = [&] (int r, const Run& run)
    {
        for (const auto& seg : rows[(size_t) r].segs) if (seg.type == Seg::Number && std::abs (seg.cx() - run.x) < tolX) return true;
        return false;
    };

    for (const auto& run : runs)
    {
        Mode mode;
        const int n = (int) run.rows.size();

        // the run's rows: from a little above its first number (a range there belongs to channel 1, its number
        // in the middle of a tall cell) to the last range under its last number
        int first = run.rows.front(), last = run.rows.back();
        while (first > 0 && first > run.rows.front() - 12 && ! rangesIn (first - 1, run).empty() && ! hasNumberNear (first - 1, run)) --first;
        while (last + 1 < (int) rows.size() && last < run.rows.back() + 24 && ! rangesIn (last + 1, run).empty() && ! hasNumberNear (last + 1, run)
               && rows[(size_t) last + 1].y - rows[(size_t) last].y < 3.0f * h)
            ++last;

        // ranges in sequences (each starts again low): a sequence is the channel's whose number is beside it
        std::vector<std::vector<RangeAt>> groups;
        for (int r = first; r <= last; ++r)
            for (const auto& ra : rangesIn (r, run))
            {
                if (groups.empty() || ra.range.from <= groups.back().back().range.to) groups.emplace_back();
                groups.back().push_back (ra);
            }
        std::vector<std::vector<Range>> rangesOf ((size_t) n);
        std::vector<juce::String> sideLabel ((size_t) n);
        for (const auto& g : groups)
        {
            const int top = g.front().row, bottom = g.back().row;
            int owner = -1;
            for (int i = 0; i < n && owner < 0; ++i) if (run.rows[(size_t) i] >= top && run.rows[(size_t) i] <= bottom) owner = i;
            if (owner < 0) for (int i = 0; i < n; ++i) if (run.rows[(size_t) i] <= top) owner = i;
            if (owner < 0) owner = 0;
            for (const auto& ra : g) rangesOf[(size_t) owner].push_back (ra.range);
            // a channel's name in a tall cell may sit in one of the range rows
            for (const auto& ra : g)
                if (sideLabel[(size_t) owner].isEmpty())
                    for (const auto& seg : rows[(size_t) ra.row].segs)
                    {
                        if (seg.type == Seg::Range) break;
                        if (seg.type == Seg::Text && seg.cx() > run.x && ! isNoFunction (seg.text)) { sideLabel[(size_t) owner] = seg.text; break; }
                    }
        }

        for (int i = 0; i < n; ++i)
        {
            Channel ch;
            ch.number = run.values[(size_t) i];
            const int r = run.rows[(size_t) i];
            auto f = labelIn (r, run, run.stopX);
            if (f.label.isEmpty()) f.label = sideLabel[(size_t) i];
            ch.ranges = rangesOf[(size_t) i];
            const auto g = guessFor (f.label, ch.ranges);
            ch.kind = g.kind;
            ch.sure = g.sure && f.conf >= 0.3f;
            ch.note = g.note;
            if (run.segs[(size_t) i] < 0)
            {
                ch.sure = false;
                ch.note = "Hedron didn't read this channel's number: it is the row between " + juce::String (ch.number - 1) + " and " + juce::String (ch.number + 1) + ".";
            }
            else
            {
                const auto& seg = rows[(size_t) r].segs[(size_t) run.segs[(size_t) i]];
                ch.numberBox = seg.box;
                if (seg.conf < 0.3f) ch.sure = false;
            }
            ch.words = f.label;
            if (ch.words.isEmpty())
            {
                juce::StringArray said;
                for (const auto& rg : ch.ranges) if (rg.text.isNotEmpty() && ! isNoFunction (rg.text)) said.add (rg.text);
                ch.words = said.joinIntoString (", ");
            }
            ch.words = shortWords (ch.words);
            if (ch.kind == ChannelKind::ColorWheel)
                for (const auto& rg : ch.ranges)
                    if (const auto c = wheelColour (rg.text); c.isNotEmpty() && ! ch.wheel.count (c)) ch.wheel[c] = (rg.from + rg.to) / 2;
            mode.channels.push_back (ch);
        }

        const auto heading = headingOf (run);
        const int bestCount = heading.count;
        const auto bestLabel = heading.label;
        mode.label = bestLabel;
        mode.chartCount = bestCount;
        if (bestCount > 0 && bestCount != n)
            mode.note = "The chart says " + juce::String (bestCount) + " channels, Hedron found " + juce::String (n) + ".";

        // a list of numbers with nothing Hedron knows beside them isn't a DMX chart (a numbered list, gobo pictures)
        int known = 0;
        for (const auto& c : mode.channels) if (c.kind != ChannelKind::Generic || c.sure) ++known;
        if (known * 2 < n || known == 0) continue;
        result.modes.push_back (mode);
    }

    // --- no channel numbers: a list of functions down the page, in order (every row to check)
    if (result.modes.empty())
    {
        struct Item { int row; float x; juce::String text; ChannelKind kind; };
        std::vector<Item> items;
        for (int r = 0; r < (int) rows.size(); ++r)
            for (const auto& seg : rows[(size_t) r].segs)
                if (seg.type == Seg::Text)
                {
                    bool sure = false;
                    const auto k = kindForWords (seg.text, sure);
                    if (sure && Words (seg.text).tokens.size() <= 4) items.push_back ({ r, seg.x0, seg.text, k });
                    break;
                }
        std::vector<Item> best;
        for (const auto& a : items)
        {
            std::vector<Item> col;
            for (const auto& b : items) if (std::abs (b.x - a.x) < 2.0f * h) col.push_back (b);
            if (col.size() > best.size()) best = col;
        }
        if (best.size() >= 2)
        {
            Mode mode;
            Run whole;
            whole.x = best.front().x - h;
            for (size_t i = 0; i < best.size(); ++i)
            {
                Channel ch;
                ch.number = (int) i + 1;
                ch.words = best[i].text;
                ch.kind = best[i].kind;
                ch.sure = false;
                ch.note = "No channel number: Hedron took the rows from top to bottom.";
                for (const auto& ra : rangesIn (best[i].row, whole)) ch.ranges.push_back (ra.range);
                mode.channels.push_back (ch);
            }
            result.modes.push_back (mode);
            result.numbered = false;
        }
    }

    if (result.modes.empty())
    {
        result.problem = "Hedron read the text but found no DMX chart in it (no channel numbers 1, 2, 3... down a column). "
                         "Take a straighter, closer photo of just the chart, in good light.";
        return result;
    }

    for (size_t i = 0; i < result.modes.size(); ++i)
        if (result.bestMode < 0 || result.modes[i].channels.size() > result.modes[(size_t) result.bestMode].channels.size())
            result.bestMode = (int) i;

    // --- the chart's heading: big letters above the table (not a line of the table)
    {
        std::set<int> inTable;
        for (int r = 0; r < (int) rows.size(); ++r)
        {
            bool table = rowsHaveRange (rows[(size_t) r]);
            for (int sg = 0; sg < (int) rows[(size_t) r].segs.size(); ++sg) table = table || used.count ({ r, sg }) > 0;   // (not a page number)
            if (table) for (int li : rows[(size_t) r].lines) inTable.insert (li);
        }
        float tableTop = 1.0e9f;
        for (const auto& run : runs) tableTop = juce::jmin (tableTop, rows[(size_t) run.rows.front()].y);
        float bestH = 0.0f;
        for (size_t i = 0; i < lines.size(); ++i)
        {
            const auto& l = lines[i];
            const auto t = l.text.trim();
            const Words w (t);
            int letters = 0;
            for (auto p = t.getCharPointer(); ! p.isEmpty(); ++p) if (juce::CharacterFunctions::isLetter (*p)) ++letters;
            if (letters < 3 || centre[i].y >= tableTop || inTable.count ((int) i) || isHeaderWords (t) || countIn (t) > 0) continue;
            // (a long line on a turned photo has a taller box than its letters)
            const float letterH = l.box.getHeight() - l.box.getWidth() * std::abs (std::sin (angle));
            if (letterH >= 1.25f * h && letterH > bestH) { bestH = letterH; result.name = t; }
        }
        result.name = result.name.trimCharactersAtEnd (":.-").trim();

        // no heading naming the light ("Functions in 24-channel DMX mode"): a page's header or footer that names it,
        // the product with the mode's channel count ("LED BARbara 16, LED BARbara 24" in 24-channel mode)
        if (result.name.isEmpty())
        {
            const auto count = juce::String ((int) result.modes[(size_t) result.bestMode].channels.size());
            for (size_t i = 0; i < lines.size() && result.name.isEmpty(); ++i)
            {
                const auto t = lines[i].text.trim();
                if (inTable.count ((int) i) || isHeaderWords (t) || t.length() > 60 || t.endsWithChar ('.')) continue;
                for (const auto& part : juce::StringArray::fromTokens (t, ",;/|", ""))
                {
                    auto tokens = juce::StringArray::fromTokens (part, " ", "");
                    tokens.removeEmptyStrings();
                    bool hasLetters = false;
                    for (const auto& tk : tokens) hasLetters = hasLetters || tk.containsAnyOf ("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz");
                    if (hasLetters && tokens.size() >= 2 && tokens.size() <= 6 && tokens.contains (count)) { result.name = part.trim(); break; }
                }
            }
        }
    }
    {
        std::vector<ChannelKind> kinds;
        for (const auto& c : result.modes[(size_t) result.bestMode].channels) kinds.push_back (c.kind);
        result.shape = shapeFor (kinds, result.name);
    }
    return result;
}

FixtureType toFixtureType (const Reading& r, int modeIndex, const juce::String& name, const std::vector<ChannelKind>& kinds, FixtureShape shape)
{
    FixtureType t;
    t.name = name;
    t.shape = shape;
    if (! juce::isPositiveAndBelow (modeIndex, (int) r.modes.size())) return t;
    const auto& m = r.modes[(size_t) modeIndex];
    for (size_t i = 0; i < m.channels.size(); ++i)
    {
        const auto k = i < kinds.size() ? kinds[i] : m.channels[i].kind;
        t.channels.push_back (k);
        if (k == ChannelKind::ColorWheel && t.wheel.empty()) t.wheel = m.channels[i].wheel;
    }
    return t;
}

} // namespace sl::chart
