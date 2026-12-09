#pragma once

#include "UiCommon.h"
#include "ChartParse.h"

namespace sl::ui
{

/** A fixture type from a photo of the light's DMX chart: the computer's own text recognition reads the photo
    (offline, ChartOcr.h), Hedron works out the channels (ChartParse.h), and this sheet shows the photo beside what
    Hedron made of it, one row per channel, to check and correct before the type is added. Rows Hedron guessed
    weakly say so in orange. */
class ChartReader : public juce::Component
{
public:
    explicit ChartReader (const juce::File& picture);
    ~ChartReader() override;

    /** The type to add (the user pressed "Add the type"). */
    std::function<void (const FixtureType&)> onAdd;
    /** Cancel, Escape, or after Add: whoever shows the sheet takes it away. */
    std::function<void()> onClose;

    /** The sheet over Hedron's own window (not a window of its own: that could open behind the main window or on
        another desktop while the main window waited for it, and Hedron would look frozen). */
    class Overlay;
    /** The files the sheet takes (pictures; PDFs on the Mac). */
    static bool takes (const juce::File&);

    bool isReading() const { return reading; }

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    class PictureView;
    class ChannelRow;

    void read (const juce::File&);
    void showPage (int page);
    void showMode (int mode);
    void setStatus (const juce::String&, juce::Colour);
    void anotherPhoto();
    void addType();
    void close();
    juce::String defaultName() const;
    FixtureType currentType() const;

    juce::File file;
    bool reading = false;
    std::vector<OcrPage> pages;
    std::vector<chart::Reading> readings;     // one per page
    int page = 0, mode = -1;
    std::map<std::pair<int, int>, std::vector<ChannelKind>> chosen;   // (page, mode) -> the kinds as the user set them
    bool nameEdited = false, shapeEdited = false;

    juce::Label pictureTitle, fileLabel, title, status, nameLbl, modeLbl, shapeLbl, pageLbl, columnsLbl;
    std::unique_ptr<PictureView> picture;
    juce::TextEditor name;
    juce::ComboBox modeBox, shapeBox, pageBox;
    juce::Viewport rowsView;
    juce::Component rowsHolder;
    juce::OwnedArray<ChannelRow> rows;
    juce::TextButton addButton { "Add the type" }, cancelButton { "Cancel" }, anotherButton { "Another photo..." };
    std::unique_ptr<juce::FileChooser> chooser;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
};

/** The chart reader in the middle of a dimmed cover over the whole window: clicks beside it do nothing. */
class ChartReader::Overlay : public juce::Component
{
public:
    explicit Overlay (const juce::File& photo) : reader (photo) { addAndMakeVisible (reader); setWantsKeyboardFocus (false); }
    ChartReader reader;

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::black.withAlpha (0.55f)); }
    void resized() override
    {
        const auto area = getLocalBounds().reduced (16);
        reader.setBounds (area.withSizeKeepingCentre (juce::jmin (1080, area.getWidth()), juce::jmin (720, area.getHeight())));
    }
    void mouseDown (const juce::MouseEvent&) override {}   // (the cover takes the clicks meant for what's under it)
    void parentSizeChanged() override { if (auto* p = getParentComponent()) setBounds (p->getLocalBounds()); }
};

} // namespace sl::ui
