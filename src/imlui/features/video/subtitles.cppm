// Subtitles: the cues of an .srt (SubRip) or .vtt (WebVTT) file, and which of them a time has. One lenient reader for
// both, as players have: a cue is a line with `-->` between two times and the lines after it, up to an empty one.
//
// Of the markup, bold and underline are kept; every other tag (italics too: the themes' fonts have none), a cue's
// settings (where on the picture) and SubRip's `{\an8}` codes are left out. The files come from anywhere: a broken one
// gives the cues that can be read, in a time that grows with its size, never more than the limits below.
export module imlui.features.video.subtitles;

import std;

export namespace imlui::video {

/// A stretch of a cue's text that looks the same.
struct CuePart {
    std::string text; ///< UTF-8, with '\n' between lines
    bool bold = false;
    bool underline = false;

    bool operator==(const CuePart&) const = default;
};

struct Cue {
    double start = 0; ///< seconds
    double end = 0;   ///< the first moment without it
    std::vector<CuePart> parts{}; ///< never empty, nor is a part's text
};

/// The cues of a file. Immutable: read on any thread, then used on one.
class Subtitles {
public:
    /// A file larger than this isn't subtitles (a long film's are 200 KB).
    static constexpr std::size_t maxBytes = std::size_t{8} * 1024 * 1024;
    /// Of one cue, markup included; the rest is left out.
    static constexpr std::size_t maxCueBytes = 4096;
    /// Cues at one time; the later ones are left out.
    static constexpr std::size_t maxAtOnce = 8;

    Subtitles() = default;
    /// The cues in a file's bytes: UTF-8, or UTF-16 with its byte order mark. The message when it is neither format
    /// (a WebVTT file without cues is one).
    [[nodiscard]] static std::expected<Subtitles, std::string> parse(std::string_view bytes);

