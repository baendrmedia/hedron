// The chart reader (Source/ChartParse.h): made-up DMX charts as the OCR would hand them over (lines with boxes), for
// the typical layouts and the OCR's usual mistakes; and on the Mac the same charts drawn as pictures (straight, and
// a little turned and blurred, as a photo is) through Apple's Vision and the parser, end to end.
//
// HedronTests --chart-images <folder>   writes the drawn charts as PNGs (to look at, or for the click-through)
// HedronTests --ocr <picture>           reads a picture and prints the lines and what Hedron makes of them

#include "AppTests.h"
#include "../Source/ChartParse.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include <map>

using namespace sl;
using K = ChannelKind;

namespace
{
//==============================================================================
// A made-up chart: a heading and a table; cells sit in columns, a cell can span rows (its text in the middle)

struct Cell { int col; juce::String text; int span = 1; };
struct Spec
{
    struct Free { float x, y, h; juce::String text; };
    juce::String heading;
    juce::String font = "Helvetica";
    std::vector<Free> extra;                 // text outside the table (a manual page's paragraphs)
    std::vector<K> expect;                   // the best mode's channels, for the accuracy report
    bool shadeHeader = false;                // the header row dark with white letters, every other row grey
    std::vector<float> cols;                 // the columns' left edges in pixels
    int width = 900;
    float rowH = 34.0f, textH = 17.0f;
    std::vector<std::vector<Cell>> rows;     // a row's cells; a row with no cells is the next line of a spanning cell
    std::vector<int> ruleBefore;             // rows that get a full line above them (others: only the columns' lines)
    float top = 110.0f;
};

float textWidth (const juce::String& s, float h) { return (float) s.length() * h * 0.55f; }

/** What an ideal OCR would say about the chart: one line per cell, its box where the text is drawn. */
std::vector<OcrLine> linesOf (const Spec& s)
{
    std::vector<OcrLine> out;
    out.push_back ({ s.heading, { 40.0f, 40.0f, textWidth (s.heading, 30.0f), 30.0f }, 0.0f, 1.0f });
    for (const auto& e : s.extra) out.push_back ({ e.text, { e.x, e.y, textWidth (e.text, e.h), e.h }, 0.0f, 1.0f });
    for (size_t r = 0; r < s.rows.size(); ++r)
        for (const auto& c : s.rows[r])
        {
            const float y = s.top + s.rowH * (float) r + (s.rowH * (float) c.span - s.textH) * 0.5f;
            out.push_back ({ c.text, { s.cols[(size_t) c.col] + 8.0f, y, textWidth (c.text, s.textH), s.textH }, 0.0f, 1.0f });
        }
    return out;
}

/** A font this computer really draws with: the one asked for, else the first of the others for the same writing that
    puts ink on the paper. (On newer macOS, JUCE draws nothing with PingFang SC, a system font it can name but not get
    the letters' outlines from, and the bilingual chart came out as an empty table.) */
juce::String drawableFont (const juce::String& wanted)
{
    static std::map<juce::String, juce::String> known;
    if (const auto it = known.find (wanted); it != known.end()) return it->second;
    auto inks = [] (const juce::String& name)
    {
        juce::Image img (juce::Image::RGB, 200, 40, true, juce::SoftwareImageType());
        {
            juce::Graphics g (img);
            g.fillAll (juce::Colours::white);
            g.setColour (juce::Colours::black);
            g.setFont (juce::FontOptions (name, 24.0f, juce::Font::plain));
            g.drawText (juce::String::fromUTF8 ("Red \xe7\xba\xa2"), 0, 0, 200, 40, juce::Justification::centredLeft);
        }
        int dark = 0;
        for (int y = 0; y < img.getHeight(); ++y)
            for (int x = 0; x < img.getWidth(); ++x) if (img.getPixelAt (x, y).getBrightness() < 0.5f) ++dark;
        return dark > 40;
    };
    juce::String use = wanted;
    if (! inks (wanted))
        for (const char* other : { "Hiragino Sans GB", "Songti SC", "STHeiti", "Heiti SC", "Arial Unicode MS", "Helvetica" })
            if (inks (other)) { use = other; break; }
    known[wanted] = use;
    return use;
}

/** The chart drawn as a picture: white paper, black lines and text. rotate: degrees; blur: a soft photo. */
juce::Image draw (const Spec& spec, float rotate = 0.0f, bool blur = false)
{
    Spec s = spec;
    s.font = drawableFont (spec.font);
    float lowest = s.top + s.rowH * (float) s.rows.size();
    for (const auto& e : s.extra) lowest = juce::jmax (lowest, e.y + e.h);
    const int h = (int) (lowest + 60.0f);
    juce::Image img (juce::Image::RGB, s.width, h, true, juce::SoftwareImageType());
    {
        juce::Graphics g (img);
        g.fillAll (juce::Colours::white);
        g.addTransform (juce::AffineTransform::rotation (juce::degreesToRadians (rotate), (float) s.width * 0.5f, (float) h * 0.5f));
        g.setColour (juce::Colours::black);
        g.setFont (juce::FontOptions (s.font, 30.0f, juce::Font::bold));
        g.drawText (s.heading, 40, 36, s.width - 80, 40, juce::Justification::centredLeft);
        for (const auto& e : s.extra)
        {
            g.setFont (juce::FontOptions (s.font, e.h * 1.15f, juce::Font::plain));
            g.drawText (e.text, juce::Rectangle<float> (e.x, e.y - e.h * 0.4f, (float) s.width - e.x - 10.0f, e.h * 1.8f), juce::Justification::centredLeft);
        }
        g.setFont (juce::FontOptions (s.font, s.textH * 1.15f, juce::Font::plain));
        const float right = (float) s.width - 20.0f;
        const float bottom = s.top + s.rowH * (float) s.rows.size();
        if (s.shadeHeader)
        {
            for (size_t r = 2; r < s.rows.size(); r += 2)
            {
                g.setColour (juce::Colour (0xffe4e4e4));
                g.fillRect (juce::Rectangle<float> (s.cols[0], s.top + s.rowH * (float) r, right - s.cols[0], s.rowH));
            }
            g.setColour (juce::Colour (0xff303848));
            g.fillRect (juce::Rectangle<float> (s.cols[0], s.top, right - s.cols[0], s.rowH));
            g.setColour (juce::Colours::black);
        }
        g.drawRect (juce::Rectangle<float> (s.cols[0], s.top, right - s.cols[0], bottom - s.top), 1.5f);
        for (size_t c = 1; c < s.cols.size(); ++c) g.drawLine (s.cols[c], s.top, s.cols[c], bottom, 1.0f);
        for (size_t r = 1; r < s.rows.size(); ++r)
        {
            const float y = s.top + s.rowH * (float) r;
            const bool full = r == 1 || std::find (s.ruleBefore.begin(), s.ruleBefore.end(), (int) r) != s.ruleBefore.end();
            // lines between sub-rows only where cells are (not through a spanning cell)
            if (full) g.drawLine (s.cols[0], y, right, y, 1.0f);
            else for (const auto& cell : s.rows[r])
                g.drawLine (s.cols[(size_t) cell.col], y, cell.col + 1 < (int) s.cols.size() ? s.cols[(size_t) cell.col + 1] : right, y, 0.8f);
        }
        for (size_t r = 0; r < s.rows.size(); ++r)
            for (const auto& c : s.rows[r])
            {
                g.setColour (s.shadeHeader && r == 0 ? juce::Colours::white : juce::Colours::black);
                const float y = s.top + s.rowH * (float) r;
                const float x = s.cols[(size_t) c.col] + 8.0f;
                const float w = (c.col + 1 < (int) s.cols.size() ? s.cols[(size_t) c.col + 1] : right) - x - 4.0f;
                g.drawText (c.text, juce::Rectangle<float> (x, y, w, s.rowH * (float) c.span), juce::Justification::centredLeft);
            }
    }
    if (blur)
    {
        juce::ImageConvolutionKernel k (5);
        k.createGaussianBlur (1.6f);
        k.applyToImage (img, img, img.getBounds());
    }
    return img;
}

//==============================================================================
// The charts

const std::vector<K> par8Kinds { K::Dimmer, K::Red, K::Green, K::Blue, K::White, K::Strobe, K::Program, K::Speed };
const std::vector<K> spot12Kinds { K::Pan, K::PanFine, K::Tilt, K::TiltFine, K::Speed, K::Dimmer, K::Strobe, K::ColorWheel,
                                   K::Gobo, K::Prism, K::Program, K::Generic };
const std::vector<K> spot10Kinds { K::Pan, K::Tilt, K::Speed, K::Dimmer, K::Strobe, K::ColorWheel, K::Gobo, K::Prism, K::Program, K::Generic };
const std::vector<K> germanKinds { K::Dimmer, K::Red, K::Green, K::Blue, K::White, K::Amber, K::UV, K::Strobe, K::Program, K::Speed };
const std::vector<K> stacked7 { K::Pan, K::Tilt, K::ColorWheel, K::Gobo, K::Strobe, K::Dimmer, K::Speed };
const std::vector<K> stacked9 { K::Pan, K::PanFine, K::Tilt, K::TiltFine, K::ColorWheel, K::Gobo, K::Strobe, K::Dimmer, K::Generic };


Spec rgbwPar()
{
    Spec s;
    s.heading = "LED Flat Par RGBW";
    s.cols = { 40, 200, 460 };
    s.width = 700;
    s.rows = { { { 0, "Channel" }, { 1, "Function" }, { 2, "Value" } },
               { { 0, "1" }, { 1, "Red" }, { 2, "0-255" } },
               { { 0, "2" }, { 1, "Green" }, { 2, "0-255" } },
               { { 0, "3" }, { 1, "Blue" }, { 2, "0-255" } },
               { { 0, "4" }, { 1, "White" }, { 2, "0-255" } } };
    s.ruleBefore = { 1, 2, 3, 4 };
    s.expect = { K::Red, K::Green, K::Blue, K::White };
    return s;
}

Spec par8()
{
    Spec s;
    s.heading = "PAR 64 RGBW";
    s.cols = { 30, 100, 320, 460 };
    s.rows = { { { 0, "CH" }, { 1, "Function" }, { 2, "Value" }, { 3, "Description" } },
               { { 0, "1" }, { 1, "Dimmer" }, { 2, "0-255" }, { 3, "0-100%" } },
               { { 0, "2" }, { 1, "Red" }, { 2, "0-255" }, { 3, "0-100%" } },
               { { 0, "3" }, { 1, "Green" }, { 2, "0-255" }, { 3, "0-100%" } },
               { { 0, "4" }, { 1, "Blue" }, { 2, "0-255" }, { 3, "0-100%" } },
               { { 0, "5" }, { 1, "White" }, { 2, "0-255" }, { 3, "0-100%" } },
               { { 0, "6", 2 }, { 1, "Strobe", 2 }, { 2, "0-10" }, { 3, "No function" } },
               { { 2, "11-255" }, { 3, "Strobe slow to fast" } },
               { { 0, "7", 5 }, { 1, "Program", 5 }, { 2, "0-50" }, { 3, "DMX mode" } },
               { { 2, "51-100" }, { 3, "Auto run" } },
               { { 2, "101-150" }, { 3, "Colour jump" } },
               { { 2, "151-200" }, { 3, "Colour fade" } },
               { { 2, "201-255" }, { 3, "Sound active" } },
               { { 0, "8" }, { 1, "Program speed" }, { 2, "0-255" }, { 3, "Slow to fast" } } };
    s.ruleBefore = { 1, 2, 3, 4, 5, 6, 8, 13 };
    s.expect = par8Kinds;
    return s;
}

/** A moving head spot, its two modes side by side: the 10 channel mode has no fine channels. */
Spec spot()
{
    Spec s;
    s.heading = "Moving Head Spot 60W";
    s.cols = { 30, 110, 190, 390, 520 };
    s.width = 1000;
    s.rowH = 30.0f;
    s.textH = 15.0f;
    s.rows = { { { 0, "10CH" }, { 1, "12CH" }, { 2, "Function" }, { 3, "Value" }, { 4, "Description" } },
               { { 0, "1" }, { 1, "1" }, { 2, "Pan" }, { 3, "0-255" }, { 4, "Horizontal movement" } },
               { { 1, "2" }, { 2, "Pan fine" }, { 3, "0-255" }, { 4, "16 bit" } },
               { { 0, "2" }, { 1, "3" }, { 2, "Tilt" }, { 3, "0-255" }, { 4, "Vertical movement" } },
               { { 1, "4" }, { 2, "Tilt fine" }, { 3, "0-255" }, { 4, "16 bit" } },
               { { 0, "3" }, { 1, "5" }, { 2, "Pan/Tilt speed" }, { 3, "0-255" }, { 4, "Fast to slow" } },
               { { 0, "4" }, { 1, "6" }, { 2, "Dimmer" }, { 3, "0-255" }, { 4, "0-100%" } },
               { { 0, "5", 2 }, { 1, "7", 2 }, { 2, "Strobe", 2 }, { 3, "0-7" }, { 4, "Open" } },
               { { 3, "8-255" }, { 4, "Strobe slow to fast" } },
               { { 0, "6", 8 }, { 1, "8", 8 }, { 2, "Colour wheel", 8 }, { 3, "0-9" }, { 4, "White" } },
               { { 3, "10-19" }, { 4, "Red" } },
               { { 3, "20-29" }, { 4, "Orange" } },
               { { 3, "30-39" }, { 4, "Yellow" } },
               { { 3, "40-49" }, { 4, "Green" } },
               { { 3, "50-59" }, { 4, "Blue" } },
               { { 3, "60-69" }, { 4, "Pink" } },
               { { 3, "128-255" }, { 4, "Rainbow slow to fast" } },
               { { 0, "7", 3 }, { 1, "9", 3 }, { 2, "Gobo", 3 }, { 3, "0-7" }, { 4, "Open" } },
               { { 3, "8-63" }, { 4, "Gobo 1-7" } },
               { { 3, "64-255" }, { 4, "Gobo shake" } },
               { { 0, "8", 2 }, { 1, "10", 2 }, { 2, "Prism", 2 }, { 3, "0-127" }, { 4, "Off" } },
               { { 3, "128-255" }, { 4, "Prism rotation" } },
               { { 0, "9", 3 }, { 1, "11", 3 }, { 2, "Macro", 3 }, { 3, "0-29" }, { 4, "No function" } },
               { { 3, "30-129" }, { 4, "Auto mode" } },
               { { 3, "130-255" }, { 4, "Sound active" } },
               { { 0, "10", 2 }, { 1, "12", 2 }, { 2, "Reset", 2 }, { 3, "0-249" }, { 4, "No function" } },
               { { 3, "250-255" }, { 4, "Reset (hold 3 s)" } } };
    s.ruleBefore = { 1, 2, 3, 4, 5, 6, 7, 9, 17, 20, 22, 25 };
    s.expect = spot12Kinds;
    return s;
}

Spec german()
{
    Spec s;
    s.heading = "Partylicht PAR 10";
    s.cols = { 30, 120, 360, 490 };
    s.rows = { { { 0, "Kanal" }, { 1, "Funktion" }, { 2, "Wert" }, { 3, "Beschreibung" } },
               { { 0, "1" }, { 1, "Gesamthelligkeit" }, { 2, "0-255" }, { 3, "0-100 %" } },
               { { 0, "2" }, { 1, "Rot" }, { 2, "0-255" }, { 3, "0-100 %" } },
               { { 0, "3" }, { 1, juce::String::fromUTF8 ("Gr\xc3\xbcn") }, { 2, "0-255" }, { 3, "0-100 %" } },
               { { 0, "4" }, { 1, "Blau" }, { 2, "0-255" }, { 3, "0-100 %" } },
               { { 0, "5" }, { 1, juce::String::fromUTF8 ("Wei\xc3\x9f") }, { 2, "0-255" }, { 3, "0-100 %" } },
               { { 0, "6" }, { 1, "Bernstein" }, { 2, "0-255" }, { 3, "0-100 %" } },
               { { 0, "7" }, { 1, "UV" }, { 2, "0-255" }, { 3, "0-100 %" } },
               { { 0, "8", 2 }, { 1, "Stroboskop", 2 }, { 2, "0-9" }, { 3, "Aus" } },
               { { 2, "10-255" }, { 3, "Langsam bis schnell" } },
               { { 0, "9", 3 }, { 1, "Programme", 3 }, { 2, "0-50" }, { 3, "Keine Funktion" } },
               { { 2, "51-150" }, { 3, "Farbwechsel" } },
               { { 2, "151-255" }, { 3, "Musiksteuerung" } },
               { { 0, "10" }, { 1, "Geschwindigkeit" }, { 2, "0-255" }, { 3, "Langsam bis schnell" } } };
    s.ruleBefore = { 1, 2, 3, 4, 5, 6, 7, 8, 10, 13 };
    s.expect = germanKinds;
    return s;
}

/** Two modes one under the other, "CH1" numbering, German. */
Spec stacked()
{
    Spec s;
    s.heading = "Mini Moving Head";
    s.cols = { 30, 130, 420 };
    s.width = 760;
    s.rowH = 30.0f;
    s.textH = 15.0f;
    s.rows = { { { 1, "7-Kanal-Modus" } },
               { { 0, "CH1" }, { 1, "Schwenk" }, { 2, "0-255" } },
               { { 0, "CH2" }, { 1, "Neigung" }, { 2, "0-255" } },
               { { 0, "CH3" }, { 1, "Farbrad" }, { 2, "0-255" } },
               { { 0, "CH4" }, { 1, "Gobo" }, { 2, "0-255" } },
               { { 0, "CH5" }, { 1, "Stroboskop" }, { 2, "0-255" } },
               { { 0, "CH6" }, { 1, "Dimmer" }, { 2, "0-255" } },
               { { 0, "CH7" }, { 1, "Bewegungsgeschwindigkeit" }, { 2, "0-255" } },
               { { 1, "9-Kanal-Modus" } },
               { { 0, "CH1" }, { 1, "Schwenk" }, { 2, "0-255" } },
               { { 0, "CH2" }, { 1, "Schwenk fein" }, { 2, "0-255" } },
               { { 0, "CH3" }, { 1, "Neigung" }, { 2, "0-255" } },
               { { 0, "CH4" }, { 1, "Neigung fein" }, { 2, "0-255" } },
               { { 0, "CH5" }, { 1, "Farbrad" }, { 2, "0-255" } },
               { { 0, "CH6" }, { 1, "Gobo" }, { 2, "0-255" } },
               { { 0, "CH7" }, { 1, "Stroboskop" }, { 2, "0-255" } },
               { { 0, "CH8" }, { 1, "Dimmer" }, { 2, "0-255" } },
               { { 0, "CH9" }, { 1, "Reset" }, { 2, "0-255" } } };
    for (int r = 1; r < (int) s.rows.size(); ++r) s.ruleBefore.push_back (r);
    s.expect = stacked9;
    return s;
}

/** Two tables side by side, one per mode. */
Spec twoTables()
{
    Spec s;
    s.heading = "LED Par 7x10W";
    s.cols = { 30, 90, 300, 520, 580, 790 };
    s.width = 1000;
    s.rowH = 30.0f;
    s.textH = 15.0f;
    const char* six[] = { "Dimmer", "Red", "Green", "Blue", "Strobe", "Program" };
    const char* ten[] = { "Dimmer", "Red", "Green", "Blue", "White", "Amber", "UV", "Strobe", "Program", "Speed" };
    s.rows = { { { 1, "6-channel mode" }, { 4, "10-channel mode" } },
               { { 0, "CH" }, { 1, "Function" }, { 2, "Value" }, { 3, "CH" }, { 4, "Function" }, { 5, "Value" } } };
    for (int i = 0; i < 10; ++i)
    {
        std::vector<Cell> row;
        if (i < 6) { row.push_back ({ 0, juce::String (i + 1) }); row.push_back ({ 1, six[i] }); row.push_back ({ 2, "0-255" }); }
        row.push_back ({ 3, juce::String (i + 1) }); row.push_back ({ 4, ten[i] }); row.push_back ({ 5, "0-255" });
        s.rows.push_back (row);
    }
    for (int r = 1; r < (int) s.rows.size(); ++r) s.ruleBefore.push_back (r);
    s.expect = { K::Dimmer, K::Red, K::Green, K::Blue, K::White, K::Amber, K::UV, K::Strobe, K::Program, K::Speed };
    return s;
}

/** The values first, then what each does: no name column. */
Spec valuesFirst()
{
    Spec s;
    s.heading = "Wash Bar 12";
    s.font = "Times New Roman";
    s.cols = { 30, 110, 260 };
    s.width = 760;
    s.rows = { { { 0, "Channel" }, { 1, "Value" }, { 2, "Function" } },
               { { 0, "1" }, { 1, "0-255" }, { 2, "Master dimmer 0-100%" } },
               { { 0, "2", 2 }, { 1, "0-9" }, { 2, "No function" } },
               { { 1, "10-255" }, { 2, "Strobe, slow to fast" } },
               { { 0, "3" }, { 1, "0-255" }, { 2, "Red 0-100%" } },
               { { 0, "4" }, { 1, "0-255" }, { 2, "Green 0-100%" } },
               { { 0, "5" }, { 1, "0-255" }, { 2, "Blue 0-100%" } },
               { { 0, "6", 3 }, { 1, "0-50" }, { 2, "No function" } },
               { { 1, "51-200" }, { 2, "Colour change" } },
               { { 1, "201-255" }, { 2, "Sound control" } } };
    s.ruleBefore = { 1, 2, 4, 5, 6, 7 };
    s.expect = { K::Dimmer, K::Strobe, K::Red, K::Green, K::Blue, K::Program };
    return s;
}

/** A whole manual page: words, a numbered list, the chart in small print, a dark header row and grey rows. */
Spec manualPage()
{
    Spec s;
    s.heading = "Profi Spot 150";
    s.width = 1240;
    s.cols = { 60, 130, 420, 560 };
    s.rowH = 24.0f;
    s.textH = 12.0f;
    s.top = 420.0f;
    s.shadeHeader = true;
    s.extra = { { 40, 100, 14, "Thank you for choosing this fixture. Read this manual before you use it." },
                { 40, 124, 14, "Keep it away from water and never look into the beam." },
                { 40, 170, 14, "1. Unpack the fixture and check it for damage." },
                { 40, 194, 14, "2. Mount it on a truss with a safety cable." },
                { 40, 218, 14, "3. Connect the cable from the controller." },
                { 40, 242, 14, "4. Set the address in the menu." },
                { 40, 300, 18, "DMX channels (11-channel mode)" },
                { 40, 340, 13, "Set the fixture to 11CH in its menu. The start address is the first channel." },
                { 1100, 1110, 12, "Page 12" } };
    s.rows = { { { 0, "CH" }, { 1, "Function" }, { 2, "Value" }, { 3, "Description" } },
               { { 0, "1" }, { 1, "Pan" }, { 2, "0-255" }, { 3, "0-540 degrees" } },
               { { 0, "2" }, { 1, "Tilt" }, { 2, "0-255" }, { 3, "0-270 degrees" } },
               { { 0, "3" }, { 1, "Pan fine" }, { 2, "0-255" }, { 3, "" } },
               { { 0, "4" }, { 1, "Tilt fine" }, { 2, "0-255" }, { 3, "" } },
               { { 0, "5" }, { 1, "Pan/Tilt speed" }, { 2, "0-255" }, { 3, "Fast to slow" } },
               { { 0, "6" }, { 1, "Dimmer" }, { 2, "0-255" }, { 3, "0-100%" } },
               { { 0, "7", 2 }, { 1, "Shutter", 2 }, { 2, "0-3" }, { 3, "Closed" } },
               { { 2, "4-255" }, { 3, "Strobe, slow to fast" } },
               { { 0, "8", 4 }, { 1, "Colour", 4 }, { 2, "0-15" }, { 3, "White" } },
               { { 2, "16-31" }, { 3, "Red" } },
               { { 2, "32-47" }, { 3, "Blue" } },
               { { 2, "48-63" }, { 3, "Green" } },
               { { 0, "9" }, { 1, "Gobo" }, { 2, "0-255" }, { 3, "8 gobos and shake" } },
               { { 0, "10", 2 }, { 1, "Program", 2 }, { 2, "0-127" }, { 3, "DMX control" } },
               { { 2, "128-255" }, { 3, "Sound active" } },
               { { 0, "11", 2 }, { 1, "Reset", 2 }, { 2, "0-249" }, { 3, "No function" } },
               { { 2, "250-255" }, { 3, "Reset after 5 s" } } };
    for (auto& row : s.rows) row.erase (std::remove_if (row.begin(), row.end(), [] (const Cell& c) { return c.text.isEmpty(); }), row.end());
    s.ruleBefore = { 1, 2, 3, 4, 5, 6, 7, 9, 13, 14, 16 };
    s.expect = { K::Pan, K::Tilt, K::PanFine, K::TiltFine, K::Speed, K::Dimmer, K::Strobe, K::ColorWheel, K::Gobo, K::Program, K::Generic };
    return s;
}

/** Chinese and English, as many cheap lights' manuals are. */
Spec bilingual()
{
    Spec s;
    s.heading = "LED PAR 18x10W";
    s.font = "PingFang SC";
    s.cols = { 30, 110, 360, 480 };
    s.rows = { { { 0, juce::String::fromUTF8 ("\xe9\x80\x9a\xe9\x81\x93 CH") }, { 1, juce::String::fromUTF8 ("\xe5\x8a\x9f\xe8\x83\xbd Function") }, { 2, "Value" } } };
    const char* names[] = { "\xe8\xb0\x83\xe5\x85\x89 Dimmer", "\xe7\xba\xa2 Red", "\xe7\xbb\xbf Green", "\xe8\x93\x9d Blue", "\xe7\x99\xbd White",
                            "\xe9\xa2\x91\xe9\x97\xaa Strobe", "\xe5\xae\x8f Macro", "\xe9\x80\x9f\xe5\xba\xa6 Speed" };
    for (int i = 0; i < 8; ++i)
        s.rows.push_back ({ { 0, juce::String (i + 1) }, { 1, juce::String::fromUTF8 (names[i]) }, { 2, "0-255" } });
    for (int r = 1; r < (int) s.rows.size(); ++r) s.ruleBefore.push_back (r);
    s.expect = par8Kinds;
    s.expect[6] = K::Program;
    return s;
}

/** A bar's chart in a manual (as LED BARbara 24's): "Channel | Value | Function", values as "0…255", a generic
    heading, and the table going on over a page break: the page's footer (its number in the channel column, the
    product's names), the next page's header, the table's header again, then channels 15 to 24. 8 RGB segments. */
Spec pageBreak()
{
    Spec s;
    s.heading = "Functions in 24-channel DMX mode";
    s.cols = { 20, 170, 320 };
    s.width = 1030;
    s.rowH = 32.0f;
    s.textH = 15.0f;
    const auto range = juce::String::fromUTF8 ("0\xe2\x80\xa6" "255");
    const auto percent = juce::String::fromUTF8 ("Intensity (0%\xe2\x80\xa6" "100%) of the ");
    const char* colour[] = { "red", "green", "blue" };
    auto channel = [&] (int n) -> std::vector<Cell>
    {
        return { { 0, juce::String (n) }, { 1, range }, { 2, percent + colour[(n - 1) % 3] + " LEDs in segment " + juce::String ((n - 1) / 3 + 1) } };
    };
    s.rows.push_back ({ { 0, "Channel" }, { 1, "Value" }, { 2, "Function" } });
    for (int n = 1; n <= 14; ++n) s.rows.push_back (channel (n));
    s.rows.push_back ({});
    s.rows.push_back ({ { 0, "34" }, { 2, "Stage Bar 16, Stage Bar 24" } });   // (in the wide column: a narrow one cuts it short)
    s.rows.push_back ({ { 2, "LED Bar" } });
    s.rows.push_back ({ { 2, "Operating" } });
    s.rows.push_back ({ { 0, "Channel" }, { 1, "Value" }, { 2, "Function" } });
    for (int n = 15; n <= 24; ++n) s.rows.push_back (channel (n));
    for (int r = 1; r < (int) s.rows.size(); ++r) s.ruleBefore.push_back (r);
    for (int i = 0; i < 8; ++i) for (auto k : { K::Red, K::Green, K::Blue }) s.expect.push_back (k);
    return s;
}

std::vector<std::pair<juce::String, Spec>> allSpecs()
{
    return { { "chart-rgbw-par", rgbwPar() }, { "chart-par-8ch", par8() }, { "chart-spot", spot() },
             { "chart-german", german() }, { "chart-stacked", stacked() }, { "chart-two-tables", twoTables() },
             { "chart-values-first", valuesFirst() }, { "chart-manual-page", manualPage() }, { "chart-bilingual", bilingual() },
             { "chart-page-break", pageBreak() } };
}

//==============================================================================
std::vector<std::pair<juce::String, Spec>> allSpecs();
std::vector<K> kindsOf (const chart::Mode& m) { std::vector<K> k; for (const auto& c : m.channels) k.push_back (c.kind); return k; }

juce::String describe (const chart::Reading& r)
{
    juce::String s;
    s << "name \"" << r.name << "\", shape " << shapeName (r.shape) << ", best mode " << r.bestMode
      << (r.problem.isNotEmpty() ? ", problem: " + r.problem : juce::String()) << "\n";
    for (const auto& m : r.modes)
    {
        s << "  mode " << m.title() << (m.note.isNotEmpty() ? "  [" + m.note + "]" : juce::String()) << "\n";
        for (const auto& c : m.channels)
        {
            s << "    " << c.number << "  " << kindName (c.kind) << (c.sure ? "" : " (not sure)") << "  <- \"" << c.words << "\"";
            for (const auto& rg : c.ranges) s << "  [" << rg.from << "-" << rg.to << " " << rg.text << "]";
            for (const auto& [n, v] : c.wheel) s << "  wheel " << n << "=" << v;
            if (c.note.isNotEmpty()) s << "  note: " << c.note;
            s << "\n";
        }
    }
    return s;
}

int modeWith (const chart::Reading& r, int channels)
{
    for (size_t i = 0; i < r.modes.size(); ++i) if ((int) r.modes[i].channels.size() == channels) return (int) i;
    return -1;
}

/** The checks every reading of these charts must pass, from the ideal lines or from the real OCR. */
void checkReading (const juce::String& which, const chart::Reading& r, int& failures, bool fromPicture)
{
    const int failedBefore = failures;
    if (which == "chart-rgbw-par")
    {
        APP_CHECK (r.modes.size() == 1);
        APP_CHECK (r.bestMode == 0 && kindsOf (r.modes[0]) == std::vector<K> ({ K::Red, K::Green, K::Blue, K::White }));
        APP_CHECK (r.name == "LED Flat Par RGBW");
        APP_CHECK (r.shape == FixtureShape::Par);
        for (const auto& c : r.modes[0].channels) APP_CHECK (c.sure);
    }
    else if (which == "chart-par-8ch")
    {
        APP_CHECK (r.modes.size() == 1);
        if (r.modes.size() == 1)
        {
            const auto& m = r.modes[0];
            APP_CHECK (kindsOf (m) == par8Kinds);
            APP_CHECK (m.channels.size() == 8 && m.channels[5].ranges.size() == 2 && m.channels[5].ranges[1].from == 11
                       && m.channels[5].ranges[1].text.containsIgnoreCase ("slow to fast"));
            APP_CHECK (m.channels.size() == 8 && m.channels[6].ranges.size() == 5 && m.channels[6].ranges[0].to == 50);
            for (const auto& c : m.channels) APP_CHECK (c.sure);
        }
        APP_CHECK (r.name == "PAR 64 RGBW");
    }
    else if (which == "chart-spot")
    {
        APP_CHECK (r.modes.size() == 2);
        const int m12 = modeWith (r, 12), m10 = modeWith (r, 10);
        APP_CHECK (m12 >= 0 && m10 >= 0 && r.bestMode == m12);
        if (m12 >= 0)
        {
            const auto& m = r.modes[(size_t) m12];
            APP_CHECK (kindsOf (m) == spot12Kinds);
            APP_CHECK (m.label == "12CH" && m.chartCount == 12);
            if (m.channels.size() == 12)
            {
                const auto& wheel = m.channels[7].wheel;
                APP_CHECK (wheel.count ("white") && wheel.at ("white") == 4);
                APP_CHECK (wheel.count ("red") && wheel.at ("red") == 14);
                APP_CHECK (wheel.count ("blue") && wheel.at ("blue") == 54);
                APP_CHECK (wheel.count ("purple") && wheel.at ("purple") == 64);   // pink
                APP_CHECK (m.channels[6].ranges.size() == 2);
            }
        }
        if (m10 >= 0) APP_CHECK (kindsOf (r.modes[(size_t) m10]) == spot10Kinds);
        APP_CHECK (r.shape == FixtureShape::MovingHead);
        APP_CHECK (r.name == "Moving Head Spot 60W");
    }
    else if (which == "chart-german")
    {
        APP_CHECK (r.modes.size() == 1 && kindsOf (r.modes[0]) == germanKinds);
        APP_CHECK (r.name == "Partylicht PAR 10");
    }
    else if (which == "chart-page-break")
    {
        APP_CHECK (r.modes.size() == 1 && r.bestMode == 0);
        if (r.bestMode == 0)
        {
            const auto& m = r.modes[0];
            std::vector<K> want;
            for (int i = 0; i < 8; ++i) for (auto k : { K::Red, K::Green, K::Blue }) want.push_back (k);
            APP_CHECK (kindsOf (m) == want && m.chartCount == 24);
            APP_CHECK (m.channels.size() == 24 && m.channels[0].words == "red LEDs, segment 1" && m.channels[23].words == "blue LEDs, segment 8");
            APP_CHECK (m.channels.size() == 24 && m.channels[14].ranges.size() == 1 && m.channels[14].ranges[0].to == 255);
            if (! fromPicture) for (const auto& c : m.channels) APP_CHECK (c.sure);
        }
        APP_CHECK (r.name == "Stage Bar 24");
        APP_CHECK (r.shape == FixtureShape::Bar);
    }
    else if (which == "chart-two-tables" || which == "chart-values-first" || which == "chart-manual-page" || which == "chart-bilingual")
    {
        std::vector<K> want;
        for (const auto& [n, spec] : allSpecs()) if (n == which) want = spec.expect;
        APP_CHECK (r.bestMode >= 0 && kindsOf (r.modes[(size_t) r.bestMode]) == want);
        if (which == "chart-two-tables")
        {
            APP_CHECK (r.modes.size() == 2 && modeWith (r, 6) >= 0 && r.modes[(size_t) juce::jmax (0, modeWith (r, 6))].chartCount == 6);
            if (modeWith (r, 6) >= 0)
                APP_CHECK (kindsOf (r.modes[(size_t) modeWith (r, 6)]) == std::vector<K> ({ K::Dimmer, K::Red, K::Green, K::Blue, K::Strobe, K::Program }));
        }
        if (which == "chart-manual-page")
        {
            APP_CHECK (r.modes.size() == 1 && r.modes[0].chartCount == 11);   // (not the numbered list above the chart)
            APP_CHECK (r.name == "Profi Spot 150");
            if (r.bestMode >= 0 && r.modes[(size_t) r.bestMode].channels.size() == 11)
            {
                const auto& wheel = r.modes[(size_t) r.bestMode].channels[7].wheel;
                APP_CHECK (wheel.count ("red") && wheel.at ("red") == 23);
            }
        }
        if (which == "chart-values-first" && r.bestMode >= 0 && ! fromPicture)
            for (const auto& c : r.modes[(size_t) r.bestMode].channels) APP_CHECK (c.sure);
    }
    else if (which == "chart-stacked")
    {
        APP_CHECK (r.modes.size() == 2);
        const int m7 = modeWith (r, 7), m9 = modeWith (r, 9);
        APP_CHECK (m7 >= 0 && m9 >= 0 && r.bestMode == m9);
        if (m7 >= 0) APP_CHECK (kindsOf (r.modes[(size_t) m7]) == stacked7 && r.modes[(size_t) m7].chartCount == 7);
        if (m9 >= 0) APP_CHECK (kindsOf (r.modes[(size_t) m9]) == stacked9 && r.modes[(size_t) m9].chartCount == 9);
        APP_CHECK (r.shape == FixtureShape::MovingHead);
    }
    if (failures != failedBefore)
        std::printf ("  (chart %s%s)\n%s", which.toRawUTF8(), fromPicture ? ", from the picture" : "", describe (r).toRawUTF8());
}

//==============================================================================
// The OCR's usual mistakes

void noisyCharts (int& failures)
{
    // a row read as one line, "CH 1" / "CH2" / "Ch.3", "0~255", an en dash, O for 0, rows a little uneven
    std::vector<OcrLine> lines;
    auto add = [&lines] (const char* text, float x, float y, float h = 16.0f)
    {
        const auto t = juce::String::fromUTF8 (text);
        lines.push_back ({ t, { x, y, textWidth (t, h), h }, 0.0f, 0.9f });
    };
    add ("Stage Wash 7", 40, 30, 28);
    add ("CH 1 Dimmer", 30, 100);
    add ("0~255", 320, 101);
    add ("CH2", 30, 134); add ("Red", 120, 133); add ("O-255", 320, 135);
    add ("Ch.3", 30, 168); add ("Green", 121, 169); add ("0\xe2\x80\x93" "255", 320, 167);
    add ("CH4 Blue 000-255", 30, 202);
    add ("CH5", 31, 236); add ("Strobe", 120, 236); add ("000-010", 320, 236); add ("off", 440, 236);
    add ("011\xe2\x80\x93" "255", 320, 262); add ("slow - fast", 440, 262);
    // the OCR missed "CH6": Hedron fills it in from the row and says it isn't sure
    add ("Auto", 120, 296); add ("0-255", 320, 296);
    add ("CH7", 30, 330); add ("Sound", 120, 331); add ("0-255", 320, 330);
    const auto r = chart::read (lines);
    APP_CHECK (r.modes.size() == 1);
    if (r.modes.size() == 1)
    {
        const auto& m = r.modes[0];
        APP_CHECK (kindsOf (m) == std::vector<K> ({ K::Dimmer, K::Red, K::Green, K::Blue, K::Strobe, K::Program, K::Program }));
        APP_CHECK (m.channels.size() == 7 && ! m.channels[5].sure && m.channels[5].note.isNotEmpty());
        APP_CHECK (m.channels.size() == 7 && m.channels[4].ranges.size() == 2 && m.channels[4].ranges[0].to == 10 && m.channels[4].ranges[1].from == 11);
        APP_CHECK (m.channels.size() == 7 && m.channels[2].ranges.size() == 1 && m.channels[2].ranges[0].to == 255);
        APP_CHECK (m.channels.size() == 7 && m.channels[1].ranges.size() == 1 && m.channels[1].ranges[0].from == 0);
        for (int i : { 0, 1, 2, 3, 4, 6 }) APP_CHECK (m.channels.size() == 7 && m.channels[(size_t) i].sure);
        if (failures > 0) std::printf ("%s", describe (r).toRawUTF8());
    }
    APP_CHECK (r.name == "Stage Wash 7");

    // the photo a little turned: rows slope, Vision says by how much
    {
        auto turned = linesOf (par8());
        const float a = juce::degreesToRadians (3.0f);
        for (auto& l : turned)
        {
            const auto c = l.box.getCentre();
            const auto p = c.transformedBy (juce::AffineTransform::rotation (a, 450.0f, 300.0f));
            l.box.setCentre (p);
            l.angle = a;
        }
        checkReading ("chart-par-8ch", chart::read (turned), failures, false);
    }

    // nothing chart-like: a plain message
    {
        std::vector<OcrLine> text { { "Thank you for buying this product.", { 30, 30, 400, 20 } },
                                    { "Read the safety notes before use.", { 30, 60, 380, 20 } } };
        const auto r2 = chart::read (text);
        APP_CHECK (r2.modes.empty() && r2.problem.isNotEmpty());
        APP_CHECK (chart::read ({}).problem.isNotEmpty());
    }

    // no numbers at all, a list of functions down the page: taken in order, every row "not sure"
    {
        std::vector<OcrLine> list;
        float y = 80.0f;
        for (const char* t : { "Dimmer", "Red", "Green", "Blue", "Strobe" })
        {
            list.push_back ({ t, { 40.0f, y, textWidth (t, 16.0f), 16.0f } });
            list.push_back ({ "0-255", { 240.0f, y, textWidth ("0-255", 16.0f), 16.0f } });
            y += 30.0f;
        }
        const auto r3 = chart::read (list);
        APP_CHECK (r3.modes.size() == 1 && ! r3.numbered);
        if (r3.modes.size() == 1)
        {
            APP_CHECK (kindsOf (r3.modes[0]) == std::vector<K> ({ K::Dimmer, K::Red, K::Green, K::Blue, K::Strobe }));
            for (const auto& c : r3.modes[0].channels) APP_CHECK (! c.sure);
        }
    }
}

void words (int& failures)
{
    auto is = [] (const char* w, K want, bool wantSure)
    {
        bool sure = false;
        const auto k = chart::kindForWords (juce::String::fromUTF8 (w), sure);
        if (k != want || sure != wantSure)
        {
            std::printf ("  \"%s\" -> %s%s, wanted %s%s\n", w, kindName (k).toRawUTF8(), sure ? "" : " (not sure)",
                         kindName (want).toRawUTF8(), wantSure ? "" : " (not sure)");
            return false;
        }
        return true;
    };
    APP_CHECK (is ("Dimmer", K::Dimmer, true));
    APP_CHECK (is ("Master dimmer 0-100%", K::Dimmer, true));
    APP_CHECK (is ("Helligkeit", K::Dimmer, true));
    APP_CHECK (is ("Red", K::Red, true));
    APP_CHECK (is ("Rot", K::Red, true));
    APP_CHECK (is ("R", K::Red, true));
    APP_CHECK (is ("Red dimmer", K::Red, true));
    APP_CHECK (is ("Gruen", K::Green, true));
    APP_CHECK (is ("Blau", K::Blue, true));
    APP_CHECK (is ("Weiss", K::White, true));
    APP_CHECK (is ("Warm white", K::White, true));
    APP_CHECK (is ("Bernstein", K::Amber, true));
    APP_CHECK (is ("Ultraviolett", K::UV, true));
    APP_CHECK (is ("Shutter", K::Strobe, true));
    APP_CHECK (is ("Stroboskop", K::Strobe, true));
    APP_CHECK (is ("Strobe speed", K::Strobe, true));
    APP_CHECK (is ("Schwenk", K::Pan, true));
    APP_CHECK (is ("Pan 16 bit", K::PanFine, true));
    APP_CHECK (is ("X-axis fine", K::PanFine, true));
    APP_CHECK (is ("Neigung fein", K::TiltFine, true));
    APP_CHECK (is ("Tilt", K::Tilt, true));
    APP_CHECK (is ("Farbrad", K::ColorWheel, true));
    APP_CHECK (is ("Color", K::ColorWheel, false));
    APP_CHECK (is ("Goborad", K::Gobo, true));
    APP_CHECK (is ("Gobo rotation", K::Generic, true));
    APP_CHECK (is ("Prisma", K::Prism, true));
    APP_CHECK (is ("Geschwindigkeit", K::Speed, true));
    APP_CHECK (is ("XY speed", K::Speed, true));
    APP_CHECK (is ("Programm", K::Program, true));
    APP_CHECK (is ("Auto / Sound", K::Program, true));
    APP_CHECK (is ("Colour macro", K::Program, true));
    APP_CHECK (is ("Reset", K::Generic, true));
    APP_CHECK (is ("Focus", K::Generic, true));
    APP_CHECK (is ("Nebel", K::Haze, true));
    APP_CHECK (is ("Fan", K::Fan, true));
    APP_CHECK (is ("Dimmer/Strobe", K::Dimmer, false));
    APP_CHECK (is ("Xyzzy", K::Generic, false));
}

/** What Windows' OCR (through the PowerShell script) and tesseract hand back, as text: parsed into cells. */
void otherComputers (int& failures)
{
    // Windows: one line across a whole table row, its words with boxes; a wide gap starts a new cell
    const juce::String json = R"({"width":800,"height":600,"angle":-1.5,"lines":[
        {"words":[{"t":"1","x":30,"y":100,"w":10,"h":16},{"t":"Dimmer","x":110,"y":100,"w":60,"h":16},{"t":"0-255","x":320,"y":100,"w":44,"h":16}]},
        {"words":[{"t":"2","x":30,"y":134,"w":10,"h":16},{"t":"Pan","x":110,"y":134,"w":30,"h":16},{"t":"fine","x":146,"y":134,"w":30,"h":16}]}]})";
    int w = 0, h = 0;
    juce::String error;
    const auto lines = ocr::fromWindowsJson (json, w, h, error);
    APP_CHECK (error.isEmpty() && w == 800 && h == 600);
    APP_CHECK (lines.size() == 5);
    if (lines.size() == 5)
    {
        APP_CHECK (lines[1].text == "Dimmer" && lines[4].text == "Pan fine" && std::abs (lines[0].angle - juce::degreesToRadians (-1.5f)) < 0.001f);
        APP_CHECK (lines[4].box.getX() == 110.0f && lines[4].box.getRight() == 176.0f);
    }
    juce::String e2;
    APP_CHECK (ocr::fromWindowsJson (R"({"error":"no language"})", w, h, e2).empty() && e2.startsWith ("Windows couldn't read the picture: no language"));
    juce::String e3;
    APP_CHECK (ocr::fromWindowsJson ("", w, h, e3).empty() && e3.startsWith ("Windows couldn't read the picture"));
    juce::String e4;
    APP_CHECK (ocr::fromWindowsJson (R"({"error":"not a picture"})", w, h, e4).empty() && e4.startsWith ("This isn't a picture"));
    // Windows reads the 0 of "10CH" as an O and splits it off; "2O-255" has one too
    const auto zeros = ocr::fromWindowsJson (R"({"width":800,"height":600,"angle":0,"lines":[
        {"words":[{"t":"1","x":30,"y":100,"w":8,"h":16},{"t":"OCH","x":40,"y":100,"w":30,"h":16},{"t":"12CH","x":110,"y":100,"w":40,"h":16}]},
        {"words":[{"t":"2O-255","x":30,"y":134,"w":50,"h":16},{"t":"Off","x":110,"y":134,"w":30,"h":16}]}]})", w, h, error);
    APP_CHECK (zeros.size() == 4);
    if (zeros.size() == 4)
        APP_CHECK (zeros[0].text == "10CH" && zeros[0].box.getX() == 30.0f && zeros[1].text == "12CH" && zeros[2].text == "20-255" && zeros[3].text == "Off");

    // tesseract's tsv: words (level 5) grouped by block/paragraph/line, split at wide gaps
    const juce::String tsv = "level\tpage_num\tblock_num\tpar_num\tline_num\tword_num\tleft\ttop\twidth\theight\tconf\ttext\n"
                             "1\t1\t0\t0\t0\t0\t0\t0\t800\t600\t-1\t\n"
                             "5\t1\t1\t1\t1\t1\t30\t100\t10\t16\t91\t1\n"
                             "5\t1\t1\t1\t1\t2\t110\t100\t40\t16\t88\tRed\n"
                             "5\t1\t1\t1\t1\t3\t320\t100\t44\t16\t90\t0-255\n"
                             "5\t1\t1\t1\t2\t1\t30\t134\t10\t16\t35\t2\n"
                             "5\t1\t1\t1\t2\t2\t110\t134\t50\t16\t93\tGreen\n";
    const auto t = ocr::fromTesseractTsv (tsv);
    APP_CHECK (t.size() == 5 && t[1].text == "Red" && t[4].text == "Green" && std::abs (t[3].confidence - 0.35f) < 0.01f);
    const auto r = chart::read (t);
    APP_CHECK (r.modes.size() == 1 && kindsOf (r.modes[0]) == std::vector<K> ({ K::Red, K::Green }));
}

