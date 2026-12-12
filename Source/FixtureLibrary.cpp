#include "FixtureLibrary.h"

namespace sl::ui
{

namespace
{
    constexpr const char* treeUrl = "https://api.github.com/repos/OpenLightingProject/open-fixture-library/git/trees/master?recursive=1";
    constexpr const char* rawBase = "https://raw.githubusercontent.com/OpenLightingProject/open-fixture-library/master/";

    juce::String fetch (const juce::String& url)
    {
        int status = 0;
        auto options = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                           .withConnectionTimeoutMs (10000)
                           .withStatusCode (&status)
                           .withExtraHeaders ("User-Agent: Hedron");
        std::unique_ptr<juce::InputStream> in (juce::URL (url).createInputStream (options));
        if (in == nullptr || status >= 400) return {};
        return in->readEntireStreamAsString();
    }

    /** The library built into Hedron (Open Fixture Library, MIT licence): works without internet. */
    juce::ZipFile& builtIn()
    {
        static juce::ZipFile zip (new juce::MemoryInputStream (BinaryData::fixturelibrary_zip, (size_t) BinaryData::fixturelibrary_zipSize, false), true);
        return zip;
    }

    juce::String builtInFile (const juce::String& name)
    {
        auto& zip = builtIn();
        if (auto* e = zip.getEntry (name))
            if (std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (*e)); in != nullptr)
                return in->readEntireStreamAsString();
        return {};
    }

    juce::String readable (const juce::String& fileName)
    {
        // "mini-moving-head-lm70s" -> "Mini Moving Head Lm70s" (the real name comes with the fixture's file)
        auto words = juce::StringArray::fromTokens (fileName, "-", "");
        for (auto& w : words) w = w.substring (0, 1).toUpperCase() + w.substring (1);
        return words.joinIntoString (" ");
    }
}

juce::File FixtureLibrary::cacheDir()
{
    auto d = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                 .getChildFile (juce::SystemStats::getOperatingSystemType() & juce::SystemStats::MacOSX ? "Application Support/Hedron/Fixture library" : "Hedron/Fixture library");
    d.createDirectory();
    return d;
}

void FixtureLibrary::open (std::function<void (const FixtureType&, const juce::StringArray&)> onUse)
{
    auto* lib = new FixtureLibrary();
    lib->onUse = std::move (onUse);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (lib);
    o.dialogTitle = "Fixture library";
    o.dialogBackgroundColour = colours::bg;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();
}

FixtureLibrary::FixtureLibrary()
{
    styleHeading (title, "Fixture library");
    status.setFont (fonts::mono (13.0f));
    status.setColour (juce::Label::textColourId, colours::dim);
    status.setText ("Loading the list...", juce::dontSendNotification);
    fixtureTitle.setFont (fonts::display (24.0f));
    preview.setFont (fonts::mono (13.0f));
    preview.setJustificationType (juce::Justification::topLeft);
    preview.setText ("Search for the maker or the model, then pick a light.\n\nThe library is open-fixture-library.org, "
                     "a free collection made by lighting people (MIT licence), built into Hedron: it works without internet. "
                     "Cheap lights are often sold under many names: if yours "
                     "isn't there, make the type by hand from the manual's DMX chart.", juce::dontSendNotification);

    search.setTextToShowWhenEmpty ("Search: maker or model, e.g. \"stairville par\" or \"moving head\"", colours::dim);
    search.onTextChange = [this] { filter(); };
    list.setRowHeight (28);
    mode.onChange = [this] { showMode(); };
    useButton.setEnabled (false);
    useButton.onClick = [this]
    {
        if (fixture.isVoid()) return;
        juce::StringArray notes;
        const auto t = ofl::toFixtureType (fixture, juce::jmax (0, mode.getSelectedItemIndex()), fixtureManufacturer, &notes);
        if (onUse) onUse (t, notes);
        if (auto* dw = findParentComponentOfClass<juce::DialogWindow>()) dw->exitModalState (1);
    };
    cancelButton.onClick = [this] { if (auto* dw = findParentComponentOfClass<juce::DialogWindow>()) dw->exitModalState (0); };

    for (juce::Component* c : { (juce::Component*) &title, (juce::Component*) &status, (juce::Component*) &search, (juce::Component*) &list,
                                (juce::Component*) &fixtureTitle, (juce::Component*) &mode, (juce::Component*) &preview,
                                (juce::Component*) &useButton, (juce::Component*) &cancelButton })
        addAndMakeVisible (c);

    setSize (900, 600);
    loadIndex();
}

