// Part of the app's session (AppSession.h): places, interfaces, trims, rigs and the mixer per place.

#include "FilePick.h"
#include "AppSession.h"
#include "RigChanges.h"
#include "AppAsk.h"
#include "RppExport.h"
#include "RppImport.h"
#include "HostText.h"
#include "LineUp.h"
#include "Timeline.h"
#include "SetCollect.h"
#include "SongLevels.h"
#include <thread>
#include "DemoSet.h"
#include "AppSessionThreads.h"

namespace sl::app
{

//==============================================================================
int AppSession::layoutIndex()
{
    const auto all = layouts();
    const auto name = settings.layoutName();
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].name == name) return (int) i;
    // nothing picked yet (or a place that was deleted): everything on 1/2 until the user says where they are
    return startLayout (all, juce::jmax (2, engine.numOutputs()));
}

OutputLayout AppSession::layout()
{
    const auto all = layouts();
    const int i = layoutIndex();
    return juce::isPositiveAndBelow (i, (int) all.size()) ? all[(size_t) i] : OutputLayout { "Home", {} };
}

bool AppSession::placeChosen()
{
    const auto all = layouts();
    if (all.size() == 1) return true;   // there's only one place to be (a new user's Home)
    const auto name = settings.layoutName();
    if (name.isEmpty()) return false;
    for (const auto& l : all) if (l.name == name) return true;
    return false;
}

void AppSession::chooseLayout (const juce::String& name)
{
    engine.lookNow();   // (not while playing: then it goes by the last look)
    juce::String type, device;
    for (const auto& l : layouts())
        if (l.name == name) { type = l.deviceType; device = l.deviceName; }
    if (placeSwitch (device, engine.deviceName(), engine.hasInterface (type, device), isPlaying()) != PlaceSwitch::Ask)
    {
        setPlace (name);
        return;
    }
    // mid-song: the interface is closed and another one opened, the sound is gone for that long
    Boxes::ask (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle ("The set is playing")
                                      .withMessage ("Switching to " + name + " changes the interface (to \"" + device + "\"): the sound stops for a moment.")
                                      .withButton ("Switch now", 1).withButton ("After this song", 2).withButton ("Cancel", 0),
                                  [safe = juce::WeakReference<AppSession> (this), name] (int result)
    {
        if (safe == nullptr) return;
        if (result == 1) safe->setPlace (name);
        else if (result == 2 && safe->isPlaying())
        {
            safe->pendingPlace = name;
            safe->followTimer.startTimer (250);
        }
        else if (result == 2) safe->setPlace (name);   // (it stopped while the question was up)
        safe->sendChangeMessage();   // (cancelled: the place's box shows the place in use again)
    });
    sendChangeMessage();
}

void AppSession::setPlace (const juce::String& name)
{
    pendingPlace.clear();
    followFailed.clear();
    followTries = 0;
    settings.setLayoutName (name);
    processor.brightnessLimit.store (layout().lightLimit);   // the place's own brightness limit
    applyPlaceInterface();
    player.setLayout (layout());
    engine.setDrums (set(), layout());
    updateInputs();
    acknowledged.clear();
    refreshAway();
    if (placeAway().isNotEmpty()) followTimer.startTimer (250);
    followMixer();
    followRig();
    followTrims (false);   // the place's brightness trims (100 % where it has none)
    sendChangeMessage();
}

void AppSession::refreshAway()
{
    awayNow = placeChosen() ? placeAwayLine (layout().deviceName, engine.deviceName()) : juce::String();
}

void AppSession::followPlace()
{
    if (isPlaying()) return;
    if (pendingPlace.isNotEmpty())
    {
        // "After this song": the set stands still now (it waits for PLAY, or was stopped)
        const auto name = pendingPlace;
        pendingPlace.clear();
        bool there = false;
        for (const auto& l : layouts()) there = there || l.name == name;
        if (there) setPlace (name);
        return;
    }
    if (! placeChosen()) { followTimer.stopTimer(); return; }
    const auto place = layout();
    if (place.deviceName.isEmpty() || place.deviceName == engine.deviceName()) { followTimer.stopTimer(); return; }
    if (! engine.hasInterface (place.deviceType, place.deviceName)) { followFailed.clear(); followTries = 0; return; }
    // the place's interface is there (it was plugged in, or the song is over): open it. One that doesn't open is
    // tried again after 10 seconds, three times in all (a try can take the open interface away for a moment);
    // after that when it was unplugged and plugged in again, or the place is picked again.
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (followFailed == place.deviceName && (followTries >= 3 || now - followFailedMs < 10000.0)) return;
    const auto error = engine.useDevice (place.deviceType, place.deviceName);
    if (error.isEmpty() && engine.deviceName() == place.deviceName)
    {
        followFailed.clear();
        followTimer.stopTimer();
        player.setLayout (layout());
        engine.setDrums (set(), layout());
        acknowledged.clear();
    }
    else
    {
        followFailed = place.deviceName;
        followFailedMs = now;
        ++followTries;
    }
    refreshAway();
    sendChangeMessage();
}

