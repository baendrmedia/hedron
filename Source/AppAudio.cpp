#include "AppAudio.h"
#include "MidiGuard.h"

#include <cmath>
#include <cstring>
#if JUCE_LINUX
 #include <cstdlib>
 #include <dlfcn.h>
#endif

namespace sl::app
{

namespace
{
/** Gives `inBlock` back when the block is done, whichever way it ends. */
struct BlockTurn
{
    explicit BlockTurn (std::atomic<bool>& f) : flag (f) {}
    ~BlockTurn() { flag.store (false, std::memory_order_release); }
    std::atomic<bool>& flag;
};
#if JUCE_LINUX
/** JACK's block size is the server's, not the app's: Hedron asks for one before it opens the device. Under PipeWire
    (Fedora, Ubuntu...) PIPEWIRE_QUANTUM, which holds while Hedron's JACK client lives and goes when it does (nothing
    stays changed for the other programs); a real JACK server is asked to change its own (jack_set_buffer_size, for
    everyone using it, as its own tools would). */
void askJackFor (int samples, double rate)
{
    if (samples <= 0) return;
    const int hz = rate > 0.0 ? juce::roundToInt (rate) : 48000;
    const auto runtime = juce::SystemStats::getEnvironmentVariable ("XDG_RUNTIME_DIR", {});
    const bool pipeWire = runtime.isNotEmpty() && juce::File (runtime).getChildFile ("pipewire-0").exists();
    if (pipeWire)
    {
        setenv ("PIPEWIRE_QUANTUM", (juce::String (samples) + "/" + juce::String (hz)).toRawUTF8(), 1);
        return;
    }
    static void* lib = [] { void* l = dlopen ("libjack.so.0", RTLD_LAZY | RTLD_LOCAL); return l != nullptr ? l : dlopen ("libjack.so", RTLD_LAZY | RTLD_LOCAL); }();
    if (lib == nullptr) return;
    using Open = void* (*) (const char*, int, int*, ...);
    using SetSize = int (*) (void*, unsigned int);
    using Close = int (*) (void*);
    auto open = (Open) dlsym (lib, "jack_client_open");
    auto setSize = (SetSize) dlsym (lib, "jack_set_buffer_size");
    auto close = (Close) dlsym (lib, "jack_client_close");
    if (open == nullptr || setSize == nullptr || close == nullptr) return;
    int status = 0;
    if (void* client = open ("Hedron buffer", 0x01 /* JackNoStartServer */, &status))
    {
        setSize (client, (unsigned int) samples);
        close (client);
    }
}
#endif

constexpr double kIdleAfterMs = 100.0;   // no audio callback for this long: the stand-in clock takes over (longer for
                                         // a very large buffer, whose callbacks are that far apart anyway)
}

/** The light engine's clock while no audio callback comes (see AppEngine::idleBlock). */
struct AppEngine::IdleClock final : juce::Thread
{
    explicit IdleClock (AppEngine& e) : juce::Thread ("Hedron lights clock"), engine (e) {}
    ~IdleClock() override { stopThread (2000); }
    void run() override
    {
        while (! threadShouldExit())
        {
            engine.idleBlock();
            wait (10);
        }
    }
    AppEngine& engine;
};

AppEngine::AppEngine (AppPlayer& p, HedronProcessor& proc, AppHost& h, AppSettings& s)
    : juce::Thread ("Hedron MIDI out"), player (p), processor (proc), host (h), settings (s)
{
    for (auto& t : trackSlot) t.store (-1);
    for (auto& t : trackChannel) t.store (0);
    for (auto& n : notePad) n.store (0);
    for (auto& pk : peaks) pk.store (0.0f);
    for (auto& pk : inPeaks) pk.store (0.0f);
    for (auto& c : inClipped) c.store (false);
    fakeIns.store (juce::jlimit (0, (int) kMeters, juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_FAKE_INPUTS", "0").getIntValue()));
    fakeBuffer.setSize (kMeters, 8192);   // (made once: the audio thread uses it while the count may change)
    for (auto& l : limited) l.store (1.0f);
    limiting.store (settings.limiter());
    trackMidiFn = [this] (int track, const juce::MidiBuffer& midi) { trackMidi (track, midi); };
    hedronMidi.ensureSize (16384);
    idleMidi.ensureSize (16384);
    liveMidi.ensureSize (4096);
    idleBuffer.setSize (2, 8192);
    lightsName = settings.lightsDevice();
    controls = settings.controlMap();
    selfRef = this;
    for (auto& h : padHolds) h.store (false);
    drumFormats.registerBasicFormats();
    drumPlayer.setEngine (&drumHost);
    processor.setPlayHead (&playHead);
    startThread (juce::Thread::Priority::high);
}

AppEngine::~AppEngine()
{
    stopTimer();
    idleClock.reset();
    manager.removeChangeListener (this);
    manager.removeMidiInputDeviceCallback ({}, this);
    manager.removeAudioCallback (this);
    selfRef = nullptr;           // (no MIDI input calls any more)
    masterReference.clear();     // calls on their way to the message thread find nothing
    manager.closeAudioDevice();
    processor.setPlayHead (nullptr);
    stopThread (1000);
    const juce::ScopedLock sl (slotLock);
    for (auto& slot : slots) slot.device.reset();
}

void AppEngine::start()
{
    const auto saved = settings.deviceState();
    if (saved != nullptr)
    {
        chosenType = saved->getStringAttribute ("deviceType");
        chosenName = saved->getStringAttribute ("audioOutputDeviceName");
    }
    // developer aid: HEDRON_APP_NODEVICE=<an interface's name> starts without any audio device, as if that interface
    // were the choice and unplugged (the lights then run on the stand-in clock)
    const auto noDevice = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_NODEVICE", {});
    if (noDevice.isNotEmpty())
    {
        chosenName = noDevice;
        if (chosenType.isEmpty()) chosenType = "none";
        lastError = "it isn't connected";
    }
    else
    {
        // no inputs (nothing is recorded), every output the interface has
        const auto error = manager.initialise (0, 256, saved.get(), true);
        if (error.isNotEmpty()) lastError = error;
    }
    // an interface that was saved with fewer outputs switched on: all of them
    if (auto* device = manager.getCurrentAudioDevice())
        if (device->getActiveOutputChannels().countNumberOfSetBits() < device->getOutputChannelNames().size())
        {
            auto setup = manager.getAudioDeviceSetup();
            setup.useDefaultOutputChannels = true;
            manager.setAudioDeviceSetup (setup, true);
        }
    // (the interface an earlier Hedron saved, before it kept this list: known, its buffer stays as it was set)
    if (! settings.interfacesSeenKept() && saved != nullptr && chosenName.isNotEmpty() && deviceName() == chosenName)
        settings.addInterfaceSeen (deviceType() + "|" + deviceName());
    firstTimeBuffer();
    manager.addAudioCallback (this);
    manager.addChangeListener (this);
    manager.addMidiInputDeviceCallback ({}, this);
    rescanMidi();
    if (chosenName.isEmpty())   // the first start: the interface that opened is the choice until Setup says otherwise
    {
        chosenName = deviceName();
        chosenType = deviceType();
    }
    lookForInterfaces (true);
    lastCallbackMs.store (juce::Time::getMillisecondCounterHiRes());
    idleClock = std::make_unique<IdleClock> (*this);
    idleClock->startThread (juce::Thread::Priority::high);
    startTimer (2000);
}

//==============================================================================
bool AppEngine::soundRunning() const
{
    return isOpen() && juce::Time::getMillisecondCounterHiRes() - lastCallbackMs.load() < 1000.0;
}

bool AppEngine::isOpen() const
{
    auto* d = manager.getCurrentAudioDevice();
    return d != nullptr && d->isOpen() && outputs.load() > 0;
}

juce::String AppEngine::deviceName() const
{
    if (pretend.isNotEmpty()) return pretend;
    return realDeviceName();
}

juce::String AppEngine::realDeviceName() const
{
    if (auto* d = manager.getCurrentAudioDevice()) return d->getName();
    return {};
}

juce::String AppEngine::deviceType() const { return manager.getCurrentAudioDeviceType(); }

int AppEngine::dropouts() const
{
    if (auto* d = manager.getCurrentAudioDevice()) return juce::jmax (0, d->getXRunCount());
    return 0;
}

juce::StringArray AppEngine::deviceTypes()
{
    juce::StringArray names;
    for (auto* t : manager.getAvailableDeviceTypes()) names.add (t->getTypeName());
    return names;
}

juce::StringArray AppEngine::devicesOfType (const juce::String& type)
{
    for (auto* t : manager.getAvailableDeviceTypes())
        if (t->getTypeName() == type)
        {
            t->scanForDevices();
            return t->getDeviceNames (false);
        }
    return {};
}

void AppEngine::applyRemembered (juce::AudioDeviceManager::AudioDeviceSetup& setup, const juce::String& type, const juce::String& name)
{
    // every interface comes back with the sample rate and the buffer it was last used with (0: its own choice; one
    // Hedron never opened gets 512 samples, see firstTimeBuffer)
    setup.sampleRate = settings.rateFor (type + "|" + name);
    setup.bufferSize = settings.bufferFor (type + "|" + name);
   #if JUCE_LINUX
    // JACK: the remembered buffer is asked of the server, and the device made again so it opens with it
    if (type == "JACK" && setup.bufferSize > 0)
    {
        askJackFor (setup.bufferSize, setup.sampleRate);
        if (auto* d = manager.getCurrentAudioDevice(); d != nullptr && d->getTypeName() == "JACK" && d->getCurrentBufferSizeSamples() != setup.bufferSize)
            manager.closeAudioDevice();
    }
   #endif
}

juce::String AppEngine::useDevice (const juce::String& type, const juce::String& name)
{
    // a test run's made-up interface: only the name changes, the real interface plays on untouched
    if (fakeInterfaces.contains (name))
    {
        pretend = name;
        chosenType = deviceType();
        chosenName = name;
        lastError.clear();
        sendChangeMessage();
        return {};
    }
    // a run that plays the app by itself never opens another real interface than the one it started on (a Helix
    // plugged into the computer is an audio interface too)
    if (midiOutputGuard() && (name != realDeviceName() || type != deviceType()))
        return lastError = "a test run doesn't open another real interface";
    pretend.clear();
    if (name == realDeviceName() && type == deviceType() && isOpen())
    {
        // (it is open already: e.g. back from a made-up one)
        chosenType = type;
        chosenName = name;
        lastError.clear();
        if (! midiOutputGuard()) if (auto xml = manager.createStateXml()) settings.setDeviceState (xml.get());
        sendChangeMessage();
        return {};
    }
    if (manager.getCurrentAudioDeviceType() != type) manager.setCurrentAudioDeviceType (type, true);
    auto setup = manager.getAudioDeviceSetup();
    setup.outputDeviceName = name;
    applyInputs (setup);
    setup.useDefaultOutputChannels = true;
    applyRemembered (setup, type, name);
    lastError = manager.setAudioDeviceSetup (setup, true);
    if (lastError.isNotEmpty() && (setup.sampleRate > 0.0 || setup.bufferSize > 0) && realDeviceName() != name)
    {
        // it didn't take what was remembered (another rate set on the box since): its own choice
        setup.sampleRate = 0.0;
        setup.bufferSize = 0;
        lastError = manager.setAudioDeviceSetup (setup, true);
    }
    if (lastError.isEmpty() && deviceName() == name)
    {
        firstTimeBuffer();
        chosenType = type;
        chosenName = name;
        if (auto xml = manager.createStateXml()) settings.setDeviceState (xml.get());
    }
    sendChangeMessage();
    return lastError;
}

void AppEngine::firstTimeBuffer()
{
    // An interface Hedron opens for the first time: a buffer of 512 samples if it has that size (the driver's own
    // choice is often smaller, and a show wants no crackles more than it wants a fast answer). Only once: after
    // that the buffer is what the user sets in Setup, or what the place remembers.
    auto* device = manager.getCurrentAudioDevice();
    if (device == nullptr) return;
    const auto id = device->getTypeName() + "|" + device->getName();
    if (settings.interfacesSeen().contains (id)) return;
    settings.addInterfaceSeen (id);
    if (device->getCurrentBufferSizeSamples() == kFirstBuffer || ! device->getAvailableBufferSizes().contains (kFirstBuffer)) return;
    auto setup = manager.getAudioDeviceSetup();
    setup.bufferSize = kFirstBuffer;
    const auto error = manager.setAudioDeviceSetup (setup, true);
    if (error.isNotEmpty())
    {
        // it didn't take it: back to its own size
        setup.bufferSize = 0;
        lastError = manager.setAudioDeviceSetup (setup, true);
    }
}

void AppEngine::keepCurrentDevice()
{
    if (deviceName().isEmpty() || deviceName() == chosenName) return;
    chosenType = deviceType();
    chosenName = deviceName();
    lastError.clear();
    if (auto xml = manager.createStateXml()) settings.setDeviceState (xml.get());
    sendChangeMessage();
}

void AppEngine::lookNow()
{
    if (! player.isPlaying()) lookForInterfaces (false);
}

int AppEngine::interfaceOutputs (const juce::String& type, const juce::String& name)
{
    if (const int fake = fakeInterfaces.indexOf (name); fake >= 0) return fakeOutputs[fake];
    if (isAsioType (type)) return -1;   // (making an ASIO device loads its driver)
    if (name == realDeviceName() && type == deviceType())
        if (auto* d = manager.getCurrentAudioDevice()) return d->getOutputChannelNames().size();
    for (auto* t : manager.getAvailableDeviceTypes())
        if (t->getTypeName() == type && t->getDeviceNames (false).contains (name))
        {
            // (made, asked for its outputs and let go: it isn't opened)
            const std::unique_ptr<juce::AudioIODevice> device (t->createDevice (name, {}));
            return device != nullptr ? device->getOutputChannelNames().size() : -1;
        }
    return -1;
}

void AppEngine::plugFakeInterface (const juce::String& name, bool in, int numOutputs)
{
    if (const int at = fakeInterfaces.indexOf (name); at >= 0) { fakeInterfaces.remove (at); fakeOutputs.remove (at); }
    if (in) { fakeInterfaces.add (name); fakeOutputs.add (numOutputs); }
    else if (pretend == name) pretend.clear();   // (unplugged while "open": the real one stands in, as it would)
    lookForInterfaces (false);
    sendChangeMessage();
}

void AppEngine::lookForInterfaces (bool first)
{
    juce::StringArray now;
    for (auto* t : manager.getAvailableDeviceTypes())
    {
        t->scanForDevices();
        for (const auto& name : t->getDeviceNames (false)) now.add (t->getTypeName() + "|" + name);
    }
    for (const auto& name : fakeInterfaces) now.add (deviceType() + "|" + name);
    if (now == interfaces) return;
    const auto fresh = first ? juce::StringArray() : newInterfaces (interfaces, now, deviceName(), chosenName);
    interfaces = now;
    // The newest one is offered. Windows: an ASIO box never arrives (its driver is always listed), its WASAPI /
    // DirectSound endpoint does: the ASIO driver of that box is what's offered, and it comes first.
    juce::String news;
    bool newsIsAsio = false;
    for (const auto& id : fresh)
    {
        const auto offered = offerIdFor (id, now);
        const auto name = offered.fromFirstOccurrenceOf ("|", false, false);
        if (name == deviceName() || name == chosenName) continue;   // (the box in use, seen through its other driver)
        const bool asio = offered != id;
        if (newsIsAsio && ! asio) continue;
        news = offered;
        newsIsAsio = asio;
    }
    if (news.isNotEmpty()) arrived = news;
    if (! first) sendChangeMessage();
}

juce::Array<double> AppEngine::sampleRates() const
{
    if (auto* d = manager.getCurrentAudioDevice()) return d->getAvailableSampleRates();
    return {};
}

juce::Array<int> AppEngine::bufferSizes() const
{
    auto* d = manager.getCurrentAudioDevice();
    if (d == nullptr) return {};
    auto sizes = d->getAvailableBufferSizes();
   #if JUCE_LINUX
    // JACK offers only the size it runs at: Hedron asks the server for another one (setBufferSize)
    if (d->getTypeName() == "JACK")
        for (const int n : { 128, 256, 512, 1024, 2048 }) sizes.addIfNotAlreadyThere (n);
    sizes.sort();
   #endif
    return sizes;
}

juce::String AppEngine::setSampleRate (double r)
{
    auto setup = manager.getAudioDeviceSetup();
    setup.sampleRate = r;
    return lastError = manager.setAudioDeviceSetup (setup, true);
}

juce::String AppEngine::setBufferSize (int b)
{
    auto setup = manager.getAudioDeviceSetup();
    setup.bufferSize = b;
   #if JUCE_LINUX
    if (auto* d = manager.getCurrentAudioDevice(); d != nullptr && d->getTypeName() == "JACK")
    {
        // asked of the server, then the device made again (it opens with the server's new size; Hedron prepares its
        // sound for the size a device starts with)
        askJackFor (b, d->getCurrentSampleRate());
        manager.closeAudioDevice();
        lastError = manager.setAudioDeviceSetup (setup, true);
        if (auto* now = manager.getCurrentAudioDevice(); lastError.isEmpty() && now != nullptr)
        {
            settings.setBufferFor (now->getTypeName() + "|" + now->getName(), b);   // (kept even if the server gave another size)
            if (now->getCurrentBufferSizeSamples() != b)
                lastError = "JACK runs at " + juce::String (now->getCurrentBufferSizeSamples()) + " samples (another program may want that)";
        }
        return lastError;
    }
   #endif
    return lastError = manager.setAudioDeviceSetup (setup, true);
}

void AppEngine::applyInputs (juce::AudioDeviceManager::AudioDeviceSetup& setup)
{
    // the inputs of the same box as the outputs (on a Mac CoreAudio lists it under the same name both ways); never
    // another device's: a Helix plugged in is an audio interface too
    setup.inputDeviceName = {};
    setup.useDefaultInputChannels = false;
    setup.inputChannels.clear();
    if (! wantInputs || fakeIns.load() > 0 || setup.outputDeviceName.isEmpty()) return;
    // (a run that plays the app by itself never opens a Helix's inputs: an HX Stomp plugged into the computer is an
    // audio interface too)
    if (midiOutputGuard() && (setup.outputDeviceName.containsIgnoreCase ("HX ") || setup.outputDeviceName.containsIgnoreCase ("Helix"))) return;
    auto* type = manager.getCurrentDeviceTypeObject();
    if (type == nullptr || ! type->getDeviceNames (true).contains (setup.outputDeviceName)) return;
    setup.inputDeviceName = setup.outputDeviceName;
    setup.inputChannels.setRange (0, kMeters, true);
}

void AppEngine::setInputsWanted (bool on)
{
    if (wantInputs == on) return;
    wantInputs = on;
    if (fakeIns.load() > 0 || pretend.isNotEmpty()) return;
    auto* device = manager.getCurrentAudioDevice();
    if (device == nullptr) return;
    auto setup = manager.getAudioDeviceSetup();
    const auto before = setup.inputDeviceName;
    applyInputs (setup);
    if (setup.inputDeviceName == before && (on || before.isEmpty())) return;
    const auto error = manager.setAudioDeviceSetup (setup, true);
    if (error.isNotEmpty()) lastError = error;
    sendChangeMessage();
}

void AppEngine::listenToVoiceInput (int channel)
{
    voiceChannel.store (-1);
    // what is left from before goes (taken here, the reader's side: the audio thread is never in the way)
    std::vector<float> gone (4096);
    while (readVoiceInput (gone.data(), (int) gone.size()) > 0) {}
    voiceChannel.store (channel);
}

int AppEngine::readVoiceInput (float* dest, int max)
{
    int s1, n1, s2, n2;
    voiceFifo.prepareToRead (max, s1, n1, s2, n2);
    std::copy (voiceRing.data() + s1, voiceRing.data() + s1 + n1, dest);
    std::copy (voiceRing.data() + s2, voiceRing.data() + s2 + n2, dest + n1);
    voiceFifo.finishedRead (n1 + n2);
    return n1 + n2;
}

void AppEngine::setFakeInputs (int n)
{
    fakeIns.store (juce::jlimit (0, (int) kMeters, n));
    if (n > 0) inputs.store (fakeIns.load());
    else if (auto* d = manager.getCurrentAudioDevice()) inputs.store (d->getActiveInputChannels().countNumberOfSetBits());
    sendChangeMessage();
}

int AppEngine::inputsOfInterface()
{
    if (fakeIns.load() > 0) return fakeIns.load();
    if (inputs.load() > 0) return inputs.load();
    auto* type = manager.getCurrentDeviceTypeObject();
    const auto name = realDeviceName();
    if (type == nullptr || name.isEmpty() || ! type->getDeviceNames (true).contains (name)) return 0;
    if (auto* d = manager.getCurrentAudioDevice(); d != nullptr && d->getName() == name && d->getInputChannelNames().size() > 0)
        return d->getInputChannelNames().size();
    return -1;   // (it has inputs; how many is seen when they're opened)
}

float AppEngine::takeInputPeak (int channel, bool* clipped)
{
    if (! juce::isPositiveAndBelow (channel, (int) kMeters)) return 0.0f;
    const bool c = inClipped[(size_t) channel].exchange (false);
    if (clipped != nullptr) *clipped = c;
    return inPeaks[(size_t) channel].exchange (0.0f);
}

void AppEngine::setLimiterOn (bool on)
{
    limiting.store (on);
    settings.setLimiter (on);
    sendChangeMessage();
}

float AppEngine::takeLimiting (int channel)
{
    return juce::isPositiveAndBelow (channel, kMeters) ? limited[(size_t) channel].exchange (1.0f) : 1.0f;
}

float AppEngine::takePeak (int channel)
{
    return juce::isPositiveAndBelow (channel, kMeters) ? peaks[(size_t) channel].exchange (0.0f) : 0.0f;
}

void AppEngine::testTone (const TrackOutput& o)
{
    toneChannel.store (o.channel);
    toneChannels.store (o.mono ? 1 : 2);
    toneLeft.store (juce::roundToInt (0.7 * juce::jmax (8000.0, rate.load())));
}

void AppEngine::preview (juce::AudioBuffer<float>&& mono, double sourceRate, const std::vector<TrackOutput>& outs)
{
    juce::AudioBuffer<float> incoming (std::move (mono));
    {
        const juce::SpinLock::ScopedLockType lock (previewLock);
        std::swap (previewBuffer, incoming);
        previewPos = 0.0;
        previewStep = sourceRate / juce::jmax (8000.0, rate.load());
        previewNumOuts = juce::jmin ((int) outs.size(), (int) previewOuts.size());
        for (int i = 0; i < previewNumOuts; ++i) previewOuts[(size_t) i] = outs[(size_t) i];
        previewOn = previewBuffer.getNumSamples() > 1 && previewNumOuts > 0;
    }
    // the sound before is let go here, not on the audio thread
}

//==============================================================================
void AppEngine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    // the stand-in clock may be in the light engine right now: it's done in a moment (this isn't the audio callback)
    while (inBlock.exchange (true, std::memory_order_acquire)) juce::Thread::sleep (1);
    const BlockTurn turn (inBlock);
    lastCallbackMs.store (juce::Time::getMillisecondCounterHiRes());
    const double sr = device->getCurrentSampleRate();
    const int size = device->getCurrentBufferSizeSamples();
    const int outs = device->getActiveOutputChannels().countNumberOfSetBits();
    const int ins = fakeIns.load() > 0 ? fakeIns.load() : device->getActiveInputChannels().countNumberOfSetBits();
    callbackRate = sr > 0.0 ? sr : 44100.0;
    idleAfterMs.store (juce::jmax (kIdleAfterMs, 4.0 * 1000.0 * size / callbackRate));
    for (auto& l : limiters) l.prepare (callbackRate);
    // what's heard is later by the interface's latency and the limiter's look-ahead: the MIDI and the transport wait for it
    latencyMs = 1000.0 * (device->getOutputLatencyInSamples() + limiters[0].delaySamples()) / callbackRate;
    host.outputLatency.store (latencyMs * 0.001);
    latencyIn.store (fakeIns.load() > 0 ? 0 : device->getInputLatencyInSamples());
    latencyOut.store (device->getOutputLatencyInSamples() + limiters[0].delaySamples());
    fakeBuffer.setSize (kMeters, juce::jmax (size, 8192));
    inputs.store (ins);
    dummy.setSize (2, juce::jmax (size, 8192));
    toneLength = juce::roundToInt (0.7 * callbackRate);
    playHead.sampleRate = callbackRate;
    clock.reset();
    drumPlayer.reset();
    drumHost.prepare (callbackRate, size);
    player.prepare (callbackRate, juce::jmax (size, 64), outs);
    processor.setRateAndBufferSizeDetails (callbackRate, size);
    processor.prepareToPlay (callbackRate, size);
    rate.store (callbackRate);
    block.store (size);
    outputs.store (outs);
    lastError.clear();
}

void AppEngine::audioDeviceStopped()
{
    outputs.store (0);
    inputs.store (0);
}

void AppEngine::audioDeviceError (const juce::String& message)
{
    juce::MessageManager::callAsync ([message, safe = juce::WeakReference<AppEngine> (this)]
    {
        if (safe == nullptr) return;
        safe->lastError = message;
        safe->sendChangeMessage();
    });
}

juce::Optional<juce::AudioPlayHead::PositionInfo> AppEngine::PlayHead::getPosition() const
{
    PositionInfo info;
    info.setIsPlaying (head.playing);
    info.setIsRecording (false);
    info.setIsLooping (false);
    info.setTimeInSeconds (head.seconds);
    info.setTimeInSamples ((juce::int64) std::llround (head.seconds * sampleRate));
    info.setPpqPosition (head.qn);
    info.setBpm (head.bpm);
    info.setTimeSignature (juce::AudioPlayHead::TimeSignature { head.num > 0 ? head.num : 4, head.den > 0 ? head.den : 4 });
    return info;
}

void AppEngine::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut, int numSamples,
                                                  const juce::AudioIODeviceCallbackContext&)
{
    juce::ScopedNoDenormals noDenormals;
    callbacks.fetch_add (1, std::memory_order_relaxed);
    lastCallbackMs.store (juce::Time::getMillisecondCounterHiRes(), std::memory_order_relaxed);
    if (inBlock.exchange (true, std::memory_order_acquire))
    {
        // the stand-in clock is in the light engine at this very moment (the interface just came back): this one
        // block stays silent rather than wait for it or run the engine twice at once
        for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) juce::FloatVectorOperations::clear (out[c], numSamples);
        return;
    }
    const BlockTurn turn (inBlock);
    blockStartMs = clock.next (juce::Time::getMillisecondCounterHiRes(), 1000.0 * numSamples / callbackRate);

