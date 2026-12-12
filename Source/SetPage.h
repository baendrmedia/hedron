#pragma once

#include "AppSheets.h"
#include "KeyText.h"

namespace sl::app
{

/** The app's first tab: the set. The songs in order with a play button each, the selected song's tracks (what each
    is, where it goes, volume, mute), the sample pads, the metronome, the spoken cues and a level meter per output.
    Setup, the gig check and the small editors open as sheets over it. */
class SetPage : public juce::Component,
                public juce::FileDragAndDropTarget,
                private juce::ChangeListener,
                private juce::Timer
{
public:
    explicit SetPage (AppSession&);
    ~SetPage() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override;

    /** For the app's own pictures of itself (developer aid). */
    void openSheet (const juce::String& which, int step = 0);
    void closeSheet();
    /** The open sheet's title ("" when none is open). */
    juce::String sheetTitle() const { return sheet != nullptr ? sheet->titleText() : juce::String(); }
    /** A key for the open sheet, when the keyboard focus is somewhere else in the window. */
    bool keyToSheet (const juce::KeyPress& k) { return sheet != nullptr && sheet->keyPressed (k); }
    /** A sheet over the tab (also the tube's way to the sheets it doesn't have itself). */
    void open (std::unique_ptr<Sheet>);

private:
    class SongList;
    class TrackRow;
    class PadButton;
    class Meters;
    class DrumLine;
    class StartPanel;
    class OfferBar;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void refresh();
    void rebuildTracks();
    void showFileMenu();
    void showVoiceMenu();
    void songMenu (int song);
    void addShelfItems (juce::PopupMenu&);           // the shelf's songs and the song file items (ids 2000 and up)
    bool shelfPicked (int id);                       // true when the id was one of those
    void trackMenu (int track);
    void showEmpty (bool empty);
    int songUnder (int x, int y) const;    // the song row at a point of the page, -1: none
    int trackUnder (int x, int y) const;   // the track (its index in the set) whose row is there, -1: none
    void selectSong (int song);
    void moveSong (int from, int to);

    AppSession& session;
    int selectedSong = 0;
    bool showAll = false;
    juce::String tracksSeen, gigSeen;
    int followedSong = -1;
    double checkedAt = 0.0;

    // the top row
    juce::TextButton fileButton { "Set" }, saveButton { "Save set" }, addSongButton { "+ Song" }, undoButton { "Undo" };
    juce::TextButton shelfButton { "Shelf" };       // the songs on the shelf, song files, songs from another set
    juce::Label whereLabel, whereLine;
    std::unique_ptr<OfferBar> offerBar;
    std::unique_ptr<StartPanel> startPanel;
    std::vector<juce::Component*> setParts;          // everything under the top row: hidden while the set has no songs
    bool emptyShown = false;
    int setupToResume = -1;                          // Setup was open when another sheet came up over it: back to this step
    juce::ComboBox where;
    juce::TextButton setupButton { "Setup" }, gigButton { "GIG CHECK" };
    bool placeNote = false;                          // a note about the place shows under the top row (its interface is away, another place waits)

    // songs
    juce::Label songsHeading, songsHint;
    juce::Viewport songView;
    std::unique_ptr<SongList> songList;

    // tracks
    juce::Label tracksHeading, colName, colKind, colGoes, colVolume, missingLabel, tracksHint;
    juce::Label routeNote;                         // one line over the table while no place is picked (the cells say just "-> 1/2")
    juce::ToggleButton allTracks { "All tracks" };
    juce::TextButton tracksEdit;                   // Edit tracks / Done: the rows' boxes, All tracks and + Track only while editing (remembered)
    bool editingTracks() const;
    juce::TextButton findButton { "Find missing files..." }, addTrackButton { "+ Track" };
    std::function<void()> addDeviceTrack;          // asks for its name, then adds a track for a device (Helix, amp...)
    juce::Viewport trackView;
    juce::Component trackHolder;
    std::vector<std::unique_ptr<TrackRow>> rows;

    // sample pads
    juce::Label padsHeading, padsSummary;
    juce::TextButton padsToggle;                   // Show / Hide: the pads are folded away until wanted (remembered)
    juce::TextButton padsAdd { "+ Sample pads" };  // no pads yet: their panel is away, this (by the tracks) brings it
    bool padsShown() const;
    bool anyPads() const;
    bool padsThere = false, routeNoteShown = false;   // what the layout was made for (refresh lays out again when they change)
    void updatePadsSummary();
    void setPadsShown (bool);
    std::vector<std::unique_ptr<PadButton>> pads;

    // metronome
    juce::Label metroHeading, metroVolumeLabel, metroStatus;
    juce::ToggleButton metroOn { "On" }, metroCountIn { "Only to count the song in" }, metroAccent { "Accent on the one" };
    juce::ComboBox metroSound, metroSub;
    juce::Slider metroVolume;
    juce::Label metroSummary;                      // folded: what's set, in one line
    juce::TextButton metroEdit;                    // Edit / Done: the rest of the panel, in place (remembered)
    bool metroNote = false;                        // a warning to show while folded
    bool metroShown() const;

    // spoken cues
    juce::Label cuesHeading, cuesVolumeLabel, cuesStatus;
    juce::ToggleButton cuesOn { "On" }, cuesNames { "Song names" }, cuesCount { "Count-in" }, cuesParts { "Part names" };
    juce::Slider cuesVolume;
    juce::TextButton cuesVoice { "Voice..." }, cuesFolder { "Folder..." }, cuesListen { "Listen" };
    juce::Label cuesSummary;
    juce::TextButton cuesEdit;
    bool cuesNote = false;
    bool cuesShown() const;
    void setFold (const juce::String& key, bool open);   // "tracksEdit", "metroShown", "cuesShown"

    // outputs
    juce::Label metersHeading;
    juce::ToggleButton limiterOn { "Limiter" };
    juce::Label volumeLabel, volumeText;             // Volume (all outputs): the set's whole sound
    juce::Slider volume;
    juce::Label lightsLabel, lightsText;             // Lights brightness: the lights' master, next to the sound's
    juce::Slider lights;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> lightsAttachment;
    std::unique_ptr<Meters> meters;
    std::unique_ptr<DrumLine> drumLine;              // the drums played live: their dots, Mute, Edit
    juce::TextButton metersSetup { "Open Setup" };   // there while no audio interface is open

    juce::Rectangle<int> songsPanel, tracksPanel, padsPanel, metroPanel, cuesPanel, metersPanel;
    std::unique_ptr<Sheet> sheet;
    std::unique_ptr<juce::FileChooser> chooser;
    bool firstDrag = true, voiceMenuWanted = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SetPage)
};

