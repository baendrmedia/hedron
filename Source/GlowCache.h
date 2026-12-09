#pragma once

#include <juce_graphics/juce_graphics.h>
#include <algorithm>
#include <map>
#include <vector>

namespace sl::ui
{

/** Soft halos for glowing text: the text rendered once, Gaussian-blurred, and kept for reuse.

    Texts that keep changing (the transport's clock, the bar and beat) add a halo each time. When there are too many
    the ones not drawn for the longest go, so the labels on screen keep theirs. (Throwing all of them away at once,
    as this did, made the next picture blur every label on the tab again: 50 ms about every two minutes while a set
    played, and 30 to 45 MB of pictures building up in between.) */
class GlowCache
{
public:
    static GlowCache& get() { static GlowCache c; return c; }

    static constexpr int kMost = 600, kDropped = 150;   // plenty for every label on every tab; how many go when it's full

    /** Returns a blurred image of the text (already in its colour), padded by pad() on every side. */
    juce::Image halo (const juce::String& text, const juce::Font& font, juce::Rectangle<int> size,
                      juce::Justification just, juce::Colour c, int maxLines, int radius)
    {
        const auto key = text + "|" + font.toString() + "|" + juce::String (font.getHeight()) + "|" + c.toString()
                       + "|" + juce::String (size.getWidth()) + "x" + juce::String (size.getHeight())
                       + "|" + juce::String (just.getFlags()) + "|" + juce::String (maxLines) + "|" + juce::String (radius);
        ++now;
        if (auto it = images.find (key); it != images.end())
        {
            it->second.used = now;
            return it->second.image;
        }

        const int pad = radius * 2;
        juce::Image src (juce::Image::ARGB, size.getWidth() + pad * 2, size.getHeight() + pad * 2, true);
        {
            juce::Graphics g (src);
            g.setFont (font);
            g.setColour (c);
            g.drawFittedText (text, size.withPosition (pad, pad), just, maxLines, 0.85f);
        }
        juce::Image blurred (juce::Image::ARGB, src.getWidth(), src.getHeight(), true);
        juce::ImageConvolutionKernel k (radius * 2 + 1);
        k.createGaussianBlur ((float) radius);
        k.applyToImage (blurred, src, src.getBounds());

        if ((int) images.size() >= kMost) dropOldest();
        images[key] = { blurred, now };
        return blurred;
    }

    int size() const { return (int) images.size(); }

private:
    struct Entry { juce::Image image; juce::uint64 used = 0; };

    void dropOldest()
    {
        std::vector<juce::uint64> used;
        used.reserve (images.size());
        for (const auto& e : images) used.push_back (e.second.used);
        std::nth_element (used.begin(), used.begin() + (kDropped - 1), used.end());
        const auto limit = used[(size_t) kDropped - 1];
        for (auto it = images.begin(); it != images.end();) it = it->second.used <= limit ? images.erase (it) : std::next (it);
    }

    std::map<juce::String, Entry> images;
    juce::uint64 now = 0;
};

} // namespace sl::ui
