#import <AppKit/AppKit.h>

#include "chat_view.hpp"
#include "chat_format.hpp"
#include "chat_history.hpp"

#include <algorithm>
#include <cmath>

using agent_world::chat::color;

namespace {
NSString* string(const std::string& value) {
    // A provider chunk may end in the middle of a UTF-8 scalar. Keep the
    // complete prefix visible until the next update supplies its final bytes.
    for (std::size_t drop = 0; drop <= std::min<std::size_t>(3,value.size()); ++drop) {
        auto result = [[NSString alloc] initWithBytes:value.data() length:value.size()-drop
                                           encoding:NSUTF8StringEncoding];
        if (result) return result;
    }
    return @"";
}
}

// A text view can be the first responder while GLFW owns the window. Keep
// edit commands local and pass send/back to the game on its next input tick.
@interface AWChatText : NSTextView <NSTextViewDelegate>
@property(nonatomic) BOOL escapePressed;
@property(nonatomic, copy) void (^beforeSelectAll)(void);
@property(nonatomic, strong) NSURL* requestedFile;
@end

@implementation AWChatText
- (void)selectAll:(id)sender {
    if (self.beforeSelectAll) self.beforeSelectAll();
    [super selectAll:sender];
}
- (BOOL)writeSelectionToPasteboard:(NSPasteboard*)board type:(NSPasteboardType)type {
    // NSTextView still advertises the legacy NSStringPboardType for Cmd+C
    // on some macOS releases, even when a direct request uses the newer UTI.
    const bool plain = [type isEqual:NSPasteboardTypeString] || [type isEqual:@"NSStringPboardType"];
    if (plain && self.selectedRanges.count == 1 && self.selectedRange.length)
        return [board setString:agent_world::chat::copy_text(self.textStorage,self.selectedRange) forType:type];
    return [super writeSelectionToPasteboard:board type:type];
}
- (void)keyDown:(NSEvent*)event {
    if (event.keyCode == 53 && !self.hasMarkedText) {
        self.escapePressed = YES;
        return;
    }
    // Native selection owns the copy shortcuts. Return typing to the game
    // composer, including the key that moved focus.
    if (!(event.modifierFlags & NSEventModifierFlagFunction)) {
        NSView* host = self.window.contentView;
        [self.window makeFirstResponder:host];
        [host keyDown:event];
        return;
    }
    [super keyDown:event];
}
- (BOOL)performKeyEquivalent:(NSEvent*)event {
    if (self.window.firstResponder == self && (event.modifierFlags & NSEventModifierFlagCommand)) {
        NSString* key = event.charactersIgnoringModifiers.lowercaseString;
        if ([key isEqual:@"a"]) { [self selectAll:nil]; return YES; }
        if ([key isEqual:@"c"]) { [self copy:nil]; return YES; }
    }
    return [super performKeyEquivalent:event];
}
- (BOOL)textView:(NSTextView*)view clickedOnLink:(id)link atIndex:(NSUInteger)index {
    (void)view; (void)index;
    if (![link isKindOfClass:NSURL.class]) return YES;
    NSURL* url = link;
    if (url.isFileURL) self.requestedFile = url;
    else if (([url.scheme.lowercaseString isEqual:@"https"] || [url.scheme.lowercaseString isEqual:@"http"])
             && url.host.length) [NSWorkspace.sharedWorkspace openURL:url];
    return YES;
}
@end

