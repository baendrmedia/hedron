// The chart reader's text recognition on the Mac: Apple's Vision framework (VNRecognizeTextRequest), all on the
// computer. ImageIO opens the picture (so an iPhone's HEIC works, turned upright from its EXIF), CoreGraphics
// draws a PDF's pages. See ChartOcr.h.

#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#import <CoreGraphics/CoreGraphics.h>
#import <Vision/Vision.h>

#include "ChartOcr.h"

namespace sl
{

namespace
{
    /** A CGImage as a JUCE image (premultiplied ARGB, the bytes in the order JUCE keeps them), at most maxSide. */
    juce::Image toJuceImage (CGImageRef cg, int maxSide, float& scale)
    {
        const auto w = (int) CGImageGetWidth (cg), h = (int) CGImageGetHeight (cg);
        scale = juce::jmin (1.0f, (float) maxSide / (float) juce::jmax (1, juce::jmax (w, h)));
        const int pw = juce::jmax (1, juce::roundToInt ((float) w * scale)), ph = juce::jmax (1, juce::roundToInt ((float) h * scale));
        juce::Image img (juce::Image::ARGB, pw, ph, true, juce::SoftwareImageType());
        {
            const juce::Image::BitmapData bits (img, juce::Image::BitmapData::writeOnly);
            CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
            CGContextRef ctx = CGBitmapContextCreate (bits.data, (size_t) pw, (size_t) ph, 8, (size_t) bits.lineStride, space,
                                                      (uint32_t) kCGImageAlphaPremultipliedFirst | (uint32_t) kCGBitmapByteOrder32Little);
            CGColorSpaceRelease (space);
            if (ctx != nullptr)
            {
                CGContextSetInterpolationQuality (ctx, kCGInterpolationHigh);
                CGContextDrawImage (ctx, CGRectMake (0, 0, pw, ph), cg);
                CGContextRelease (ctx);
            }
        }
        return img;
    }

    /** One page of a PDF drawn on white, the longer side about `side` pixels (about 200 dpi for A4). */
    CGImageRef drawPdfPage (CGPDFPageRef page, int side)
    {
        CGRect box = CGPDFPageGetBoxRect (page, kCGPDFCropBox);
        const int rot = ((CGPDFPageGetRotationAngle (page) % 360) + 360) % 360;
        double pw = box.size.width, ph = box.size.height;
        if (rot == 90 || rot == 270) std::swap (pw, ph);
        const double s = (double) side / juce::jmax (1.0, juce::jmax (pw, ph));
        const int w = juce::jmax (1, (int) std::lround (pw * s)), h = juce::jmax (1, (int) std::lround (ph * s));
        CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
        CGContextRef ctx = CGBitmapContextCreate (nullptr, (size_t) w, (size_t) h, 8, 0, space, (uint32_t) kCGImageAlphaNoneSkipLast);
        CGColorSpaceRelease (space);
        if (ctx == nullptr) return nullptr;
        CGContextSetRGBFillColor (ctx, 1, 1, 1, 1);
        CGContextFillRect (ctx, CGRectMake (0, 0, w, h));
        CGContextScaleCTM (ctx, (CGFloat) s, (CGFloat) s);
        // (the drawing transform turns the page upright; it only ever shrinks, so the scale comes first)
        CGContextConcatCTM (ctx, CGPDFPageGetDrawingTransform (page, kCGPDFCropBox, CGRectMake (0, 0, pw, ph), 0, true));
        CGContextDrawPDFPage (ctx, page);
        CGImageRef img = CGBitmapContextCreateImage (ctx);
        CGContextRelease (ctx);
        return img;
    }

    /** A copy `factor` times the size (drawn smoothly), for small print. */
    CGImageRef scaled (CGImageRef cg, double factor)
    {
        const auto w = (size_t) std::lround ((double) CGImageGetWidth (cg) * factor), h = (size_t) std::lround ((double) CGImageGetHeight (cg) * factor);
        CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
        CGContextRef ctx = CGBitmapContextCreate (nullptr, w, h, 8, 0, space, (uint32_t) kCGImageAlphaNoneSkipLast);
        CGColorSpaceRelease (space);
        if (ctx == nullptr) return nullptr;
        CGContextSetInterpolationQuality (ctx, kCGInterpolationHigh);
        CGContextDrawImage (ctx, CGRectMake (0, 0, (CGFloat) w, (CGFloat) h), cg);
        CGImageRef img = CGBitmapContextCreateImage (ctx);
        CGContextRelease (ctx);
        return img;
    }