    // the drums played live: the drum plugin works on this block while the set is played
    const double drumsUntil = juce::Time::getMillisecondCounterHiRes() + 0.7 * 1000.0 * numSamples / callbackRate;
    drumPlayer.begin (numSamples, blockStartMs, callbackRate);

    // the set: audio to the outputs, the MIDI tracks to their devices, Hedron's own notes for the lights
    hedronMidi.clear();
    player.process (out, numOut, numSamples, hedronMidi, trackMidiFn);
    // the drums played live: next to the set, so its volume and STOP don't touch them
    drumPlayer.render (out, numOut, numSamples, callbackRate, drumsUntil);
    if (const float g = testGain.load(); g < 0.999f)
        for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) juce::FloatVectorOperations::multiply (out[c], g, numSamples);

    // the inputs: made-up ones (a test run), their meters, and the recorder with where the set was in this block
    if (const int fakeN = fakeIns.load (std::memory_order_relaxed); fakeN > 0 && numSamples <= fakeBuffer.getNumSamples())
    {
        const double step = juce::MathConstants<double>::twoPi * 220.0 / callbackRate;
        for (int c = 0; c < fakeN; ++c)
        {
            float* d = fakeBuffer.getWritePointer (c);
            for (int i = 0; i < numSamples; ++i)
            {
                const double ph = fakePhase + step * i * (1 + c % 4);
                d[i] = c == 1 ? (std::sin (ph) >= 0.0 ? 1.0f : -1.0f) : (c == fakeN - 1 && fakeN >= 3) ? 0.0f : 0.2f * (float) std::sin (ph);
            }
        }
        fakePhase = std::fmod (fakePhase + step * numSamples, juce::MathConstants<double>::twoPi * 12.0);
        in = fakeBuffer.getArrayOfReadPointers();
        numIn = fakeN;
    }
    for (int c = 0; c < juce::jmin (numIn, (int) kMeters); ++c)
    {
        if (in[c] == nullptr) continue;
        const auto range = juce::FloatVectorOperations::findMinAndMax (in[c], numSamples);
        const float peak = juce::jmax (std::abs (range.getStart()), std::abs (range.getEnd()));
        if (peak > inPeaks[(size_t) c].load (std::memory_order_relaxed)) inPeaks[(size_t) c].store (peak, std::memory_order_relaxed);
        if (peak >= 0.999f) inClipped[(size_t) c].store (true, std::memory_order_relaxed);
    }
    {
        const int n = player.lastSpans (spans.data(), (int) spans.size());
        recorder.process (in, numIn, numSamples, spans.data(), n);
    }
    if (const int vc = voiceChannel.load (std::memory_order_relaxed); vc >= 0 && vc < numIn && in[vc] != nullptr)
    {
        int s1, n1, s2, n2;
        voiceFifo.prepareToWrite (numSamples, s1, n1, s2, n2);
        if (n1 + n2 == numSamples)   // (else nobody takes it: left out)
        {
            std::copy (in[vc], in[vc] + n1, voiceRing.data() + s1);
            std::copy (in[vc] + n1, in[vc] + n1 + n2, voiceRing.data() + s2);
            voiceFifo.finishedWrite (n1 + n2);
        }
    }

    // the light engine on the same clock, as in REAPER: its track's notes and the play head
    playHead.head = player.head();
    sendClock (numSamples, callbackRate, playHead.head.bpm, blockStartMs, latencyMs);
    if (numSamples <= dummy.getNumSamples())
    {
        juce::AudioBuffer<float> buffer (dummy.getArrayOfWritePointers(), 2, numSamples);
        buffer.clear();
        // a part note the player sent again (after a jump, on PLAY) says nothing about where the part starts
        processor.learnPartStarts.store (! player.chasedInLastBlock(), std::memory_order_relaxed);
        processor.rehearsalShowing.store (processor.rehearsalLights.load (std::memory_order_relaxed) && ! player.isPlaying(), std::memory_order_relaxed);
        followStandStill();
        feedLiveMidi();
        processor.processBlock (buffer, hedronMidi);
        // what comes back is the lights' data as MIDI (the show's output set to "MIDI out of plugin")
        if (const int slot = lightsSlot.load(); slot >= 0)
            for (const auto meta : hedronMidi)
                queue (slot, meta.getMessage(), midiSendTime (blockStartMs, meta.samplePosition, callbackRate, latencyMs), 0);
    }

    // the test tone: quiet, with soft edges
    if (int left = toneLeft.load(); left > 0)
    {
        const int first = toneChannel.load(), count = toneChannels.load();
        const double step = juce::MathConstants<double>::twoPi * 660.0 / callbackRate;
        const int n = juce::jmin (left, numSamples);
        for (int i = 0; i < n; ++i)
        {
            const int done = toneLength - left + i;
            const float fade = juce::jmin (1.0f, (float) done / 600.0f, (float) (left - i) / 2400.0f);
            const float v = 0.06f * fade * (float) std::sin (tonePhase);
            tonePhase += step;
            for (int c = first; c < first + count; ++c)
                if (juce::isPositiveAndBelow (c, numOut)) out[c][i] += v;
        }
        toneLeft.store (left - n);
        if (left - n <= 0) tonePhase = 0.0;
    }

    // a sound being tried out
    if (const juce::SpinLock::ScopedTryLockType lock (previewLock); lock.isLocked() && previewOn)
    {
        const int length = previewBuffer.getNumSamples();
        const float* src = previewBuffer.getReadPointer (0);
        for (int i = 0; i < numSamples; ++i)
        {
            const int at = (int) previewPos;
            if (at + 1 >= length) { previewOn = false; break; }
            const float frac = (float) (previewPos - at);
            const float v = src[at] + (src[at + 1] - src[at]) * frac;
            previewPos += previewStep;
            for (int o = 0; o < previewNumOuts; ++o)
                for (int c = previewOuts[(size_t) o].channel; c < previewOuts[(size_t) o].channel + (previewOuts[(size_t) o].mono ? 1 : 2); ++c)
                    if (juce::isPositiveAndBelow (c, numOut)) out[c][i] += v * previewOuts[(size_t) o].gain;
        }
    }

    // last of all: no output goes over the ceiling, whatever was summed onto it
    {
        const bool on = limiting.load (std::memory_order_relaxed);
        for (int c = 0; c < juce::jmin (numOut, (int) kMeters); ++c)
        {
            if (out[c] == nullptr) continue;
            auto& l = limiters[(size_t) c];
            l.process (out[c], numSamples, on);
            if (const float low = l.takeLowest(); low < limited[(size_t) c].load (std::memory_order_relaxed))
                limited[(size_t) c].store (low, std::memory_order_relaxed);
        }
    }

    for (int c = 0; c < juce::jmin (numOut, (int) kMeters); ++c)
    {
        const auto range = juce::FloatVectorOperations::findMinAndMax (out[c], numSamples);
        const float peak = juce::jmax (std::abs (range.getStart()), std::abs (range.getEnd()));
        if (peak > peaks[(size_t) c].load (std::memory_order_relaxed)) peaks[(size_t) c].store (peak, std::memory_order_relaxed);
    }
}

