// Icons: the glyph an icon name draws with. An icon pack (imlui.theme.icon_pack) is a font and its codepoints, and its
// names are its own: Material Icons Round's ("close", "home") in the pack "material", Fluent UI System Icons'
// ("dismiss", "chevron_down") in "fluent". There is no translation between packs. No pack is guaranteed; a program
// links the packs of the skins it chose and those it added (cmake/ImluiSkins.cmake, imlui.theme.linked_icons).
//
// An app's icon name (an element's `icon` prop, a painter's icon, `hasIcon()`) goes through the theme's `icons` map
// first (useIconAliases(): an app's alias -> a name, plain or qualified): appIcon() gives what it draws. The icons a
// skin draws for its controls (a checkbox's check, a dialog's close) don't: the map is the app's, so `check = "..."`
// changes an app's `Icon { "check" }` and not the checkbox. Then a plain name is resolved in this order:
//   1. the active skin's pack (useIconPack(): the theme sets its design's Design::iconPack), by that pack's own name;
//   2. the other linked packs, in their order, by their own names.
// A qualified name ("fluent:dismiss", "material:home") is that pack's own glyph only. A name nothing draws is missing:
// drawIcon() (imlui.draw.primitives) draws a placeholder box in its place, and reportMissingIcon() logs it once per name
// when missing-icon warnings are on (defaultConfig() turns them on in a dev build, EngineConfig::missingIconWarnings).
//
// Each skin draws its own pack's names and lists them (Skin::iconNames(), imlui.skin.base); the skin test kit
// checks that the skin's pack has every one and that the skin draws no other.
export module imlui.theme.icons;

import std;

import imgui;
import imlui.diag.cache_registry;
import imlui.log;
import imlui.resources;
export import imlui.theme.icon_pack;
import imlui.theme.font_check;
import imlui.theme.linked_icons;