void fixtureTypes (int& failures)
{
    const auto r = chart::read (linesOf (spot()));
    const int m = modeWith (r, 12);
    APP_CHECK (m >= 0);
    if (m < 0) return;
    auto t = chart::toFixtureType (r, m, "My spot (12ch)", {}, FixtureShape::MovingHead);
    APP_CHECK (t.name == "My spot (12ch)" && t.channels == spot12Kinds && t.shape == FixtureShape::MovingHead);
    APP_CHECK (t.wheel.count ("red") && t.wheel.at ("red") == 14);
    // the user changed the colour wheel to Generic: no wheel then
    auto kinds = spot12Kinds;
    kinds[7] = K::Generic;
    t = chart::toFixtureType (r, m, "Spot", kinds, FixtureShape::MovingHead);
    APP_CHECK (t.channels == kinds && t.wheel.empty());
}

#if JUCE_MAC
/** The charts drawn as pictures, through Vision and the parser: straight, then turned a little and blurred. */
void endToEnd (int& failures)
{
    const auto dir = juce::File::createTempFile ("hedron-charts");
    dir.createDirectory();
    // variants: 0 straight, 1 turned 2 degrees and blurred (a photo), 2 that photo at half the size (a page from
    // afar: letters about 8 pixels high), 3 turned 5 degrees. 0 and 1 must read right; 2 and 3 are only reported.
    std::printf ("  chart reader, from pictures (channels read right / channels; not sure; time):\n");
    for (const auto& [name, spec] : allSpecs())
    {
        juce::String line = "    " + name.paddedRight (' ', 20);
        for (int variant = 0; variant < 4; ++variant)
        {
            const auto file = dir.getChildFile (name + "-" + juce::String (variant) + (variant == 0 ? ".png" : ".jpg"));
            {
                juce::FileOutputStream out (file);
                juce::JPEGImageFormat jpg;
                jpg.setQuality (0.7f);
                if (variant == 0) juce::PNGImageFormat().writeImageToStream (draw (spec), out);
                else if (variant == 1) jpg.writeImageToStream (draw (spec, -2.0f, true), out);
                else if (variant == 2) { auto img = draw (spec, -2.0f, true); jpg.writeImageToStream (img.rescaled (img.getWidth() / 2, img.getHeight() / 2), out); }
                else jpg.writeImageToStream (draw (spec, 5.0f, true), out);
            }
            juce::String error;
            const auto started = juce::Time::getMillisecondCounterHiRes();
            const auto pages = readChart (file, error);
            APP_CHECK (error.isEmpty() && pages.size() == 1);
            if (pages.empty()) continue;
            const auto r = chart::read (pages[0].lines);
            int right = 0, unsure = 0;
            if (r.bestMode >= 0)
            {
                const auto& m = r.modes[(size_t) r.bestMode];
                for (size_t i = 0; i < m.channels.size() && i < spec.expect.size(); ++i) if (m.channels[i].kind == spec.expect[i]) ++right;
                for (const auto& c : m.channels) if (! c.sure) ++unsure;
                if (m.channels.size() != spec.expect.size()) right = -right;   // (minus: the count of channels is wrong)
            }
            line << juce::String::formatted ("  %3d/%-2d %2d %.1fs", right, (int) spec.expect.size(), unsure, (juce::Time::getMillisecondCounterHiRes() - started) / 1000.0);
            if (variant < 2)
            {
                // GitHub's build machines read the drawn pictures a little differently (their text recognition runs
                // without the Mac's own models): shown there, counted only on a real computer
                int pictureFailures = 0;
                checkReading (name, r, pictureFailures, true);
                if (juce::SystemStats::getEnvironmentVariable ("GITHUB_ACTIONS", {}).isEmpty()) failures += pictureFailures;
                else if (pictureFailures > 0) std::printf ("  (%s: %d picture checks differ on the build machine, not counted)\n", file.getFileName().toRawUTF8(), pictureFailures);
            }
            else if (juce::SystemStats::getEnvironmentVariable ("HEDRON_CHART_VERBOSE", {}).isNotEmpty() && right != (int) spec.expect.size())
                std::printf ("  (%s)\n%s", file.getFileName().toRawUTF8(), describe (r).toRawUTF8());
        }
        std::printf ("%s\n", line.toRawUTF8());
    }
    // a PDF page (a chart printed to PDF) and something that isn't a picture
    {
        juce::String error;
        const auto notAPicture = dir.getChildFile ("not-a-picture.jpg");
        notAPicture.replaceWithText ("hello");
        APP_CHECK (readChart (notAPicture, error).empty() && error.isNotEmpty());
    }
    dir.deleteRecursively();
}
#endif