FixtureLibrary::~FixtureLibrary() { *alive = false; }

void FixtureLibrary::loadIndex()
{
    juce::Component::SafePointer<FixtureLibrary> safe (this);
    auto stillHere = alive;
    juce::Thread::launch ([safe, stillHere]
    {
        juce::String about;
        auto entries = readIndex (about);
        juce::MessageManager::callAsync ([safe, stillHere, entries, about]
        {
            if (! *stillHere || safe == nullptr) return;
            safe->all = entries;
            safe->status.setText (about, juce::dontSendNotification);
            safe->filter();
            safe->search.grabKeyboardFocus();
        });
    });
}

std::vector<FixtureLibrary::Entry> FixtureLibrary::readIndex (juce::String& about)
{
    {
        // the built-in library first: no internet needed
        juce::StringArray keys;
        for (int i = 0; i < builtIn().getNumEntries(); ++i)
        {
            const auto name = builtIn().getEntry (i)->filename.replaceCharacter ('\\', '/');
            if (name.endsWith (".json") && name.containsChar ('/'))
                keys.add (name.dropLastCharacters (5));
        }
        const auto version = builtInFile ("VERSION.txt").trim();
        juce::String makers = builtInFile ("manufacturers.json");

        // lights added online since this Hedron was built (fetched before, or now, at most every two weeks)
        auto dir = cacheDir();
        auto indexFile = dir.getChildFile ("index.json"), makersFile = dir.getChildFile ("manufacturers.json");
        const bool fresh = indexFile.existsAsFile()
                        && indexFile.getLastModificationTime() > juce::Time::getCurrentTime() - juce::RelativeTime::days (14);
        if (! fresh)
        {
            const auto tree = juce::JSON::parse (fetch (treeUrl));
            juce::Array<juce::var> online;
            if (auto* arr = tree["tree"].getArray())
                for (auto& e : *arr)
                {
                    const auto path = e["path"].toString();
                    if (path.startsWith ("fixtures/") && path.endsWith (".json") && path.retainCharacters ("/").length() == 2)
                        online.add (path.fromFirstOccurrenceOf ("fixtures/", false, false).dropLastCharacters (5));
                }
            if (! online.isEmpty())
            {
                indexFile.replaceWithText (juce::JSON::toString (juce::var (online)));
                const auto m = fetch (juce::String (rawBase) + "fixtures/manufacturers.json");
                if (m.isNotEmpty()) makersFile.replaceWithText (m);
            }
        }
        int added = 0;
        const auto cached = juce::JSON::parse (indexFile.loadFileAsString());   // keep it alive while reading its array
        if (auto* arr = cached.getArray())
            for (auto& k : *arr)
                if (! keys.contains (k.toString())) { keys.add (k.toString()); ++added; }
        if (makersFile.existsAsFile()) makers = makersFile.loadFileAsString();

        std::vector<Entry> entries;
        const auto mv = juce::JSON::parse (makers);
        keys.sort (true);
        for (auto& key : keys)
        {
            const auto man = key.upToFirstOccurrenceOf ("/", false, false);
            const auto manName = mv[juce::Identifier (man)]["name"].toString();
            entries.push_back ({ key, manName.isNotEmpty() ? manName : readable (man), readable (key.fromFirstOccurrenceOf ("/", false, false)) });
        }

        about = juce::String ((int) entries.size()) + " lights (built in, library of " + version + ")"
                + (added > 0 ? ", " + juce::String (added) + " newer ones online" : juce::String());
        return entries;
    }
}

void FixtureLibrary::filter()
{
    auto words = juce::StringArray::fromTokens (search.getText().toLowerCase(), " ", "");
    words.removeEmptyStrings();
    shown.clear();
    for (auto& e : all)
    {
        const auto hay = (e.manufacturer + " " + e.model + " " + e.key).toLowerCase();
        bool ok = true;
        for (auto& w : words) ok = ok && hay.contains (w);
        if (ok) shown.push_back (e);
    }
    list.updateContent();
    list.repaint();
}