namespace agent_world {
namespace {

NSScrollView* surface(AWChatText* text) {
    auto scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(0,0,300,100)];
    scroll.borderType = NSNoBorder;
    scroll.hasVerticalScroller = YES;
    scroll.autohidesScrollers = YES;
    scroll.scrollerStyle = NSScrollerStyleOverlay;
    scroll.scrollerKnobStyle = NSScrollerKnobStyleLight;
    scroll.backgroundColor = color(0x1D1A3A);
    text.frame = scroll.bounds;
    text.minSize = NSMakeSize(0,0);
    text.maxSize = NSMakeSize(CGFLOAT_MAX,CGFLOAT_MAX);
    text.verticallyResizable = YES;
    text.horizontallyResizable = NO;
    text.autoresizingMask = NSViewNotSizable;
    text.textContainer.containerSize = NSMakeSize(300,CGFLOAT_MAX);
    text.textContainer.widthTracksTextView = YES;
    text.textContainer.lineFragmentPadding = 0;
    text.textContainerInset = NSMakeSize(12,12);
    text.backgroundColor = scroll.backgroundColor;
    text.insertionPointColor = color(0xFFC661);
    text.editable = NO;
    text.selectable = YES;
    text.richText = YES;
    text.importsGraphics = NO;
    text.allowsUndo = NO;
    text.automaticQuoteSubstitutionEnabled = NO;
    text.automaticDashSubstitutionEnabled = NO;
    text.automaticTextReplacementEnabled = NO;
    text.automaticLinkDetectionEnabled = NO;
    text.font = [NSFont systemFontOfSize:14.5];
    text.textColor = color(0xF3F0FF);
    text.selectedTextAttributes = @{NSBackgroundColorAttributeName:color(0x58508C),
                                    NSForegroundColorAttributeName:NSColor.whiteColor};
    text.linkTextAttributes = @{NSForegroundColorAttributeName:color(0x83EBDE),
                                NSCursorAttributeName:NSCursor.pointingHandCursor};
    text.delegate = text;
    [text setAccessibilityLabel:@"Character conversation"];
    scroll.documentView = text;
    return scroll;
}

void place(NSScrollView* scroll, NSView* host, Rectangle area) {
    if (area.width < 1 || area.height < 1) {
        scroll.hidden = YES;
        return;
    }
    if (!scroll.superview) [host addSubview:scroll];
    const CGFloat y = host.flipped ? area.y : host.bounds.size.height - area.y-area.height;
    const NSRect frame = NSMakeRect(std::round(area.x),std::round(y),std::floor(area.width),std::floor(area.height));
    if (!NSEqualRects(scroll.frame,frame)) scroll.frame = frame;
    scroll.hidden = NO;
}

void heading(NSMutableAttributedString* content, NSString* title, unsigned rgb, bool afterHistory = false) {
    auto style = [NSMutableParagraphStyle new];
    style.paragraphSpacingBefore = content.length || afterHistory ? 13 : 0;
    style.paragraphSpacing = 5;
    [content appendAttributedString:[[NSAttributedString alloc] initWithString:[title stringByAppendingString:@"\n"]
        attributes:@{NSFontAttributeName:[NSFont systemFontOfSize:13 weight:NSFontWeightBold],
                     NSForegroundColorAttributeName:color(rgb),NSParagraphStyleAttributeName:style}]];
}

} // namespace

struct ChatView::Impl {
    AWChatText* history = [AWChatText new];
    NSScrollView* transcript = surface(history);
    NSURL* file = nil;
    std::string id, project, progress;
    ChatHistory committed;
    chat::ThumbnailCache thumbnails;
    struct Entry {
        NSAttributedString* text = nil;
        CGFloat width = 0;
        unsigned thumbnails = 0;
    };
    std::vector<Entry> entries;
    std::size_t revision = 0, first = 0;
    CGFloat width = -1, previewWidth = -1, previousScroll = 0, committedWidth = 0;
    NSRange previousSelection{};
    NSUInteger liveStart = 0;
    bool follow = true, restored = false, running = false;

    Impl() { history.beforeSelectAll = ^{ if (!file && first) earlier(true); }; }
    ~Impl() { history.beforeSelectAll = nil; }

    // TextKit lays out everything after a deletion at the head. Keep a
    // recent page in the view while following long chats. The roster still
    // holds the entire transcript, including the part above the viewport.
    std::size_t page_start(std::size_t end) const {
        const auto& messages = committed.messages();
        std::size_t bytes = 0, i = end;
        while (i && (i == end || bytes + messages[i-1].text.size() <= 9000))
            bytes += messages[--i].text.size();
        return i;
    }