void AppSession::applyPlaceInterface()
{
    if (! placeChosen()) return;
    auto all = layouts();
    const int at = layoutIndex();
    if (! juce::isPositiveAndBelow (at, (int) all.size())) return;
    auto& place = all[(size_t) at];
    if (place.deviceName.isNotEmpty())
    {
        switch (placeSwitch (place.deviceName, engine.deviceName(), engine.hasInterface (place.deviceType, place.deviceName), false))
        {
            case PlaceSwitch::RoutingOnly:
                engine.keepCurrentDevice();   // (it may have been standing in for the interface of the place before)
                break;
            case PlaceSwitch::OpenNow:
            case PlaceSwitch::Ask:            // (asked and answered, see chooseLayout)
                if (engine.useDevice (place.deviceType, place.deviceName).isNotEmpty())
                {
                    followFailed = place.deviceName;
                    followFailedMs = juce::Time::getMillisecondCounterHiRes();
                    followTries = 1;
                }
                break;
            case PlaceSwitch::Away:           // the open interface keeps playing; followPlace switches when it's there
                break;
        }
        return;
    }
    // a place without an interface yet remembers the one that's open, if the place fits on it
    if (! engine.isOpen() || outputsNeeded (place) > engine.numOutputs()) return;
    place.deviceType = engine.deviceType();
    place.deviceName = engine.deviceName();
    settings.setLayouts (all);
    engine.keepCurrentDevice();   // (it may have been standing in for the interface of the place before)
}

juce::String AppSession::useInterface (const juce::String& type, const juce::String& name)
{
    const auto error = engine.useDevice (type, name);
    if (error.isEmpty() && engine.deviceName() == name) rememberInterfaceHere (true);
    return error;
}

void AppSession::rememberInterfaceHere (bool remember)
{
    if (! placeChosen()) return;
    auto all = layouts();
    const int at = layoutIndex();
    if (! juce::isPositiveAndBelow (at, (int) all.size())) return;
    all[(size_t) at].deviceType = remember ? engine.deviceType() : juce::String();
    all[(size_t) at].deviceName = remember ? engine.deviceName() : juce::String();
    settings.setLayouts (all);
    if (remember) engine.keepCurrentDevice();
    refreshAway();
    sendChangeMessage();
}

void AppSession::dismissOffer()
{
    offer = {};
    sendChangeMessage();
}

void AppSession::acceptOffer (const juce::String& place)
{
    const auto taken = offer;
    offer = {};
    auto all = layouts();
    for (auto& l : all)
        if (l.name == place) { l.deviceType = taken.type; l.deviceName = taken.name; }
    settings.setLayouts (all);
    chooseLayout (place);
}

juce::String AppSession::newPlace()
{
    auto all = layouts();
    auto copy = layout();
    copy.name = numberedName ("New place", [&all] (const juce::String& n) { return std::any_of (all.begin(), all.end(), [&n] (const OutputLayout& l) { return l.name == n; }); });
    copy.deviceType.clear();
    copy.deviceName.clear();
    copy.mixer = {};   // (another room: its own mixer, if any)
    copy.trims = neutralTrims();   // (and its own brightness trims, once set there)
    copy.hasTrims = false;
    copy.drumInput.clear();        // (and its own drum outputs)
    copy.drumOutputs.clear();
    all.push_back (copy);
    settings.setLayouts (all);
    return copy.name;
}

void AppSession::saveLayouts (const std::vector<OutputLayout>& edited, const juce::String& current)
{
    // (the place editor saves as the user types: what goes where changes, the interface isn't switched here)
    // A place's mixer is the Mixer tab's: the editor's copy may be older than what the Mixer tab set meanwhile.
    auto all = edited;
    const auto before = layouts();
    // (the same for its light rig: the Lights tab's)
    for (auto& l : all)
        for (const auto& b : before)
            if (b.name == l.name) { l.mixer = b.mixer; l.rig = b.rig; l.drumInput = b.drumInput; l.drumOutputs = b.drumOutputs; }
    settings.setLayouts (all);
    settings.setLayoutName (current);
    player.setLayout (layout());
    engine.setDrums (set(), layout());
    updateInputs();
    acknowledged.clear();
    refreshAway();
    followMixer();
    followRig();
    followTrims (false);
    sendChangeMessage();
}

void AppSession::followMixer() { mixer.use (layout().mixer); }

