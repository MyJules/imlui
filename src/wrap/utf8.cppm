// UTF-8 as a C library or a file system wants it: checked, or repaired. What a script or a file gives may be any bytes
// (a Lua string is), and some C APIs end the process over invalid UTF-8 (libdbus). No third-party code.
export module imlui.platform.utf8;

import std;

export namespace imlui::platform {

/// Whether `s` is well-formed UTF-8 (no overlong forms, surrogates or code points past U+10FFFF).
[[nodiscard]] bool validUtf8(std::string_view s);
/// `s` with each malformed part replaced by U+FFFD (as Unicode recommends: one for each maximal part of a sequence,
/// so a cut-off character is one U+FFFD); `s` itself when it is well-formed.
[[nodiscard]] std::string repairUtf8(std::string_view s);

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

} // namespace imlui::platform