    // Newest replies get first choice of the six available thumbnails.
    // Keep formatted replies intact unless a newer image displaces one.
    std::size_t format(std::size_t begin, std::size_t redrawFrom) {
        unsigned remaining = 6;
        for (auto i = entries.size(); i > begin;) {
            auto& e = entries[--i];
            if (e.text && e.thumbnails <= remaining) {
                remaining -= e.thumbnails;
                continue;
            }
            const auto& m = committed.messages()[i];
            const bool you = !m.reply && m.from == "You";
            const bool status = !m.reply && m.from == "Agent World";
            NSString* marker = you ? @"◆  " : status ? @"•  " : @"✦  ";
            auto block = [NSMutableAttributedString new];
            heading(block,[marker stringByAppendingString:string(m.from)],
                    you ? 0xFFC661 : status ? 0xB5AED6 : 0x8DE9CA, i != 0);
            const auto before = remaining;
            [block appendAttributedString:chat::formatted(string(m.text),project,width,remaining,!you,&thumbnails)];
            e = {block,chat::document_width(block,width),before-remaining};
            redrawFrom = std::min(redrawFrom,i);
        }
        committedWidth = width;
        for (auto i = begin; i < entries.size(); ++i)
            committedWidth = std::max(committedWidth,entries[i].width);
        return redrawFrom;
    }

    void earlier(bool all) {
        const auto start = all ? 0 : page_start(first);
        format(start,first);
        auto prefix = [NSMutableAttributedString new];
        for (auto i = start; i < first; ++i) [prefix appendAttributedString:entries[i].text];
        first = start;
        const auto origin = history.visibleRect.origin;
        auto selected = history.selectedRange;
        selected.location += prefix.length;
        liveStart += prefix.length;
        const auto frameWidth = committedWidth+2*history.textContainerInset.width;
        if (frameWidth > history.frame.size.width) {
            transcript.hasHorizontalScroller = YES;
            [history setFrameSize:NSMakeSize(frameWidth,history.frame.size.height)];
        }
        [history.textStorage insertAttributedString:prefix atIndex:0];
        history.selectedRange = selected;
        auto lm = history.layoutManager;
        [lm ensureLayoutForTextContainer:history.textContainer];
        const auto glyph = [lm glyphIndexForCharacterAtIndex:prefix.length];
        const auto offset = NSMinY([lm lineFragmentRectForGlyphAtIndex:glyph effectiveRange:nullptr]);
        [history scrollPoint:NSMakePoint(origin.x,origin.y+offset)];
    }

    void focus_game() {
        NSWindow* window = transcript.window;
        if (window.firstResponder == history)
            [window makeFirstResponder:window.contentView];
    }

    void document(NSAttributedString* content, NSRange selection, CGFloat scroll, bool bottom,
                  CGFloat contentWidth, NSUInteger replaceFrom = 0) {
        const auto inset = 2 * history.textContainerInset.width;
        const auto viewport = transcript.contentSize.width;
        const auto frameWidth = std::max(viewport,contentWidth+inset);
        const CGFloat x = std::min(history.visibleRect.origin.x, frameWidth-viewport);
        transcript.hasHorizontalScroller = frameWidth > viewport;
        if (history.frame.size.width != frameWidth)
            [history setFrameSize:NSMakeSize(frameWidth,history.frame.size.height)];
        // Keep unchanged tables, thumbnails and selection across provider updates.
        NSString* selected = selection.length && !restored && NSMaxRange(selection) > replaceFrom &&
            NSMaxRange(selection) <= history.string.length
            ? [history.string substringWithRange:selection] : nil;
        [history.textStorage replaceCharactersInRange:NSMakeRange(replaceFrom,history.string.length-replaceFrom)
                                withAttributedString:content];
        if (selected && (NSMaxRange(selection)>history.string.length ||
            ![[history.string substringWithRange:selection] isEqual:selected])) {
            // A newly completed delimiter can turn the selected source into
            // rich text, shifting its position even when the words stay put.
            const auto start = std::min(selection.location,replaceFrom);
            auto moved = [history.string rangeOfString:selected options:NSLiteralSearch
                range:NSMakeRange(start,history.string.length-start)];
            // Never silently select different words if a draft is replaced.
            selection = moved.location == NSNotFound ? NSMakeRange(0,0) : moved;
        }
        if (NSMaxRange(selection)<=history.string.length) history.selectedRange = selection;
        [history.layoutManager ensureLayoutForTextContainer:history.textContainer];
        const CGFloat end = std::max(0., history.bounds.size.height-transcript.contentSize.height);
        [history scrollPoint:NSMakePoint(x,bottom ? end : std::min(scroll,end))];
    }
};