export namespace imlui {

/// Loads the font and the codepoints of every icon pack (the linked ones, and those addIconPack() added) from
/// `resources`, which must outlive the font atlas (see loadFonts()); a pack added later is loaded then, from the same
/// resources. A pack whose font or codepoints can't be read is logged and draws nothing. Call after loadFonts() (which
/// clears the font atlas).
void loadIcons(const Resources& resources);
/// Forgets the packs' fonts and the resources loadIcons() read from, and lets go of the fonts' bytes: until the next
/// loadIcons() no pack has a font (iconPackFont() is nullptr), and a pack added meanwhile is loaded then. The code
/// points read stay. Call when the font atlas is cleared or destroyed, before the resources go away, as
/// clearFontLibrary().
void clearIcons();

/// Adds `pack` after the linked ones, or replaces the pack of its name where it is (a linked one included): an app's
/// or a test's own pack at run time. Loaded at once when loadIcons() ran. Main thread, between frames.
void addIconPack(IconPack pack);
/// Removes pack `name` (linked or added); false when there is none. Its font stays in the atlas until it is cleared.
/// For tests, and for a host that takes back a pack it added. Main thread, between frames.
bool removeIconPack(std::string_view name);
/// The packs' names in the order a plain name tries them after the active one: the linked packs, then those
/// addIconPack() added. What `iconPacks()` returns in Lua.
[[nodiscard]] std::vector<std::string> iconPackNames();
/// The pack named `name`; nullptr when none is linked or added. Valid until the next addIconPack() or removeIconPack().
[[nodiscard]] const IconPack* findIconPack(std::string_view name);
/// The font of pack `name`, nullptr when there is no such pack, loadIcons() didn't run or its font couldn't be loaded.
[[nodiscard]] ImFont* iconPackFont(std::string_view name);
/// The code point pack `pack` draws its own icon `name` with, at the design size nearest `pixels` it has: what
/// "<pack>:<name>" draws. 0 when there is no such pack or its codepoints lack the name. Needs no font.
[[nodiscard]] unsigned iconPackCode(std::string_view pack, std::string_view name, float pixels = 20.0f);

/// Makes pack `name` the one a plain icon name tries first, from the next icon drawn (the theme sets its design's
/// between frames); "" or a pack that isn't linked: none first, the packs in their order.
void useIconPack(std::string_view name);
/// The name useIconPack() was last given.
[[nodiscard]] std::string_view activeIconPack();

/// An app's icon alias: `name` (a plain name) draws `target`, a plain or a qualified name resolved without the aliases
/// (theme { icons = { close = "dismiss", back = "material:arrow_back" } }).
struct IconAlias {
    std::string name;
    std::string target;
};
/// Makes `aliases` the ones a plain name is looked up in first (the theme sets its `icons` between frames). A later
/// alias of the same name wins.
void useIconAliases(std::span<const IconAlias> aliases);
/// The target alias `name` draws, empty when there is none.
[[nodiscard]] std::string_view iconAlias(std::string_view name);
/// What an app's icon name draws: its alias's target when the theme's `icons` map has `name` (a plain name), else
/// `name`. The elements pass their icon props through it before a skin draws them; a skin's own icons don't. Valid
/// until the next useIconAliases() (between frames) or as long as `name`.
[[nodiscard]] std::string_view appIcon(std::string_view name);

/// The glyph an icon name draws with: its font, its UTF-8 text and code point, whether it is centered on its ink box
/// (IconPack::centerInk) and the pack it is from. No font and empty text for a missing name (no linked pack draws it).
struct IconGlyph {
    ImFont* font = nullptr;
    std::string text;
    unsigned code = 0;
    bool centered = false;
    std::string_view pack; ///< its pack's name; valid until the next addIconPack() or removeIconPack()
};
/// `name` resolved in the packs as the module comment says, without the `icons` map (pass an app's name through
/// appIcon() first); `pixels` picks a pack's design size (see IconPack::sizes), the nearest it has.
[[nodiscard]] IconGlyph iconGlyph(std::string_view name, float pixels = 20.0f);

/// Whether a linked pack draws app icon name `name` (plain or qualified, through appIcon() and then as iconGlyph()
/// resolves it). What `hasIcon()` returns in Lua. Not what a control asks to lay out its icon: that is showsIcon().
[[nodiscard]] bool hasIcon(std::string_view name);

/// Whether a control shows an icon for `name`: any name but the empty one, as a name no pack has draws the placeholder
/// box in its place, so a typo or a pack the build left out shows instead of vanishing.
[[nodiscard]] constexpr bool showsIcon(std::string_view name) { return !name.empty(); }

/// Turns the missing-icon warnings on or off (off by default; the Engine sets EngineConfig::missingIconWarnings, which
/// defaultConfig() turns on in a dev build), and forgets which names were reported (also forgotten every
/// maxReportedIcons names, so a script that makes up names can't grow the set for good).
void setMissingIconWarnings(bool on);
/// Whether they are on.
[[nodiscard]] bool missingIconWarnings();
/// Logs that `name` is missing (no linked pack draws it), once per name, when the warnings are on: true when it logged
/// now. drawIcon() calls it when it draws the placeholder.
bool reportMissingIcon(std::string_view name);
/// Calls `recorder` with the name of every icon drawIcon() draws (the empty one too), until it is set to nothing: the
/// skin test kit checks the names a skin draws against its iconNames(). Main thread.
void setIconDrawRecorder(std::function<void(std::string_view)> recorder);
/// What drawIcon() calls with each name it draws.
void noteIconDrawn(std::string_view name);

/// How many reported names reportMissingIcon() remembers before it forgets them all (and may report them again).
inline constexpr std::size_t maxReportedIcons = 256;

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// Hashes std::string and std::string_view alike, so a lookup by name doesn't build a std::string.
struct NameHash {
    using is_transparent = void;
    std::size_t operator()(std::string_view name) const noexcept { return std::hash<std::string_view>{}(name); }
};
using CodeTable = std::unordered_map<std::string, unsigned, NameHash, std::equal_to<>>;
using NameTable = std::unordered_map<std::string, std::string, NameHash, std::equal_to<>>;

/// An icon's code point at one of its pack's design sizes.
struct SizedCode {
    int size;
    unsigned code;
};
using SizedTable = std::unordered_map<std::string, std::vector<SizedCode>, NameHash, std::equal_to<>>;

/// A pack and what loadIcons() made of it. Not `Entry` or `Pack`: an anonymous-namespace type of the same name in
/// another module's map clashes under the Itanium ABI (see imlui.skin.registry's SkinEntry).
struct IconPackEntry {
    IconPack pack;
    ImFont* font = nullptr;  ///< null before loadIcons(), or when the font couldn't be loaded
    ResourceData bytes;      ///< the font's data, which the atlas points into without a copy
    CodeTable codes;         ///< "<name>[_<size>]" -> code point
    SizedTable sized;        ///< "<name>" -> its code points by design size, in the pack's order of sizes
};

/// The highest code point a glyph can have: Unicode's last.
constexpr unsigned maxIconCode = 0x10FFFF;
static_assert(sizeof(ImWchar) == 4, "a 16-bit ImWchar would cut an icon's code point");

/// The packs and the module's state. Function-local, like the other theme state touched before main().
struct IconState {
    std::vector<std::unique_ptr<IconPackEntry>> packs; ///< the order a plain name tries them in, after the active one
    /// Entries addIconPack() replaced: the atlas may still point into their font's bytes, kept until it is cleared.
    std::vector<std::unique_ptr<IconPackEntry>> retired;
    bool listed = false;                 ///< the linked packs were added
    const Resources* resources = nullptr; ///< what loadIcons() read from: a pack added later loads from it
    std::string active;                  ///< useIconPack()'s name
    IconPackEntry* activeEntry = nullptr; ///< its entry, null when it isn't one
    bool warnings = false;
    std::set<std::string, std::less<>> reported; ///< the missing names logged so far
    NameTable aliases;                           ///< the theme's `icons`: alias -> target
    std::function<void(std::string_view)> recorder;
};

IconState& iconState() {
    static IconState s;
    return s;
}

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

/// Reads a codepoints file (one "name hex" pair per line, as Material Icons ships it) into `table`. A code point
/// beyond U+10FFFF, which no font has, is skipped, with one warning for pack `pack`.
void readCodepoints(const Resources& resources, std::string_view pack, std::string_view name, CodeTable& table) {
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
    std::size_t beyond = 0;
    std::string_view first;
    for (std::size_t i = 0; i + 1 < words.size(); i += 2) {
        unsigned code = 0;
        const std::string_view hex = words[i + 1];
        const auto [ptr, ec] = std::from_chars(hex.data(), hex.data() + hex.size(), code, 16);
        if (ec != std::errc{} || ptr != hex.data() + hex.size()) continue;
        if (code > maxIconCode) {
            if (beyond++ == 0) first = words[i];
            continue;
        }
        table[std::string{words[i]}] = code;
    }
    if (beyond > 0)
        log::warn("icon pack '{}': {} code point(s) beyond U+10FFFF, Unicode's last, in '{}' skipped ('{}' the first)",
                  pack, beyond, name, first);
}

/// Fills `e.sized` from `e.codes`: an icon is looked up every frame it is drawn, so its sizes are gathered here once
/// and ownCode() builds no "<name>_<size>" key.
void gatherSizes(IconPackEntry& e) {
    e.sized.clear();
    for (const int size : e.pack.sizes) {
        const std::string suffix = std::format("_{}", size);
        for (const auto& [name, code] : e.codes) {
            if (name.size() <= suffix.size() || !name.ends_with(suffix)) continue;
            e.sized[name.substr(0, name.size() - suffix.size())].push_back({size, code});
        }
    }
}

/// Loads `e`'s font and codepoints from `resources`.
void loadPack(IconPackEntry& e, const Resources& resources) {
    e.font = addIconFont(resources, e.pack.font, e.bytes);
    readCodepoints(resources, e.pack.name, e.pack.codepoints, e.codes);
    gatherSizes(e);
}

IconPackEntry* findEntry(IconState& s, std::string_view name) {
    for (const auto& e : s.packs)
        if (e->pack.name == name) return e.get();
    return nullptr;
}

/// Adds `pack` to `s`, replacing the one of its name where it is.
void insertPack(IconState& s, IconPack pack) {
    auto e = std::make_unique<IconPackEntry>();
    e->pack = std::move(pack);
    if (s.resources) loadPack(*e, *s.resources);
    const auto same = std::ranges::find_if(s.packs, [&](const auto& p) { return p->pack.name == e->pack.name; });
    if (same != s.packs.end()) {
        s.retired.push_back(std::move(*same));
        *same = std::move(e);
    } else {
        s.packs.push_back(std::move(e));
    }
    s.activeEntry = findEntry(s, s.active);
}

/// The module's state with the linked packs listed: every entry point starts here.
IconState& packs() {
    IconState& s = iconState();
    if (!s.listed) {
        s.listed = true;
        for (const LinkedIconPack& linked : linkedIconPacks())
            if (linked.pack) insertPack(s, linked.pack());
    }
    return s;
}

/// The code `e` draws its own name `own` with at `pixels`: at the design size nearest `pixels` it has (a tie: the one
/// listed first), else `own` as it is.
unsigned ownCode(const IconPackEntry& e, std::string_view own, float pixels) {
    if (const auto sizes = e.sized.find(own); sizes != e.sized.end())
        return std::ranges::min_element(sizes->second, {}, [pixels](const SizedCode& c) {
                   return std::abs(static_cast<float>(c.size) - pixels);
               })->code;
    const auto it = e.codes.find(own);
    return it != e.codes.end() ? it->second : 0;
}

/// `e`'s glyph for `code`, empty when there is none (0, no font, not in the font, beyond Unicode).
IconGlyph glyphOf(const IconPackEntry& e, unsigned code) {
    if (code == 0 || code > maxIconCode || !e.font || !e.font->IsGlyphInFont(static_cast<ImWchar>(code))) return {};
    std::string text = utf8(code);
    if (text.empty()) return {};
    return {e.font, std::move(text), code, e.pack.centerInk, e.pack.name};
}

/// `names` as "a, b, c", "none" when empty.
std::string listed(const std::vector<std::string>& names) {
    std::string out;
    for (const std::string& n : names) {
        if (!out.empty()) out += ", ";
        out += n;
    }
    return out.empty() ? std::string{"none"} : out;
}

} // namespace