    /** Vision's lines on one picture, in its pixels from the top left; each line split at wide gaps (cells).
        revision: 0 = the system's newest. */
    std::vector<OcrLine> recogniseWith (CGImageRef cg, NSUInteger revision, juce::String& error)
    {
        std::vector<OcrLine> out;
        const double W = (double) CGImageGetWidth (cg), H = (double) CGImageGetHeight (cg);
        VNRecognizeTextRequest* request = [[VNRecognizeTextRequest alloc] init];
        if (revision != 0) request.revision = revision;
        request.recognitionLevel = VNRequestTextRecognitionLevelAccurate;
        request.usesLanguageCorrection = YES;
        // small print on a whole page photographed from afar still counts
        request.minimumTextHeight = 0.0f;
        NSMutableArray<NSString*>* languages = [NSMutableArray array];
        NSArray<NSString*>* supported = [request supportedRecognitionLanguagesAndReturnError: nil];
        for (NSString* l in @[ @"en-US", @"de-DE" ])
            if (supported == nil || [supported containsObject: l]) [languages addObject: l];
        if ([languages count] > 0) request.recognitionLanguages = languages;

        VNImageRequestHandler* handler = [[VNImageRequestHandler alloc] initWithCGImage: cg options: @{}];
        NSError* problem = nil;
        if (! [handler performRequests: @[ request ] error: &problem])
        {
            error = "The Mac couldn't read the picture: " + juce::String::fromUTF8 (problem != nil ? [[problem localizedDescription] UTF8String] : "unknown problem");
            [handler release];
            [request release];
            return out;
        }

        auto toPixels = [W, H] (CGRect r)   // Vision: normalised, from the bottom left
        {
            return juce::Rectangle<float> ((float) (r.origin.x * W), (float) ((1.0 - r.origin.y - r.size.height) * H),
                                           (float) (r.size.width * W), (float) (r.size.height * H));
        };

        for (VNRecognizedTextObservation* o in request.results)
        {
            VNRecognizedText* best = [[o topCandidates: 1] firstObject];
            if (best == nil) continue;
            const juce::String text = juce::String::fromUTF8 ([best.string UTF8String]);
            const float angle = (float) std::atan2 (-(o.topRight.y - o.topLeft.y) * H, (o.topRight.x - o.topLeft.x) * W);

            // the words' own boxes, so a table row Vision read as one line comes back cell by cell
            std::vector<ocr::Word> words;
            NSString* s = best.string;
            const NSUInteger n = [s length];
            NSUInteger i = 0;
            bool wordBoxesOk = true;
            while (i < n)
            {
                while (i < n && [[NSCharacterSet whitespaceCharacterSet] characterIsMember: [s characterAtIndex: i]]) ++i;
                const NSUInteger start = i;
                while (i < n && ! [[NSCharacterSet whitespaceCharacterSet] characterIsMember: [s characterAtIndex: i]]) ++i;
                if (i == start) break;
                NSError* e = nil;
                VNRectangleObservation* wb = [best boundingBoxForRange: NSMakeRange (start, i - start) error: &e];
                if (wb == nil) { wordBoxesOk = false; break; }
                words.push_back ({ juce::String::fromUTF8 ([[s substringWithRange: NSMakeRange (start, i - start)] UTF8String]),
                                   toPixels (wb.boundingBox), (float) best.confidence });
            }
            if (wordBoxesOk && ! words.empty())
                ocr::addLine (out, words, angle);
            else
                out.push_back ({ text, toPixels (o.boundingBox), angle, (float) best.confidence });
        }
        [handler release];
        [request release];
        return out;
    }

