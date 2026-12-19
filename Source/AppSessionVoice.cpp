#include "AppSession.h"

// "Record the voice": the spoken cues' words in the band's own voice, from the mic, all in one take (VoiceTake.h cuts
// it at the pauses). The recordings go in the voice folder's Recorded folder and win over the computer's voice.

namespace sl::app
{

std::vector<CueWord> AppSession::voiceItems()
{
    auto s = set();
    s.cues.folder.clear();
    // no voice folder at all: every word the cues say is "missing", so this lists the count's numbers really used
    std::vector<juce::String> used;
    planCues (s, juce::File(), &used);
    std::vector<CueWord> out;
    for (const auto& w : cueWords (s))
    {
        const bool number = juce::StringArray { "one", "two", "three", "four", "five", "six", "seven", "eight" }.contains (w.stem);
        if (number && std::find (used.begin(), used.end(), w.stem) == used.end()) continue;
        out.push_back (w);
    }
    return out;
}

juce::File AppSession::recordedVoiceFile (const juce::String& stem)
{
    const auto dir = voiceFolder().getChildFile (kRecordedVoiceFolder);
    for (auto* ext : { ".wav", ".aiff", ".aif", ".mp3", ".flac", ".ogg" })
        if (const auto f = dir.getChildFile (stem + ext); f.existsAsFile()) return f;
    return {};
}

bool AppSession::startVoiceTake (int from, bool single, juce::String& why)
{
    why.clear();
    if (voiceTaking()) { why = "A take is running."; return false; }
    if (set().cues.folder.isEmpty() && setVoiceFolder() == juce::File())
    {
        why = set().file == juce::File() ? juce::String ("Save the set first: the recordings are kept in its folder, so they go along with it.")
                                         : juce::String ("The set's folder can't be written to (a locked card?): the recordings have nowhere to go.");
        return false;
    }
    if (isPlaying()) { why = "Stop the set first."; return false; }
    const auto items = voiceItems();
    if (! juce::isPositiveAndBelow (from, (int) items.size())) { why = "Nothing to record: the cues say no words (switch on Song names or the count)."; return false; }
    const double rate = engine.sampleRate();
    if (rate <= 0.0) { why = "No audio interface is open: pick one in Setup."; return false; }
    if (engine.numInputs() <= 0)
    {
        updateInputs();
        why = engine.inputsOfInterface() == 0 ? juce::String ("The audio interface has no inputs: plug the mic into one that has.")
                                              : juce::String ("The interface's inputs are opening: try again in a moment.");
        return false;
    }
    int input = settings.voiceInput();
    if (! juce::isPositiveAndBelow (input, engine.numInputs())) input = 0;
    voiceSplit = std::make_unique<VoiceSplitter> (rate);
    voiceWords.assign (items.begin() + from, single ? items.begin() + from + 1 : items.end());
    voiceFrom = from;
    voiceSingle = single;
    voiceFed = false;
    voiceTakeSaid.clear();
    engine.listenToVoiceInput (input);
    sendChangeMessage();
    return true;
}

int AppSession::voiceTakeNow() const
{
    if (voiceSplit == nullptr) return -1;
    const int n = (int) voiceSplit->cuts (false).size();
    if (voiceSingle) return n >= 1 ? -1 : voiceFrom;
    return n >= (int) voiceWords.size() ? -1 : voiceFrom + n;
}

void AppSession::pollVoiceTake()
{
    if (voiceSplit == nullptr) return;
    std::vector<float> buffer (8192);
    for (;;)
    {
        const int n = engine.readVoiceInput (buffer.data(), (int) buffer.size());
        if (n <= 0) break;
        if (! voiceFed) voiceSplit->add (buffer.data(), n);
    }
    // over by itself: every word asked for has been said, and it's quiet again (or it has gone on for 15 minutes)
    const int pieces = (int) voiceSplit->cuts (false).size();
    const double quiet = voiceSplit->quietAtEnd();
    if ((voiceSingle && pieces >= 1 && quiet >= 1.2) || (! voiceSingle && pieces >= (int) voiceWords.size() && quiet >= 1.0)
        || voiceSplit->seconds() > 15.0 * 60.0)
        stopVoiceTake();
}

void AppSession::feedVoiceTake (const std::vector<float>& sound)
{
    if (voiceSplit == nullptr) return;
    if (! voiceFed) { voiceSplit->clear(); voiceFed = true; }
    voiceSplit->add (sound.data(), (int) sound.size());
}

void AppSession::cancelVoiceTake()
{
    engine.listenToVoiceInput (-1);
    voiceSplit.reset();
    sendChangeMessage();
}

void AppSession::stopVoiceTake()
{
    if (voiceSplit == nullptr) return;
    {
        std::vector<float> buffer (8192);
        for (int n; (n = engine.readVoiceInput (buffer.data(), (int) buffer.size())) > 0;)
            if (! voiceFed) voiceSplit->add (buffer.data(), n);
    }
    engine.listenToVoiceInput (-1);
    const auto take = std::move (voiceSplit);
    const auto cuts = take->cuts (true);
    const double rate = take->sampleRate();
    const auto dir = voiceFolder().getChildFile (kRecordedVoiceFolder);
    int saved = 0;
    juce::String error;
    auto save = [&] (const CueWord& w, VoiceCut cut)
    {
        const auto piece = cleanVoicePiece (take->audio(), cut, rate);
        if (piece.empty()) return;
        // (one recorded before under another kind of file goes: the new one is the word's recording)
        for (auto* ext : { ".aiff", ".aif", ".mp3", ".flac", ".ogg" }) dir.getChildFile (w.stem + ext).deleteFile();
        juce::String why;
        if (writeVoiceFile (dir.getChildFile (w.stem + ".wav"), piece, rate, why)) ++saved;
        else if (error.isEmpty()) error = why;
    };
    const auto words = voiceWords;
    const int asked = (int) words.size(), heard = (int) cuts.size();
    if (voiceSingle)
    {
        // one word: all of it, from its first sound to its last (a name with a pause in it stays whole)
        if (heard > 0) save (words.front(), { cuts.front().start, cuts.back().end });
    }
    else
        for (int i = 0; i < juce::jmin (asked, heard); ++i) save (words[(size_t) i], cuts[(size_t) i]);

    juce::String said;
    if (heard == 0) said = "Nothing was heard: is the mic on the input picked above, and turned up?";
    else if (voiceSingle) said = saved > 0 ? "\"" + words.front().text + "\" is recorded." : juce::String();
    else if (heard == asked) said = "Recorded " + juce::String (saved) + (saved == 1 ? " word" : " words") + ", each given to its word in order. Listen to them below: Again records one of them again.";
    else if (heard < asked)
        said = "Heard " + juce::String (heard) + (heard == 1 ? " piece" : " pieces") + " for " + juce::String (asked) + " words: the first " + juce::String (saved)
             + " are saved, the rest aren't recorded yet (Again records one at a time, or Record all from there).";
    else
        said = "Heard " + juce::String (heard) + " pieces for " + juce::String (asked) + " words: the first " + juce::String (saved) + " are saved, the "
             + juce::String (heard - asked) + " after them were left out. If a word went to the wrong song (a cough counts as a word), record it again.";
    if (heard > 0 && take->loudest() < -40.0f) said << " It was very quiet: turn the mic up a little.";
    if (error.isNotEmpty()) said = "Couldn't save the recording: " + error;
    voiceTakeSaid = said.trim();
    pushSet();   // the player picks up the recordings
    sendChangeMessage();
}

void AppSession::removeRecordedVoice (const juce::String& stem)
{
    const auto dir = voiceFolder().getChildFile (kRecordedVoiceFolder);
    for (auto* ext : { ".wav", ".aiff", ".aif", ".mp3", ".flac", ".ogg" })
        if (const auto f = dir.getChildFile (stem + ext); f.existsAsFile())
            if (! f.moveToTrash()) f.deleteFile();
    voiceFailed.removeString (stem);
    pushSet();
    makeVoices();   // the computer's voice says it again
    sendChangeMessage();
}

} // namespace sl::app
