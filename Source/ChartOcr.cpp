// The chart reader's text recognition, the parts every computer shares, and Windows and Linux.
// The Mac's is in ChartOcrMac.mm (Apple's Vision). Nothing leaves the computer.

#include "ChartOcr.h"

namespace sl
{

namespace ocr
{

void addLine (std::vector<OcrLine>& out, const std::vector<Word>& words, float angle)
{
    if (words.empty()) return;
    // the line's typical letter height: a gap of more than about two letters is a new cell
    std::vector<float> heights;
    for (const auto& w : words) heights.push_back (w.box.getHeight());
    std::sort (heights.begin(), heights.end());
    const float h = juce::jmax (1.0f, heights[heights.size() / 2]);

    OcrLine cur;
    float confSum = 0.0f;
    int count = 0;
    auto flush = [&]
    {
        if (count == 0) return;
        cur.text = cur.text.trim();
        cur.confidence = confSum / (float) count;
        cur.angle = angle;
        out.push_back (cur);
        cur = {};
        confSum = 0.0f;
        count = 0;
    };
    for (size_t i = 0; i < words.size(); ++i)
    {
        const auto& w = words[i];
        if (count > 0 && w.box.getX() - cur.box.getRight() > 1.6f * h) flush();
        cur.box = count == 0 ? w.box : cur.box.getUnion (w.box);
        cur.text << (count == 0 ? "" : " ") << w.text;
        confSum += w.confidence;
        ++count;
    }
    flush();
}

std::vector<OcrLine> fromTesseractTsv (const juce::String& tsv)
{
    // level page_num block_num par_num line_num word_num left top width height conf text
    std::vector<OcrLine> out;
    std::vector<Word> words;
    juce::String lineKey;
    for (const auto& row : juce::StringArray::fromLines (tsv))
    {
        const auto f = juce::StringArray::fromTokens (row, "\t", "");
        if (f.size() < 12 || f[0] != "5") continue;           // words only (and not the header)
        const auto text = f[11].trim();
        if (text.isEmpty()) continue;
        const auto key = f[1] + "/" + f[2] + "/" + f[3] + "/" + f[4];
        if (key != lineKey) { addLine (out, words); words.clear(); lineKey = key; }
        words.push_back ({ text, { f[6].getFloatValue(), f[7].getFloatValue(), f[8].getFloatValue(), f[9].getFloatValue() },
                           juce::jlimit (0.0f, 1.0f, f[10].getFloatValue() / 100.0f) });
    }
    addLine (out, words);
    return out;
}

/** Windows' OCR reads a 0 beside a digit as the letter O, and splits "10CH" into "1" and "OCH": put them back. */
static void fixWindowsZeros (std::vector<Word>& words)
{
    auto isDigit = [] (juce::juce_wchar c) { return c >= '0' && c <= '9'; };
    for (auto& w : words)
    {
        auto t = w.text;
        if (! t.containsAnyOf ("0123456789")) continue;
        for (int i = 0; i < t.length(); ++i)
            if ((t[i] == 'O' || t[i] == 'o') && ((i > 0 && isDigit (t[i - 1])) || (i + 1 < t.length() && isDigit (t[i + 1]))))
                t = t.replaceSection (i, 1, "0");
        w.text = t;
    }
    for (size_t i = 0; i + 1 < words.size(); ++i)
    {
        auto& a = words[i];
        const auto& b = words[i + 1];
        const auto tail = b.text.trimCharactersAtStart ("Oo");
        const int zeros = b.text.length() - tail.length();
        const float gap = b.box.getX() - a.box.getRight();
        if (a.text.containsOnly ("0123456789") && zeros > 0 && tail.equalsIgnoreCase ("CH") && gap < a.box.getHeight())
        {
            a.text = a.text + juce::String::repeatedString ("0", zeros) + tail;
            a.box = a.box.getUnion (b.box);
            words.erase (words.begin() + (long) i + 1);
        }
    }
}

std::vector<OcrLine> fromWindowsJson (const juce::String& json, int& width, int& height, juce::String& error)
{
    std::vector<OcrLine> out;
    const auto v = juce::JSON::parse (json);
    if (! v.isObject())
    {
        error = "Windows couldn't read the picture: " + (json.trim().isEmpty() ? juce::String ("no answer from its text recognition") : json.trim().substring (0, 300));
        return out;
    }
    if (v["error"].toString() == "not a picture") { error = "This isn't a picture Windows can open. Use a photo (JPG, PNG) or a screenshot."; return out; }
    if (v["error"].toString().isNotEmpty()) { error = "Windows couldn't read the picture: " + v["error"].toString(); return out; }
    width = (int) v["width"];
    height = (int) v["height"];
    const float angle = juce::degreesToRadians ((float) (double) v["angle"]);
    if (auto* lines = v["lines"].getArray())
        for (const auto& l : *lines)
        {
            std::vector<Word> words;
            if (auto* ws = l["words"].getArray())
                for (const auto& w : *ws)
                    words.push_back ({ w["t"].toString(), { (float) (double) w["x"], (float) (double) w["y"], (float) (double) w["w"], (float) (double) w["h"] }, 1.0f });
            fixWindowsZeros (words);
            addLine (out, words, angle);
        }
    return out;
}

} // namespace ocr

#if ! JUCE_MAC

juce::String chartFileWildcard() { return "*.jpg;*.jpeg;*.png;*.heic;*.heif;*.tif;*.tiff;*.bmp;*.gif"; }
bool chartReaderReadsPdf() { return false; }

namespace
{
    /** What a child process prints, read as it comes (a long answer mustn't fill the pipe). */
    juce::String runAndRead (juce::ChildProcess& p, int timeoutMs, const std::function<bool()>& stop)
    {
        juce::MemoryOutputStream text;
        char buffer[4096];
        const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
        for (;;)
        {
            const int n = p.readProcessOutput (buffer, (int) sizeof (buffer));
            if (n > 0) { text.write (buffer, (size_t) n); continue; }
            if (! p.isRunning()) break;
            if ((stop && stop()) || juce::Time::getMillisecondCounter() > until) { p.kill(); break; }
            juce::Thread::sleep (20);
        }
        return text.toString();
    }