void AppEngine::idleBlock()
{
    // Runs on the stand-in clock's thread, about every 10 ms. While audio callbacks arrive it does nothing.
    const double now = juce::Time::getMillisecondCounterHiRes();
    const double after = idleAfterMs.load (std::memory_order_relaxed);
    if (now - lastCallbackMs.load (std::memory_order_relaxed) < after) { idleLastMs = 0.0; return; }
    if (inBlock.exchange (true, std::memory_order_acquire)) return;   // a callback came just now: it has the turn
    const BlockTurn turn (inBlock);
    if (juce::Time::getMillisecondCounterHiRes() - lastCallbackMs.load (std::memory_order_relaxed) < after) { idleLastMs = 0.0; return; }

    // as much time as went by since the last turn, so the looks run at their real speed
    const double elapsed = idleLastMs > 0.0 ? juce::jlimit (0.001, 0.1, (now - idleLastMs) * 0.001) : 0.01;
    idleLastMs = now;
    const int numSamples = juce::jlimit (16, idleBuffer.getNumSamples(), juce::roundToInt (elapsed * callbackRate));

    // nothing sounds, so for the lights the set stands still where it is: the looks, the live pads and the MIDI
    // pads go on as they do while the transport is stopped
    AppPlayer::Head head;
    head.playing = false;
    head.seconds = player.position();
    head.bpm = standInBpm.load (std::memory_order_relaxed);   // the set's tempo here, not a made-up 120: the looks keep their speed
    playHead.head = head;
    sendClock (numSamples, callbackRate, head.bpm, now, 0.0);
    juce::AudioBuffer<float> buffer (idleBuffer.getArrayOfWritePointers(), 2, numSamples);
    buffer.clear();
    idleMidi.clear();
    feedLiveMidi();
    processor.processBlock (buffer, idleMidi);
    if (const int slot = lightsSlot.load(); slot >= 0)
        for (const auto meta : idleMidi)
            queue (slot, meta.getMessage(), now, 0);
    idleBlocks.fetch_add (1, std::memory_order_relaxed);
}

