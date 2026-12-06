// Icons: the Material Icons font and its name -> codepoint table, and the icon set of the design in use (an IconSet: a
// font of its own for the Material names it maps, as the Fluent design draws Fluent UI System Icons).
export module imlui.theme.icons;

import std;

import imgui;
import imlui.log;
import imlui.resources;
import imlui.theme.font_check;

export namespace imlui {

/// A design's icons: its own icon font for the Material icon names it maps, each name it leaves unmapped drawn with
/// Material Icons. The theme makes its design's set the one in use (useIconSet()).
struct IconSet {
    std::string font;       ///< the icon font's resource name ("imlui:/fonts/FluentSystemIcons-Regular.ttf")
    std::string codepoints; ///< its name -> codepoint table: one "name hex" pair per line, as Material Icons ships it
    /// Material icon name -> this font's name ("close" -> "dismiss"), in any order.
    std::vector<std::pair<std::string, std::string>> names;
    /// The design sizes (px) the font has each icon at, as a `_<size>` suffix of the codepoints' names ("dismiss_20");
    /// empty: the names have no suffix. The size nearest the pixels drawn is used, a tie going to the one listed
    /// first; a name missing at that size takes the next nearest.
    std::vector<int> sizes;
};

/// Loads Material Icons Round and its name -> codepoint table (`imlui:/fonts/MaterialIconsRound-Regular.otf`,
/// `.codepoints`) from `resources`, which must outlive the font atlas (see loadFonts()), and the icon set in use, if
/// any (useIconSet()); a set made the one in use later is loaded then, from the same resources. Call after
/// loadFonts() (which clears the font atlas).
void loadIcons(const Resources& resources);

/// The icon font, or nullptr if it could not be loaded.
[[nodiscard]] ImFont* iconFont();

/// UTF-8 for a Material icon name ("home", "add", ...); empty if unknown or beyond Unicode.
[[nodiscard]] std::string iconText(std::string_view name);

[[nodiscard]] bool hasIcon(std::string_view name);

/// Draws the Material icon names `set` maps with its font, from the next icon drawn (the theme sets its design's
/// between frames); null: Material Icons only. Loads its font and codepoints the first time (after loadIcons(); a
/// font that can't be loaded is logged, and the names stay Material's). The set is kept alive while in use.
void useIconSet(std::shared_ptr<const IconSet> set);
/// The icon set in use, null when none.
[[nodiscard]] const IconSet* iconSet();
/// The font of the icon set in use, nullptr when none is in use or its font couldn't be loaded.
[[nodiscard]] ImFont* iconSetFont();
/// The name the icon set in use gives Material icon `name`, empty when it maps none (or no set is in use).
[[nodiscard]] std::string_view iconSetName(std::string_view name);
/// The code point the icon set in use draws Material name `name` with, at the design size nearest `pixels` that its
/// font has; 0 when the name isn't mapped, the set has no font, or none is in use.
[[nodiscard]] unsigned iconSetCode(std::string_view name, float pixels = 20.0f);

/// The glyph an icon name draws with: its font, its UTF-8 text, and whether it is a glyph of the icon set in use
/// (`centered` on its ink box, as an icon set's glyphs needn't share Material's baseline). Empty text for an unknown
/// name.
struct IconGlyph {
    ImFont* font = nullptr;
    std::string text;
    unsigned code = 0;
    bool centered = false;
};
/// `pixels` picks an icon set's design size (see IconSet::sizes), the nearest it has.
[[nodiscard]] IconGlyph iconGlyph(std::string_view name, float pixels = 20.0f);

} // namespace imlui

module :private;

