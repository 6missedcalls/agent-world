#include "chat_format.hpp"
#include "chat_markdown.hpp"
#import <ImageIO/ImageIO.h>

#include <algorithm>
#include <numeric>
#include <fcntl.h>
#include <unistd.h>

namespace agent_world::chat {
namespace fs = std::filesystem;

NSColor* color(unsigned rgb) {
    return [NSColor colorWithSRGBRed:((rgb>>16)&255)/255.0 green:((rgb>>8)&255)/255.0
                              blue:(rgb&255)/255.0 alpha:1];
}

static NSTextCheckingResult* line_suffix(NSString* target) {
    static NSRegularExpression* suffix = [NSRegularExpression regularExpressionWithPattern:
        @"(?:#L|:)([1-9][0-9]{0,7})(?:[-:]L?[0-9]+)?$" options:0 error:nil];
    return [suffix firstMatchInString:target options:0 range:NSMakeRange(0,target.length)];
}

NSURL* project_file(NSString* target, const fs::path& project) {
    if (project.empty() || !project.is_absolute() || !target.length || target.length > 4096) return nil;
    if ([target hasPrefix:@"<"] && [target hasSuffix:@">"]) target = [target substringWithRange:NSMakeRange(1,target.length-2)];
    if ([target hasPrefix:@"file:"]) {
        NSURL* file = [NSURL URLWithString:target];
        if (!file.isFileURL || (file.host.length && ![file.host isEqualToString:@"localhost"])) return nil;
        target = file.fragment.length ? [file.path stringByAppendingFormat:@"#%@",file.fragment] : file.path;
    } else {
        if ([target containsString:@"://"] || [target hasPrefix:@"//"]) return nil;
        if (NSString* decoded = target.stringByRemovingPercentEncoding) target = decoded;
    }
    if ([target rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].location != NSNotFound) return nil;
    auto match = line_suffix(target);
    NSString* line = match ? [target substringWithRange:[match rangeAtIndex:1]] : nil;
    if (match) target = [target substringToIndex:match.range.location];
    else if ([target containsString:@"#"]) target = [target componentsSeparatedByString:@"#"].firstObject;
    if (!target.length || !target.fileSystemRepresentation || [target hasPrefix:@"//"]) return nil;
    std::error_code ec;
    const auto root = fs::canonical(project, ec);
    if (ec || root == root.root_path()) return nil;
    auto path = (root / target.fileSystemRepresentation).lexically_normal();
    const auto inside = [&](const fs::path& file) {
        const auto relative = file.lexically_relative(root);
        return !relative.empty() && *relative.begin() != "..";
    };
    if (!inside(path)) return nil;
    path = fs::canonical(path, ec);
    if (ec || !inside(path) || !fs::is_regular_file(path,ec)) return nil;
    NSURL* url = [NSURL fileURLWithFileSystemRepresentation:path.c_str() isDirectory:NO relativeToURL:nil];
    return line ? [NSURL URLWithString:[url.absoluteString stringByAppendingFormat:@"#L%@",line]] : url;
}

namespace {

constexpr unsigned body = 0xF3F0FF, muted = 0xB5AED6, aqua = 0x83EBDE;
NSFont* mono() { return [NSFont monospacedSystemFontOfSize:13 weight:NSFontWeightRegular]; }

void add(NSMutableAttributedString* out, NSString* value, NSFont* font, unsigned rgb,
         NSDictionary* extra = nil) {
    if (!value.length) return;
    NSMutableDictionary* attrs = [@{NSFontAttributeName:font, NSForegroundColorAttributeName:color(rgb)} mutableCopy];
    if (extra) [attrs addEntriesFromDictionary:extra];
    [out appendAttributedString:[[NSAttributedString alloc] initWithString:value attributes:attrs]];
}

bool image_file(NSURL* url) {
    return [@[@"png",@"jpeg",@"jpg",@"webp",@"gif",@"heic",@"tif",@"tiff"] containsObject:url.pathExtension.lowercaseString];
}

// Never launch a file handler to render a reply. Bound bytes and decoded pixels.
NSFileHandle* open_local(NSURL* file, off_t limit, struct stat& info) {
    const int fd = open(file.fileSystemRepresentation, O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if (fd < 0) return nil;
    NSFileHandle* handle = [[NSFileHandle alloc] initWithFileDescriptor:fd closeOnDealloc:YES];
    if (fstat(fd,&info) || !S_ISREG(info.st_mode) || info.st_size > limit) return nil;
    return handle;
}
} // namespace

NSImage* ThumbnailCache::load(NSURL* url, int pixels) {
    // Re-open without following symlinks even on hits. A replaced image or a
    // revoked file must not be served from a path-only cache.
    struct stat info{};
    auto handle = open_local(url, 12*1024*1024, info);
    if (!handle) return nil;
    for (auto it = items_.begin(); it != items_.end(); ++it) {
        const auto& f = it->file;
        if (it->pixels == pixels && f.st_dev == info.st_dev && f.st_ino == info.st_ino &&
            f.st_size == info.st_size &&
            f.st_mtimespec.tv_sec == info.st_mtimespec.tv_sec &&
            f.st_mtimespec.tv_nsec == info.st_mtimespec.tv_nsec &&
            f.st_ctimespec.tv_sec == info.st_ctimespec.tv_sec &&
            f.st_ctimespec.tv_nsec == info.st_ctimespec.tv_nsec) {
            std::rotate(items_.begin(), it, it + 1);
            return items_.front().image;
        }
    }
    NSData* data = [handle readDataUpToLength:static_cast<NSUInteger>(info.st_size) error:nil];
    if (!data.length) return nil;
    auto source = CGImageSourceCreateWithData((__bridge CFDataRef)data, nullptr);
    if (!source) return nil;
    NSDictionary* options = @{(__bridge NSString*)kCGImageSourceCreateThumbnailFromImageAlways:@YES,
        (__bridge NSString*)kCGImageSourceCreateThumbnailWithTransform:@YES,
        (__bridge NSString*)kCGImageSourceShouldCacheImmediately:@YES,
        (__bridge NSString*)kCGImageSourceThumbnailMaxPixelSize:@(pixels)};
    auto image = CGImageSourceCreateThumbnailAtIndex(source,0,(__bridge CFDictionaryRef)options);
    CFRelease(source);
    if (!image) return nil;
    const auto cost = CGImageGetBytesPerRow(image) * CGImageGetHeight(image);
    auto decoded = [[NSImage alloc] initWithCGImage:image size:NSZeroSize];
    CGImageRelease(image);
    constexpr std::size_t max_bytes = 24 * 1024 * 1024;
    if (!decoded || cost > max_bytes) return decoded;
    while (items_.size() >= 12 || bytes_ + cost > max_bytes) {
        bytes_ -= items_.back().bytes;
        items_.pop_back();
    }
    items_.insert(items_.begin(), Item{info, pixels, cost, decoded});
    bytes_ += cost;
    return decoded;
}

namespace {
NSAttributedString* thumbnail(NSURL* url, CGFloat width, bool large, ThumbnailCache* cache) {
    ThumbnailCache temporary;
    auto image = (cache ? *cache : temporary).load(url, large ? 1600 : 640);
    if (!image) return nil;
    const CGFloat w = image.size.width, h = image.size.height;
    const CGFloat scale = std::min({1., (width-6)/w, (large ? 1300. : 188.)/h});
    NSSize size = NSMakeSize(std::floor(w*scale),std::floor(h*scale));
    auto attachment = [NSTextAttachment new];
    attachment.image = image;
    attachment.bounds = NSMakeRect(0,0,size.width,size.height);
    return [NSAttributedString attributedStringWithAttachment:attachment];
}

NSDictionary* link_info(NSURL* url, NSString* tip) {
    return @{NSLinkAttributeName:url, NSToolTipAttributeName:tip,
             NSUnderlineStyleAttributeName:@(NSUnderlineStyleSingle)};
}

namespace md = agent_world::markdown;

NSString* string(const std::string& text) {
    auto value = [[NSString alloc] initWithBytes:text.data() length:text.size() encoding:NSUTF8StringEncoding];
    return value ? value : @"";
}

NSFont* face(NSFont* base, const md::Run& run) {
    NSFont* font = run.code ? mono() : base;
    auto manager = NSFontManager.sharedFontManager;
    if (run.bold || (run.code && ([manager traitsOfFont:base] & NSBoldFontMask)))
        font = [manager convertFont:font toHaveTrait:NSBoldFontMask];
    if (run.italic) font = [manager convertFont:font toHaveTrait:NSItalicFontMask];
    return font;
}

// Fit common tables to the viewport. Reserve a readable minimum for every
// column, then give more space to the columns with long text. Very wide
// tables get horizontal scrolling instead of one character per line.
std::vector<CGFloat> column_widths(const md::Block& table, CGFloat width) {
    const auto count = table.alignments.size();
    std::vector<CGFloat> weights(count, 0), minimums(count, 64);
    for (const auto& row : table.rows) {
        for (std::size_t i = 0; i < count; ++i) {
            @autoreleasepool {
                auto value = string(md::plain(row[i]));
                const CGFloat measured = value.length > 60 ? 330 :
                    std::ceil([value sizeWithAttributes:@{NSFontAttributeName:[NSFont boldSystemFontOfSize:14]}].width) + 12;
                weights[i] = std::max(weights[i], std::clamp(measured, 64., 330.));
                // Keep short labels together before distributing space to prose.
                if (measured <= 122) minimums[i] = std::max(minimums[i],measured);
            }
        }
    }
    const CGFloat total = std::max(width - 2, count * 64.);
    // At the narrowest dock size, even short labels may have to wrap so
    // that prose doesn't end up in the smallest column.
    if (std::accumulate(minimums.begin(),minimums.end(),0.) > total * .8)
        std::fill(minimums.begin(),minimums.end(),64.);
    const CGFloat extra = total - std::accumulate(minimums.begin(),minimums.end(),0.);
    CGFloat remaining = total;
    const auto sum = std::accumulate(weights.begin(), weights.end(), 0.);
    for (std::size_t i = 0; i < count; ++i) {
        weights[i] = (i + 1 == count) ? remaining : minimums[i] + std::floor(extra * weights[i] / sum);
        remaining -= weights[i];
    }
    return weights;
}

// TextKit 1 lays out and paints NSTextTableBlock, but ignores the borders
// and background of a standalone NSTextBlock. A one-cell table also keeps
// multiline code together without turning its text into an attachment.
NSTextTableBlock* panel(const md::Block& b, CGFloat width) {
    auto table = [NSTextTable new];
    table.numberOfColumns = 1;
    table.layoutAlgorithm = NSTextTableFixedLayoutAlgorithm;
    [table setContentWidth:width-2 type:NSTextBlockAbsoluteValueType];
    auto cell = [[NSTextTableBlock alloc] initWithTable:table startingRow:0 rowSpan:1 startingColumn:0 columnSpan:1];
    const CGFloat inset = b.quote_depth ? 13 * std::min(5u,b.quote_depth-1) : 0;
    const CGFloat padding = b.kind == md::Kind::code ? 8 : 0;
    const CGFloat stripe = b.quote_depth ? 3 : 0;
    const CGFloat leading = b.quote_depth ? 9 : padding;
    [cell setContentWidth:std::max(1.,width-2-inset-stripe-leading-padding) type:NSTextBlockAbsoluteValueType];
    [cell setWidth:inset type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockMargin edge:NSMinXEdge];
    [cell setWidth:6 type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockMargin edge:NSMaxYEdge];
    [cell setWidth:padding type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockPadding];
    [cell setWidth:leading type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockPadding edge:NSMinXEdge];
    if (b.quote_depth) {
        [cell setWidth:stripe type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockBorder edge:NSMinXEdge];
        [cell setBorderColor:color(0x847CB0) forEdge:NSMinXEdge];
    }
    if (b.kind == md::Kind::rule) {
        [cell setWidth:1 type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockBorder edge:NSMaxYEdge];
        [cell setBorderColor:color(0x615982) forEdge:NSMaxYEdge];
    }
    if (b.kind == md::Kind::code) cell.backgroundColor = color(0x302D50);
    return cell;
}

struct Renderer {
    const fs::path& project;
    CGFloat width;
    unsigned& thumbnails;
    ThumbnailCache* cache;
    unsigned budget = 128;
    NSMutableAttributedString* out = [NSMutableAttributedString new];
    NSMutableOrderedSet<NSURL*>* images = [NSMutableOrderedSet orderedSet];
    NSMutableSet<NSURL*>* shown = [NSMutableSet set];
    NSFont* regular = [NSFont systemFontOfSize:14.5];