void loadIcons(const Resources& resources) {
    // The atlas was cleared (loadFonts()): the fonts of every pack went with it, the retired ones' too.
    IconState& s = packs();
    s.resources = &resources;
    s.retired.clear();
    for (const auto& e : s.packs)
        loadPack(*e, resources);
}

void clearIcons() {
    IconState& s = iconState();
    s.resources = nullptr;
    s.retired.clear();
    for (const auto& e : s.packs) {
        e->font = nullptr;
        e->bytes = {};
    }
}

void addIconPack(IconPack pack) { insertPack(packs(), std::move(pack)); }

std::vector<std::string> iconPackNames() {
    std::vector<std::string> names;
    for (const auto& e : packs().packs)
        names.push_back(e->pack.name);
    return names;
}

const IconPack* findIconPack(std::string_view name) {
    const IconPackEntry* e = findEntry(packs(), name);
    return e ? &e->pack : nullptr;
}

ImFont* iconPackFont(std::string_view name) {
    const IconPackEntry* e = findEntry(packs(), name);
    return e ? e->font : nullptr;
}

unsigned iconPackCode(std::string_view pack, std::string_view name, float pixels) {
    const IconPackEntry* e = findEntry(packs(), pack);
    return e && !name.empty() ? ownCode(*e, name, pixels) : 0;
}