    /** The newest recogniser reads words best, the older one (revision 2) lone digits in a table's cells, which
        the newest often drops (and reads 3 as a Cyrillic Ze): both, the older one's lines where the newest has none. */
    std::vector<OcrLine> recognise (CGImageRef cg, juce::String& error)
    {
        if (@available (macOS 13.0, *))
        {
            auto lines = recogniseWith (cg, VNRecognizeTextRequestRevision3, error);
            if (error.isNotEmpty()) return lines;
            // (the older one reads small print better on a bigger copy of a small picture: up to three times)
            juce::String ignored;
            const double longest = (double) juce::jmax (CGImageGetWidth (cg), CGImageGetHeight (cg));
            const double up = juce::jlimit (1.0, 3.0, 3200.0 / juce::jmax (1.0, longest));
            CGImageRef bigger = up > 1.2 ? scaled (cg, up) : nullptr;
            auto older = recogniseWith (bigger != nullptr ? bigger : cg, VNRecognizeTextRequestRevision2, ignored);
            if (bigger != nullptr)
            {
                CGImageRelease (bigger);
                for (auto& o : older) o.box = o.box / (float) up;
            }
            const auto newest = lines.size();
            for (const auto& o : older)
            {
                bool covered = false;
                for (size_t i = 0; i < newest && ! covered; ++i)
                {
                    const auto overlap = lines[i].box.getIntersection (o.box);
                    covered = overlap.getWidth() * overlap.getHeight() > 0.3f * juce::jmin (o.box.getWidth() * o.box.getHeight(), lines[i].box.getWidth() * lines[i].box.getHeight());
                }
                if (! covered) lines.push_back (o);
            }
            return lines;
        }
        return recogniseWith (cg, 0, error);
    }
}

juce::String chartFileWildcard() { return "*.jpg;*.jpeg;*.png;*.heic;*.heif;*.tif;*.tiff;*.bmp;*.gif;*.pdf"; }
bool chartReaderReadsPdf() { return true; }

static std::vector<OcrPage> readChartUnguarded (const juce::File& file, juce::String& error, int maxPages, const std::function<bool()>& stop)
{
    std::vector<OcrPage> pages;

    @autoreleasepool
    {
        NSString* path = [NSString stringWithUTF8String: file.getFullPathName().toRawUTF8()];
        if (path == nil) { error = "Hedron couldn't open this file."; return pages; }
        NSURL* url = [NSURL fileURLWithPath: path];

        auto addPage = [&pages, &error] (CGImageRef cg)
        {
            OcrPage p;
            p.width = (int) CGImageGetWidth (cg);
            p.height = (int) CGImageGetHeight (cg);
            p.picture = toJuceImage (cg, 1800, p.pictureScale);
            p.lines = recognise (cg, error);
            pages.push_back (std::move (p));
        };

        if (file.hasFileExtension ("pdf"))
        {
            CGPDFDocumentRef doc = CGPDFDocumentCreateWithURL ((CFURLRef) url);
            if (doc == nullptr) { error = "The Mac couldn't open this PDF."; return pages; }
            const int count = juce::jmin ((int) CGPDFDocumentGetNumberOfPages (doc), juce::jmax (1, maxPages));
            for (int i = 1; i <= count && error.isEmpty(); ++i)
            {
                if (stop && stop()) break;
                @autoreleasepool
                {
                    if (CGPDFPageRef page = CGPDFDocumentGetPage (doc, (size_t) i))
                        if (CGImageRef img = drawPdfPage (page, 2400)) { addPage (img); CGImageRelease (img); }
                }
            }
            CGPDFDocumentRelease (doc);
            if (pages.empty() && error.isEmpty()) error = "This PDF has no pages Hedron could draw.";
            return pages;
        }

        CGImageSourceRef source = CGImageSourceCreateWithURL ((CFURLRef) url, nullptr);
        if (source == nullptr || CGImageSourceGetCount (source) == 0)
        {
            if (source != nullptr) CFRelease (source);
            error = "This isn't a picture the Mac can open. Use a photo (JPG, PNG, HEIC) or a screenshot.";
            return pages;
        }
        // upright (an iPhone photo's EXIF turn applied), at most 4096 pixels across: plenty for the text
        NSDictionary* options = @{ (id) kCGImageSourceCreateThumbnailFromImageAlways: @YES,
                                   (id) kCGImageSourceCreateThumbnailWithTransform: @YES,
                                   (id) kCGImageSourceThumbnailMaxPixelSize: @4096 };
        CGImageRef img = CGImageSourceCreateThumbnailAtIndex (source, 0, (CFDictionaryRef) options);
        CFRelease (source);
        if (img == nullptr) { error = "The Mac couldn't open this picture."; return pages; }
        addPage (img);
        CGImageRelease (img);
    }
    return pages;
}

std::vector<OcrPage> readChart (const juce::File& file, juce::String& error, int maxPages, std::function<bool()> stop)
{
    error.clear();
    if (! file.existsAsFile()) { error = "The file isn't there any more (a picture dragged from a screenshot tool may be gone once it's dropped: save it first)."; return {}; }
    {
        // a folder macOS guards (Downloads, Desktop, Documents) Hedron wasn't allowed into
        juce::FileInputStream in (file);
        if (in.failedToOpen())
        {
            error = "Hedron isn't allowed to read this file. Allow Hedron in System Settings > Privacy & Security > Files and Folders, "
                    "or move the picture to another folder.";
            return {};
        }
    }
    // Vision and ImageIO may throw on an odd file: a message, never a crash
    @try
    {
        return readChartUnguarded (file, error, maxPages, stop);
    }
    @catch (NSException* e)
    {
        error = "The Mac couldn't read the picture: " + juce::String::fromUTF8 (e.reason != nil ? [e.reason UTF8String] : "unknown problem");
        return {};
    }
}

} // namespace sl