    void inline_runs(const md::Runs& runs, NSFont* base, unsigned rgb) {
        NSURL* file = nil;
        for (std::size_t i = 0; i < runs.size(); ++i) {
            const auto& run = runs[i];
            NSString* text = string(run.text);
            auto style = [NSMutableDictionary dictionary];
            auto font = face(base,run);
            unsigned ink = run.code ? 0xFFDA94 : rgb;
            if (run.strike) style[NSStrikethroughStyleAttributeName] = @(NSUnderlineStyleSingle);
            if (run.code) style[NSBackgroundColorAttributeName] = color(0x39355B);
            if (run.mention == references::Kind::skill || run.folder()) {
                const bool folder = run.folder();
                style[NSBackgroundColorAttributeName] = color(folder ? 0x39355B : 0x493957);
                style[NSToolTipAttributeName] = folder ? @"Folder reference" : @"Skill reference";
                add(out,text,font,folder ? 0x8DE9CA : 0xFFC661,style);
                continue;
            }

            const bool linked = !run.link.empty();
            const bool first = !linked || run.mention || !i || runs[i-1].mention || runs[i-1].link != run.link;
            const bool last = !linked || run.mention || i+1 == runs.size() || runs[i+1].mention || runs[i+1].link != run.link;
            NSString* reference = linked ? string(run.link) : run.code && !run.link_label ? text : nil;
            NSURL* target = linked ? [NSURL URLWithString:reference] : nil;
            auto scheme = target.scheme.lowercaseString;
            if (!run.image && run.mention != references::Kind::file &&
                references::web_link(run.link) && target.host.length) {
                [style addEntriesFromDictionary:link_info(target,target.absoluteString)];
                ink = aqua;
            } else if (reference) {
                if (first) {
                    file = nil;
                    // NSURL interprets a top-level path like main.cpp:42 as a scheme.
                    if (budget && (!linked || !scheme.length || [scheme isEqual:@"file"] ||
                        line_suffix(reference).range.location == scheme.length)) {
                        --budget;
                        file = project_file(reference,project);
                    }
                }
                if (file) {
                    // Autodetection must never mutate a prompt's copy buffer,
                    // shorten a bare path or load an image mentioned in prose.
                    if (!run.mention) {
                        if (first && last && (!text.length || [text hasPrefix:@"/"] || [text hasPrefix:@"file:"]))
                            text = file.lastPathComponent;
                        if (first) text = [@"▤  " stringByAppendingString:text];
                        if (last && file.fragment && ![text containsString:@"#L"] && ![text containsString:@":"])
                            text = [text stringByAppendingFormat:@" · %@",file.fragment];
                        if (image_file(file)) [images addObject:file];
                    } else style[NSBackgroundColorAttributeName] = color(0x39355B);
                    [style addEntriesFromDictionary:link_info(file,[@"Preview  " stringByAppendingString:file.path])];
                    ink = aqua;
                } else if (linked && !run.mention) {
                    style[NSToolTipAttributeName] = @"File unavailable or outside this project";
                }
            }
            add(out,text,font,ink,style);
        }
    }

