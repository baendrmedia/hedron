#pragma once

#include "Visualizer.h"

namespace sl::ui
{

/** Per-light look settings for whatever is selected in the stage view; changes show live. */
class SelectedLightPanel : public juce::Component,
                           private juce::ChangeListener
{
public:
    SelectedLightPanel (HedronProcessor&, UiState&);
    ~SelectedLightPanel() override;

    void refresh();
    void resized() override;
    void paint (juce::Graphics&) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
    template <typename Fn> void applyToSelection (Fn&&);

    HedronProcessor& processor;
    UiState& state;
    bool loading = false;

    juce::Label title, nameLabel, angleLbl, widthLbl, sizeLbl, rotLbl, hint;
    FineSlider angle, width, size, rotation;
    juce::ToggleButton mirror { "Mirror angle on the right side" }, face { "Faces the audience" }, faceBand { "Faces the band" }, stand { "On a stand" }, behind { "Behind the drum kit" };
    juce::TextButton downButton { "Down" }, upButton { "Up" };
};

/** Visualizer look and stage layout. */
class LookPage : public juce::Component
{
public:
    LookPage (HedronProcessor&, UiState&);

    /** The app theme (Terminal or Glass) was picked; the editor rebuilds itself in it. */
    std::function<void (Theme)> onThemeChanged;

    void tick (const DmxFrame&);
    void resized() override;
    void paint (juce::Graphics&) override;

private:
    void loadFromShow();
    void pickColour (juce::Colour VisualSettings::* member, juce::Component& anchor);
    void arrange (int how);

    HedronProcessor& processor;
    UiState& state;
    Visualizer visualizer;
    SelectedLightPanel lightPanel;

    juce::Label title, layoutTitle, hint;
    juce::TextButton bgButton { "Background" }, floorButton { "Floor" }, trussButton { "Truss" };
    juce::Label glowLbl, beamLenLbl, beamWidthLbl, sizeLbl, hazeLbl, drumXLbl, drumSizeLbl, bannerXLbl, bannerYLbl, bannerSizeLbl;
    FineSlider glow, beamLen, beamWidth, size, haze, drumX, drumSize, bannerX, bannerY, bannerSize;
    juce::ToggleButton labels { "Names" }, address { "DMX addresses" }, beams { "Beams" }, truss { "Truss" }, editLayout { "Edit layout (drag fixtures)" }, drums { "Drum kit" }, crt { "CRT screen effect" },
                       leftHanded { "Left-handed drummer" };
    juce::TextButton logoButton { "Kick logo..." };
    juce::ToggleButton bannerToggle { "Banner (3D)" };
    std::unique_ptr<juce::FileChooser> logoChooser;
    void chooseLogo();
    juce::TextButton terminalTheme { "Terminal" }, plainTheme { "Plain" };
    /** Right-click on Terminal: the hidden menu (the old CRT on everything). */
    struct ThemeClicks : juce::MouseListener
    {
        std::function<void()> onPopup;
        bool popup = false;
        void mouseDown (const juce::MouseEvent& e) override { popup = e.mods.isPopupMenu(); if (popup && onPopup) onPopup(); }
    } themeClicks;
    juce::TextButton lineButton { "Line up" }, arcButton { "Arc" }, twoRowsButton { "Two rows" }, floorRowButton { "Put on floor" };
    juce::Label stageTitle, stageWidthLbl;                 // the 3D stage's size
    juce::TextButton roomButton { "Small" }, clubButton { "Club" }, bigButton { "Big" };
    FineSlider stageWidth;
    juce::ToggleButton band { "The band on stage" };
    // the panel on the right, in a view that scrolls when the page is too low for it
    juce::Component sideContent;
    juce::Viewport sideView;
    int layoutSide (int width);   // lays the panel out that wide; its height
};

} // namespace sl::ui