    juce::Image loadPicture (const juce::File& file, float& scale)
    {
        auto img = juce::ImageFileFormat::loadFrom (file);
        scale = 1.0f;
        if (img.isValid() && juce::jmax (img.getWidth(), img.getHeight()) > 1800)
        {
            scale = 1800.0f / (float) juce::jmax (img.getWidth(), img.getHeight());
            img = img.rescaled (juce::roundToInt ((float) img.getWidth() * scale), juce::roundToInt ((float) img.getHeight() * scale));
        }
        return img;
    }
}

 #if JUCE_WINDOWS
// Tried on Windows 11 (25H2): Windows 10 and 11 have text recognition built in
// (Windows.Media.Ocr, the same as the Photos app); Windows PowerShell 5.1 can reach it through its WinRT types.
// The script opens the picture, reads it in English (else German, else the user's own language) and prints the
// lines' words with their boxes as JSON. Any problem comes back as {"error": "..."}.
static juce::String windowsOcrScript (const juce::File& file)
{
    auto quote = [] (const juce::String& s) { return "'" + s.replace ("'", "''") + "'"; };
    juce::String s;
    s << "$ErrorActionPreference = 'Stop'\n"
         "$ProgressPreference = 'SilentlyContinue'\n"
         "[Console]::OutputEncoding = [System.Text.Encoding]::UTF8\n"
         "try {\n"
         "  Add-Type -AssemblyName System.Runtime.WindowsRuntime\n"
         "  $null = [Windows.Storage.StorageFile, Windows.Storage, ContentType = WindowsRuntime]\n"
         "  $null = [Windows.Storage.Streams.IRandomAccessStream, Windows.Storage.Streams, ContentType = WindowsRuntime]\n"
         "  $null = [Windows.Graphics.Imaging.BitmapDecoder, Windows.Foundation, ContentType = WindowsRuntime]\n"
         "  $null = [Windows.Graphics.Imaging.SoftwareBitmap, Windows.Foundation, ContentType = WindowsRuntime]\n"
         "  $null = [Windows.Media.Ocr.OcrEngine, Windows.Foundation, ContentType = WindowsRuntime]\n"
         "  $null = [Windows.Globalization.Language, Windows.Foundation, ContentType = WindowsRuntime]\n"
         "  $asTask = ([System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object { $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1' })[0]\n"
         "  function Await($op, [Type]$type) { $t = $asTask.MakeGenericMethod($type).Invoke($null, @($op)); $null = $t.Wait(-1); $t.Result }\n"
         "  $file = Await ([Windows.Storage.StorageFile]::GetFileFromPathAsync(" << quote (file.getFullPathName()) << ")) ([Windows.Storage.StorageFile])\n"
         "  $stream = Await ($file.OpenAsync([Windows.Storage.FileAccessMode]::Read)) ([Windows.Storage.Streams.IRandomAccessStream])\n"
         "  try { $decoder = Await ([Windows.Graphics.Imaging.BitmapDecoder]::CreateAsync($stream)) ([Windows.Graphics.Imaging.BitmapDecoder]) }\n"
         "  catch { @{ error = 'not a picture' } | ConvertTo-Json -Compress; return }\n"
         // the OCR takes at most MaxImageDimension pixels across (a phone photo is bigger): scaled down, turned upright.
         // A small picture is scaled up twice: Windows' OCR misses short words ("1") in letters about 15 pixels high.
         "  $max = [double][Windows.Media.Ocr.OcrEngine]::MaxImageDimension\n"
         "  $w = [double]$decoder.OrientedPixelWidth; $h = [double]$decoder.OrientedPixelHeight\n"
         "  $transform = New-Object Windows.Graphics.Imaging.BitmapTransform\n"
         "  $s = 1.0; if ($w -gt $max -or $h -gt $max) { $s = $max / [Math]::Max($w, $h) } elseif ([Math]::Max($w, $h) -lt 1600) { $s = [Math]::Min(2.0, $max / [Math]::Max($w, $h)) }\n"
         "  if ($s -ne 1.0) { $transform.ScaledWidth = [uint32][Math]::Floor($decoder.PixelWidth * $s); $transform.ScaledHeight = [uint32][Math]::Floor($decoder.PixelHeight * $s); $transform.InterpolationMode = [Windows.Graphics.Imaging.BitmapInterpolationMode]::Fant }\n"
         "  $bitmap = Await ($decoder.GetSoftwareBitmapAsync([Windows.Graphics.Imaging.BitmapPixelFormat]::Bgra8, [Windows.Graphics.Imaging.BitmapAlphaMode]::Premultiplied, $transform, [Windows.Graphics.Imaging.ExifOrientationMode]::RespectExifOrientation, [Windows.Graphics.Imaging.ColorManagementMode]::DoNotColorManage)) ([Windows.Graphics.Imaging.SoftwareBitmap])\n"
         "  $engine = $null\n"
         "  foreach ($tag in @('en-US', 'en-GB', 'de-DE')) { $lang = New-Object Windows.Globalization.Language $tag; if ([Windows.Media.Ocr.OcrEngine]::IsLanguageSupported($lang)) { $engine = [Windows.Media.Ocr.OcrEngine]::TryCreateFromLanguage($lang); break } }\n"
         "  if ($engine -eq $null) { $engine = [Windows.Media.Ocr.OcrEngine]::TryCreateFromUserProfileLanguages() }\n"
         "  if ($engine -eq $null) { throw 'Windows has no text recognition language installed (Settings > Time & language > Language: add English with its optical character recognition).' }\n"
         "  $result = Await ($engine.RecognizeAsync($bitmap)) ([Windows.Media.Ocr.OcrResult])\n"
         "  $lines = @()\n"
         "  foreach ($l in $result.Lines) { $words = @(); foreach ($w in $l.Words) { $r = $w.BoundingRect; $words += @{ t = $w.Text; x = $r.X; y = $r.Y; w = $r.Width; h = $r.Height } }; $lines += @{ words = $words } }\n"
         "  $angle = 0; if ($result.TextAngle -ne $null) { $angle = [double]$result.TextAngle }\n"
         "  @{ width = $bitmap.PixelWidth; height = $bitmap.PixelHeight; angle = $angle; lines = $lines } | ConvertTo-Json -Depth 6 -Compress\n"
         "} catch { @{ error = $_.Exception.Message } | ConvertTo-Json -Compress }\n";
    return s;
}
 #endif

std::vector<OcrPage> readChart (const juce::File& file, juce::String& error, int, std::function<bool()> stop)
{
    std::vector<OcrPage> pages;
    error.clear();
    if (! file.existsAsFile()) { error = "The file isn't there any more."; return pages; }
    OcrPage page;
    page.picture = loadPicture (file, page.pictureScale);

 #if JUCE_WINDOWS
    // -EncodedCommand: the script as UTF-16 in base64, so no path or quote can break the command line
    const auto script = windowsOcrScript (file);
    juce::MemoryOutputStream utf16;
    for (auto p = script.getCharPointer(); ! p.isEmpty(); ++p)
    {
        const auto c = (juce::uint32) *p;
        if (c >= 0x10000) { const auto v = c - 0x10000; utf16.writeShort ((short) (0xd800 + (v >> 10))); utf16.writeShort ((short) (0xdc00 + (v & 0x3ff))); }
        else utf16.writeShort ((short) c);
    }
    // stdout only: with -EncodedCommand PowerShell writes its other streams to stderr as "#< CLIXML" (the WinRT
    // types' loading progress), which would land in front of the JSON
    juce::ChildProcess p;
    if (! p.start (juce::StringArray { "powershell", "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-EncodedCommand",
                                       juce::Base64::toBase64 (utf16.getData(), utf16.getDataSize()) }, juce::ChildProcess::wantStdOut))
    {
        error = "Windows couldn't read the picture: PowerShell didn't start.";
        return pages;
    }
    const auto answer = runAndRead (p, 60000, stop);
    page.lines = ocr::fromWindowsJson (answer, page.width, page.height, error);
 #else
    // Linux: the tesseract command, if it's installed (English and German where both are there)
    juce::ChildProcess probe;
    if (! probe.start ("tesseract --list-langs"))
    {
        error = "Reading a chart needs the free text recognition program tesseract. Install it (e.g. sudo apt install "
                "tesseract-ocr tesseract-ocr-deu) and try again.";
        return pages;
    }
    const auto langs = runAndRead (probe, 10000, stop);
    juce::String lang = "eng";
    if (langs.contains ("deu")) lang = langs.contains ("eng") ? "eng+deu" : "deu";
    juce::ChildProcess p;
    if (! p.start (juce::StringArray { "tesseract", file.getFullPathName(), "-", "-l", lang, "--psm", "11", "tsv" }))
    {
        error = "tesseract didn't start.";
        return pages;
    }
    const auto tsv = runAndRead (p, 120000, stop);
    page.lines = ocr::fromTesseractTsv (tsv);
    if (page.lines.empty() && ! tsv.contains ("level\t")) { error = "tesseract couldn't read this picture (it can't open HEIC: use a JPG or PNG)."; return pages; }
    if (page.picture.isValid()) { page.width = juce::roundToInt ((float) page.picture.getWidth() / page.pictureScale); page.height = juce::roundToInt ((float) page.picture.getHeight() / page.pictureScale); }
 #endif
    if (error.isNotEmpty()) return pages;
    if (page.width <= 0 && page.picture.isValid()) { page.width = page.picture.getWidth(); page.height = page.picture.getHeight(); }
    if (page.picture.isValid() && page.width > 0) page.pictureScale = (float) page.picture.getWidth() / (float) page.width;
    pages.push_back (std::move (page));
    return pages;
}

#endif

} // namespace sl
