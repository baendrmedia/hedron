#pragma once

#include "AppSheets.h"

namespace sl::app
{

/** The app's Mixer tab (F5): the place's mixer (an X32 or an X18 / XR18 on the network) as a desk. A strip on top
    with the mixer (the picker, a dot and its address, Mixer settings), the mixes as buttons (MAIN, then the in-ear
    buses by the desk's names), the pages (Ch 1-16, 17-32, Aux / FX), sixteen faders and the mix's own volume on the
    right. In an in-ear mix the faders are the channels' sends to that bus, in MAIN the channels' faders. A fader is
    dragged (Shift: finer), scrolled (1 dB a notch), double-clicked (0 dB), or moved with - / + (1 dB). Every change
    goes to the desk at once, and the desk's own moves show at once. Without a mixer that answers the page says so
    and offers Find mixers and an address to type. Nothing of it is in the set. */
class MixerPage : public juce::Component,
                  private juce::ChangeListener,
                  private juce::Timer
{
public:
    explicit MixerPage (AppSession&);
    ~MixerPage() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** The mix shown: 0 MAIN, else the bus (1-based). */
    int shownMix() const { return mix; }
    void showMix (int);
    void showPage (int);
    void openSettings();

    class Fader;

private:
    class Strip;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void refresh();
    void rebuildMixes();
    void rebuildPicker();
    void rebuildFound();
    int pagesNow() const;
    int stripAt (int slot) const;
    void pick (const PlaceMixer&);

    AppSession& session;
    MixerLink& link;
    int mix = 0, page = 0;

    // the strip on top
    juce::Label caption, place, status, hint;
    juce::ComboBox picker;
    juce::TextButton settingsButton { "Mixer settings" };
    juce::Rectangle<int> topArea, dotArea, captionArea, volumeCaptionArea;
    std::vector<PlaceMixer> pickerDesks;

    // the mixes and the pages
    juce::Label mixCaption;
    juce::OwnedArray<juce::TextButton> mixButtons, pageButtons;
    std::vector<int> mixesShown;   // per mix button: 0 MAIN, else the bus
    juce::StringArray mixNamesShown;
    int pagesShown = 0;

    // the faders
    juce::OwnedArray<Strip> strips;
    std::unique_ptr<Strip> volume;

    // no mixer that answers: what to do
    juce::Label noticeTitle, noticeText, typeCaption, findState;
    juce::TextButton findButton { "Find mixers" }, connectButton { "Connect" };
    juce::TextEditor addressBox;
    juce::OwnedArray<juce::TextButton> foundButtons;
    std::vector<PlaceMixer> foundShown;
    juce::Rectangle<int> noticeArea;
    bool noticeUp = false;
    juce::String pendingAddress;   // typed and Connect pressed: the desk answering from there is picked
    juce::String pageShown;        // what the page's own painting showed last
    double badAddressAt = -1.0e9;  // when Connect was pressed with something that isn't an address

    std::unique_ptr<Sheet> settingsSheet;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixerPage)
};

/** Mixer settings for the place in use: its mixer, which buses are in-ear mixes, forget the mixer. */
std::unique_ptr<Sheet> makeMixerSettingsSheet (AppSession&);

} // namespace sl::app
