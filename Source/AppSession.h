#pragma once

#include "LiveDrums.h"
#include "AppAudio.h"
#include "AppSet.h"
#include "Mixer.h"
#include "VoiceTake.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace sl::app
{

/** Everything the app is besides its window: the set being played (with its file, autosave and recent list), the
    player, the audio engine, the venue layout, the transport, the gig check and the spoken cues' voice files.
    Message thread. Tells its listeners when anything they show may have changed. */
class AppSession : public juce::ChangeBroadcaster,
                   private juce::ChangeListener,
                   private juce::Timer
{
public:
    explicit AppSession (HedronProcessor&);
    ~AppSession() override;

    /** Opens the interface and the last set (or an empty one). */
    void start();

    HedronProcessor& processor;
    AppSettings settings;
    SetDocument doc;
    AppPlayer player;
    AppHost host { doc, player };
    AppEngine engine { player, processor, host, settings };
    /** The place's mixer (an X32 or XR18 on the network: the Mixer tab, Stage mode's MIXES). Hedron talks to the
        mixer the place in use remembers; nothing of it is in the set. */
    MixerLink mixer;
    /** The drums played live (a trigger module), for whatever screen shows them. */
    LiveDrums drums { *this };

    const ShowSet& set() const { return doc.get(); }
    void edit (const juce::String& what, const std::function<void (ShowSet&)>& fn) { doc.edit (what, fn); }
    /** A change made while dragging (a volume slider): the whole drag is one undo step. */
    void dragEdit (bool first, const juce::String& what, const std::function<void (ShowSet&)>& fn);

    //==============================================================================
    // the venue: where each role goes, and what the outputs are called
    std::vector<OutputLayout> layouts() { return settings.layouts(); }
    OutputLayout layout();
    int layoutIndex();
    /** The user says where they are (app::placeSwitch). The place's interface is opened if it's connected; while the
        set plays that is asked first (Switch now / After this song / Cancel). An interface that isn't connected:
        the open one keeps playing with the place's routing, and Hedron switches when it's plugged in (while the
        set stands still). A place that has no interface yet remembers the one that's open. */
    void chooseLayout (const juce::String& name);
    /** The place the user picked while playing with "After this song": it is switched to when the set next stands
        still (a song that waits for PLAY, or STOP). Empty: none. */
    juce::String pendingPlace;
    /** "<its interface> isn't connected: playing on <the open one> for now; Hedron switches when it's plugged in"
        for the place in use, "" when its interface is the open one (or it has none). */
    juce::String placeAway() const { return awayNow; }
    /** Another interface (Setup's first step): the place in use remembers it. */
    juce::String useInterface (const juce::String& type, const juce::String& name);
    /** The place in use remembers the interface that's open now (or forgets its interface). */
    void rememberInterfaceHere (bool remember);
    /** An interface that was just plugged in, with the place that knows it: the Set tab offers to play there.
        name empty: nothing to offer. */
    InterfaceOffer offer;
    void dismissOffer();
    /** Plays at `place` with the offered interface: the place remembers it from now on. */
    void acceptOffer (const juce::String& place);
    /** A new place (a copy of the one in use) with a name that isn't taken; returns the name. */
    juce::String newPlace();
    /** Has the user said where they are? (With one place only, that's it.) Until then everything plays on 1/2. */
    bool placeChosen();
    void saveLayouts (const std::vector<OutputLayout>&, const juce::String& current);
    OutputNames outputNames() { return settings.outputNames (engine.deviceName()); }
    /** The mixer the place in use remembers (!isSet(): none). */
    PlaceMixer placeMixer() { return layout().mixer; }
    /** The live drums at the place in use: the trigger module's MIDI input (empty: any), and where a drum goes. */
    void setPlaceDrumInput (const juce::String&);
    void setPlaceDrumOutputs (const juce::String& drum, const std::vector<TrackOutput>&);
    /** The place in use remembers this mixer from now on (a place that wasn't picked yet is picked), and Hedron talks
        to it. An empty one: the place forgets its mixer. */
    void setPlaceMixer (const PlaceMixer&);
    /** The place's in-ear mixes: its mixer's buses (1-based), but the ones unticked in Mixer settings. */
    std::vector<int> inEarMixes();
    /** The light rig the place in use plays with, by name, as the place remembers it ("": the set's first). */
    juce::String placeRig() { return layout().rig; }
    /** The place in use plays with this rig of the set from now on (a place that wasn't picked yet is picked), and
        the lights switch to it. */
    void setPlaceRig (const juce::String& rig);
    /** A rig of the set was renamed (to: the new name) or deleted (to empty): the places that named it follow. */
    void placesRigRenamed (const juce::String& from, const juce::String& to);
    /** The rig the place names that this set doesn't have ("" when there's nothing to say). */
    juce::String placeRigMissing();
    /** The place in use keeps these brightness trims (Calibrate changed them; the show has them already). */
    void setPlaceTrims (const Trims&);
    void setOutputNames (const OutputNames&);

    //==============================================================================
    // files
    juce::String setName() const;                  // "Post Void" or "New set"
    /** Whether the set has changes that aren't saved, worked out exactly now (the light show is compared as text:
        tens of ms with a big light show). For the questions on save, close and open. */
    bool isDirty();
    /** The same for what's on screen (the title's star, Save set): the light show part as the last check on its own
        thread found it, at most a moment old. Never stalls the window. */
    bool looksDirty() const;
    /** The set as it would be saved now (unsaved changes and the light show too), as text: for Save a report. */
    juce::String setTextNow() const { return setToText (withShow()); }
    /** Starts that check on its own thread (one at a time); looksDirty follows when it is done. */
    void checkShowLater();
    /** For the scripted click-through: the first place where the light show isn't as it was saved ("" when all is). */
    juce::String showChange() const;
    void newSet();
    void openSet();                                // asks for the file (or a set folder)
    /** A .hedronset, or a set folder (Save as makes one): the set in it (setInFolder). */
    void openSetFile (const juce::File&);
    void openReaperProject();                      // asks for the .RPP
    void importReaperFile (const juce::File&);
    void save (std::function<void (bool)> done = {});
    /** Save as: asks for the set's name and where, then makes the set folder (SetCollect.h): "<name>/<name>.hedronset"
        and "<name>/Media" with a copy of every file the set plays, to take it to another computer. The copying runs
        away from the window (collecting(), collectLine(), stopCollect()); the set plays on meanwhile. Only once
        everything is copied is the set saved there and the open set becomes that one. A set of that name in the
        folder: asked first. done: saved (true), or not (cancelled, stopped, failed: the open set is as it was). */
    void saveAs (std::function<void (bool)> done = {});
    /** Save the set file only...: the .hedronset alone, wherever the user says; it points at the audio files where
        they are (nothing is copied). What Save as did before set folders. */
    void saveSetFileOnly (std::function<void (bool)> done = {});
    /** Save as a zip to share...: the set folder as one .zip (the files stored as they are). The open set stays as
        it is, where it is. */
    void saveAsZip();
    /** Save as into this set file (<folder>/<name>.hedronset) without asking where: what saveAs does after the
        dialog (a set there already: asked first). zip: the folder as this .zip instead. */
    void collectTo (const juce::File& setFile, const juce::File& zip, std::function<void (bool)> done = {});
    bool collecting() const { return collector != nullptr; }
    /** "Copying 12 of 24 files, 310 of 597 MB..." while it copies; for a few seconds after, what came of it. */
    juce::String collectLine() const;
    /** Stops the copying: what was copied is removed again, the open set is as it was. */
    void stopCollect();
    /** What the last Save as (as a folder or a zip) came to, in a line ("" before the first). */
    juce::String lastCollect;
    /** Unsaved changes: asks Save / Don't save / Cancel, then runs fn unless cancelled. */
    void askToSave (std::function<void()> then);
    void addSongFromFiles();                       // asks for the audio files, then shows the new song's sheet
    void addFilesToSong (int song);                // asks for audio files, then "What is it?" and Add to the song
    /** Audio files for a new song (toSong < 0), or more files for a song that's there: read, their roles guessed,
        then onShowSong asks the user what each is (and a new song's name, tempo and count-in). */
    struct SongRequest
    {
        std::vector<NewFile> files;
        std::vector<bool> unsure;                  // per file: Hedron had nothing to go by for its role
        juce::String name;
        int toSong = -1;                           // more files for this song
    };
    void offerFiles (const juce::Array<juce::File>&, int toSong = -1);
    std::function<void (const SongRequest&)> onShowSong;
    /** Adds the song (one undo step) and goes to it. starterShow: then the Timeline tab makes its first light show from
        its audio (Song > Make a starter light show; its own undo step). */
    void addNewSong (const juce::String& name, const std::vector<NewFile>&, const NewSong&, bool starterShow = false);
    /** Adds the files to the song (index into songsOf), copied into the set's Media folder first. */
    void addFilesToSongCopied (int song, const std::vector<NewFile>&);
    /** A song's settings from its sheet: name, how it starts, its tempo changes, the count-in (< 0: as it is). The
        light show's parts move along with the song's sound. One undo step. Not while the set plays (the songs'
        sounds would move under the play head): false then, and nothing is changed. */
    bool applySongSettings (int song, const juce::String& name, const SongTempo&, int countInBars);
    /** A new MIDI track for a device, shown at once. Returns its index. */
    int addDeviceTrack (const juce::String& name);
    /** One audio file straight onto a track, in a song. */
    void addFileToTrack (const juce::File&, int track, int song);
    /** The tempo of a click track file (0: no steady click found). Reads up to two minutes of it. */
    double clickTempo (const juce::File&);
    /** The audio files among these (by their endings). */
    static juce::Array<juce::File> audioFilesIn (const juce::StringArray& paths);
    /** Moves a song to another place in the set (app::moveSong): everything in it goes along, every song keeps its
        tempo, the setlist and the Hedron track's song numbers follow. One undo step. Not while the set plays.
        False when it couldn't (playing, or nothing to move). */
    bool moveSong (int from, int to);
    /** Opens the demo set (DemoSet.h): two short songs with their light show, in ~/Documents/Hedron demo (a test run:
        in its own folder). Asks to save the open set first. */
    void openDemo();
    juce::File demoFolder() const;

    // A song on its own (app::songAlone): the shelf, song files, songs from another set. Each change is one undo
    // step (the set and the light show together); none while the set plays.
    /** Takes a song out of the set for good: everything that's its (app::takeOutSong), its song in the light show
        too; the songs after it close up. One undo step. */
    bool takeSongOut (int song);
    /** Puts a song on the set's shelf: out of the set with everything that is its, kept in the set file. */
    bool shelveSong (int song);
    /** Puts a song from the shelf back into the set at `place` (0 .. the number of songs; past that: the end). */
    bool putBackFromShelf (int shelfIndex, int place);
    /** Takes a song off the shelf for good (asks first). */
    void dropFromShelf (int shelfIndex);
    /** Writes a song of the set (or of the shelf: shelfIndex >= 0, song ignored) as a .hedronsong: a zip with the
        song, its light show and its audio files. Asks where. */
    void exportSong (int song, int shelfIndex = -1);
    /** Adds the song of a .hedronsong at the end of the set (asks which file). Its audio files are unpacked next to
        the set (<set folder>/Songs/<name>/), or into ~/Music/Hedron songs/<name>/ for a set not saved yet. */
    void importSongFile();
    bool importSongFile (const juce::File&);
    /** Opens another set and offers its songs (and its shelf's) to copy into this one, at the end. */
    void songsFromAnotherSet();
    void songsFromSet (const juce::File&);
    /** The window's way to offer that set's songs (the tube's sheet): its set and its name. Without one, all its
        songs come over. */
    std::function<void (const ShowSet& other, const juce::String& name)> pickSongsOf;
    /** Copies songs of another set (`songs`: places in it; `shelved`: places on its shelf) to the end of this one. */
    bool addSongsFrom (const ShowSet& other, const std::vector<int>& songs, const std::vector<int>& shelved);
    /** Is a song of the show's setlist one of the set's songs? (No: left over from another set, a light show
        imported on its own.) */
    bool isLeftoverSong (int showSong) const;
    /** Takes such a song out of the show's setlist; the set's part changes of the songs after it follow. */
    bool removeLeftoverSong (int showSong);
    /** A song's level on one of its tracks (SongLevels.h). first: a new step for Undo (a fader's drag is one step). */
    void setSongLevel (int song, int track, float gain, bool first);
    /** Measures how loud the song is and the set's other songs are (LUFS), away from the window; done(song, target)
        comes on the message thread. */
    void measureLoudness (int song, std::function<void (double song, double target)> done);
    /** Match loudness: the song's level change to the set's (one step for Undo). Returns the change made in dB. */
    double matchLoudness (int song, double songLufs, double target);
    /** What the last put-back or import should tell the user (looks that found no free slot). */
    juce::StringArray songNotes;

    /** After moveSong: sounds that run from one song well into the next, whose two songs are apart now (see
        soundsLeftBehind). Empty when there is nothing to look at. */
    juce::StringArray moveCheck;
    void findMissingFiles();                       // asks for a folder
    /** Lines the original songs up with the click (LineUp.h): listens to them away from the window, then moves
        them in one undoable step and says by how much. songs: indices into songsOf, empty = all. */
    void lineUpWithClick (const std::vector<int>& songs = {});
    bool lineUpRunning() const;
    bool hasOriginalSongs (const std::vector<int>& songs = {}) const;
    /** Files added to a saved set are copied into its Media folder first (away from the window: songs are big), so the
        set's folder has everything it plays (SetCollect.h, mediaPlaceFor). then, on the message thread: each file's
        place to link to (its copy; the file itself when the set isn't saved yet, it's in the folder already, or the
        copy failed: said). */
    void copyIntoSet (const juce::Array<juce::File>&, std::function<void (const juce::Array<juce::File>&)> then);
    /** A new recording in place of a clip's (the mix for the demo): asks for the file, finds where it matches the old
        one (in the background), and puts it there, with Undo. done (what to tell) when it's over. */
    void replaceClipAudio (int track, double position, const juce::String& file, std::function<void (juce::String)> done);
    bool replaceRunning() const { return replacer != nullptr; }
    juce::String lastReport;                       // what the last REAPER import brought over, in plain words
    /** The REAPER project the open set came from, until the set is saved for the first time (or another set is
        opened): the report offers to save it next to the project. */
    juce::File importedFrom;
    /** Set menu > Save as a REAPER project...: the Set tab shows its sheet. */
    std::function<void()> onShowRppExport;
    /** Writes the set as a REAPER project (RppExport.h) with the outputs of the place named `place` (the one in use
        if there's none of that name). `report`: what came over to REAPER and what didn't, in plain words (or why it
        couldn't be written). The set isn't changed. */
    bool exportReaperProject (const juce::File& project, const juce::String& place, juce::String& report);
    /** Where "Save as a REAPER project" suggests to write: next to the set, "<set> (from Hedron).RPP" (never over the
        REAPER project the set came from). */
    juce::File reaperExportTarget();
    juce::File lastExport;                         // the REAPER project written last
    /** Saves the set that came from REAPER as "<project>.hedronset" next to the project (a set file that's there
        already: asks first). */
    void saveNextToProject (std::function<void (bool)> done = {});
    /** Sample pads and clips take their files from here. */
    static juce::String audioWildcard() { return "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg"; }

    //==============================================================================
    // transport
    bool isPlaying() const { return player.isPlaying(); }
    double position() const { return player.position(); }
    /** Plays from where the set is. Something wrong: the gig check first (not while Stage mode is up: there it plays
        and Stage mode says what's wrong). While it plays in the pause after a song's sound: on to the next song now. */
    void play();
    void playAnyway();
    /** Is this song left out tonight ("Not tonight" in its menu)? PLAY from it starts the next song that is played,
        the song jumps and Home / End pass over it; its own play button (goToSong with andPlay) still plays it. */
    bool leftOutTonight (int song);
    /** Stops, and the set goes to the start of the song it is in (in the pause after a song's sound: to the next
        song's start), so PLAY starts that song. While editing on the Timeline tab: back to where PLAY started. */
    /** Stop, and back to the start of the song it is in (where it's announced): Stage mode, the foot switch, a
        controller. PLAY then plays that song from the top, the gig's restart. */
    void stop();
    /** Stop where it is: PLAY goes on from there. Space and PLAY / STOP in the window (not Stage mode). */
    void pause();
    void togglePlay() { if (isPlaying()) stop(); else play(); }   // Stage mode, the foot switch: stop goes to the song's start
    void togglePause() { if (isPlaying()) pause(); else play(); } // the window: stop stays where it is
    void seek (double seconds);
    /** One rule for every song jump (Stage mode, the transport bar, the keys, the foot switch, the menu): while it
        plays it keeps playing, from the new song's start; standing still it moves there and waits for PLAY. */
    void goToSong (int song, bool andPlay = false);
    /** +1: the next song's start. -1: the start of this song first, again (within its first second) the one before. */
    void stepSong (int delta);
    int currentSong();
    /** The lights go to the next (+1) or previous (-1) part of the song the set is in, and the set goes to where
        that part starts (the Hedron track's part note in the song). */
    void stepPart (int delta);
    /** HELIX AGAIN: every MIDI track's device gets what it would have at this place once more. The set doesn't move. */
    void helixAgain();
    /** Stops and blacks the lights out. */
    void panic();
    bool blackout() const;
    void setBlackout (bool);
    /** The rehearsal lights (Stage mode): while the set doesn't play, a warm white on every light and a pure white on
        the Ignition, so the band sees between songs; PLAY brings the show back. Kept per computer. */
    bool rehearsalLights() const { return processor.rehearsalLights.load(); }
    void setRehearsalLights (bool);
    /** The Work light (Stage mode): a clean white over everything (80 %), playing or not, for a broken string or a
        tuning break, until it's switched off again; then the lights are what they'd be without it. Blackout wins. */
    bool workLight() const { return processor.workLight.load(); }
    void setWorkLight (bool on) { processor.workLight.store (on); sendChangeMessage(); }
    /** The place's brightness limit (Stage mode): 1 full, 0.7 a club, 0.35 a rehearsal room. Every light's brightness
        is scaled by it, so the show keeps its contrast. Kept in the place (the app's settings). */
    float brightnessLimit();
    void setBrightnessLimit (float);
    /** What the lights do after a song (Song settings), and before the first song (a set option). */
    SongEnd songEnd (int song);
    void setSongEnd (int song, SongEnd);
    bool darkBeforeFirstSong() const { return set().darkBeforeFirstSong; }
    void setDarkBeforeFirstSong (bool);
    /** A command from the foot switch (AppEngine::onControl), or from anything else that wants the same. */
    void control (Control);
    /** Where the set is, for Stage mode. */
    StageView stageView();
    /** The setlist's song (Show::songs) for a song of the set, -1 if it has none. */
    int showSong (int setSong);
    /** The light show's colour palette for a song of the set (Song settings): one step for Undo. False when the song
        isn't there. */
    bool setSongColours (int setSong, const SongPalette&);
    /** The same for a song of the light show (Show::songs). */
    bool setShowSongColours (int showSong, const SongPalette&);
    /** Its palette now (none set: an empty one). */
    SongPalette songColours (int setSong);
    /** Stage mode is up (set by the window): PLAY never opens a sheet behind it. */
    bool stageUp = false;
    /** Is the Timeline tab in front (set by the window)? Stopping there is editing: back to where PLAY started. */
    std::function<bool()> editingTimeline;
    /** Something Stage mode should say for a few seconds ("Playing with 2 problems: ..."); empty when there's nothing. */
    juce::String stageNotice() const;
    /** What Stage mode's screen says right now (written by it, for the scripted click-through). */
    struct StageSays { juce::String banner, then, dots, rec, mixes, mixRow; bool locked = false, lockOffered = false; };
    StageSays stageSays;
    void notice (const juce::String&);
    bool keyPressed (const juce::KeyPress&);
    /** A sample pad's key (the rest of keyPressed is Space, the song jumps and the file keys). */
    bool padKeyPressed (const juce::KeyPress&);
    /** The system repeats a key that is held (after a quarter of a second, on some computers): true when this is
        such a repeat and not a new press. Space held a moment too long mustn't start the set and stop it again,
        Page Down mustn't run through the songs. */
    bool keyRepeated (int keyCode);
    /** A key went up (or may have): a hold pad fired by its key stops. Also called a few times a second, in case
        the release went to another window. */
    void keysChanged();
    /** Is this key held right now? The keyboard's own state; the scripted click-through holds keys of its own. */
    std::function<bool (int keyCode)> keyIsDown = [] (int code) { return juce::KeyPress::isKeyCurrentlyDown (code); };

    //==============================================================================
    // Recording (REC): the inputs of the place's interface, a folder per take (TakeRecorder)
    enum class Rec { Off, Ready, Recording };
    Rec recState() const;
    /** REC (the transport bar, Stage mode, R, the foot switch): switched on while stopped it is ready ("REC ready"),
        PLAY then records; switched on while the set plays it records at once; switched off it ends the take (the
        set plays on). It stays on after a take: the next PLAY is the next take. Nothing ticked to record here yet:
        the record setup comes up instead (in Stage mode a notice). */
    void toggleRecord();
    /** "REC", "REC ready", "REC 12:34". */
    juce::String recText() const;
    /** "2 h 10 min left on the disk", with dropped blocks and problems: under REC. */
    juce::String recDetail() const;
    /** How long the disk holds the inputs ticked here (seconds; < 0 when nothing is ticked). */
    double recSecondsLeft() const { return secondsLeft; }
    /** The place's inputs, as many as the interface has (named "Input 1".. where the place has no name yet). */
    std::vector<RecordInput> recordInputs();
    void setRecordInputs (const std::vector<RecordInput>&);
    /** The record setup is open (its meters want the inputs open). */
    void setRecordSetupOpen (bool);
    /** The take written last (its folder), and what came of it. */
    juce::File lastTake;
    juce::String lastTakeSaid;
    /** The Set tab shows the record setup (step: "record" the inputs, "takes" the recordings). */
    std::function<void (const juce::String&)> onShowRecord;
    /** "Use these as drum tracks for the light show": the take's files of each kind on a muted track per kind, where
        they were recorded (TakeRecorder::addDrumStems). One undo step. Returns how many clips went in. */
    int useAsDrumStems (const TakeRecorder::TakeFolder&, const std::vector<int>& kinds);

    //==============================================================================
    std::vector<GigItem> gigCheck();
    /** Asked for by the session when PLAY finds problems; the Set tab shows the check. */
    std::function<void (bool beforePlay)> onShowGigCheck;
    std::function<void()> onShowSetup;
    std::function<void()> onShowReport;

    //==============================================================================
    // spoken cues: the computer's voice
    /** Where the cues' voice files are: the set's own folder (cues.folder), else Media/Voice next to the saved set
        (setVoiceFolder: the files go along with the set), else the app's own folder for the voice (a set not saved
        yet). The recordings are in its Recorded folder (kRecordedVoiceFolder). */
    juce::File voiceFolder();
    /** Media/Voice next to the set file, when the set uses it: saved, Hedron's files (no folder of its own), and the
        set's folder can be written. Empty otherwise. */
    juce::File setVoiceFolder();
    /** The computer's voices, as the system listed them (empty until voicesReady()). */
    const std::vector<SystemVoice>& systemVoices() const { return voiceInfo; }
    /** The voice picked in the Cues settings as this computer can speak it: "Best voice" (empty setting) is
        bestVoice(); a voice this computer doesn't have is too. Empty: the system's default. */
    juce::String chosenVoice();
    /** The voice the set's cues are made with: the one that made the set's files (Media/Voice/.voice) when this
        computer has it, else chosenVoice(). */
    juce::String cueVoice();
    /** The user picks a voice (empty: Best voice): the set's made files are made again with it; recordings stay. */
    void chooseVoice (const juce::String& name);
    int voicesMissing();
    void makeVoices();
    bool makingVoices() const;
    juce::String voiceProblem;
    /** The computer's voices. Asking the system for them takes a moment (a second or two on Windows), so that
        happens on a thread, started when Hedron starts: voices() is what has been read (empty until voicesReady(),
        or when the computer has none); listeners hear when the list is there. */
    juce::StringArray voices();
    bool voicesReady() const { return voiceListRead; }
    void readVoices();                             // starts the reading if it hasn't been done (message thread)
    void previewCue (const juce::String& text);
    void previewFile (const juce::File&, Role);
    void previewFileTo (const juce::File&, std::vector<TrackOutput>);
    /** Test for a place: the computer's voice says the role ("click", "cues", "song", "samples") on these outputs, so
        whoever is at the desk hears which line is which. Until the voice files are made (a moment after the first
        start) it is the short tone. */
    void speakRole (Role, const std::vector<TrackOutput>&);
    bool roleVoicesReady();
    juce::String lastSpoken;                       // what Test said last ("click"), or "tone"

    //==============================================================================
    // Record the voice: the cues' words in the band's own voice, from the mic (AppSessionVoice.cpp)
    /** The words the cues say, in the order a take asks for them: the song names in the set's order, the count's
        numbers the count-ins use, the part names, the Say lane's words. */
    std::vector<CueWord> voiceItems();
    /** A word's recording, if it has one. */
    juce::File recordedVoiceFile (const juce::String& stem);
    /** Starts a take: from item `from` on (single: that one only, it stops by itself after the word). The input is
        the one picked (AppSettings::voiceInput). False (why says it in plain words) when it can't start. */
    bool startVoiceTake (int from, bool single, juce::String& why);
    /** The take is over: it is cut at its pauses, each piece cleaned up and saved as its word's recording. */
    void stopVoiceTake();
    void cancelVoiceTake();                        // nothing is kept
    bool voiceTaking() const { return voiceSplit != nullptr; }
    /** Takes what came in from the mic since the last call (the sheet's frames and the timer call it); stops the
        take by itself once every word asked for has been said and it's quiet. */
    void pollVoiceTake();
    /** The take that is running (nullptr when none is). */
    const VoiceSplitter* voiceTake() const { return voiceSplit.get(); }
    int voiceTakeFrom() const { return voiceFrom; }
    int voiceTakeCount() const { return (int) voiceWords.size(); }   // the words the take asks for
    bool voiceTakeSingle() const { return voiceSingle; }
    /** The word to say now (an index of voiceItems), -1 when the take has all it asked for. */
    int voiceTakeNow() const;
    juce::String voiceTakeSaid;                    // what came of the last take, in plain words
    /** A word's recording goes (to the bin): the computer's voice says it again. */
    void removeRecordedVoice (const juce::String& stem);
    /** For the scripted click-through: this sound goes into the take as if it came from the mic (and the mic's own
        sound is left out of it from then on). */
    void feedVoiceTake (const std::vector<float>&);

    void undo();
    void redo();

private:
    /** One step that changes the set and the light show's songs and My looks together (the shelf, song files):
        `change` works on copies; false from it changes nothing. Undo puts both back. */
    bool changeSongs (const juce::String& name, const std::function<bool (ShowSet&, Show&)>& change);
    juce::File songFolderFor (const juce::String& name) const;   // where an imported song's files are unpacked
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void pushSet();
    void syncLightsLead();
    void replaceSet (ShowSet, bool loadShow);
    juce::String showJson (bool withState) const;
    ShowSet withShow() const;
    /** Saves the set into this file. relink: how its paths change on the way (Save as into a set folder);
        none: as moveSetTo says (relative inside the new file's folder). */
    bool write (const juce::File&, std::function<void (ShowSet&)> relink = {});
    struct CollectThread;
    std::unique_ptr<CollectThread> collector;      // Save as's copying (and the zip's packing); never two at once
    std::function<void (bool)> collectDone;
    void finishCollect();
    juce::String collectSaid;                      // what came of it, shown for a few seconds after
    double collectSaidAt = 0.0;
    struct Told { juce::String title, text; bool warning = false; };
    std::vector<Told> toldLater;                   // said once Stage mode is closed (no question over a show)
    void tell (const juce::String& title, const juce::String& text, bool warning);
    juce::File autosaveFile() const;
    void autosave();
    void finishAutosave (bool wait);
    void discardAutosave();                        // the set has no unsaved changes: its autosave copy goes
    struct SaveThread;
    std::unique_ptr<SaveThread> autosaver;         // writes the autosave's file; never two at once
    int loadingTicks = 0;                          // seconds the player has been reading the songs' starts
    double fileRate (const juce::File&);

    std::unique_ptr<juce::FileChooser> chooser;
    juce::String savedShow;                        // the show as it was saved or loaded
    void setSavedShow (juce::String);
    // the light show compared with savedShow on its own thread (the window got a 25-60 ms hitch every 2 s from it)
    struct DirtyCheck;
    std::unique_ptr<DirtyCheck> dirtyCheck;
    int savedShowRound = 0;                        // +1 whenever savedShow changes: a check from before doesn't count
    bool showChangedSeen = false;                  // the last check's answer
    bool dirtyCheckAgain = false;                  // the show changed while a check ran
    void dirtyCheckDone();
    bool showBaselinePending = false;
    int ticks = 0;
    int dragSteps = 0;
    struct KeyDown { int code = 0, pad = -1; bool hold = false; };
    std::vector<KeyDown> keysDown;                 // the sample pads' keys that are held right now
    struct HeldKey { int code = 0; double lastMs = 0.0; };
    std::vector<HeldKey> transportKeysDown;        // Space, the song and part keys that are held right now (keyRepeated)
    juce::String acknowledged;                     // the problems the user said "play anyway" to
    juce::String noticeText;
    double noticeAt = 0.0, panicArmedAt = 0.0;
    bool playLeftOut = false;                      // PLAY was asked for a song that's left out tonight itself
    void afterUndo (const std::function<void()>& step);
    std::map<juce::String, double> rates;
    juce::AudioFormatManager formats;
    struct VoiceThread;
    std::unique_ptr<VoiceThread> voiceThread, roleVoiceThread;
    juce::File roleVoiceFolder();
    juce::File roleVoiceFile (Role);
    void makeRoleVoices();
    void applyPlaceInterface();
    void followMixer();                            // MixerLink talks to the mixer of the place in use
    void followRig();                              // the light show plays with the rig of the place in use
    /** The light show plays with the place's brightness trims (100 % where it has none). adopt: a place without trims
        of its own takes the show's (a set or show that brought some) instead. */
    void followTrims (bool adopt);
    int rigPatchSeen = -1;                         // the light show's patch version followRig last looked at
    void updateInputs();                           // the inputs open when the place records or its setup is open
    void watchRecording();                         // the timer's: finished takes, the disk, the interface changed
    bool recordSetupOpen = false;
    double secondsLeft = -1.0;
    void setPlace (const juce::String& name);
    /** The place in use has an interface that isn't the open one, it is connected and the set stands still: open
        it. Also carries out pendingPlace. */
    void followPlace();
    struct FastTimer : juce::Timer { std::function<void()> fn; void timerCallback() override { if (fn) fn(); } };
    juce::String awayNow;                          // placeAway's line, kept (the transport bar asks for it all the time)
    void refreshAway();
    FastTimer followTimer;                         // runs only while something waits for the set to stand still
    FastTimer collectTimer;                        // runs only while Save as copies
    juce::String followFailed;                     // the interface that didn't open ...
    int followTries = 0;                           // ... how often
    double followFailedMs = 0.0;                   // ... and when: tried again after 10 s, not at once
    struct VoiceListThread;
    std::unique_ptr<VoiceListThread> voiceLister;
    struct LineUpThread;
    std::unique_ptr<LineUpThread> lineUpper;
    struct ReplaceThread;
    std::unique_ptr<ReplaceThread> replacer;
    bool putSongsNow (const std::vector<ShowSet>& alones);
    void addNewSongNow (const juce::String& name, const std::vector<NewFile>&, const NewSong&, bool starterShow);
    struct CopyThread;
    std::vector<std::unique_ptr<CopyThread>> copiers;
    juce::StringArray voiceFailed, voiceList;
    std::vector<SystemVoice> voiceInfo;
    bool voiceListRead = false;
    int voiceCountdown = 0;
    juce::String hearWhenMade;                     // a word Listen asked for before its file was there
    juce::File pushedVoiceFolder;                  // the voice folder the player was given last
    juce::String voiceEngine (const juce::String& name) const;
    std::unique_ptr<VoiceSplitter> voiceSplit;     // the voice take that is running
    std::vector<CueWord> voiceWords;               // what it asks for
    int voiceFrom = 0;
    bool voiceSingle = false, voiceFed = false;

    JUCE_DECLARE_WEAK_REFERENCEABLE (AppSession)
};

} // namespace sl::app