    void paragraph(NSUInteger start, NSMutableParagraphStyle* style, NSFont* font, unsigned rgb) {
        add(out,@"\n",font,rgb);
        [out addAttribute:NSParagraphStyleAttributeName value:style range:NSMakeRange(start,out.length-start)];
    }

    void grid(const md::Block& b) {
        const CGFloat inset = 18 * std::min(6u,b.list_depth) + 13 * std::min(5u,b.quote_depth);
        auto widths = column_widths(b,width-inset);
        auto table = [NSTextTable new];
        table.numberOfColumns = widths.size();
        table.layoutAlgorithm = NSTextTableFixedLayoutAlgorithm;
        // AppKit ignores cell margins when collapsing adjacent borders.
        table.collapsesBorders = inset == 0;
        table.hidesEmptyCells = NO;
        [table setContentWidth:std::accumulate(widths.begin(),widths.end(),inset) type:NSTextBlockAbsoluteValueType];
        for (std::size_t row = 0; row < b.rows.size(); ++row) {
            for (std::size_t col = 0; col < widths.size(); ++col) {
                @autoreleasepool {
                    auto cell = [[NSTextTableBlock alloc] initWithTable:table startingRow:row rowSpan:1
                                                        startingColumn:col columnSpan:1];
                    [cell setWidth:5 type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockPadding];
                    [cell setWidth:1 type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockBorder];
                    [cell setContentWidth:widths[col]-(inset ? 12 : 11) type:NSTextBlockAbsoluteValueType];
                    [cell setBorderColor:color(0x514B74)];
                    if (col == 0 && inset > 0) {
                        [cell setWidth:inset type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockMargin edge:NSMinXEdge];
                        if (b.quote_depth) [cell setBorderColor:color(0x847CB0) forEdge:NSMinXEdge];
                    }
                    cell.backgroundColor = color(!row ? 0x39355B : row%2 ? 0x242042 : 0x2B274A);
                    cell.verticalAlignment = NSTextBlockTopAlignment;
                    auto p = [NSMutableParagraphStyle new];
                    p.textBlocks = @[cell];
                    p.lineSpacing = 2;
                    p.lineBreakMode = NSLineBreakByWordWrapping;
                    p.alignment = b.alignments[col] == md::Align::center ? NSTextAlignmentCenter :
                                  b.alignments[col] == md::Align::right ? NSTextAlignmentRight : NSTextAlignmentLeft;
                    const auto start = out.length;
                    auto font = [NSFont systemFontOfSize:14 weight:row ? NSFontWeightRegular : NSFontWeightBold];
                    const auto ink = row ? body : 0xFFF0C6;
                    if (!row && !col && !b.marker.empty())
                        add(out,[string(b.marker) stringByAppendingString:@"  "],font,0xFFC661);
                    inline_runs(b.rows[row][col],font,ink);
                    // Every cell, even an empty one, is one native paragraph.
                    paragraph(start,p,font,ink);
                }
            }
        }
    }