    /// By their start; those of one start in the file's order.
    [[nodiscard]] const std::vector<Cue>& cues() const { return m_cues; }
    [[nodiscard]] bool empty() const { return m_cues.empty(); }
    /// The indices of the cues at `seconds`, in their order, into `out`.
    void at(double seconds, std::vector<std::size_t>& out) const;
    /// The next time after `seconds` a cue starts or one of the current ends; infinite when none does.
    [[nodiscard]] double nextChange(double seconds) const;

private:
    std::vector<Cue> m_cues;
    std::vector<double> m_endsBy; ///< the latest end among the cues up to each
};

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace {

constexpr double never = std::numeric_limits<double>::infinity();

bool isDigit(char c) { return c >= '0' && c <= '9'; }
bool isLetter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool isBlank(char c) { return c == ' ' || c == '\t'; }

std::string_view trimmed(std::string_view s) {
    while (!s.empty() && isBlank(s.front())) s.remove_prefix(1);
    while (!s.empty() && isBlank(s.back())) s.remove_suffix(1);
    return s;
}

void appendUtf8(std::string& out, char32_t c) {
    if (c == 0 || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000)) c = 0xFFFD;
    const auto add = [&](char32_t byte) { out += static_cast<char>(static_cast<unsigned char>(byte)); };
    if (c < 0x80) {
        add(c);
    } else if (c < 0x800) {
        add(0xC0 | (c >> 6));
        add(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        add(0xE0 | (c >> 12));
        add(0x80 | ((c >> 6) & 0x3F));
        add(0x80 | (c & 0x3F));
    } else {
        add(0xF0 | (c >> 18));
        add(0x80 | ((c >> 12) & 0x3F));
        add(0x80 | ((c >> 6) & 0x3F));
        add(0x80 | (c & 0x3F));
    }
}

/// UTF-16 without its byte order mark, as UTF-8.
std::string fromUtf16(std::string_view bytes, bool bigEndian) {
    const auto unit = [&](std::size_t i) {
        const auto first = static_cast<unsigned char>(bytes[i]);
        const auto second = static_cast<unsigned char>(bytes[i + 1]);
        return static_cast<char32_t>(bigEndian ? first << 8 | second : second << 8 | first);
    };
    std::string out;
    out.reserve(bytes.size() / 2);
    for (std::size_t i = 0; i + 1 < bytes.size(); i += 2) {
        char32_t c = unit(i);
        if (c >= 0xD800 && c < 0xDC00 && i + 3 < bytes.size()) {
            if (const char32_t low = unit(i + 2); low >= 0xDC00 && low < 0xE000) {
                c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
                i += 2;
            }
        }
        appendUtf8(out, c);
    }
    return out;
}

/// The next line of `text` from `at`, without its end (\n, \r\n or \r alone); `at` moves past it.
std::string_view nextLine(std::string_view text, std::size_t& at) {
    const std::size_t end = std::min(text.find_first_of("\r\n", at), text.size());
    const std::string_view line = text.substr(at, end - at);
    at = end;
    if (at < text.size()) at += text.substr(at).starts_with("\r\n") ? 2 : 1;
    return line;
}

/// The time `s` begins with (`1:02:03,450`, `02:03.45`: hours may be missing), taken off it.
std::optional<double> takeTime(std::string_view& s) {
    constexpr std::size_t mostDigits = 9;
    double total = 0;
    int fields = 0;
    std::string_view rest = s;
    const auto digits = [&]() -> std::optional<std::string_view> {
        std::size_t n = 0;
        while (n < rest.size() && isDigit(rest[n])) ++n;
        if (n == 0 || n > mostDigits) return std::nullopt;
        const std::string_view taken = rest.substr(0, n);
        rest.remove_prefix(n);
        return taken;
    };
    const auto value = [](std::string_view number) {
        double v = 0;
        for (const char c : number) v = v * 10 + (c - '0');
        return v;
    };
    for (;;) {
        const auto field = digits();
        if (!field) return std::nullopt;
        total = total * 60 + value(*field);
        ++fields;
        if (fields == 3 || !rest.starts_with(':')) break;
        rest.remove_prefix(1);
    }
    if (fields < 2) return std::nullopt;
    if (rest.starts_with(',') || rest.starts_with('.')) {
        rest.remove_prefix(1);
        const auto fraction = digits();
        if (!fraction) return std::nullopt;
        total += value(*fraction) / std::pow(10.0, static_cast<double>(fraction->size()));
    }
    s = rest;
    return total;
}

/// A cue's times, when `line` has them. What follows them is where to put it: left out.
std::optional<std::pair<double, double>> timesOf(std::string_view line) {
    line = trimmed(line);
    const auto start = takeTime(line);
    if (!start) return std::nullopt;
    line = trimmed(line);
    if (!line.starts_with("-->")) return std::nullopt;
    line = trimmed(line.substr(3));
    const auto end = takeTime(line);
    if (!end || (!line.empty() && !isBlank(line.front()))) return std::nullopt;
    return std::pair{*start, *end};
}

/// The character a WebVTT `&name;` at the start of `s` stands for, and its length in `s`.
std::optional<std::pair<char32_t, std::size_t>> entityAt(std::string_view s) {
    constexpr std::size_t longest = 10; // &#x10FFFF;
    const std::size_t end = s.substr(0, longest).find(';');
    if (end == std::string_view::npos || end < 2) return std::nullopt;
    std::string_view name = s.substr(1, end - 1);
    constexpr std::pair<std::string_view, char32_t> named[] = {{"amp", U'&'},      {"lt", U'<'},       {"gt", U'>'},
                                                               {"quot", U'"'},     {"apos", U'\''},    {"nbsp", 0xA0},
                                                               {"lrm", 0x200E}, {"rlm", 0x200F}};
    for (const auto& [known, c] : named)
        if (name == known) return std::pair{c, end + 1};
    if (!name.starts_with('#')) return std::nullopt;
    name.remove_prefix(1);
    const bool hex = name.starts_with('x') || name.starts_with('X');
    if (hex) name.remove_prefix(1);
    std::uint32_t code = 0;
    const auto [stopped, error] = std::from_chars(name.data(), name.data() + name.size(), code, hex ? 16 : 10);
    if (name.empty() || error != std::errc{} || stopped != name.data() + name.size()) return std::nullopt;
    return std::pair{static_cast<char32_t>(code), end + 1};
}

/// What a cue's text shows: its markup taken out.
std::vector<CuePart> partsOf(std::string_view text, bool entities) {
    std::vector<CuePart> parts;
    int bold = 0;
    int underline = 0;
    const auto target = [&]() -> std::string& {
        if (parts.empty() || parts.back().bold != bold > 0 || parts.back().underline != underline > 0)
            parts.push_back({.text = {}, .bold = bold > 0, .underline = underline > 0});
        return parts.back().text;
    };
    for (std::size_t i = 0; i < text.size();) {
        const std::string_view rest = text.substr(i);
        if (rest[0] == '<' && rest.size() > 1 && (isLetter(rest[1]) || isDigit(rest[1]) || rest[1] == '/')) {
            // "<3" is a heart, <00:00:01.000> a karaoke's time.
            const std::size_t end = rest.find('>');
            const std::string_view tag = end == std::string_view::npos ? std::string_view{} : rest.substr(1, end - 1);
            if (!tag.empty() && (!isDigit(tag[0]) || tag.contains(':'))) {
                const bool closes = tag[0] == '/';
                const std::string_view inner = tag.substr(closes ? 1 : 0);
                const std::string_view name = inner.substr(0, inner.find_first_of(" \t\n.")); // <b.loud>: a class
                int* const level = name == "b" || name == "B" ? &bold : name == "u" || name == "U" ? &underline : nullptr;
                if (level) *level = closes ? std::max(0, *level - 1) : *level + 1;
                i += end + 1;
                continue;
            }
        } else if (rest.starts_with("{\\")) {
            if (const std::size_t end = rest.find('}'); end != std::string_view::npos) {
                i += end + 1;
                continue;
            }
        } else if (entities && rest[0] == '&') {
            if (const auto entity = entityAt(rest)) {
                appendUtf8(target(), entity->first);
                i += entity->second;
                continue;
            }
        }
        target() += rest[0];
        ++i;
    }
    // No blank lines around it, nor parts of nothing.
    constexpr std::string_view blanks = " \t\n";
    while (!parts.empty()) {
        std::string& first = parts.front().text;
        first.erase(0, std::min(first.find_first_not_of(blanks), first.size()));
        if (!first.empty()) break;
        parts.erase(parts.begin());
    }
    while (!parts.empty()) {
        std::string& last = parts.back().text;
        last.erase(last.find_last_not_of(blanks) + 1); // npos + 1: all of it
        if (!last.empty()) break;
        parts.pop_back();
    }
    return parts;
}

/// `s` cut to `most` bytes, not inside a character.
std::string_view cutTo(std::string_view s, std::size_t most) {
    if (s.size() <= most) return s;
    while (most > 0 && (static_cast<unsigned char>(s[most]) & 0xC0) == 0x80) --most;
    return s.substr(0, most);
}

} // namespace

std::expected<Subtitles, std::string> Subtitles::parse(std::string_view bytes) {
    if (bytes.size() > maxBytes) return std::unexpected{std::string{"too large to be subtitles"}};
    std::string converted;
    if (bytes.starts_with("\xFF\xFE") || bytes.starts_with("\xFE\xFF")) {
        converted = fromUtf16(bytes.substr(2), bytes[0] == '\xFE');
        bytes = converted;
    }
    if (bytes.starts_with("\xEF\xBB\xBF")) bytes.remove_prefix(3);
    const bool web = bytes.starts_with("WEBVTT");

    Subtitles made;
    std::size_t at = 0;
    std::optional<std::pair<double, double>> times;
    while (at < bytes.size() || times) {
        if (!times) {
            times = timesOf(nextLine(bytes, at));
            continue;
        }
        // Its text: up to an empty line, or the next cue's times where that line is missing (its number is no text).
        std::string text;
        std::optional<std::pair<double, double>> next;
        std::size_t lastLine = 0;
        while (at < bytes.size()) {
            const std::string_view line = nextLine(bytes, at);
            if (trimmed(line).empty()) break;
            if (line.contains("-->")) {
                next = timesOf(line);
                if (next && std::ranges::all_of(trimmed(std::string_view{text}.substr(lastLine)), isDigit))
                    text.resize(lastLine);
                if (next) break;
            }
            if (text.size() >= maxCueBytes) continue;
            if (!text.empty()) text += '\n';
            lastLine = text.size();
            text += cutTo(line, maxCueBytes - std::min(text.size(), maxCueBytes));
        }
        if (times->second > times->first)
            if (auto parts = partsOf(text, web); !parts.empty())
                made.m_cues.push_back({.start = times->first, .end = times->second, .parts = std::move(parts)});
        times = next;
    }
    if (made.m_cues.empty() && !web) return std::unexpected{std::string{"not an .srt or .vtt file: no cue in it"}};

    std::ranges::stable_sort(made.m_cues, {}, &Cue::start);
    made.m_endsBy.reserve(made.m_cues.size());
    double latest = 0;
    for (const Cue& cue : made.m_cues) made.m_endsBy.push_back(latest = std::max(latest, cue.end));
    return made;
}

void Subtitles::at(double seconds, std::vector<std::size_t>& out) const {
    out.clear();
    const auto after = std::ranges::upper_bound(m_cues, seconds, {}, &Cue::start);
    const auto started = static_cast<std::size_t>(after - m_cues.begin());
    // The first whose end, or an earlier one's, is still to come: before it all are over.
    const auto from = std::ranges::upper_bound(m_endsBy.begin(), m_endsBy.begin() + (after - m_cues.begin()), seconds);
    for (auto i = static_cast<std::size_t>(from - m_endsBy.begin()); i < started && out.size() < maxAtOnce; ++i)
        if (m_cues[i].end > seconds) out.push_back(i);
}

double Subtitles::nextChange(double seconds) const {
    const auto after = std::ranges::upper_bound(m_cues, seconds, {}, &Cue::start);
    double next = after == m_cues.end() ? never : after->start;
    const auto from = std::ranges::upper_bound(m_endsBy.begin(), m_endsBy.begin() + (after - m_cues.begin()), seconds);
    for (auto i = m_cues.begin() + (from - m_endsBy.begin()); i != after; ++i)
        if (i->end > seconds) next = std::min(next, i->end);
    return next;
}

} // namespace imlui::video
