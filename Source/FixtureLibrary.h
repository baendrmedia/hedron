#pragma once

#include "UiCommon.h"
#include "OflImport.h"

namespace sl::ui
{

/** Search the Open Fixture Library (open-fixture-library.org, a free community database of lights), pick a fixture
    and its DMX mode, and get a fixture type to check and save. Needs internet the first time; the list and every
    fixture you open are kept, so it works offline afterwards. */
class FixtureLibrary : public juce::Component,
                       private juce::ListBoxModel
{
public:
    FixtureLibrary();
    ~FixtureLibrary() override;

    /** The chosen fixture as a type, plus notes on channels worth checking. */
    std::function<void (const FixtureType&, const juce::StringArray& notes)> onUse;

    static void open (std::function<void (const FixtureType&, const juce::StringArray&)> onUse);
    /** For the snapshot tool: search and pick the first result. */
    void setSearchForTest (const juce::String& text) { search.setText (text, true); filter(); if (! shown.empty()) list.selectRow (0); }

    void resized() override;
    void paint (juce::Graphics&) override;

    /** One light of the library: "<maker>/<file>", the maker's name, the model's. */
    struct Entry { juce::String key, manufacturer, model; };
    /** The library's lights, sorted (the built-in ones and the newer ones online, fetched at most every two weeks);
        about: "1234 lights (built in, ...)". It reads files and may go online: call it on a thread. */
    static std::vector<Entry> readIndex (juce::String& about);
    /** One light's definition (kept, built in, or fetched and kept); void when it can't be had. Call it on a thread. */
    static juce::var readFixture (const Entry&);

private:

    int getNumRows() override { return (int) shown.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
    void selectedRowsChanged (int row) override;

    void loadIndex();
    void filter();
    void loadFixture (const Entry&);
    void showMode();
    static juce::File cacheDir();

    juce::Label title, status, fixtureTitle, preview;
    juce::TextEditor search;
    juce::ListBox list { "fixtures", this };
    juce::ComboBox mode;
    juce::TextButton useButton { "Use this" }, cancelButton { "Cancel" };

    std::vector<Entry> all, shown;
    juce::var fixture;             // the selected fixture's JSON
    juce::String fixtureManufacturer;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
};

} // namespace sl::ui