    void block(const md::Block& b) {
        if (b.kind == md::Kind::table) { grid(b); return; }
        const auto start = out.length;
        auto p = [NSMutableParagraphStyle new];
        p.lineSpacing = 3;
        p.paragraphSpacing = b.list_depth ? 3 : 6;
        p.tailIndent = width;
        auto font = regular;
        unsigned ink = b.quote_depth ? muted : body;
        const CGFloat left = b.list_depth ? std::min(6u,b.list_depth-1) * 18 : 0;
        p.firstLineHeadIndent = p.headIndent = left;
        if (b.quote_depth || b.kind == md::Kind::code || b.kind == md::Kind::rule) {
            p.textBlocks = @[panel(b,width)];
            p.tailIndent = 0;
            p.paragraphSpacing = 0;
        }
        if (!b.marker.empty()) {
            NSString* marker = [string(b.marker) stringByAppendingString:@"  "];
            add(out,marker,regular,0xFFC661);
            p.headIndent += std::ceil([marker sizeWithAttributes:@{NSFontAttributeName:regular}].width);
        } else if (b.list_depth) {
            p.firstLineHeadIndent = p.headIndent = left + 18;
        }

        if (b.kind == md::Kind::rule) {
            font = [NSFont systemFontOfSize:3];
        } else if (b.kind == md::Kind::code) {
            p.lineSpacing = 2;
            if (!b.language.empty()) {
                add(out,[string(b.language).uppercaseString stringByAppendingString:@"\n"],
                    [NSFont systemFontOfSize:11 weight:NSFontWeightBold],muted);
            }
            font = mono();
            ink = 0xD9F6E9;
            add(out,string(md::plain(b.runs)),font,ink);
        } else {
            if (b.heading) {
                constexpr CGFloat sizes[] = {21,19,17,16,15,14};
                font = [NSFont systemFontOfSize:sizes[b.heading-1] weight:NSFontWeightBold];
                ink = 0xFFF0C6;
                p.paragraphSpacingBefore = 5;
            }
            inline_runs(b.runs,font,ink);
        }
        paragraph(start,p,font,ink);
    }