void AppEngine::sendClock (int numSamples, double sampleRate, double bpm, double startMs, double latency)
{
    // 24 ticks a beat, at the tempo where the set is: the devices whose track says so (a Helix follows it, playing or
    // not, so its delays have the song's tempo before it starts). No Start or Stop: nothing gets started by it
    bool any = false;
    for (auto& c : clockSlot) any = any || c.load (std::memory_order_relaxed);
    if (! any || sampleRate <= 0.0 || numSamples <= 0) { clockPhase = 0.0; return; }
    const double perSample = juce::jlimit (20.0, 400.0, bpm > 0.0 ? bpm : 120.0) * 24.0 / 60.0 / sampleRate;
    const double end = clockPhase + perSample * numSamples;
    const int ticks = (int) std::floor (end);
    const juce::MidiMessage tick (0xF8);
    for (int k = 1; k <= ticks; ++k)
    {
        const int offset = juce::jlimit (0, numSamples - 1, (int) std::floor (((double) k - clockPhase) / perSample));
        const double t = midiSendTime (startMs, offset, sampleRate, latency);
        for (int s = 0; s < kSlots; ++s)
            if (clockSlot[(size_t) s].load (std::memory_order_relaxed)) queue (s, tick, t, 0);
    }
    clockPhase = end - ticks;
}