namespace imlui {

namespace {
ImFont* icons = nullptr;
ResourceData iconBytes; ///< the font's data, which the atlas points into without a copy
/// Hashes std::string and std::string_view alike, so a lookup by name doesn't build a std::string.
struct NameHash {
    using is_transparent = void;
    std::size_t operator()(std::string_view name) const noexcept { return std::hash<std::string_view>{}(name); }
};
using CodeTable = std::unordered_map<std::string, unsigned, NameHash, std::equal_to<>>;
CodeTable iconCodes;

/// The resources loadIcons() read from: an icon set made the one in use later loads from them.
const Resources* iconResources = nullptr;

/// An icon set's font in the atlas, by resource name, with its data (as iconBytes). Not `LoadedFont` or `Entry`: an
/// anonymous-namespace type of the same name in another module's map clashes under the Itanium ABI (see
/// imlui.skin.registry's SkinEntry).
struct IconSetFont {
    ImFont* font = nullptr;
    ResourceData bytes;
};
/// The icon set fonts and codepoint tables loaded since the atlas was last cleared (loadIcons()), by resource name: a
/// design switched back to finds its set's font here instead of adding it to the atlas again.
std::map<std::string, IconSetFont, std::less<>> setFonts;
std::map<std::string, CodeTable, std::less<>> setCodes;

/// The icon set in use: the set, its Material name table, and its font and codepoints once loaded.
struct ActiveIconSet {
    std::shared_ptr<const IconSet> set;
    CodeTable names;                  ///< Material name -> index into set->names
    ImFont* font = nullptr;           ///< null before loadIcons(), or when the font couldn't be loaded
    const CodeTable* codes = nullptr; ///< "<name>[_<size>]" -> code point
};
ActiveIconSet active;

std::string utf8(unsigned c) {
    std::string out;
    if (c < 0x80) {
        out += static_cast<char>(c);
    } else if (c < 0x800) {
        out += static_cast<char>(0xC0 | (c >> 6));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        out += static_cast<char>(0xE0 | (c >> 12));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x110000) {
        out += static_cast<char>(0xF0 | (c >> 18));
        out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
    return out;
}

/// Adds the icon font `name` from `resources` to the atlas, keeping its bytes in `bytes`; nullptr (logged) when it is
/// missing or broken.
ImFont* addIconFont(const Resources& resources, std::string_view name, ResourceData& bytes) {
    bytes = {};
    auto read = resources.read(name);
    if (!read || read->empty()) {
        log::warn("font '{}' not found", name);
        return nullptr;
    }
    if (const auto problem = checkFont(read->bytes())) {
        log::warn("font '{}': {}", name, *problem);
        return nullptr;
    }
    bytes = std::move(*read);
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false; // `bytes` keeps the data alive, like the text fonts' handles
    ImFont* font = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<std::byte*>(bytes.data()),
                                                              static_cast<int>(bytes.size()), 16.0f, &cfg);
    if (!font) bytes = {};
    return font;
}

/// Reads a codepoints file (one "name hex" pair per line, as Material Icons ships it) into `table`.
void readCodepoints(const Resources& resources, std::string_view name, CodeTable& table) {
    table.clear();
    const auto codepoints = resources.read(name);
    if (!codepoints) {
        log::warn("icon codepoints '{}' not found", name);
        return;
    }
    const std::string_view text = codepoints->text();
    std::vector<std::string_view> words;
    for (std::size_t pos = 0; pos < text.size();) {
        const std::size_t start = text.find_first_not_of(" \t\r\n", pos);
        if (start == std::string_view::npos) break;
        std::size_t end = text.find_first_of(" \t\r\n", start);
        if (end == std::string_view::npos) end = text.size();
        words.push_back(text.substr(start, end - start));
        pos = end;
    }
    for (std::size_t i = 0; i + 1 < words.size(); i += 2) {
        unsigned code = 0;
        const std::string_view hex = words[i + 1];
        const auto [ptr, ec] = std::from_chars(hex.data(), hex.data() + hex.size(), code, 16);
        if (ec == std::errc{} && ptr == hex.data() + hex.size()) table[std::string{words[i]}] = code;
    }
}

/// Finds or loads the font and codepoints of the set in use, from iconResources.
void loadSet() {
    active.font = nullptr;
    active.codes = nullptr;
    if (!active.set || !iconResources) return;
    auto font = setFonts.find(active.set->font);
    if (font == setFonts.end()) {
        font = setFonts.try_emplace(active.set->font).first;
        font->second.font = addIconFont(*iconResources, active.set->font, font->second.bytes);
    }
    auto codes = setCodes.find(active.set->codepoints);
    if (codes == setCodes.end()) {
        codes = setCodes.try_emplace(active.set->codepoints).first;
        readCodepoints(*iconResources, active.set->codepoints, codes->second);
    }
    active.font = font->second.font;
    active.codes = &codes->second;
}

} // namespace

void loadIcons(const Resources& resources) {
    // The atlas was cleared (loadFonts()): the icon fonts went with it.
    iconResources = &resources;
    icons = addIconFont(resources, "imlui:/fonts/MaterialIconsRound-Regular.otf", iconBytes);
    readCodepoints(resources, "imlui:/fonts/MaterialIconsRound-Regular.codepoints", iconCodes);
    setFonts.clear();
    setCodes.clear();
    loadSet();
}

ImFont* iconFont() { return icons; }

std::string iconText(std::string_view name) {
    auto it = iconCodes.find(name);
    if (it == iconCodes.end()) return {};
    return utf8(it->second);
}

bool hasIcon(std::string_view name) { return !name.empty() && iconCodes.contains(name); }

void useIconSet(std::shared_ptr<const IconSet> set) {
    if (set == active.set) return;
    active = ActiveIconSet{};
    active.set = std::move(set);
    if (!active.set) return;
    for (std::size_t i = 0; i < active.set->names.size(); ++i)
        active.names.try_emplace(active.set->names[i].first, static_cast<unsigned>(i));
    loadSet();
}

const IconSet* iconSet() { return active.set.get(); }

ImFont* iconSetFont() { return active.font; }

std::string_view iconSetName(std::string_view name) {
    const auto it = active.names.find(name);
    return it != active.names.end() ? std::string_view{active.set->names[it->second].second} : std::string_view{};
}

unsigned iconSetCode(std::string_view name, float pixels) {
    const std::string_view mapped = iconSetName(name);
    if (mapped.empty() || !active.font || !active.codes) return 0;
    std::string key{mapped};
    const std::vector<int>& sizes = active.set->sizes;
    if (sizes.empty()) {
        const auto it = active.codes->find(key);
        return it != active.codes->end() ? it->second : 0;
    }
    // The design sizes nearest first, a tie keeping the listed order.
    std::vector<int> order = sizes;
    std::ranges::stable_sort(order, {}, [pixels](int size) { return std::abs(static_cast<float>(size) - pixels); });
    key += '_';
    const std::size_t base = key.size();
    for (const int size : order) {
        key.resize(base);
        key += std::to_string(size);
        if (const auto it = active.codes->find(key); it != active.codes->end()) return it->second;
    }
    return 0;
}

IconGlyph iconGlyph(std::string_view name, float pixels) {
    if (ImFont* f = iconSetFont()) {
        const unsigned code = iconSetCode(name, pixels);
        if (code != 0 && f->IsGlyphInFont(static_cast<ImWchar>(code))) return {f, utf8(code), code, true};
    }
    const auto it = iconCodes.find(name);
    if (it == iconCodes.end()) return {icons, {}, 0, false};
    return {icons, utf8(it->second), it->second, false};
}

} // namespace imlui