ChatView::ChatView() = default;
ChatView::~ChatView() {
    hide();
    if (!impl_) return;
    [impl_->transcript removeFromSuperview];
}

void ChatView::hide() {
    if (!impl_ || impl_->transcript.hidden) return;
    impl_->focus_game();
    impl_->transcript.hidden = YES;
    impl_->history.escapePressed = NO;
    impl_->history.requestedFile = nil;
    if (impl_->file) back();
}

bool ChatView::previewing() const { return impl_ && impl_->file; }

std::string ChatView::filename() const {
    return previewing() ? impl_->file.lastPathComponent.UTF8String : "";
}

void ChatView::reveal() const {
    if (!previewing()) return;
    NSURL* file = chat::project_file(impl_->file.absoluteString,impl_->project);
    if (file) [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[[NSURL fileURLWithPath:file.path]]];
}

void ChatView::back() {
    if (!previewing()) return;
    impl_->file = nil;
    impl_->focus_game();
    impl_->width = -1;
    impl_->restored = true;
}

bool ChatView::escape() {
    if (!impl_) return false;
    const bool pressed = impl_->history.escapePressed;
    impl_->history.escapePressed = NO;
    return pressed;
}

void ChatView::focus_game() { if (impl_) impl_->focus_game(); }

void ChatView::latest() { if (impl_) impl_->follow = true; }

