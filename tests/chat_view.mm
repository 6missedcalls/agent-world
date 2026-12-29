#import <AppKit/AppKit.h>
#include "chat_view.hpp"
#include "chat_format.hpp"
#include "chat_image_fixture.hpp"
#include "chat_markdown_fixtures.hpp"
#include "transcript_fixture.hpp"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace agent_world;
namespace fs = std::filesystem;
namespace samples = agent_world::markdown::fixtures;

// Exercise the production ChatView and its actual NSTextView without a GLFW
// session, an active user clipboard, or a provider account.
@interface TestHost : NSObject
@property(strong) NSView* contentView;
@end
@implementation TestHost
- (BOOL)makeFirstResponder:(id)responder { (void)responder; return YES; }
@end
@interface ResizingHost : NSView
@property BOOL resizing;
@end
@implementation ResizingHost
- (BOOL)inLiveResize { return self.resizing; }
@end
static TestHost* host;
extern "C" void* GetWindowHandle() { return (__bridge void*)host; }

@interface TestClipboard : NSObject
@property(copy) NSString* text;
@property(copy) NSData* rich;
@end
@implementation TestClipboard
- (NSInteger)declareTypes:(NSArray*)types owner:(id)owner { (void)types; (void)owner; return 1; }
- (BOOL)setData:(NSData*)data forType:(NSString*)type {
    if (![type isEqual:NSPasteboardTypeRTF] && ![type containsString:@"Rich Text Format"]) return NO;
    self.rich = data;
    return YES;
}
- (BOOL)setString:(NSString*)text forType:(NSString*)type {
    if (![type isEqual:NSPasteboardTypeString] && ![type isEqual:@"NSStringPboardType"]) return NO;
    self.text = text;
    return YES;
}
@end

namespace {
void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
NSRange find(NSTextView* view, NSString* word) {
    auto range = [view.string rangeOfString:word];
    if (range.location == NSNotFound) throw std::runtime_error("Missing text: " + std::string(word.UTF8String));
    return range;
}
id attr(NSTextView* view, NSString* word, NSAttributedStringKey name) {
    return [view.textStorage attribute:name atIndex:find(view,word).location effectiveRange:nil];
}
NSParagraphStyle* paragraph(NSTextView* view, NSString* word) {
    return attr(view,word,NSParagraphStyleAttributeName);
}
NSRect line(NSTextView* view, NSString* word) {
    auto glyph = [view.layoutManager glyphIndexForCharacterAtIndex:find(view,word).location];
    return [view.layoutManager lineFragmentUsedRectForGlyphAtIndex:glyph effectiveRange:nil];
}

void snapshot(NSTextView* view, NSString* name) {
    auto lm = view.layoutManager;
    const auto width = std::ceil(view.frame.size.width);
    const auto height = std::ceil(NSMaxY([lm usedRectForTextContainer:view.textContainer])) + 24;
    auto rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr pixelsWide:width*2 pixelsHigh:height*2
        bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
        bytesPerRow:0 bitsPerPixel:0];
    rep = [rep bitmapImageRepByRetaggingWithColorSpace:NSColorSpace.sRGBColorSpace];
    rep.size = NSMakeSize(width,height);
    auto bitmap = [NSGraphicsContext graphicsContextWithBitmapImageRep:rep];
    auto cg = bitmap.CGContext;
    [NSGraphicsContext saveGraphicsState];
    CGContextTranslateCTM(cg,0,height);
    CGContextScaleCTM(cg,1,-1);
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:cg flipped:YES];
    [view.backgroundColor setFill];
    NSRectFill(NSMakeRect(0,0,width,height));
    const auto all = NSMakeRange(0,lm.numberOfGlyphs);
    [lm drawBackgroundForGlyphRange:all atPoint:NSMakePoint(12,12)];
    [lm drawGlyphsForGlyphRange:all atPoint:NSMakePoint(12,12)];
    [NSGraphicsContext restoreGraphicsState];
    // Attribute presence alone isn't enough. AppKit accepts some text block
    // styles without actually painting their backgrounds or borders.
    unsigned headers = 0, rules = 0, bars = 0, code = 0;
    for (NSInteger y = 0; y < rep.pixelsHigh; ++y) {
        auto* pixel = rep.bitmapData + y * rep.bytesPerRow;
        for (NSInteger x = 0; x < rep.pixelsWide; ++x, pixel += 4) {
            const unsigned rgb = (pixel[0] << 16) | (pixel[1] << 8) | pixel[2];
            headers += rgb == 0x39355B;
            rules += rgb == 0x615982;
            bars += rgb == 0x847CB0;
            code += rgb == 0x302D50;
        }
    }
    check(headers > 10000 && rules > width && bars > 150 && code > 10000, "missing painted Markdown decoration");
    auto* directory = std::getenv("AW_CHAT_SNAPSHOTS");
    if (!directory) return;
    NSString* path = [[NSString stringWithUTF8String:directory] stringByAppendingPathComponent:name];
    check([[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:path atomically:YES],
          "Snapshot write failed");
}