    void pictures() {
        for (NSURL* url in images) {
            if (!thumbnails || [shown containsObject:url]) continue;
            [shown addObject:url];
            --thumbnails;
            auto picture = thumbnail(url,width,false,cache);
            if (!picture) continue;
            const auto offset = out.length;
            [out appendAttributedString:picture];
            [out addAttributes:link_info(url,@"Preview image") range:NSMakeRange(offset,picture.length)];
            add(out,@"\n",regular,body);
        }
        [images removeAllObjects];
    }
};
} // namespace

NSAttributedString* formatted(NSString* source, const fs::path& project, CGFloat width, unsigned& thumbnails,
                              bool rich, ThumbnailCache* cache) {
    Renderer renderer{project,std::max(32.,width),thumbnails,cache};
    auto data = [source dataUsingEncoding:NSUTF8StringEncoding];
    const auto blocks = markdown::parse({static_cast<const char*>(data.bytes),data.length},rich);
    for (const auto& b : blocks) {
        @autoreleasepool {
            renderer.block(b);
            renderer.pictures();
        }
    }
    return renderer.out;
}

// AppKit uses paragraph breaks between native table cells. Only the plain
// pasteboard representation converts these to tabs. Rich copying stays native.
NSString* copy_text(NSAttributedString* text, NSRange range) {
    NSMutableString* result = [[text.string substringWithRange:range] mutableCopy];
    [text enumerateAttribute:NSParagraphStyleAttributeName inRange:range options:0
        usingBlock:^(id value, NSRange part, BOOL*) {
            NSParagraphStyle* style = value;
            NSTextTableBlock* cell = style.textBlocks.lastObject;
            if (![cell isKindOfClass:NSTextTableBlock.class] || cell.startingColumn < 0) return;
            const auto columns = static_cast<NSUInteger>(cell.table.numberOfColumns);
            if (static_cast<NSUInteger>(cell.startingColumn) + 1 == columns) return;
            const NSUInteger end = NSMaxRange(part) - 1;
            if ([text.string characterAtIndex:end] == '\n')
                [result replaceCharactersInRange:NSMakeRange(end-range.location,1) withString:@"\t"];
        }];
    return result;
}

CGFloat document_width(NSAttributedString* text, CGFloat viewport) {
    __block CGFloat width = viewport;
    [text enumerateAttribute:NSParagraphStyleAttributeName inRange:NSMakeRange(0,text.length) options:0
        usingBlock:^(id value, NSRange, BOOL*) {
            NSParagraphStyle* style = value;
            NSTextTableBlock* cell = style.textBlocks.lastObject;
            if ([cell isKindOfClass:NSTextTableBlock.class]) width = std::max(width,cell.table.contentWidth+2);
        }];
    return width;
}

NSAttributedString* preview(NSURL* file, const fs::path& project, CGFloat width, NSRange& highlight,
                            ThumbnailCache* cache) {
    highlight = NSMakeRange(NSNotFound,0);
    NSURL* url = project_file(file.absoluteString, project);
    auto out = [NSMutableAttributedString new];
    auto font = [NSFont systemFontOfSize:14];
    if (!url) {
        add(out,@"This project file is no longer available.",font,muted);
        return out;
    }
    if (image_file(url)) {
        auto picture = thumbnail(url,width,true,cache);
        if (picture) return picture;
    } else {
        struct stat info{};
        auto handle = open_local(url,256*1024,info);
        NSData* data = [handle readDataUpToLength:static_cast<NSUInteger>(info.st_size) error:nil];
        NSString* source = data ? [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] : nil;
        if (source && !memchr(data.bytes,0,data.length)) {
            if ([url.pathExtension.lowercaseString isEqual:@"md"] && !url.fragment) {
                unsigned thumbnails = 0;
                return formatted(source,{},width,thumbnails);
            }
            add(out,source,mono(),body);
            if (url.fragment.length>1) {
                NSInteger line = [[url.fragment substringFromIndex:1] integerValue];
                NSUInteger i = 0;
                while (--line>0 && i<source.length) i = NSMaxRange([source lineRangeForRange:NSMakeRange(i,0)]);
                if (i<source.length) {
                    highlight = [source lineRangeForRange:NSMakeRange(i,0)];
                    [out addAttribute:NSBackgroundColorAttributeName value:color(0x594775) range:highlight];
                }
            }
            return out;
        }
    }
    add(out,@"No inline preview for this file. Use Finder to locate it.",font,muted);
    return out;
}

} // namespace agent_world::chat