void ChatView::present(const Character& character, Rectangle area, Font) {
    NSWindow* window = (__bridge NSWindow*)GetWindowHandle();
    NSView* host = window.contentView;
    if (!host) return;
    if (!impl_) impl_ = std::make_unique<Impl>();
    auto& v = *impl_;
    const bool changed = v.id != character.id || v.project != character.project;
    CGFloat scroll = v.history.visibleRect.origin.y;
    const bool at_end = NSMaxY(v.history.visibleRect) >= v.history.bounds.size.height-16;
    if (changed) {
        v.id = character.id;
        v.project = character.project;
        v.thumbnails = {};
        v.file = v.history.requestedFile = nil;
        v.follow = true;
        v.restored = false;
    }
    if (v.history.requestedFile) {
        v.file = v.history.requestedFile;
        v.history.requestedFile = nil;
        v.previewWidth = -1;
        v.previousScroll = scroll;
        v.previousSelection = v.history.selectedRange;
    }
    place(v.transcript,host,area);
    // Keep the surface at the exact pointer position, but coalesce adjacent
    // widths while AppKit tracks the drag. Reflow exactly on the first normal frame.
    const CGFloat available = std::max(32., v.transcript.contentSize.width-2*v.history.textContainerInset.width);
    const CGFloat width = host.inLiveResize ? std::floor(available / 8) * 8 : available;
    if (v.file) {
        if (width == v.previewWidth) return;
        NSRange highlight;
        auto text = chat::preview(v.file,character.project,width,highlight,&v.thumbnails);
        auto selection = v.previewWidth < 0 ? NSMakeRange(0,0) : v.history.selectedRange;
        v.document(text,selection,v.previewWidth<0 ? 0 : scroll,false,chat::document_width(text,width));
        if (highlight.location != NSNotFound) [v.history scrollRangeToVisible:highlight];
        v.previewWidth = width;
        [window makeFirstResponder:v.history];
        return;
    }
    const bool sameLayout = !changed && !v.restored && v.width == width;
    // A local upgrade notice may be replaced by real history at the same revision.
    const bool refresh = !sameLayout || character.transcript_revision != v.revision ||
                         !v.committed.messages().shares_storage(character.messages);
    if (!refresh && v.first && !v.follow && scroll < area.height && (!at_end || scroll <= 0)) {
        v.earlier(false);
        scroll = v.history.visibleRect.origin.y;
    }
    if (!refresh && character.progress == v.progress && character.running == v.running && !v.follow) return;
    NSRange selection = changed ? NSMakeRange(0,0) : v.restored ? v.previousSelection : v.history.selectedRange;
    const bool bottom = !v.restored && (v.follow || (at_end && !selection.length));
    auto content = [NSMutableAttributedString new];
    NSUInteger replaceFrom = v.liveStart;
    if (refresh) {
        const auto& messages = character.messages;
        const auto change = v.committed.update(messages,sameLayout);
        const auto oldFirst = v.first;
        v.width = width;
        v.revision = character.transcript_revision;
        if (!change.retained) {
            v.entries.clear();
            v.first = changed || sameLayout ? 0 : std::min(v.first,messages.size());
            if (v.first == messages.size()) v.first = 0;
            replaceFrom = 0;
        } else {
            v.first -= std::min(v.first,change.dropped);
        }
        // Leave some headroom for small appends before trimming a page.
        if (bottom && !selection.length) {
            std::size_t bytes = 0;
            for (auto i = v.first; i < messages.size(); ++i) bytes += messages[i].text.size();
            if (bytes > 14000) v.first = std::max(v.first,v.page_start(messages.size()));
        }
        if (change.retained) {
            NSUInteger removed = 0;
            const auto skip = std::min(change.dropped + v.first, v.entries.size());
            for (auto i = oldFirst; i < skip; ++i) removed += v.entries[i].text.length;
            v.entries.erase(v.entries.begin(),v.entries.begin()+change.dropped);
            for (std::size_t i = 0; i < v.first && i < v.entries.size(); ++i) v.entries[i] = {};
            if (removed && removed < replaceFrom && !(bottom && v.first)) {
                auto lm = v.history.layoutManager;
                const auto glyph = [lm glyphIndexForCharacterAtIndex:removed];
                const auto offset = NSMinY([lm lineFragmentRectForGlyphAtIndex:glyph effectiveRange:nullptr]);
                scroll = std::max(0.,scroll-offset);
                if (selection.location < removed) selection = NSMakeRange(0,0);
                else selection.location -= removed;
                [v.history.textStorage deleteCharactersInRange:NSMakeRange(0,removed)];
                replaceFrom -= removed;
            } else if (removed) {
                replaceFrom = 0;
                selection = NSMakeRange(0,0);
            }
        }
        v.entries.resize(messages.size());
        auto append = v.format(v.first,change.retained);
        if (append < change.retained) replaceFrom = 0; // Thumbnail budget changed.
        if (!replaceFrom) append = v.first;
        for (auto i = append; i < messages.size(); ++i)
            [content appendAttributedString:v.entries[i].text];
        v.liveStart = replaceFrom + content.length;
    }
    CGFloat contentWidth = v.committedWidth;
    if (!character.progress.empty()) {
        heading(content,character.running ? @"✦  Working" : @"•  Waiting",0x8DE9CA,v.liveStart != 0);
        unsigned none = 0;
        auto live = chat::formatted(string(character.progress),character.project,width,none);
        contentWidth = chat::document_width(live,contentWidth);
        [content appendAttributedString:live];
    }
    v.document(content,selection,v.restored ? v.previousScroll : scroll,
               bottom,contentWidth,replaceFrom);
    v.follow = v.restored = false;
    v.progress = character.progress;
    v.running = character.running;
}

} // namespace agent_world