/** Along the bottom of the app's window, on every tab: play and stop, the song jumps, where the set is. */
class TransportBar : public juce::Component, private juce::Timer
{
public:
    explicit TransportBar (AppSession&);
    void paint (juce::Graphics&) override;
    void resized() override;
    static constexpr int height = 52;

private:
    void timerCallback() override;
    /** Colours and fonts from the theme in use: again whenever the theme changes (the bar isn't rebuilt with the
        tabs, it lives under them). */
    void restyle();
    int themeShown = -1;
    AppSession& session;
    juce::TextButton playButton { "PLAY" }, prevButton { "<< Song" }, nextButton { "Song >>" };
    /** While a take is recording (or REC is ready), outside Stage mode too: a red lamp in the status area, so nobody
        forgets it's running. Only a lamp: REC is switched in Stage mode (REC, R) or with the foot switch's Record. */
    struct RecLamp : juce::Label
    {
        void paint (juce::Graphics& g) override
        {
            juce::Label::paint (g);
            const float d = 12.0f, y = ((float) getHeight() - d) * 0.5f;
            g.setColour (lit ? ui::colours::bad : ui::colours::bad.withAlpha (0.45f));
            g.fillEllipse (6.0f, y, d, d);
        }
        bool lit = false;
    };
    RecLamp recLamp;
    juce::TextButton stopSaving { "Stop saving" };   // while Save as copies the set's files
    juce::Label time, song, bar, hint;
    juce::String shown, troubleShown, recShown;
    const juce::String idleHint { "Space: play / stop   Page Up / Down: song   F12 or " + sl::keys::stage() + ": stage mode" };
};

} // namespace sl::app