void AppEngine::followStandStill()
{
    const bool playing = player.isPlaying();
    if (playing && ! standStillPlaying) processor.standStill.set (StandStill::Mode::Show);   // PLAY: the show
    standStillPlaying = playing;
    if (const int n = player.waitStops(); n != standStillWaits)
    {
        standStillWaits = n;
        if (! playing)
            switch (player.lastWaitEnd())
            {
                case SongEnd::Between:  processor.standStill.set (StandStill::Mode::Between); break;
                case SongEnd::Blackout: processor.standStill.set (StandStill::Mode::Dark); break;
                case SongEnd::Hold:     break;   // the song's last look stays, as it is
            }
    }
}

void AppEngine::feedLiveMidi()
{
    // the clock's thread (the audio callback, or the stand-in clock): what the controller sent since the last block
    const int ready = liveFifo.getNumReady();
    if (ready <= 0) return;
    liveMidi.clear();
    const auto scope = liveFifo.read (ready);
    auto add = [this] (int start, int count)
    {
        for (int i = start; i < start + count; ++i)
        {
            const auto& e = liveEvents[(size_t) i];
            liveMidi.addEvent (e.data, e.size, 0);
        }
    };
    add (scope.startIndex1, scope.blockSize1);
    add (scope.startIndex2, scope.blockSize2);
    processor.addLiveMidi (liveMidi);
    liveSent.fetch_add (ready, std::memory_order_relaxed);
}

void AppEngine::trackMidi (int track, const juce::MidiBuffer& midi)
{
    if (! juce::isPositiveAndBelow (track, (int) kTracks)) return;
    const int slot = trackSlot[(size_t) track].load();
    if (slot < 0) return;
    const int channel = trackChannel[(size_t) track].load();
    for (const auto meta : midi)
        queue (slot, meta.getMessage(), midiSendTime (blockStartMs, meta.samplePosition, callbackRate, latencyMs), channel);
}

void AppEngine::queue (int slot, const juce::MidiMessage& m, double timeMs, int channel)
{
    const int size = m.getRawDataSize();
    if (size < 1 || size > 3) return;   // no system exclusive from the set
    const auto scope = fifo.write (1);
    if (scope.blockSize1 + scope.blockSize2 < 1) return;   // the sender is stuck: drop rather than wait
    auto& e = events[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)];
    e.timeMs = timeMs;
    e.slot = (uint8_t) slot;
    e.size = (uint8_t) size;
    std::memcpy (e.data, m.getRawData(), (size_t) size);
    if (channel >= 1 && channel <= 16 && e.data[0] >= 0x80 && e.data[0] < 0xF0)
        e.data[0] = (uint8_t) ((e.data[0] & 0xF0) | (channel - 1));
}

