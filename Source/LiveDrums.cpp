#include "LiveDrums.h"
#include "AppSession.h"

namespace sl::app
{

void LiveDrums::start()
{
    auto& plugin = session.engine.drumPlugin();
    plugin.onChange = [this] { session.sendChangeMessage(); };
    plugin.onState = [this] (const juce::String& state)
    {
        const auto& now = session.set().drumPlugin;
        if (now.isSet() && now.state != state) session.edit ("The drum plugin's settings", [&] (ShowSet& s) { s.drumPlugin.state = state; });
    };
}

//==============================================================================
const std::vector<DrumTrigger>& LiveDrums::all() const { return session.set().drums; }
const DrumTrigger* LiveDrums::get (int drum) const { return juce::isPositiveAndBelow (drum, (int) all().size()) ? &all()[(size_t) drum] : nullptr; }

juce::String LiveDrums::nameOf (int drum) const
{
    const auto* d = get (drum);
    return d == nullptr || d->name.isEmpty() ? "Drum " + juce::String (drum + 1) : d->name;
}

void LiveDrums::setUp()
{
    if (! any()) session.edit ("Set up drum triggers", [] (ShowSet& s) { s.drums = defaultDrums(); });
}

void LiveDrums::add()
{
    if (! canAdd()) return;
    DrumTrigger d;
    for (int n = (int) all().size() + 1; d.id.isEmpty(); ++n)
    {
        const auto id = "drum" + juce::String (n);
        if (std::none_of (all().begin(), all().end(), [&id] (const DrumTrigger& t) { return t.id == id; })) d.id = id;
    }
    d.name = "Drum " + juce::String ((int) all().size() + 1);
    d.sound = 2;
    d.usePlugin = hasPlugin();
    const int index = (int) all().size();
    session.edit ("Add a drum", [d] (ShowSet& s) { s.drums.push_back (d); });
    learn (index);
}

void LiveDrums::remove (int drum)
{
    waiting = -1;
    if (get (drum) != nullptr) session.edit ("Remove the drum", [drum] (ShowSet& s) { s.drums.erase (s.drums.begin() + drum); });
}

void LiveDrums::change (int drum, const juce::String& what, const std::function<void (DrumTrigger&)>& fn)
{
    if (get (drum) != nullptr) session.edit (what, [&] (ShowSet& s) { fn (s.drums[(size_t) drum]); });
}

void LiveDrums::drag (bool first, int drum, const juce::String& what, const std::function<void (DrumTrigger&)>& fn)
{
    session.dragEdit (first, what, [&] (ShowSet& s) { if (juce::isPositiveAndBelow (drum, (int) s.drums.size())) fn (s.drums[(size_t) drum]); });
}

void LiveDrums::setBuiltIn (int drum, int sound) { change (drum, "Drum sound", [sound] (DrumTrigger& d) { d.file.clear(); d.sound = sound; d.usePlugin = false; }); }
void LiveDrums::useFileAgain (int drum) { change (drum, "Drum sound", [] (DrumTrigger& d) { d.usePlugin = false; }); }
void LiveDrums::usePluginFor (int drum) { change (drum, "Drum sound", [] (DrumTrigger& d) { d.usePlugin = true; }); }

void LiveDrums::setFile (int drum, const juce::File& file)
{
    // (into the set's Media folder first)
    session.copyIntoSet ({ file }, [this, drum] (const juce::Array<juce::File>& placed)
    {
        if (placed.isEmpty()) return;
        const auto path = storedPath (session.set(), placed[0]);
        change (drum, "Drum sound", [&path] (DrumTrigger& d) { d.file = path; d.usePlugin = false; });
    });
}

bool LiveDrums::playedByPlugin (int drum) const { const auto* d = get (drum); return d != nullptr && d->usePlugin && hasPlugin(); }
std::vector<TrackOutput> LiveDrums::goesTo (int drum) { const auto* d = get (drum); return d != nullptr ? drumOutputs (session.layout(), *d) : std::vector<TrackOutput> {}; }
void LiveDrums::sendTo (int drum, const std::vector<TrackOutput>& outs) { if (const auto* d = get (drum)) session.setPlaceDrumOutputs (d->id, outs); }
bool LiveDrums::allMuted() const { return any() && std::all_of (all().begin(), all().end(), [] (const DrumTrigger& d) { return d.muted; }); }

void LiveDrums::muteAll (bool silent)
{
    session.edit (silent ? "Mute the drum triggers" : "Unmute the drum triggers", [silent] (ShowSet& s) { for (auto& d : s.drums) d.muted = silent; });
}

void LiveDrums::test (int drum) { session.engine.hitDrum (drum, 110); }
int LiveDrums::hits (int drum) const { return session.engine.drums().hitsPlayed (drum); }
int LiveDrums::lastVelocity (int drum) const { return session.engine.drums().lastVelocity (drum); }

//==============================================================================
void LiveDrums::learn (int drum)
{
    waiting = get (drum) != nullptr ? drum : -1;
    session.engine.takeLastNoteIn();
}

void LiveDrums::forgetNotes()
{
    waiting = -1;
    heard.clear();
    session.engine.takeLastNoteIn();
}

bool LiveDrums::poll()
{
    if (get (waiting) == nullptr) waiting = -1;
    juce::String from;
    const int note = session.engine.takeLastNoteIn (&from);
    if (note < 0) return false;
    const int velocity = session.engine.lastVelocityIn();
    if (const int drum = std::exchange (waiting, -1); drum >= 0)
    {
        change (drum, "Drum note", [note] (DrumTrigger& d) { d.note = note; });
        // the input it was hit on is the module
        if (const auto chosen = module(); chosen.isNotEmpty() && from.isNotEmpty() && from != chosen) setModule (from);
    }
    const bool known = std::any_of (all().begin(), all().end(), [note] (const DrumTrigger& d) { return d.note == note; });
    heard = "Came in: note " + juce::String (note) + ", velocity " + juce::String (velocity) + (from.isNotEmpty() ? ", from " + from : juce::String())
          + (known ? "" : ". No drum plays it.");
    return true;
}

juce::String LiveDrums::cameIn() const
{
    if (heard.isNotEmpty()) return heard;
    return session.engine.midiInputs().isEmpty() ? "No MIDI input is connected: plug the module in." : "Hit a drum: what comes in shows here.";
}

juce::String LiveDrums::module() { return session.layout().drumInput; }
bool LiveDrums::moduleThere() { return matchMidiDevice (session.engine.midiInputs(), module()) >= 0; }
void LiveDrums::setModule (const juce::String& input) { session.setPlaceDrumInput (input); }

//==============================================================================
juce::String LiveDrums::delayText()
{
    const double ms = session.engine.drumDelayMs();
    if (ms <= 0.0) return "No audio interface is open.";
    return "Delay: about " + juce::String (juce::roundToInt (ms)) + " ms (buffer " + juce::String (session.engine.bufferSize()) + ")";
}

bool LiveDrums::delayIsHigh() { const double ms = session.engine.drumDelayMs(); return ms > 12.0 || ms <= 0.0; }
bool LiveDrums::canBeFaster() { return session.engine.bufferSize() > 128 && session.engine.bufferSizes().contains (128); }
bool LiveDrums::mayGoFasterNow() { return canBeFaster() && ! session.isPlaying(); }
juce::String LiveDrums::goFaster() { return mayGoFasterNow() ? session.engine.setBufferSize (128) : juce::String(); }

//==============================================================================
bool LiveDrums::hasPlugin() const { return session.set().drumPlugin.isSet(); }
juce::String LiveDrums::pluginName() const { return session.set().drumPlugin.name; }

void LiveDrums::loadPlugin (const juce::File& file)
{
    session.edit ("Load a drum plugin", [file] (ShowSet& set)
    {
        if (set.drums.empty()) set.drums = defaultDrums();
        DrumKitPlugin p;
        p.file = file.getFullPathName();
        p.name = file.getFileNameWithoutExtension();
        if (p.file != set.drumPlugin.file) set.drumPlugin = p;
        for (auto& d : set.drums)
        {
            // (one can be given a sound of its own again; the usual notes to start with)
            d.usePlugin = true;
            if (d.pluginNote < 0 && d.id == "kick") d.pluginNote = 36;
            if (d.pluginNote < 0 && d.id == "snare") d.pluginNote = 38;
        }
    });
}

void LiveDrums::noPlugin()
{
    session.edit ("No drum plugin", [] (ShowSet& s) { s.drumPlugin = {}; for (auto& d : s.drums) d.usePlugin = false; });
}

LiveDrums::Tone LiveDrums::pluginTone()
{
    if (! hasPlugin()) return Tone::Quiet;
    switch (session.engine.drumPlugin().status())
    {
        case DrumPlugin::Status::Playing: return Tone::Good;
        case DrumPlugin::Status::Failed:
        case DrumPlugin::Status::GaveUp:  return Tone::Bad;
        case DrumPlugin::Status::None:
        case DrumPlugin::Status::Loading:
        case DrumPlugin::Status::Busy:
        case DrumPlugin::Status::Again:   break;
    }
    return Tone::Waiting;
}

juce::String LiveDrums::pluginText()
{
    if (! hasPlugin()) return "Hedron's own sounds play. A plugin has more of them.";
    auto& plugin = session.engine.drumPlugin();
    switch (plugin.status())
    {
        case DrumPlugin::Status::Playing: return "Playing.";
        case DrumPlugin::Status::Busy:    return "Busy (loading?): Hedron's sounds play until it answers.";
        case DrumPlugin::Status::Again:   return "It stopped: starting it again. Hedron's sounds play meanwhile.";
        case DrumPlugin::Status::Failed:  return plugin.problem() + " Hedron's sounds play.";
        case DrumPlugin::Status::GaveUp:  return "It keeps crashing. Hedron's sounds play.";
        case DrumPlugin::Status::None:
        case DrumPlugin::Status::Loading: break;
    }
    return "Loading. Hedron's own sounds play meanwhile.";
}

bool LiveDrums::canOpenPlugin() { return pluginTone() == Tone::Good; }
void LiveDrums::openPlugin() { if (canOpenPlugin()) session.engine.drumPlugin().showWindow(); }
bool LiveDrums::canRetryPlugin() { return pluginTone() == Tone::Bad; }
void LiveDrums::retryPlugin() { session.engine.drumPlugin().tryAgain(); }
int LiveDrums::pluginPairs() { return canOpenPlugin() ? session.engine.drumPlugin().pairs() : 1; }
std::vector<TrackOutput> LiveDrums::pluginGoesTo (int pair) { return pluginOutputs (session.layout(), pair); }
void LiveDrums::sendPluginTo (int pair, const std::vector<TrackOutput>& outs) { session.setPlaceDrumOutputs (pluginPairId (pair), outs); }
float LiveDrums::pluginVolume() const { return session.set().drumPlugin.gain; }
void LiveDrums::setPluginVolume (bool first, float gain) { session.dragEdit (first, "Plugin volume", [gain] (ShowSet& s) { s.drumPlugin.gain = gain; }); }

} // namespace sl::app