void writeImages (const juce::File& dir)
{
    dir.createDirectory();
    for (const auto& [name, spec] : allSpecs())
    {
        juce::FileOutputStream a (dir.getChildFile (name + ".png"));
        a.setPosition (0); a.truncate();
        juce::PNGImageFormat().writeImageToStream (draw (spec), a);
        juce::FileOutputStream b (dir.getChildFile (name + "-photo.jpg"));
        b.setPosition (0); b.truncate();
        juce::JPEGImageFormat jpg;
        jpg.setQuality (0.7f);
        jpg.writeImageToStream (draw (spec, -2.0f, true), b);
    }
}
} // namespace

int chartTool (int argc, char** argv)
{
    const juce::String verb (argv[1]);
    const auto arg = juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[2]));
    if (verb == "--chart-images") { writeImages (arg); return 0; }
    juce::String error;
    const auto pages = readChart (arg, error);
    if (error.isNotEmpty()) { std::printf ("%s\n", error.toRawUTF8()); return 1; }
    for (size_t p = 0; p < pages.size(); ++p)
    {
        std::printf ("page %d (%d x %d)\n", (int) p + 1, pages[p].width, pages[p].height);
        for (const auto& l : pages[p].lines)
            std::printf ("  %7.1f %7.1f %6.1f %5.1f  %+.3f  %.2f  %s\n", l.box.getX(), l.box.getY(), l.box.getWidth(), l.box.getHeight(),
                         l.angle, l.confidence, l.text.toRawUTF8());
        std::printf ("%s", describe (chart::read (pages[p].lines)).toRawUTF8());
    }
    juce::ignoreUnused (argc);
    return 0;
}

void runChartTests (int& failures)
{
    for (const auto& [name, spec] : allSpecs())
        checkReading (name, chart::read (linesOf (spec)), failures, false);
    noisyCharts (failures);
    words (failures);
    otherComputers (failures);
    fixtureTypes (failures);
   #if JUCE_MAC
    endToEnd (failures);
   #endif
}