void AppEngine::run()
{
    juce::MidiBuffer one;
    while (! threadShouldExit())
    {
        const int ready = fifo.getNumReady();
        if (ready == 0) { wait (1); continue; }
        const auto scope = fifo.read (ready);
        const juce::ScopedLock sl (slotLock);
        auto send = [&] (const Event& e)
        {
            if (e.slot >= kSlots || slots[e.slot].device == nullptr) return;
            // the device's own timer delivers it: from now, as far ahead as the event is
            const double ahead = juce::jlimit (0.0, 2000.0, e.timeMs - juce::Time::getMillisecondCounterHiRes());
            one.clear();
            one.addEvent (e.data, e.size, 0);
            if (changesDevice (juce::MidiMessage (e.data, (int) e.size))) deviceChangeMs.store (juce::jmax (e.timeMs, juce::Time::getMillisecondCounterHiRes()));
            slots[e.slot].device->sendBlockOfMessages (one, (double) juce::Time::getMillisecondCounter() + ahead, 1000.0);
        };
        for (int i = 0; i < scope.blockSize1; ++i) send (events[(size_t) (scope.startIndex1 + i)]);
        for (int i = 0; i < scope.blockSize2; ++i) send (events[(size_t) (scope.startIndex2 + i)]);
    }
}

//==============================================================================
void AppEngine::rescanMidi()
{
    juce::StringArray outs, ins, inIds;
    for (const auto& d : usableMidiOutputs()) outs.add (d.name);
    outs = uniqueDeviceNames (outs);   // two of the same name: "HX Stomp", "HX Stomp #2", by their order
    const auto inputs = juce::MidiInput::getAvailableDevices();
    for (const auto& d : inputs) inIds.add (d.identifier);
    inputBackoff.look (inIds != midiInIds);
    // an input that went away (unplugged, its USB hub hiccuped) is let go: the device manager would keep holding the
    // dead connection as "enabled", and the pad controller would stay deaf after it's plugged in again
    for (const auto& id : midiInIds)
        if (! inIds.contains (id) && manager.isMidiInputDeviceEnabled (id)) manager.setMidiInputDeviceEnabled (id, false);
    midiInIds = inIds;
    for (const auto& d : inputs)
    {
        ins.add (d.name);
        // an input that can't be opened (another program holds it) isn't tried again every two seconds: when the
        // devices change, or after half a minute
        if (! manager.isMidiInputDeviceEnabled (d.identifier) && inputBackoff.mayTry (d.identifier))
        {
            manager.setMidiInputDeviceEnabled (d.identifier, true);
            if (! manager.isMidiInputDeviceEnabled (d.identifier)) inputBackoff.couldNotOpen (d.identifier);
        }
    }
    ins = uniqueDeviceNames (ins);
    const bool changed = outs != midiOutNames || ins != midiInNames;
    midiOutNames = outs;
    midiInNames = ins;
    {
        const juce::ScopedLock sl (padLock);
        if (inputIdsNow != inIds) inputHeardMs.assign ((size_t) inIds.size(), 0.0);
        inputIdsNow = inIds;
        inputNamesNow = ins;
    }
    resolvePadInputs();
    openSlots();
    if (changed) sendChangeMessage();
}

int AppEngine::slotFor (const juce::String& device)
{
    if (device.isEmpty()) return -1;
    for (int i = 0; i < kSlots; ++i)
        if (slots[(size_t) i].name == device) return i;
    for (int i = 0; i < kSlots; ++i)
        if (slots[(size_t) i].name.isEmpty() || ! wanted.contains (slots[(size_t) i].name))
        {
            const juce::ScopedLock sl (slotLock);
            slots[(size_t) i].device.reset();
            slots[(size_t) i].name = device;
            return i;
        }
    return -1;
}

void AppEngine::openSlots()
{
    const auto available = usableMidiOutputs();
    for (auto& slot : slots)
    {
        if (slot.name.isEmpty()) continue;
        // by the saved name, or the one device that's the same apart from what the system adds ("2- HELIX")
        juce::String identifier;
        juce::StringArray names;
        for (const auto& d : available) names.add (d.name);
        names = uniqueDeviceNames (names);
        if (const int at = matchMidiDevice (names, slot.name); at >= 0) identifier = available[at].identifier;
        if (slot.device != nullptr && identifier.isNotEmpty() && slot.device->getIdentifier() != identifier)
        {
            const juce::ScopedLock sl (slotLock);
            slot.device.reset();   // it came back on another port: open that one
        }
        if (identifier.isEmpty() && slot.device != nullptr)
        {
            const juce::ScopedLock sl (slotLock);
            slot.device.reset();   // unplugged
        }
        else if (identifier.isNotEmpty() && slot.device == nullptr)
        {
            auto opened = juce::MidiOutput::openDevice (identifier);
            if (opened != nullptr) opened->startBackgroundThread();
            const juce::ScopedLock sl (slotLock);
            slot.device = std::move (opened);
        }
    }
}

void AppEngine::setSet (const ShowSet& set)
{
    wanted.clear();
    if (lightsName.isNotEmpty()) wanted.add (lightsName);
    for (const auto& t : set.tracks)
        if (t.kind == SetTrack::Kind::Midi && t.midiDevice.isNotEmpty()) wanted.addIfNotAlreadyThere (t.midiDevice);

    std::array<bool, kSlots> clocked {};
    for (size_t i = 0; i < (size_t) kTracks; ++i)
    {
        const bool midi = i < set.tracks.size() && set.tracks[i].kind == SetTrack::Kind::Midi;
        const int slot = midi ? slotFor (set.tracks[i].midiDevice) : -1;
        trackSlot[i].store (slot);
        trackChannel[i].store (midi ? set.tracks[i].midiChannel : 0);
        if (slot >= 0 && set.tracks[i].sendClock && ! set.tracks[i].muted) clocked[(size_t) slot] = true;
    }
    for (int i = 0; i < kSlots; ++i) clockSlot[(size_t) i].store (clocked[(size_t) i]);
    lightsSlot.store (slotFor (lightsName));
    openSlots();

    for (auto& n : notePad) n.store (0);
    for (size_t p = 0; p < set.samplePads.size(); ++p)
        if (const auto& pad = set.samplePads[p]; juce::isPositiveAndBelow (pad.midiNote, 128))
            notePad[(size_t) pad.midiNote].store ((int) p + 1 + (pad.hold ? 0x10000 : 0));
    for (size_t p = 0; p < padHolds.size(); ++p) padHolds[p].store (p < set.samplePads.size() && set.samplePads[p].hold);
}

void AppEngine::setLightsDevice (const juce::String& name)
{
    lightsName = name;
    settings.setLightsDevice (name);
    if (name.isNotEmpty()) wanted.addIfNotAlreadyThere (name);
    lightsSlot.store (slotFor (name));
    openSlots();
}

void AppEngine::setDrums (const ShowSet& set, const OutputLayout& place)
{
    DrumPlayer::Kit kit;
    kit.count = juce::jmin ((int) set.drums.size(), kMaxDrums);
    kit.usesPlugin = set.drumPlugin.isSet();
    kit.pluginGain = set.drumPlugin.gain;
    for (int pair = 0; pair < kPluginPairs; ++pair)
        for (const auto& o : pluginOutputs (place, pair))
            if (auto& to = kit.pluginOuts[(size_t) pair]; to.numOuts < (int) to.outs.size()) to.outs[(size_t) to.numOuts++] = o;
    std::map<juce::String, DrumFile> inUse;
    for (int i = 0; i < kit.count; ++i)
    {
        const auto& t = set.drums[(size_t) i];
        auto& d = kit.drums[(size_t) i];
        d.gain = t.gain;
        d.dynamics = t.dynamics;
        d.muted = t.muted;
        d.plugin = t.usePlugin && kit.usesPlugin;
        d.pluginNote = t.pluginNote >= 0 ? t.pluginNote : juce::jmax (0, t.note);
        if (t.file.isNotEmpty())
        {
            const auto f = set.resolve (t.file);
            const auto path = f.getFullPathName();
            const auto changed = f.getLastModificationTime();
            auto known = drumFiles.find (path);
            if (known == drumFiles.end() || known->second.changed != changed || known->second.sample == nullptr)
                known = drumFiles.insert_or_assign (path, DrumFile { changed, readDrum (drumFormats, f) }).first;
            inUse[path] = known->second;
            d.sample = known->second.sample;
        }
        if (d.sample == nullptr) d.sample = builtInDrum (t.sound);   // (a file that's gone: the drum still sounds)
        for (const auto& o : drumOutputs (place, t))
            if (d.numOuts < (int) d.outs.size()) d.outs[(size_t) d.numOuts++] = o;
    }
    drumFiles = std::move (inUse);
    drumPlayer.setKit (kit);
    drumHost.use (set.drumPlugin);
    const juce::ScopedLock sl (padLock);
    drumMap.set (set.drums);
    drumInput = place.drumInput;
}