void geometry(NSTextView* view) {
    auto lm = view.layoutManager;
    [lm ensureLayoutForTextContainer:view.textContainer];
    const auto available = view.textContainer.containerSize.width;
    for (NSUInteger g = 0; g < lm.numberOfGlyphs;) {
        NSRange r;
        auto used = [lm lineFragmentUsedRectForGlyphAtIndex:g effectiveRange:&r];
        check(r.length && std::isfinite(used.origin.x) && NSMinX(used) >= -1 &&
              NSMaxX(used) <= available + 1, "glyphs overflow the text container");
        g = NSMaxRange(r);
    }
}

void verify(const fs::path& project) {
    fs::create_directories(project / "src");
    std::ofstream(project / "src/main.cpp") << "first\nsecond\nthird\n";
    std::ofstream(project / "sample.md") << samples::table;
    // Initialize ImageIO before creating the offscreen AppKit view.
    chat::fixtures::write_png(project/"image.png");
    unsigned budget = 1;
    auto image = chat::formatted(@"![Picture](image.png)",project,330,budget);
    check([image.string containsString:@"\uFFFC"], "test thumbnail failed to decode");
    host = [TestHost new];
    auto surface = [[ResizingHost alloc] initWithFrame:NSMakeRect(0,0,1200,850)];
    host.contentView = surface;
    ChatView chat;
    Character c;
    c.id = "1";
    c.project = project.string();
    c.messages = {{"You","**literal prompt**",false},
                  {"Pip",std::string(samples::table)+"\n\n"+std::string(samples::blocks)+"\n\n[Report](sample.md)",true}};
    auto present = [&](float panel, float height = 400) {
        // 18 point outer gutters plus a five point inset on each edge.
        chat.present(c,{10,10,panel-46,height},Font{});
        auto scroll = (NSScrollView*)host.contentView.subviews.firstObject;
        auto view = (NSTextView*)scroll.documentView;
        check(view && view.selectable && !view.editable && !scroll.hidden, "missing selectable native chat");
        geometry(view);
        return view;
    };
    // Narrowest side dock, minimum-size window, largest dock, floating
    // conversation and expanded panel, respectively.
    auto view = present(354);
    find(view,@"**literal prompt**");
    check(!view.enclosingScrollView.hasHorizontalScroller, "three ordinary columns should fit");
    auto table = (NSTextTableBlock*)paragraph(view,@"Feature").textBlocks.lastObject;
    check([table isKindOfClass:NSTextTableBlock.class] && table.table.numberOfColumns == 3, "not a native table");
    check(paragraph(view,@"Feature").alignment == NSTextAlignmentLeft &&
          paragraph(view,@"ready").alignment == NSTextAlignmentCenter &&
          paragraph(view,@"42").alignment == NSTextAlignmentRight, "alignment");
    check(NSMinY(line(view,@"Feature")) == NSMinY(line(view,@"Count")) &&
          NSMinX(line(view,@"Feature")) < NSMinX(line(view,@"State")) &&
          std::abs(NSMaxX(line(view,@"Count")) - NSMaxX(line(view,@"42"))) < 1, "column positions");
    auto wrapped = line(view,@"lastcharacter");
    check(wrapped.origin.y > line(view,@"averylong").origin.y && NSMaxY(wrapped) < NSMinY(line(view,@"Prose")),
          "long cell must wrap and push down the next row");
    auto traits = [&](NSString* word) {
        return [NSFontManager.sharedFontManager traitsOfFont:attr(view,word,NSFontAttributeName)];
    };
    check((traits(@"Feature") & NSBoldFontMask) && (traits(@"Apples") & NSBoldFontMask) &&
          (traits(@"ready") & NSItalicFontMask) && (traits(@"Docs") & NSBoldFontMask) &&
          (traits(@"Both") & NSBoldFontMask) && (traits(@"Both") & NSItalicFontMask), "inline traits");
    check(attr(view,@"42",NSStrikethroughStyleAttributeName) && attr(view,@"a|b",NSBackgroundColorAttributeName),
          "strike or code style");
    check(paragraph(view,@"Inner").firstLineHeadIndent > paragraph(view,@"Finished").firstLineHeadIndent &&
          paragraph(view,@"Finished").headIndent > paragraph(view,@"Finished").firstLineHeadIndent, "nested indents");
    check(paragraph(view,@"Nested").textBlocks.count && paragraph(view,@"int answer").textBlocks.count,
          "quote or code background missing");
    check(NSMinX(line(view,@"Nested")) > NSMinX(line(view,@"Quoted")) &&
          NSMinX(line(view,@"Quoted")) > NSMinX(line(view,@"Second")), "quote nesting did not render");
    check([attr(view,@"Docs",NSLinkAttributeName) isEqual:[NSURL URLWithString:@"https://example.org/help?q=1&b=2"]],
          "web link destination changed");
    const auto cells = NSUnionRange(find(view,@"Feature"),find(view,@"42"));
    view.selectedRange = cells;
    auto clipboard = [TestClipboard new];
    NSString* tsv = @"Feature\tState\tCount\nApples | pears\tready\t42";
    check([view writeSelectionToPasteboard:(NSPasteboard*)clipboard type:NSPasteboardTypeString] &&
          [clipboard.text isEqual:tsv], "TSV selection copy");
    clipboard.text = nil;
    check([view writeSelectionToPasteboard:(NSPasteboard*)clipboard types:view.writablePasteboardTypes] &&
          [clipboard.text isEqual:tsv] && clipboard.rich.length > 30, "native rich and plain copy");
    view.selectedRange = find(view,@"Apples");
    snapshot(view,@"compact.png");
    auto compactHeight = [view.layoutManager usedRectForTextContainer:view.textContainer].size.height;
    present(420,72);
    [view scrollRangeToVisible:find(view,@"Report")];
    check(NSIntersectsRect(view.visibleRect,NSOffsetRect(line(view,@"Report"),12,12)), "short viewport cannot reach end");
    present(440);
    present(600);
    present(840);
    auto wideHeight = [view.layoutManager usedRectForTextContainer:view.textContainer].size.height;
    check(wideHeight < compactHeight && NSEqualRanges(view.selectedRange,find(view,@"Apples")), "resize or selection");
    snapshot(view,@"expanded.png");
    auto click = [&](NSString* word) {
        id target = attr(view,word,NSLinkAttributeName);
        check(target && [view.delegate textView:view clickedOnLink:target atIndex:find(view,word).location], "link click");
        present(840);
        check(chat.previewing(), "preview did not open");
    };
    click(@"Source");
    check(attr(view,@"second",NSBackgroundColorAttributeName), "source line highlight missing");
    chat.back();
    present(840);
    check(NSEqualRanges(view.selectedRange,find(view,@"Apples")), "preview back lost selection");
    click(@"Report");
    check([paragraph(view,@"Count").textBlocks.lastObject isKindOfClass:NSTextTableBlock.class], "Markdown preview lost table");
    view.selectedRange = find(view,@"pending");
    present(440);
    check(NSEqualRanges(view.selectedRange,find(view,@"pending")), "preview selection lost on resize");
    chat.back();
    present(440);

    c.running = true;
    for (float panel : {354.f,840.f}) {
        present(panel);
        auto committed = paragraph(view,@"Apples").textBlocks.lastObject;
        for (std::size_t n = 0; n <= samples::stream.size(); ++n) {
            @autoreleasepool {
                c.progress = samples::stream.substr(0,n);
                present(panel);
                check(committed == paragraph(view,@"Apples").textBlocks.lastObject &&
                      NSEqualRanges(view.selectedRange,find(view,@"Apples")), "live update disturbed history");
                if (n > samples::stream.find("| :---"))
                    check([view.string rangeOfString:@"Count" options:NSBackwardsSearch].location >
                          find(view,@"Live").location, "live header lost mid-stream");
            }
        }
    }
    c.progress = std::string("Stable UTF-8 prefix ") + "\xf0\x9f";
    present(440);
    find(view,@"Stable UTF-8 prefix");
    c.progress += "\x90\xa6";
    present(440);
    find(view,@"🐦");
    c.progress = "| Item | Count |\n|:---|";
    present(440);
    view.selectedRange = [view.string rangeOfString:@"Count" options:NSBackwardsSearch];
    c.progress += "---:|\n|One|2|";
    present(440);
    check(NSEqualRanges(view.selectedRange,[view.string rangeOfString:@"Count" options:NSBackwardsSearch]),
          "live selection moved to a different message when a table resolved");
    c.running = false;
    present(440);
    find(view,@"Waiting");
    c.running = true;
    c.progress = "## Heading\n\n> **Quote**\n\n~~~\n" + std::string(280,'W') + "endofcode";
    present(440);
    check(NSMinY(line(view,@"endofcode")) > NSMinY(line(view,@"WWWW")), "unfinished long code did not wrap");
    check(!view.selectedRange.length, "unrelated text selected after provider changed the draft");
    c.progress = "# One\n## Two\n### Three\n#### Four\n##### Five\n###### Six\n\n"
                 "> Region | Status\n> ---|---\n> v1 | v2\n\n- Label | Price\n  ---|---\n  X | Y";
    present(440);
    CGFloat previous = CGFLOAT_MAX;
    for (NSString* text in @[@"One",@"Two",@"Three",@"Four",@"Five",@"Six"]) {
        NSFont* font = attr(view,text,NSFontAttributeName);
        check(font.pointSize < previous && (traits(text) & NSBoldFontMask), "heading sizes or weight");
        previous = font.pointSize;
    }
    find(view,@"•  Label");
    check(NSMinX(line(view,@"Region")) > NSMinX(line(view,@"Feature")), "nested table indent");
    c.progress = std::string(samples::wide);
    present(440);
    check(view.enclosingScrollView.hasHorizontalScroller && view.bounds.size.width > 600, "wide table inaccessible");
    check(NSMaxX(line(view,@"ten")) > 500, "last column disappeared");
    [view scrollPoint:NSMakePoint(view.frame.size.width,view.frame.size.height)];
    check(NSMaxX(view.visibleRect) >= NSMaxX(line(view,@"ten"))+12, "last column cannot scroll into view");
    auto retained = paragraph(view,@"Apples").textBlocks.lastObject;
    view.selectedRange = find(view,@"Apples");
    c.messages.append({"Pip",std::string(samples::stream),true});
    ++c.transcript_revision;
    c.progress.clear();
    c.running = false;
    present(440);
    check(!view.enclosingScrollView.hasHorizontalScroller && ![view.string containsString:@"Working"] &&
          [view.string containsString:@"Done"], "stream commit or width reset");
    check(retained == paragraph(view,@"Apples").textBlocks.lastObject &&
          NSEqualRanges(view.selectedRange,find(view,@"Apples")), "commit replaced selected history");
    c.messages.append({"Bee",std::string(samples::wide),true});
    c.messages.append({"You","**next question**",false});
    c.progress = "pending follow-up";
    c.transcript_revision += 2;
    present(440);
    check(find(view,@"ten").location < find(view,@"**next question**").location &&
          paragraph(view,@"Bee").paragraphSpacingBefore > 0, "batch append order or heading spacing");
    c.messages.append({"Bee","final follow-up",true});
    c.progress.clear();
    ++c.transcript_revision;
    present(440);
    check(view.enclosingScrollView.hasHorizontalScroller && ![view.string containsString:@"pending follow-up"] &&
          [view.string containsString:@"final follow-up"], "commit lost wide history or retained progress");
    replace_first(c, "corrected prompt");
    c.messages.append({"Pip","new reply",true});
    ++c.transcript_revision;
    present(440);
    check([view.string containsString:@"corrected prompt"] && ![view.string containsString:@"literal prompt"],
          "append reused changed history");
    replace_first(c, "recovered conversation");
    present(440);
    check([view.string containsString:@"recovered conversation"] && ![view.string containsString:@"corrected prompt"],
          "A local draft hid the received history at the same revision");
    remove_first(c);
    c.messages.append({"Pip","rotated reply",true});
    ++c.transcript_revision;
    present(440);
    check(![view.string containsString:@"corrected prompt"] && [view.string containsString:@"rotated reply"],
          "rolling history kept an evicted prompt");

    // The newest six attachments must win even when they arrive one at a time.
    c.messages = {};
    for (int i = 0; i < 7; ++i) {
        c.messages.append({"Pip","![Picture " + std::to_string(i) + "](image.png)",true});
        ++c.transcript_revision;
        present(440);
    }
    check([view.string componentsSeparatedByString:@"\uFFFC"].count == 7 &&
          find(view,@"\uFFFC").location > find(view,@"Picture 1").location, "newest thumbnail priority");
    // Attachment geometry changes on resize, while the six decoded images
    // remain identical. Check actual image identity instead of a timing threshold.
    std::string pictures;
    for (int i = 0; i < 6; ++i) {
        const auto file = "photo-" + std::to_string(i) + ".png";
        fs::copy_file(project/"image.png", project/file);
        pictures += "![Photo " + std::to_string(i) + "](" + file + ")\n\n";
    }
    c.messages = {{"Pip", pictures, true}};
    ++c.transcript_revision;
    auto attachments = [&]() {
        NSMutableArray<NSTextAttachment*>* found = [NSMutableArray array];
        [view.textStorage enumerateAttribute:NSAttachmentAttributeName inRange:NSMakeRange(0,view.string.length)
            options:0 usingBlock:^(id value, NSRange, BOOL*) { if (value) [found addObject:value]; }];
        return found;
    };
    present(354);
    auto first = attachments();
    check(first.count == 6 && first[0].image, "thumbnail fixture unavailable");
    surface.resizing = YES;
    unsigned layouts = 0;
    auto priorAttachment = first[0];
    for (int delta = 1; delta <= 24; ++delta) {
        present(354 + delta);
        auto current = attachments();
        check(current.count == 6, "lost thumbnails during live resize");
        for (NSUInteger i = 0; i < 6; ++i)
            check(first[i].image == current[i].image, "unchanged thumbnail decoded again during resize");
        layouts += current[0] != priorAttachment;
        priorAttachment = current[0];
    }
    check(layouts > 0 && layouts < 8, "live resize failed to coalesce one-point width changes");
    surface.resizing = NO;
    present(378);
    const auto exact = attachments()[0];
    check(exact.bounds.size.width == first[0].bounds.size.width + 24 && first[0].image == exact.image,
          "resize did not finish at the exact attachment width");
    fs::last_write_time(project/"photo-0.png", fs::last_write_time(project/"photo-0.png") - std::chrono::seconds(5));
    chat::fixtures::write_png(project/"photo-1.png");
    present(379);
    auto changed = attachments();
    check(changed.count == 6 && changed[0].image != first[0].image && changed[1].image != first[1].image &&
          changed[2].image == first[2].image, "stale thumbnail after modification or atomic replacement");
    click(@"Photo 0");
    const auto large = attachments()[0].image;
    present(500);
    check(large != changed[0].image && large == attachments()[0].image,
          "preview reused the low-resolution thumbnail or decoded on every resize");
    chat.back();
    present(440);
    fs::remove(project/"photo-0.png");
    present(441);
    check(attachments().count == 5, "deleted image remained visible after reformat");
    // Large conversations should lay out a recent page. Check the actual
    // visible line as well as the backing text when rolling at the cap.
    c.id = "full";
    c.messages = {};
    for (int i = 0; i < 79; ++i)
        c.messages.append({"Pip","Entry " + std::to_string(i) + " 🐝 " + std::string(450,'a'),true});
    c.messages.append({"Pip", std::string(samples::table), true});
    ++c.transcript_revision;
    present(440);
    auto lastTable = paragraph(view,@"Apples").textBlocks.lastObject;
    check(![view.string containsString:@"Entry 0 "],"long history rendered all offscreen messages");
    for (int i = 0; i < 12; ++i) {
        c.messages.append({"Bee","New arrival " + std::to_string(i),true});
        ++c.transcript_revision;
        present(440);
        auto newest = [NSString stringWithFormat:@"New arrival %d", i];
        check(NSIntersectsRect(view.visibleRect,NSOffsetRect(line(view,newest),12,12)) &&
              lastTable == paragraph(view,@"Apples").textBlocks.lastObject,
              "rolling history lost latest reply or recreated a retained table");
    }
    view.selectedRange = find(view,@"Apples");
    [view scrollPoint:NSZeroPoint];
    const auto before = view.string.length;
    present(440);
    check(view.string.length > before && NSEqualRanges(view.selectedRange,find(view,@"Apples")) &&
          view.visibleRect.origin.y > 0, "scrolling back lost selection or did not load older replies");
    [view selectAll:nil];
    check(view.selectedRange.length == view.string.length && [view.string containsString:@"Entry 12 "] &&
          ![view.string containsString:@"Entry 11 "] && [view.string containsString:@"New arrival 11"],
          "select all missed older replies or included an evicted message");
    view.selectedRange = find(view,@"Entry 40 ");
    [view scrollRangeToVisible:view.selectedRange];
    c.messages.append({"Bee","batch one",true});
    c.messages.append({"Bee","batch two",true});
    c.transcript_revision += 2;
    present(440);
    check(NSEqualRanges(view.selectedRange,find(view,@"Entry 40 ")) &&
          NSIntersectsRect(view.visibleRect,NSOffsetRect(line(view,@"Entry 40 "),12,12)) &&
          ![view.string containsString:@"Entry 13 "],"batch rollover disturbed the reader");
    c.id = "different";
    c.messages = {{"You","new conversation",false}};
    present(440);
    [view selectAll:nil];
    check(![view.string containsString:@"Entry"] && [view.string containsString:@"new conversation"],
          "old history crossed conversations");
    chat.hide();
    check(view.enclosingScrollView.hidden, "hide failed");
    std::cout << "Native chat at 354/420/440/600/840 points, selection, pasteboard, preview clicks and "
              << 2*(samples::stream.size()+1) << " streaming layouts passed (" << compactHeight << " -> " << wideHeight << " pt)\n";
}
}  // namespace

int main() {
    @autoreleasepool {
        const auto project = fs::temp_directory_path()/NSUUID.UUID.UUIDString.UTF8String;
        try { verify(project); }
        catch (const std::exception& e) {
            fs::remove_all(project);
            std::cerr << e.what() << '\n';
            return 1;
        }
        fs::remove_all(project);
    }
}