void AppSession::followTrims (bool adopt)
{
    auto all = layouts();
    const int at = layoutIndex();
    const auto showTrims = processor.readShow ([] (const Show& sh) { return sh.trims; });
    if (! juce::isPositiveAndBelow (at, (int) all.size()))
        return;
    auto& place = all[(size_t) at];
    if (! place.hasTrims && adopt && ! isNeutral (showTrims))
    {
        // a set (or a plugin show) brought trims to a place that has none of its own yet: they are its own now
        place.trims = showTrims;
        place.hasTrims = true;
        settings.setLayouts (all);
        return;
    }
    const auto wanted = place.hasTrims ? place.trims : neutralTrims();
    if (wanted != showTrims)
        processor.editShow ([wanted] (Show& sh) { sh.trims = wanted; });
}

void AppSession::setPlaceTrims (const Trims& t)
{
    auto all = layouts();
    const int at = layoutIndex();
    if (! juce::isPositiveAndBelow (at, (int) all.size())) return;
    if (all[(size_t) at].hasTrims && all[(size_t) at].trims == t) return;
    all[(size_t) at].trims = t;
    all[(size_t) at].hasTrims = true;
    settings.setLayouts (all);
    if (! placeChosen()) settings.setLayoutName (all[(size_t) at].name);
}

void AppSession::followRig()
{
    const auto wanted = layout().rig;
    const int at = processor.readShow ([&wanted] (const Show& sh) { return rigForPlace (sh, wanted); });
    if (processor.readShow ([] (const Show& sh) { return sh.activeRig; }) == at) return;
    // the other rig's lights, the factory looks and My looks built for them
    processor.editShow ([at] (Show& sh) { sh.useRig (at); }, true);
}

juce::String AppSession::placeRigMissing()
{
    juce::String missing;
    const auto wanted = layout().rig;
    processor.readShow ([&] (const Show& sh) { return rigForPlace (sh, wanted, &missing); });
    return missing;
}

void AppSession::setPlaceRig (const juce::String& rig)
{
    auto all = layouts();
    const int at = layoutIndex();
    if (! juce::isPositiveAndBelow (at, (int) all.size())) return;
    if (all[(size_t) at].rig != rig)
    {
        all[(size_t) at].rig = rig;
        settings.setLayouts (all);
    }
    // (a place that wasn't picked yet is picked by giving it a rig)
    if (! placeChosen()) settings.setLayoutName (all[(size_t) at].name);
    followRig();
    acknowledged.clear();
    sendChangeMessage();
}

void AppSession::placesRigRenamed (const juce::String& from, const juce::String& to)
{
    if (from.isEmpty()) return;
    auto all = layouts();
    bool changed = false;
    for (auto& l : all)
        if (l.rig == from) { l.rig = to; changed = true; }
    if (changed) settings.setLayouts (all);
    followRig();
    sendChangeMessage();
}

void AppSession::setPlaceDrumInput (const juce::String& input)
{
    auto all = layouts();
    const int at = layoutIndex();
    if (! juce::isPositiveAndBelow (at, (int) all.size())) return;
    all[(size_t) at].drumInput = input;
    settings.setLayouts (all);
    if (! placeChosen()) settings.setLayoutName (all[(size_t) at].name);
    engine.setDrums (set(), layout());
    sendChangeMessage();
}

void AppSession::setPlaceDrumOutputs (const juce::String& drum, const std::vector<TrackOutput>& outs)
{
    auto all = layouts();
    const int at = layoutIndex();
    if (! juce::isPositiveAndBelow (at, (int) all.size())) return;
    auto& list = all[(size_t) at].drumOutputs;
    auto found = std::find_if (list.begin(), list.end(), [&drum] (const DrumOutput& d) { return d.drum == drum; });
    if (found == list.end()) list.push_back ({ drum, outs });
    else found->outputs = outs;
    settings.setLayouts (all);
    if (! placeChosen()) settings.setLayoutName (all[(size_t) at].name);
    engine.setDrums (set(), layout());
    sendChangeMessage();
}

void AppSession::setPlaceMixer (const PlaceMixer& m)
{
    auto all = layouts();
    const int at = layoutIndex();
    if (! juce::isPositiveAndBelow (at, (int) all.size())) return;
    if (all[(size_t) at].mixer != m)
    {
        all[(size_t) at].mixer = m;
        settings.setLayouts (all);
    }
    // (a place that wasn't picked yet is picked by giving it a mixer)
    if (! placeChosen()) settings.setLayoutName (all[(size_t) at].name);
    followMixer();
    sendChangeMessage();
}

std::vector<int> AppSession::inEarMixes()
{
    const auto m = placeMixer();
    std::vector<int> buses;
    if (! m.isSet()) return buses;
    for (int b = 1; b <= deskBuses (deskKindOf (m.model)); ++b)
        if (std::find (m.notInEars.begin(), m.notInEars.end(), b) == m.notInEars.end()) buses.push_back (b);
    return buses;
}

void AppSession::setOutputNames (const OutputNames& n)
{
    settings.setOutputNames (engine.deviceName(), n);
    sendChangeMessage();
}

} // namespace sl::app