void AppEngine::hitDrum (int drum, int velocity)
{
    const juce::ScopedLock sl (padLock);
    drumPlayer.hit (drum, velocity, juce::Time::getMillisecondCounterHiRes());
}

double AppEngine::drumDelayMs() const
{
    const double sr = rate.load();
    return sr > 0.0 ? 1000.0 * (block.load() + latencyOut.load() + drumHost.latency()) / sr : 0.0;
}

bool AppEngine::drumNote (const juce::String& from, const juce::MidiMessage& m, bool firesPad)
{
    // Is this note a live drum's (then nothing else gets it)? With no module named, any input plays the drums, but a
    // sample pad's note and a foot switch's stay theirs.
    const auto mine = drumMap.drumsOf (m.getChannel(), m.getNoteNumber());
    if (mine == 0) return false;
    if (drumInput.isEmpty())
    {
        if (firesPad && notePad[(size_t) m.getNoteNumber()].load() != 0) return false;
        if (controlNow.isNotEmpty() && from == controlNow && controls.uses (m)) return false;
    }
    else if (from != drumInput && matchMidiDevice (inputNamesNow, drumInput) != inputNamesNow.indexOf (from)) return false;
    if (m.isNoteOn())
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        const auto sound = drumMap.hit (m.getChannel(), m.getNoteNumber(), m.getVelocity(), now);
        for (int i = 0; i < kMaxDrums; ++i)
            if ((sound & (1u << i)) != 0) drumPlayer.hit (i, m.getVelocity(), now);
    }
    return true;
}

bool AppEngine::sendNow (const juce::String& device, const std::vector<juce::MidiMessage>& messages)
{
    const int slot = slotFor (device);
    if (slot < 0) return false;
    openSlots();
    const juce::ScopedLock sl (slotLock);
    auto* out = slots[(size_t) slot].device.get();
    if (out == nullptr) return false;
    juce::MidiBuffer buffer;
    int at = 0;
    for (const auto& m : messages)
    {
        if (changesDevice (m)) deviceChangeMs.store (juce::Time::getMillisecondCounterHiRes());
        buffer.addEvent (m, at);
        at += m.isNoteOn() ? 300 : 1;   // a note sounds for a moment before its off
    }
    out->sendBlockOfMessages (buffer, (double) juce::Time::getMillisecondCounter() + 1.0, 1000.0);
    return true;
}

bool AppEngine::heardFrom (const juce::String& input, double withinMs) const
{
    const juce::ScopedLock sl (padLock);
    const int at = inputNamesNow.indexOf (input);
    return juce::isPositiveAndBelow (at, (int) inputHeardMs.size()) && inputHeardMs[(size_t) at] > 0.0
           && juce::Time::getMillisecondCounterHiRes() - inputHeardMs[(size_t) at] < withinMs;
}

void AppEngine::handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& m)
{
    if (source != nullptr && ! m.isActiveSense() && ! m.isMidiClock())
    {
        // anything at all from this input: its dot in Setup blinks ("is the pedal even connected?")
        const juce::ScopedLock sl (padLock);
        if (const int at = inputIdsNow.indexOf (source->getIdentifier()); juce::isPositiveAndBelow (at, (int) inputHeardMs.size()))
            inputHeardMs[(size_t) at] = juce::Time::getMillisecondCounterHiRes();
    }
    auto from = source != nullptr ? source->getName() : juce::String();
    // the MIDI monitor: every message (not the clock's), with what came of it, handed over as this returns
    auto seen = MidiSeen::of (m, juce::Time::getMillisecondCounterHiRes(), juce::Time::currentTimeMillis());
    struct Monitored
    {
        MidiMonitor* to; MidiSeen& seen; const juce::String& from;
        ~Monitored() { if (to != nullptr) { seen.from = from; to->add (seen); } }
    } monitored { m.isActiveSense() || m.isMidiClock() || m.isQuarterFrame() ? nullptr : &monitor, seen, from };
    if (! m.isNoteOnOrOff() && ! m.isController() && ! m.isProgramChange()) return;
    const int note = m.isNoteOnOrOff() ? m.getNoteNumber() : 0;
    ControlReader::Hit hit;
    bool isHit = false;
    {
        // any input teaches a pad its note; only the inputs chosen for the pads fire them (a Helix or a keyboard
        // that happens to send the same note doesn't)
        const juce::ScopedLock sl (padLock);
        // (the name Hedron shows for it: the second of two inputs with the same name is "... #2")
        if (source != nullptr)
            if (const int at = inputIdsNow.indexOf (source->getIdentifier()); at >= 0 && at < inputNamesNow.size()) from = inputNamesNow[at];
        // the foot switch: its input's control changes, notes and program changes are stage commands
        if (const auto t = ControlTrigger::from (m); t.kind != ControlTrigger::Kind::None) { lastControl = t; lastControlFrom = from; lastControlNew = true; }
        const bool learning = controlLearning.load();
        if (learning && learnSteps.size() < 64)
        {
            bool down = true;
            if (const auto what = ControlTrigger::of (m, down); what.kind != ControlTrigger::Kind::None)
            {
                learnSteps.push_back ({ what, down, juce::Time::getMillisecondCounterHiRes() });
                learnFrom.add (from);
                seen.did = MidiSeen::Did::Learn;
            }
        }
        const bool firesPad = m.isNoteOnOrOff() && padInputsNow.contains (from);
        // a drum played live: it sounds at once, and the note does nothing else (no pad, no light)
        if (m.isNoteOnOrOff() && ! learning && drumNote (from, m, firesPad))
        {
            if (m.isNoteOn()) { lastNoteFrom = from; lastVelocity.store (m.getVelocity()); lastNoteIn.store (note); }
            seen.did = MidiSeen::Did::Drum;
            return;
        }
        if (controlNow.isNotEmpty() && from == controlNow)
        {
            controlSeen.store (juce::Time::getMillisecondCounterHiRes());
            isHit = controlReader.read (controls, m, hit) && ! learning;
            // the Helix's own snapshot or preset change (it says so): what it sends with it isn't a press either
            const double nowMs = juce::Time::getMillisecondCounterHiRes();
            if (changesDevice (m) && ! controls.uses (m)) deviceChangeMs.store (nowMs);
            // a control change just after a snapshot or preset change (Hedron's or the Helix's own): the Helix sending
            // its footswitch commands' values again, not a press (it would stop the song that just started)
            if (isHit && m.isController() && echoTime (nowMs, deviceChangeMs.load())) { isHit = false; seen.did = MidiSeen::Did::Echo; }
            // (the monitor: a pedal's control change that isn't a press, nor learnt nor an echo)
            if (! isHit && ! learning && seen.did == MidiSeen::Did::Nothing && controls.uses (m))
                seen.did = m.isController() ? MidiSeen::Did::Repeat : MidiSeen::Did::Release;
            // the light engine plays along: whatever isn't a foot switch command's or a sample pad's
            if (! learning && ! controls.uses (m) && ! (firesPad && notePad[(size_t) note].load() != 0))
            {
                const int size = m.getRawDataSize();
                const auto scope = liveFifo.write (1);
                if (size >= 1 && size <= 3 && scope.blockSize1 + scope.blockSize2 == 1)
                {
                    auto& e = liveEvents[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)];
                    e.size = (juce::uint8) size;
                    std::memcpy (e.data, m.getRawData(), (size_t) size);
                }
            }
            // a bouncing switch: the second press within a moment is the same press (it would stop what it just started)
            if (isHit && hit.down && controlReader.bounced (hit.control, juce::Time::getMillisecondCounterHiRes())) { seen.did = MidiSeen::Did::Bounce; return; }
        }
        // (the monitor: a foot switch command's message from another input, or with no input chosen for it)
        else if (! learning && seen.did == MidiSeen::Did::Nothing && controls.uses (m) && ControlTrigger::from (m).kind != ControlTrigger::Kind::None)
            seen.did = controlNow.isEmpty() && controls.input.isEmpty() ? MidiSeen::Did::NoInput : MidiSeen::Did::OtherInput;
        if (m.isNoteOn()) { lastNoteFrom = from; lastVelocity.store (m.getVelocity()); lastNoteIn.store (note); }
        if (! isHit && ! firesPad) return;
    }
    if (isHit)
    {
        seen.did = hit.down ? MidiSeen::Did::Command : MidiSeen::Did::Release;
        seen.control = hit.control;
        if (const int pad = (int) hit.control - (int) Control::Pad1; pad >= 0)
        {
            // a sample pad, at once (not by way of the window's thread)
            if (hit.down) player.triggerSample (pad);
            else if (padHolds[(size_t) pad].load()) player.stopSample (pad);
        }
        else if (hit.down)
            juce::MessageManager::callAsync ([safe = selfRef, c = hit.control]
            {
                if (safe != nullptr && safe->onControl) safe->onControl (c);
            });
        return;
    }
    const int entry = notePad[(size_t) note].load();
    if (entry == 0) return;
    const int pad = (entry & 0xffff) - 1;
    if (m.isNoteOn()) { player.triggerSample (pad); seen.did = MidiSeen::Did::Pad; seen.pad = pad; }
    else if ((entry & 0x10000) != 0) { player.stopSample (pad); seen.did = MidiSeen::Did::Release; }   // a hold pad plays while its note is held
}

