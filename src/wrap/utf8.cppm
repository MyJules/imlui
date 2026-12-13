// UTF-8 as a C library or a file system wants it: checked, or repaired. What a script or a file gives may be any bytes
// (a Lua string is), and some C APIs end the process over invalid UTF-8 (libdbus). And without its case, to sort by.
// No third-party code.
export module imlui.platform.utf8;

import std;

export namespace imlui::platform {

/// Whether `s` is well-formed UTF-8 (no overlong forms, surrogates or code points past U+10FFFF).
[[nodiscard]] bool validUtf8(std::string_view s);
/// `s` with each malformed part replaced by U+FFFD (as Unicode recommends: one for each maximal part of a sequence,
/// so a cut-off character is one U+FFFD); `s` itself when it is well-formed.
[[nodiscard]] std::string repairUtf8(std::string_view s);
/// Puts `s` in lower case (Latin, Greek and Cyrillic letters) into `out`, to compare texts without their case.
void foldCase(std::string_view s, std::string& out);

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace {

/// What the bytes at the start of a string are: a character of `length` bytes, or a malformed part of `length` bytes.
struct Sequence {
    std::size_t length = 1;
    bool valid = false;
};

/// The sequence at the start of `s`, which isn't empty.
Sequence firstSequence(std::string_view s) {
    const auto at = [&](std::size_t i) { return static_cast<unsigned char>(s[i]); };
    const unsigned char lead = at(0);
    if (lead < 0x80) return {1, true};
    if (lead < 0xC2 || lead > 0xF4) return {1, false}; // a continuation byte, an overlong form, past U+10FFFF
    const std::size_t length = lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
    // The second byte's range, narrower where the rest would be an overlong form, a surrogate or past U+10FFFF.
    unsigned char low = 0x80, high = 0xBF;
    if (lead == 0xE0) low = 0xA0;
    if (lead == 0xED) high = 0x9F;
    if (lead == 0xF0) low = 0x90;
    if (lead == 0xF4) high = 0x8F;
    for (std::size_t i = 1; i < length; ++i) {
        if (i >= s.size() || at(i) < low || at(i) > high) return {i, false};
        low = 0x80;
        high = 0xBF;
    }
    return {length, true};
}

} // namespace

bool validUtf8(std::string_view s) {
    while (!s.empty()) {
        const Sequence sequence = firstSequence(s);
        if (!sequence.valid) return false;
        s.remove_prefix(sequence.length);
    }
    return true;
}

std::string repairUtf8(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    while (!s.empty()) {
        const Sequence sequence = firstSequence(s);
        out += sequence.valid ? s.substr(0, sequence.length) : std::string_view{"\xEF\xBF\xBD"};
        s.remove_prefix(sequence.length);
    }
    return out;
}

// UTF-8 sequences of two bytes hold every letter handled here but ASCII's, and their lower case takes two bytes too.
void foldCase(std::string_view s, std::string& out) {
    out.assign(s);
    for (std::size_t i = 0; i < out.size(); ++i) {
        const auto byte = static_cast<unsigned char>(out[i]);
        if (byte >= 'A' && byte <= 'Z') {
            out[i] = static_cast<char>(byte + ('a' - 'A'));
            continue;
        }
        if ((byte & 0xE0) != 0xC0 || i + 1 >= out.size()) continue;
        const auto next = static_cast<unsigned char>(out[i + 1]);
        if ((next & 0xC0) != 0x80) continue;
        unsigned cp = ((byte & 0x1Fu) << 6) | (next & 0x3Fu);
        if ((cp >= 0xC0 && cp <= 0xDE && cp != 0xD7) || (cp >= 0x391 && cp <= 0x3A9) || (cp >= 0x410 && cp <= 0x42F))
            cp += 0x20; // Latin-1, Greek, Cyrillic
        else if (cp >= 0x400 && cp <= 0x40F)
            cp += 0x50; // Cyrillic's letters outside the Russian alphabet's run
        else if (cp == 0x490)
            cp = 0x491; // Cyrillic's ghe with upturn
        else if (cp >= 0x100 && cp <= 0x137 && cp % 2 == 0 && cp != 0x130)
            cp += 1; // Latin Extended-A, which pairs its letters
        out[i] = static_cast<char>(0xC0u | (cp >> 6));
        out[i + 1] = static_cast<char>(0x80u | (cp & 0x3Fu));
        ++i;
    }
}

} // namespace imlui::platform
