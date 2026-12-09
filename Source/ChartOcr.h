#pragma once

#include <juce_graphics/juce_graphics.h>
#include <functional>
#include <vector>

namespace sl
{

/** Reading the text in a photo of a light's DMX chart, offline, with what the computer has: Apple's Vision on the
    Mac, Windows' own OCR (Windows.Media.Ocr, through PowerShell) on Windows, the `tesseract` command on Linux.
    Nothing is sent anywhere. ChartParse.h works out the channels from what comes back. */

/** One piece of text the OCR found: a line, or the part of a line between two wide gaps (a table's cell). */
struct OcrLine
{
    juce::String text;
    juce::Rectangle<float> box;   // in the picture's pixels, from its top left
    float angle = 0.0f;           // the text's slope in radians (positive: falling to the right), 0 if not known
    float confidence = 1.0f;      // 0..1
};

/** A picture, or one page of a PDF, and the text on it. */
struct OcrPage
{
    std::vector<OcrLine> lines;
    juce::Image picture;          // to show (a smaller copy for big photos; boxes are scaled by pictureScale)
    float pictureScale = 1.0f;    // picture pixels per OCR pixel
    int width = 0, height = 0;    // the OCR's pixels
};

/** The files the chart reader takes (for a file chooser): pictures, and PDFs where the system can read them. */
juce::String chartFileWildcard();
bool chartReaderReadsPdf();

/** Reads the text of a picture (jpg, png, heic, tiff, bmp...) or of a PDF's pages (Mac only, up to maxPages).
    Slow (a second or more a page): call it away from the message thread. stop() is asked between pages.
    On failure the result is empty and error says why, in plain words. */
std::vector<OcrPage> readChart (const juce::File&, juce::String& error, int maxPages = 30,
                                std::function<bool()> stop = {});

/** One picture's lines (the first page of a PDF). */
inline std::vector<OcrLine> readChartImage (const juce::File& f, juce::String& error)
{
    auto pages = readChart (f, error, 1);
    return pages.empty() ? std::vector<OcrLine>() : std::move (pages.front().lines);
}

namespace ocr
{
    /** A word with its box, as Windows' OCR and tesseract give them. */
    struct Word { juce::String text; juce::Rectangle<float> box; float confidence = 1.0f; };

    /** Words of one line of text to OcrLines: a new piece starts where the gap to the next word is wide (a new
        table cell), so a row read as one line still comes back cell by cell. */
    void addLine (std::vector<OcrLine>& out, const std::vector<Word>& words, float angle = 0.0f);

    /** tesseract's `tsv` output to lines. */
    std::vector<OcrLine> fromTesseractTsv (const juce::String& tsv);

    /** The Windows script's JSON to lines. width/height get the picture's size. */
    std::vector<OcrLine> fromWindowsJson (const juce::String& json, int& width, int& height, juce::String& error);
}

} // namespace sl
