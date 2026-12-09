#pragma once

#include "ChartOcr.h"
#include "Model.h"

namespace sl
{

/** Working out a light's channels from the text of its DMX chart (what ChartOcr read off a photo).
    Pure translation: no files, no network, no UI. The chart is rebuilt as rows (by height on the page, the slope of
    the photo taken out) and columns; channel numbers (1, 2, CH1, "Kanal 1"...) running down a column make a mode,
    the words beside them say what each channel does (English and German), value ranges (0-10, 11-255) are kept with
    their channel. Several modes side by side ("3CH | 4CH | 8CH") or one under the other ("7-channel mode",
    "13-channel mode") each come back as a mode. */
namespace chart
{
    /** One range of a channel's values and what the chart says it does ("11-255", "strobe slow to fast"). */
    struct Range { int from = 0, to = 255; juce::String text; };

    struct Channel
    {
        int number = 0;              // 1-based, as the chart numbers it
        juce::String words;          // what the chart says the channel is ("Pan fine", "Stroboskop")
        ChannelKind kind = ChannelKind::Generic;
        bool sure = false;           // false: Hedron guessed weakly (no known word, two meanings, a number it filled in)
        std::vector<Range> ranges;
        std::map<juce::String, int> wheel;   // colour wheel slots read from the ranges ("red" -> 14), Hedron's colour names
        juce::String note;           // worth checking ("dimmer and strobe in one", "the number wasn't read")
        juce::Rectangle<float> numberBox;    // where the channel's number is in the picture (OCR pixels)
    };

    struct Mode
    {
        juce::String label;          // as the chart heads it ("8CH", "13-channel mode"), may be empty
        std::vector<Channel> channels;
        int chartCount = 0;          // the channel count the heading says (0: none), to compare with what was found
        juce::String note;           // "The chart says 8 channels, Hedron found 7."
        juce::String title() const;  // "8 channels (8CH)"
    };

    struct Reading
    {
        juce::String name;           // the chart's heading if Hedron found one, else empty
        std::vector<Mode> modes;     // in the order they stand in the chart
        int bestMode = -1;           // the one with the most channels
        FixtureShape shape = FixtureShape::Par;
        juce::String problem;        // when no chart was found: why, in plain words
        bool numbered = true;        // false: no channel numbers; the functions were taken from top to bottom
    };

    /** The channels of the chart in these lines. */
    Reading read (const std::vector<OcrLine>& lines);

    /** Hedron's meaning for a channel's words, and whether that's a clear match ("Pan fein" -> Pan fine, sure). */
    ChannelKind kindForWords (const juce::String& words, bool& sure, juce::String* note = nullptr);
    /** The same without guessing at misread words. */
    ChannelKind kindForExactWords (const juce::String& words, bool& sure, juce::String* note = nullptr);

    /** A mode as a fixture type, with the kinds the user settled on (one per channel, else the guesses). */
    FixtureType toFixtureType (const Reading&, int modeIndex, const juce::String& name,
                               const std::vector<ChannelKind>& kinds = {}, FixtureShape shape = FixtureShape::Par);

    /** The picture's shape guess for these channels (moving head with pan/tilt, hazer, strobe...). */
    FixtureShape shapeFor (const std::vector<ChannelKind>&, const juce::String& name);
}

} // namespace sl