int AppEngine::takeLastNoteIn (juce::String* from)
{
    const juce::ScopedLock sl (padLock);
    if (from != nullptr) *from = lastNoteFrom;
    return lastNoteIn.exchange (-1);
}

juce::String AppEngine::connectedOutput (const juce::String& saved) const
{
    const int at = matchMidiDevice (midiOutNames, saved);
    return at >= 0 ? midiOutNames[at] : juce::String();
}

juce::StringArray AppEngine::padInputs() const
{
    if (settings.padInputsChosen()) return settings.padInputs();
    const auto guess = guessPadInput (midiInNames);
    return guess.isEmpty() ? juce::StringArray() : juce::StringArray (guess);
}

void AppEngine::setPadInputs (const juce::StringArray& names)
{
    settings.setPadInputs (names);
    resolvePadInputs();
    sendChangeMessage();
}

void AppEngine::resolvePadInputs()
{
    juce::StringArray now;
    for (const auto& name : padInputs())
        if (const int at = matchMidiDevice (midiInNames, name); at >= 0) now.addIfNotAlreadyThere (midiInNames[at]);
    const juce::ScopedLock sl (padLock);
    padInputsNow = now;
    const int at = controls.input.isNotEmpty() ? matchMidiDevice (midiInNames, controls.input) : -1;
    controlNow = at >= 0 ? midiInNames[at] : juce::String();
}

ControlMap AppEngine::controlMap() const
{
    const juce::ScopedLock sl (padLock);
    return controls;
}

void AppEngine::setControlMap (const ControlMap& m)
{
    settings.setControlMap (m);
    {
        const juce::ScopedLock sl (padLock);
        controls = m;
    }
    resolvePadInputs();
    sendChangeMessage();
}

juce::String AppEngine::controlInputNow() const
{
    const juce::ScopedLock sl (padLock);
    return controlNow;
}

bool AppEngine::takeLastControlIn (ControlTrigger* what, juce::String* from)
{
    const juce::ScopedLock sl (padLock);
    if (! lastControlNew) return false;
    lastControlNew = false;
    if (what != nullptr) *what = lastControl;
    if (from != nullptr) *from = lastControlFrom;
    return true;
}

std::vector<LearnStep> AppEngine::takeControlsIn (juce::StringArray* from)
{
    const juce::ScopedLock sl (padLock);
    if (from != nullptr) *from = learnFrom;
    learnFrom.clear();
    return std::exchange (learnSteps, {});
}

void AppEngine::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // the interface's settings changed: remember them for next time. Not when another output is standing in for
    // the chosen interface (it was unplugged, or isn't switched on yet): that one stays the choice.
    if (onWantedDevice() && deviceName().isNotEmpty())
    {
        if (auto xml = manager.createStateXml()) settings.setDeviceState (xml.get());
    }
    // (per interface, also for one that stands in: each comes back as it was used)
    if (auto* device = manager.getCurrentAudioDevice())
    {
        const auto id = device->getTypeName() + "|" + device->getName();
        settings.setBufferFor (id, device->getCurrentBufferSizeSamples());
        settings.setRateFor (id, device->getCurrentSampleRate());
    }
    sendChangeMessage();
}

bool AppEngine::reopenChosen()
{
    for (auto* t : manager.getAvailableDeviceTypes())
    {
        if (t->getTypeName() != chosenType) continue;
        t->scanForDevices();
        if (! t->getDeviceNames (false).contains (chosenName)) return false;
        if (manager.getCurrentAudioDeviceType() != chosenType) manager.setCurrentAudioDeviceType (chosenType, true);
        auto setup = manager.getAudioDeviceSetup();
        setup.outputDeviceName = chosenName;
        applyInputs (setup);
        setup.useDefaultOutputChannels = true;
        applyRemembered (setup, chosenType, chosenName);
        if (const auto saved = settings.deviceState(); saved != nullptr && saved->getStringAttribute ("audioOutputDeviceName") == chosenName)
        {
            if (setup.sampleRate <= 0.0) setup.sampleRate = saved->getDoubleAttribute ("audioDeviceRate", 0.0);
            if (setup.bufferSize <= 0) setup.bufferSize = saved->getIntAttribute ("audioDeviceBufferSize", 0);
        }
        const auto error = manager.setAudioDeviceSetup (setup, true);
        if (error.isNotEmpty()) lastError = error;
        return error.isEmpty() && deviceName() == chosenName;
    }
    return false;
}

void AppEngine::watchDevice()
{
    // 1. the chosen interface is away and another output stands in (or none): go back as soon as it's there again.
    //    The set keeps its place and keeps playing through the change.
    if (chosenName.isNotEmpty() && deviceName() != chosenName)
    {
        stalledTicks = 0;
        // look for it 2 seconds after it went, then every 10 (an open that fails takes the stand-in output with it
        // for a moment, and some drivers take their time to say no)
        if (++awayTicks % 5 == 1 && reopenChosen())
        {
            awayTicks = 0;
            sendChangeMessage();
        }
        return;
    }
    awayTicks = 0;

    // 2. the interface is open but its callbacks stopped for 4 seconds (a driver that died without saying so, e.g.
    //    an ASIO box unplugged): close it and say so; from then on it's "away" and step 1 brings it back
    const auto now = callbacks.load (std::memory_order_relaxed);
    const bool open = manager.getCurrentAudioDevice() != nullptr;
    if (! open || now != callbacksSeen) { callbacksSeen = now; stalledTicks = 0; return; }
    if (++stalledTicks < 2) return;
    stalledTicks = 0;
    manager.closeAudioDevice();
    outputs.store (0);
    lastError = "it stopped answering (unplugged or switched off?)";
    sendChangeMessage();
}

void AppEngine::timerCallback()
{
    rescanMidi();
    watchDevice();
    // an interface that was plugged in: looked for every four seconds, and never while the set plays (asking the
    // drivers for their devices is not something to do mid-song)
    if (++lookTicks % 2 == 0 && ! player.isPlaying()) lookForInterfaces (false);
}

} // namespace sl::app
