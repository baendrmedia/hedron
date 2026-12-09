#pragma once

#include "UiCommon.h"

namespace sl::ui
{

/** One flash (bump) button. Hold to flash, drop a library look on it to set it up,
    right-click for lights, latch, rename and clear. */
class FlashPad : public juce::Component,
                 public juce::DragAndDropTarget,
                 public juce::TooltipClient
{
public:
    FlashPad (HedronProcessor&, UiState&, int index);
    juce::String getTooltip() override;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override { dropHover = true; repaint(); }
    void itemDragExit (const SourceDetails&) override  { dropHover = false; repaint(); }
    void itemDropped (const SourceDetails&) override;

private:
    void showMenu();
    void rename();

    HedronProcessor& processor;
    UiState& state;
    const int index;
    bool held = false, dropHover = false;
};

/** The flash pads under the stage view, 8 at a time on pages (like the library's banks).
    A page button lights up while a pad on that page is on, so flashes from MIDI on other pages stay visible. */
class FlashBar : public juce::Component
{
public:
    FlashBar (HedronProcessor&, UiState&);

    static constexpr int kPerPage = 8;
    static constexpr int kPages = (kNumFlashes + kPerPage - 1) / kPerPage;

    void refresh();
    void resized() override;
    void paint (juce::Graphics&) override;

private:
    void showPage (int);

    HedronProcessor& processor;
    juce::Label title, hint;
    juce::OwnedArray<FlashPad> pads;
    juce::OwnedArray<juce::TextButton> pageButtons;
    int page = 0;
    std::array<bool, kPages> pageLit {};
};

} // namespace sl::ui
