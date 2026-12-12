#pragma once

#include "Tube.h"
#include "Visualizer.h"

namespace sl::tube
{

/** The visualizer's buttons as the rest of the new interface has them: pixels in Terminal, smooth in Plain (the stage
    view on the pages and its own window). */
struct StageDress : sl::ui::LookAndFeel
{
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    /** The page's colours: true when they changed. */
    bool setPalette (const Palette&);
    Palette palette;
};

/** The stage view inside the new interface: Hedron's own (Visualizer: 2D, 3D, the lights picked, moved and aimed), as a
    real component over its place on the page, so the mouse, the keys and its buttons are its own. What it paints doesn't
    go to the window by itself: TubeView puts its picture where the page left the hole for it, so a menu or a sheet can
    lie over it. */
class LiveStage : public juce::Component
{
public:
    explicit LiveStage (HedronProcessor&);
    ~LiveStage() override;

    /** What a page wants of it in this frame (Frontend::stage). */
    struct Ask
    {
        bool on = false;
        int x = 0, y = 0, w = 0, h = 0;                     // in tube pixels
        bool picks = false;
        std::vector<int> picked;                            // the lights picked on the page
        std::function<void (const std::vector<int>&)> pick; // others were picked on the stage
    };
    /** Once a frame: where it is (in points of the parent; empty: not on this page), and whether the mouse reaches it
        (nothing lies over it). */
    void place (const Ask&, juce::Rectangle<float> box, bool reachable);

    /** Renders it when it is due, at so many screen pixels a point: true when there is a new picture. */
    bool render (float pixelsPerPoint);
    const juce::Image& picture() const { return image; }
    /** The lights are moving (the song plays, or they changed in the last half second): the view wants every frame. */
    bool lively() const;
    /** It shows the stage in 3D: in the Terminal look the picture tube goes over it too (2D keeps its colours as they are). */
    bool tube3D() const;
    /** How often the lights changed in the last second (as this view saw them). */
    int lightChangesPerSecond() const;
    /** The page's place for it, in points. */
    juce::Rectangle<float> box() const { return where; }
    /** What the mouse is over explains itself (its buttons). */
    juce::String tip() const;
    void themeChanged();
    void setColours (const Palette&);

    void resized() override;

private:
    struct Catcher;
    std::unique_ptr<struct StageDress> dress;
    HedronProcessor& processor;
    sl::ui::UiState state;
    sl::ui::Visualizer view;
    juce::Rectangle<float> where;
    juce::Image image;
    DmxFrame frame {};
    bool dirty = true;
    double framedAt = 0.0;
    double changedAt = -1.0e9;    // when the lights last changed (ms)
    std::vector<double> changes;  // when they changed, the last second (ms)
    float scale = 0.0f;
    std::vector<int> agreed;      // the picked lights, as the page and the stage both know them
};

}
