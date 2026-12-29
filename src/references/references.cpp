#include "references.hpp"

#include <algorithm>
#include <charconv>

namespace agent_world::references {
namespace {
using View = std::string_view;

bool starts(View text, View lower) {
    if (text.size() < lower.size()) return false;
    for (std::size_t i = 0; i < lower.size(); ++i) {
        char c = text[i];
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (c != lower[i]) return false;
    }
    return true;
}

bool digit(char c) { return c >= '0' && c <= '9'; }
bool letter(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
bool boundary(char c) {
    return static_cast<unsigned char>(c) <= ' ' || View("([{`<\"',;|").find(c) != View::npos;
}

// A leading Claude command can have dots. Elsewhere prefer an absolute
// filename with an extension. Nested paths are never commands.
bool skill(View name, char trigger, bool leading) {
    if (name.empty() || name.size() > 128 || (!letter(name.front()) && !digit(name.front()))) return false;
    bool lowercase = false;
    for (char c : name) {
        if (c >= 'a' && c <= 'z') lowercase = true;
        if (!letter(c) && !digit(c) && c != '-' && c != '_' && c != ':' &&
            !((trigger == '$' || leading) && c == '.')) return false;
    }
    return lowercase || (trigger == '/' && letter(name.front())); // Skip $HOME and $42.
}

bool file(View name) {
    if (name.empty() || name.find_first_of("@?*|<>=") != View::npos ||
        name.find("://") != View::npos || name.substr(0,2) == "//") return false;
    auto slash = name.find_last_of("/\\");
    auto leaf = name.substr(slash == View::npos ? 0 : slash+1);
    leaf = leaf.substr(0, leaf.find_first_of(":#"));
    if (leaf.empty() || leaf == "." || leaf == "..") return false;
    if (slash != View::npos && (name.front() == '.' || name.front() == '/' ||
        name.find_first_of("/\\") != slash || (leaf.front() >= 'A' && leaf.front() <= 'Z'))) return true;
    auto dot = leaf.rfind('.');
    return dot != View::npos && dot+1 < leaf.size() && letter(leaf[dot+1]);
}

struct Fence {
    char marker = 0;
    std::size_t width = 0;

    bool skip(View line) {
        auto i = line.find_first_not_of(" ");
        if (i > 3 || (line[i] != '`' && line[i] != '~')) return marker;
        auto end = line.find_first_not_of(line[i], i);
        auto count = std::min(end, line.size()) - i;
        if (count < 3) return marker;
        if (!marker) { marker = line[i]; width = count; }
        else if (line[i] == marker && count >= width &&
                 line.find_first_not_of(" \t\r", end) == View::npos) marker = 0;
        return true;
    }
};

// Keep matched parentheses in URLs and drop surrounding prose punctuation.
std::size_t token_size(View rest, bool web) {
    std::size_t n = 0;
    int parens = 0, brackets = 0;
    for (unsigned char c : rest) {
        if (c <= 32 || c == 127 || View("`<>\"'{}|").find(c) != View::npos) break;
        if (!web && (c == ',' || c == ';' || c == '!' || c == '?')) break;
        if (!web && (c == '(' || c == '[')) {
            auto inner = rest.substr(n+1);
            if (!inner.empty() && (inner[0] == '@' || inner[0] == '$' || inner[0] == '/' ||
                starts(inner,"https://") || starts(inner,"http://") || starts(inner,"www."))) break;
        }
        if (c == '(') ++parens;
        if (c == '[') ++brackets;
        if ((c == ')' && --parens < 0) || (c == ']' && --brackets < 0)) break;
        ++n;
    }
    while (n && View(".,;:!?").find(rest[n-1]) != View::npos) --n;
    return n;
}

// A source location belongs to the link target, but survives replacing the
// file name from a caret just before it. Both renderers support these suffixes.
std::size_t location_size(View rest) {
    std::size_t pos = rest.substr(0,2) == "#L" ? 2 : rest.substr(0,1) == ":" ? 1 : 0;
    if (!pos || pos >= rest.size() || !digit(rest[pos]) || rest[pos] == '0') return 0;
    while (pos < rest.size() && digit(rest[pos])) ++pos;
    if (pos < rest.size() && (rest[pos] == '-' || rest[pos] == ':')) {
        auto next = pos+1;
        if (next < rest.size() && rest[next] == 'L') ++next;
        while (next < rest.size() && digit(rest[next])) pos = ++next;
    }
    if (pos < rest.size() && !boundary(rest[pos]) && View(")]}.,:!?").find(rest[pos]) == View::npos)
        return 0;
    return pos;
}

struct Token {
    std::size_t begin, end;
    View value;
    bool web, quoted, closed;
    std::size_t location = 0;
};

// One tokenizer for coloring, transcript links and completion. Incomplete
// quoted paths stay editable and cannot become links until the quote closes.
template<typename Visit>
void tokens(View text, bool skip_fences, Visit visit) {
    Fence fence;
    for (std::size_t pos = 0; pos < text.size();) {
        if (skip_fences && (!pos || text[pos-1] == '\n')) {
            auto end = std::min(text.find('\n', pos), text.size());
            if (fence.skip(text.substr(pos, end-pos))) { pos = end+1; continue; }
        }
        if ((pos && !boundary(text[pos-1])) || boundary(text[pos])) {
            ++pos;
            continue;
        }
        auto rest = text.substr(pos);
        if (rest.substr(0,2) == "@\"") {
            auto end = std::min(text.find_first_of("\"\r\n", pos+2), text.size());
            bool closed = end < text.size() && text[end] == '"';
            auto location = closed ? location_size(text.substr(end+1)) : 0;
            if (visit(Token{pos,end+closed,text.substr(pos+2,end-pos-2),false,true,closed,location})) return;
            pos = end+closed+location;
            continue;
        }
        bool web = starts(rest,"https://") || starts(rest,"http://") || starts(rest,"www.");
        auto n = token_size(rest, web);
        if (!n) { ++pos; continue; }
        if (visit(Token{pos,pos+n,rest.substr(0,n),web,false,true})) return;
        pos += n;
    }
}
}  // namespace

bool web_link(std::string_view url) {
    if (url.size() > 4096) return false;
    if (starts(url, "https://")) url.remove_prefix(8);
    else if (starts(url, "http://")) url.remove_prefix(7);
    else return false;
    for (unsigned char c : url)
        if (c <= 32 || c == 127 || View("\\\"'<>`").find(c) != View::npos) return false;
    auto authority = url.substr(0, url.find_first_of("/?#"));
    if (authority.empty() || authority.find_first_of("@%") != View::npos) return false;
    auto port = authority.find(':');
    if (authority.front() == '[') {
        auto close = authority.find(']');
        if (close == View::npos || close < 3) return false;
        auto literal = authority.substr(1,close-1);
        if (literal.find_first_not_of("0123456789abcdefABCDEF:.") != View::npos ||
            std::count(literal.begin(),literal.end(),':') < 2) return false;
        if (close+1 == authority.size()) return true;
        port = close+1;
        if (authority[port] != ':') return false;
    } else {
        auto host = authority.substr(0, port);
        if (host.empty() || host.front() == '.' || host.find("..") != View::npos) return false;
        for (unsigned char c : host)
            if (c < 128 && !letter(c) && !digit(c) && c != '.' && c != '-' && c != '_') return false;
    }
    if (port == View::npos) return true;
    unsigned number = 0;
    auto end = authority.data()+authority.size();
    auto parsed = std::from_chars(authority.data()+port+1, end, number);
    return parsed.ec == std::errc{} && parsed.ptr == end && number > 0 && number <= 65535;
}

std::vector<Span> scan(std::string_view text, bool skip_fences) {
    std::vector<Span> spans;
    tokens(text, skip_fences, [&](Token t) {
        auto word = t.value;
        if (word.empty() || word.size() > 4096 || !t.closed) return false;
        if (t.web) {
            auto target = starts(word, "www.") ? "https://" + std::string(word) : std::string(word);
            if (web_link(target)) spans.push_back({t.begin,t.end,Kind::web,std::move(target)});
        } else if (t.quoted || word.front() == '@') {
            if (!t.quoted) word.remove_prefix(1);
            if (!word.empty() && word.find("://") == View::npos && (t.quoted || word.front() != '@')) {
                auto target = std::string(word);
                target.append(text.substr(t.end,t.location));
                spans.push_back({t.begin,t.end+t.location,Kind::file,std::move(target)});
            }
        } else if ((word.front() == '$' || word.front() == '/') &&
                   skill(word.substr(1),word.front(),t.begin == text.find_first_not_of(" \t\r\n"))) {
            spans.push_back({t.begin,t.end,Kind::skill,std::string(word.substr(1))});
        } else if (word.front() != '$' && file(word)) {
            spans.push_back({t.begin,t.end,Kind::file,std::string(word)});
        }
        return false;
    });
    return spans;
}

std::optional<Query> completion(std::string_view text, std::size_t cursor, char skill_trigger) {
    if (cursor > text.size() || (cursor < text.size() && (text[cursor] & 0xc0) == 0x80)) return {};
    std::optional<Query> query;
    tokens(text, true, [&](Token t) {
        if (t.begin >= cursor) return true;
        if (t.web) return false;
        const char trigger = text[t.begin];
        // Preserve a namespace separator in progress for either provider.
        if (trigger == skill_trigger && cursor == t.end+1 && (text[t.end] == ':' || text[t.end] == '.')) ++t.end;
        if (cursor > t.end) return false;
        if (trigger != '@' && (trigger != skill_trigger || (trigger != '$' && trigger != '/'))) return true;
        auto start = t.begin + (t.quoted ? 2 : 1);
        if (cursor < start || (t.quoted && t.closed && cursor == t.end)) return true;
        if (trigger != '@' && t.value.size() > 1 &&
            !skill(t.value.substr(1),trigger,t.begin == text.find_first_not_of(" \t\r\n"))) return true;
        if (trigger == '@' && !t.quoted) {
            if (t.value.find("://") != View::npos || t.value.substr(0,2) == "@@") return true;
            const auto anchor = t.value.find_first_of(":#");
            if (anchor != View::npos && location_size(t.value.substr(anchor)) == t.value.size()-anchor)
                t.end = t.begin+anchor;
            if (cursor > t.end) return true;
        }
        query = Query{t.begin,t.end,trigger,std::string(text.substr(start,cursor-start))};
        return true;
    });
    return query;
}

bool insert(std::string& text, std::size_t& cursor, const Query& query,
            std::string_view name, std::size_t limit) {
    if (name.empty() || name.find('"') != View::npos ||
        std::any_of(name.begin(),name.end(),[](unsigned char c){ return c < 32 || c == 127; })) return false;
    const auto current = completion(text,cursor,query.trigger);
    if (!current || current->begin != query.begin || current->end != query.end ||
        current->prefix != query.prefix || current->trigger != query.trigger) return false;
    std::string replacement(1, query.trigger);
    bool quote = query.trigger == '@' && (token_size(name, false) != name.size() || name.front() == '@');
    if (quote) replacement += '"';
    replacement.append(name);
    if (quote) replacement += '"';
    if (query.end == text.size()) replacement += ' ';
    if (text.size() - (query.end-query.begin) + replacement.size() > limit) return false;
    text.replace(query.begin, query.end-query.begin, replacement);
    cursor = query.begin + replacement.size();
    if (cursor < text.size() && text[cursor] == ' ') ++cursor;
    return true;
}

}  // namespace agent_world::references