void FixtureLibrary::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (! juce::isPositiveAndBelow (row, (int) shown.size())) return;
    if (selected) fillPad (g, juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (1.0f), colours::accent);
    auto& e = shown[(size_t) row];
    g.setFont (fonts::mono (14.0f));
    g.setColour (selected ? colours::ink : colours::dim);
    g.drawText (e.manufacturer, 8, 0, w / 3, h, juce::Justification::centredLeft);
    g.setColour (selected ? colours::ink : colours::text);
    g.drawText (e.model, w / 3 + 8, 0, w - w / 3 - 12, h, juce::Justification::centredLeft);
}

void FixtureLibrary::selectedRowsChanged (int row)
{
    if (juce::isPositiveAndBelow (row, (int) shown.size()))
        loadFixture (shown[(size_t) row]);
}

void FixtureLibrary::loadFixture (const Entry& e)
{
    fixture = juce::var();
    useButton.setEnabled (false);
    mode.clear (juce::dontSendNotification);
    fixtureTitle.setText (e.manufacturer + "  " + e.model, juce::dontSendNotification);
    preview.setText ("Loading...", juce::dontSendNotification);

    juce::Component::SafePointer<FixtureLibrary> safe (this);
    auto stillHere = alive;
    juce::Thread::launch ([safe, stillHere, e]
    {
        const auto json = readFixture (e);
        juce::MessageManager::callAsync ([safe, stillHere, json, e]
        {
            if (! *stillHere || safe == nullptr) return;
            if (! json.isObject())
            {
                safe->preview.setText ("Couldn't load this light (no internet?).", juce::dontSendNotification);
                return;
            }
            safe->fixture = json;
            safe->fixtureManufacturer = e.manufacturer;
            safe->fixtureTitle.setText (e.manufacturer + "  " + json["name"].toString(), juce::dontSendNotification);
            int id = 1;
            for (auto& m : ofl::modes (json))
                safe->mode.addItem (m.name + "  (" + juce::String (m.channels) + " channels)", id++);
            safe->mode.setSelectedItemIndex (0, juce::sendNotificationSync);
            safe->useButton.setEnabled (true);
        });
    });
}

juce::var FixtureLibrary::readFixture (const Entry& e)
{
    auto file = cacheDir().getChildFile (e.key + ".json");
    juce::String text = file.loadFileAsString();
    if (text.isEmpty()) text = builtInFile (e.key + ".json");
    if (text.isEmpty())
    {
        text = fetch (juce::String (rawBase) + "fixtures/" + e.key + ".json");
        if (text.isNotEmpty()) { file.getParentDirectory().createDirectory(); file.replaceWithText (text); }
    }
    return juce::JSON::parse (text);
}

void FixtureLibrary::showMode()
{
    if (fixture.isVoid()) return;
    juce::StringArray notes;
    const auto t = ofl::toFixtureType (fixture, juce::jmax (0, mode.getSelectedItemIndex()), fixtureManufacturer, &notes);
    juce::String text;
    text << "Set the light to this mode in its menu. Channels:\n";
    for (size_t i = 0; i < t.channels.size(); ++i)
        text << "  Ch " << (int) i + 1 << "  " << kindName (t.channels[i]) << "\n";
    if (! notes.isEmpty())
        text << "\nCheck:\n  " << notes.joinIntoString ("\n  ") << "\n";
    preview.setText (text, juce::dontSendNotification);
}

void FixtureLibrary::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg);
    auto r = getLocalBounds().reduced (10);
    paintPanel (g, r.removeFromLeft (r.getWidth() / 2 - 5));
    r.removeFromLeft (10);
    paintPanel (g, r);
}

void FixtureLibrary::resized()
{
    auto r = getLocalBounds().reduced (10);
    auto left = r.removeFromLeft (r.getWidth() / 2 - 5).reduced (12);
    r.removeFromLeft (10);
    auto right = r.reduced (12);

    title.setBounds (left.removeFromTop (26));
    search.setBounds (left.removeFromTop (30));
    left.removeFromTop (4);
    status.setBounds (left.removeFromBottom (20));
    list.setBounds (left);

    fixtureTitle.setBounds (right.removeFromTop (30));
    mode.setBounds (right.removeFromTop (28));
    right.removeFromTop (8);
    auto buttons = right.removeFromBottom (34);
    useButton.setBounds (buttons.removeFromRight (130).reduced (2));
    cancelButton.setBounds (buttons.removeFromRight (100).reduced (2));
    preview.setBounds (right);
}

} // namespace sl::ui