bool removeIconPack(std::string_view name) {
    IconState& s = packs();
    const auto it = std::ranges::find_if(s.packs, [&](const auto& p) { return p->pack.name == name; });
    if (it == s.packs.end()) return false;
    s.retired.push_back(std::move(*it)); // the atlas may still point into its font's bytes
    s.packs.erase(it);
    s.activeEntry = findEntry(s, s.active);
    return true;
}

void useIconPack(std::string_view name) {
    IconState& s = packs();
    if (s.active == name) return;
    s.active = name;
    s.activeEntry = findEntry(s, name);
}

std::string_view activeIconPack() { return iconState().active; }

namespace {

/// `name` without the aliases: qualified, that pack's own glyph; plain, the active pack's, then the others'.
IconGlyph resolve(IconState& s, std::string_view name, float pixels) {
    if (name.empty()) return {};
    if (const std::size_t colon = name.find(':'); colon != std::string_view::npos) {
        const IconPackEntry* e = findEntry(s, name.substr(0, colon));
        const std::string_view rest = name.substr(colon + 1);
        if (!e || rest.empty()) return {};
        return glyphOf(*e, ownCode(*e, rest, pixels));
    }
    if (s.activeEntry)
        if (IconGlyph g = glyphOf(*s.activeEntry, ownCode(*s.activeEntry, name, pixels)); g.font) return g;
    for (const auto& e : s.packs) {
        if (e.get() == s.activeEntry) continue;
        if (IconGlyph g = glyphOf(*e, ownCode(*e, name, pixels)); g.font) return g;
    }
    return {};
}

} // namespace

