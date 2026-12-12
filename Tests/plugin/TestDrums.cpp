// A made-up drum plugin for the click-through scripts (Tests/ui/drumplugin.txt): a kick on note 36 at its main outputs, a
// snare on 38 at its second pair, each with two sounds in turn. Note 100 crashes it, note 101 hangs it, note 102 holds
// up its sound for four seconds (as a sampler loading an instrument). What it's "set to"
// is how many notes it played. Not part of Hedron.
#include <juce_audio_utils/juce_audio_utils.h>

class TestDrums final : public juce::AudioProcessor
{
public:
    TestDrums() : AudioProcessor (BusesProperties().withOutput ("Main", juce::AudioChannelSet::stereo(), true).withOutput ("Snare", juce::AudioChannelSet::stereo(), true)) {}
    const juce::String getName() const override { return "TestDrums"; }
    void prepareToPlay (double sr, int) override { rate = sr; }
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& midi) override
    {
        b.clear();
        for (const auto m : midi)
        {
            const auto msg = m.getMessage();
            if (! msg.isNoteOn()) continue;
            const int note = msg.getNoteNumber();
            if (note == 100) { volatile int* nothing = nullptr; *nothing = 1; }
            if (note == 101) for (;;) juce::Thread::sleep (1000);
            if (note == 102) { juce::Thread::sleep (4000); continue; }   // (an instrument loading)
            ++played;
            auto& v = voices[note == 38 ? 1 : 0];
            v = { -m.samplePosition, (played % 2) == 0 ? 60.0 : 75.0, msg.getFloatVelocity() };
        }
        for (int n = 0; n < 2; ++n)
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                auto& v = voices[n];
                const int at = v.pos++;
                if (at < 0 || at > rate * 0.2) continue;
                const float s = v.level * 0.8f * (float) (std::sin (6.283 * v.pitch * (n + 1) * at / rate) * std::exp (-12.0 * at / rate));
                for (int c = 2 * n; c < 2 * n + 2 && c < b.getNumChannels(); ++c) b.addSample (c, i, s);
            }
    }
    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor (*this); }
    bool hasEditor() const override { return true; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.2; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& m) override { const auto t = "played " + juce::String (played.load()); m.replaceAll (t.toRawUTF8(), t.getNumBytesAsUTF8()); }
    void setStateInformation (const void* d, int n) override { played = juce::String::fromUTF8 ((const char*) d, n).getTrailingIntValue(); }

private:
    struct Voice { int pos = 1 << 24; double pitch = 60.0; float level = 0.0f; };
    Voice voices[2];
    std::atomic<int> played { 0 };
    double rate = 48000.0;
};
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TestDrums(); }