void useIconAliases(std::span<const IconAlias> aliases) {
    IconState& s = iconState();
    s.aliases.clear();
    for (const IconAlias& a : aliases)
        s.aliases.insert_or_assign(a.name, a.target);
}

std::string_view iconAlias(std::string_view name) {
    const IconState& s = iconState();
    const auto it = s.aliases.find(name);
    return it != s.aliases.end() ? std::string_view{it->second} : std::string_view{};
}

std::string_view appIcon(std::string_view name) {
    if (name.empty() || name.find(':') != std::string_view::npos) return name;
    const IconState& s = iconState();
    const auto it = s.aliases.find(name);
    return it != s.aliases.end() ? std::string_view{it->second} : name;
}

IconGlyph iconGlyph(std::string_view name, float pixels) { return resolve(packs(), name, pixels); }

bool hasIcon(std::string_view name) { return iconGlyph(appIcon(name)).font != nullptr; }

void setMissingIconWarnings(bool on) {
    IconState& s = iconState();
    s.warnings = on;
    s.reported.clear();
}

bool missingIconWarnings() { return iconState().warnings; }

void setIconDrawRecorder(std::function<void(std::string_view)> recorder) { iconState().recorder = std::move(recorder); }

void noteIconDrawn(std::string_view name) {
    if (const auto& r = iconState().recorder) r(name);
}

bool reportMissingIcon(std::string_view name) {
    IconState& s = packs();
    if (!s.warnings || name.empty() || s.reported.contains(name)) return false;
    if (s.reported.size() >= maxReportedIcons) s.reported.clear(); // the cap: names made up without end
    s.reported.emplace(name);
    const std::string linked = listed(iconPackNames());
    const std::size_t colon = name.find(':');
    if (colon != std::string_view::npos && !findEntry(s, name.substr(0, colon)))
        log::warn("icon '{}': no icon pack '{}' is linked (linked: {}); drawn as a placeholder box", name,
                  name.substr(0, colon), linked);
    else
        log::warn("icon '{}' isn't in any linked icon pack ({}); drawn as a placeholder box. A build links more with "
                  "imlui_add_app's ICONS (docs/theming.md, \"Icons\")",
                  name, linked);
    return true;
}

namespace {

// The cache registry (imlui.diag.cache_registry): the missing names reported, cleared at maxReportedIcons.
const bool registeredReported =
    diag::registerCache("icons.reportedMissing", diag::Bound::cap(maxReportedIcons), [](const diag::CacheContext&) {
        return diag::CacheSize{.entries = iconState().reported.size()};
    });

} // namespace

} // namespace imlui
