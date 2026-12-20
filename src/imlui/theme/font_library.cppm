// Font library: the text fonts in the atlas, loaded by resource name, and the set of them in use.
//
// Every text font, the default design's faces included, is loaded through here: one atlas font per resource name
// and fallback list, created on first use and reused while the resource returns the same bytes. Fonts are
// size-independent (ImGui 1.92 rasterizes glyphs on demand), so one atlas font per face is enough. A theme
// declares its faces as a FontSet (Lua: `ui.theme { fonts = { ... } }`); useFontSet() makes it current.
//
// Every text font also gets the emoji fonts (setEmojiFonts(): a linked feature's, such as Twemoji, then the system's,
// Segoe UI Emoji on Windows) merged in last, after the theme's fallbacks and the face's companions, so a character a
// text font has keeps its text look. Each is read the first time a text needs one of its characters that the fonts
// before it lack, once for all faces (imlui.theme.color_font), so an app that shows no emoji reads none, and the
// system's is read only for an emoji the bundled one lacks. A font with color glyphs (COLR), an emoji font or one a
// theme names, is drawn in color.
export module imlui.theme.font_library;

import std;

import imgui;
import imlui.log;
import imlui.resources;
import imlui.resources.name;
import imlui.theme.color_font;
import imlui.theme.font_check;
import imlui.theme.glyph_boxes;
import imlui.theme.system_fonts;
import imlui.diag.cache_registry;

export namespace imlui {

/// The fonts a theme declares. Every value is a full resource name ("app:/fonts/Inter-Regular.ttf").
struct FontSet {
    std::string regular;               ///< the type scale's Regular face; empty: the built-in face (setBuiltinFaces())
    std::string medium;                ///< the type scale's Medium face; empty: the built-in face
    std::vector<std::string> fallback; ///< merged into every text font, in order, for the glyphs it lacks
    std::map<std::string, std::string, std::less<>> named; ///< extra faces, selected per element by name

    bool operator==(const FontSet&) const = default;
};

/// The faces a FontSet that leaves `regular` or `medium` empty draws with, and what a face that fails to load falls
/// back to: the default design's (Design::regularFont and mediumFont; imlui.theme.theme sets them when the default
/// design is registered or changes). Their failures are logged, not reported as a theme's. Empty (no design registered
/// yet, or a design with no faces), or when they fail too: ImGui's own default font (ImFontAtlas::AddFontDefault(),
/// compiled into ImGui), the last resort, so the library itself names no font. Applies from the next useFontSet().
void setBuiltinFaces(std::string regular, std::string medium);

/// A font file that goes with a face (setFaceCompanions()).
struct FaceCompanion {
    std::string font; ///< a full resource name
    /// The characters from `replacesFrom` to `replacesTo` come from this font even where the face has them, so a set the
    /// face has in part (Roboto's arrows: up and down alone) looks alike. 0: only what the face lacks.
    char32_t replacesFrom = 0;
    char32_t replacesTo = 0;
};

/// Gives the font file `face` its companions: wherever the face is loaded, by any design or theme, they are merged in,
/// in order, after the theme's fallbacks, for the characters those and the face lack. For a skin whose face covers few
/// languages or symbols and that bundles the rest, one per weight, which a FontSet's `fallback`, shared by every face,
/// can't give. A companion that can't be loaded is logged and left out (and replaces nothing). `face` is a full resource
/// name; applies to faces loaded from then on.
void setFaceCompanions(std::string face, std::vector<FaceCompanion> companions);

/// The fonts merged last into every text face, in order, for the emoji and pictographs the theme's fonts lack: an emoji
/// comes from the first that has it, and each is read when it is first asked for one (see the module comment). Full
/// resource names: the linked features' (LinkedFeature::emojiFont: `imlui:/fonts/Twemoji.Mozilla.ttf` with
/// `FEATURES twemoji`), then `system:/fonts/seguiemj.ttf` (Segoe UI Emoji), by default; empty: none. A missing one
/// (another OS, system fonts off) gives no emoji, without a warning when it is a system font. Variation selectors and
/// joiners draw as nothing either way. Applies from the next resetFontLibrary().
void setEmojiFonts(std::vector<std::string> names);
/// The emoji fonts' resource names (setEmojiFonts()).
[[nodiscard]] const std::vector<std::string>& emojiFonts();
/// Whether the emoji font `name` (one of emojiFonts()) was read since the last resetFontLibrary(), also when it wasn't
/// found. For tests and measurements: it is read on the first emoji the fonts before it lack, not before.
[[nodiscard]] bool emojiFontRead(std::string_view name);

/// Whether `name` is a font file there is: a file (not a folder) of the font library's resources (resetFontLibrary()),
/// or a system font (`system:/fonts/<file>`, systemFont()). A design checks the fonts it names when it is registered,
/// and loads them when a theme uses it. False for an invalid name; true for an app font when there are no resources
/// yet (it can't tell), so the error, if any, comes when the font is loaded.
[[nodiscard]] bool fontFileExists(std::string_view name);

/// Forgets every font loaded so far (call right after clearing the atlas) and reads fonts from `resources` from now
/// on. The atlas doesn't copy font data, it points into the bytes Resources::read returned; the library keeps their
/// ResourceData handles as long as it keeps the atlas font, so `resources` (its mounts) must outlive the font atlas.
void resetFontLibrary(const Resources& resources);

/// What is told of the atlas fonts the library takes away: each font useFontSet() removes, before it goes (its bytes
/// still there), and nullptr when clearFontLibrary() forgets them all (the atlas is being cleared or destroyed, and
/// its fonts with it). For what keeps something of its own per font: the textshaping feature's glyph fonts, which share
/// a face's bytes. Null (the default): nothing is told.
using FontRemovedHook = void (*)(ImFont* font);
void setFontRemovedHook(FontRemovedHook hook);

/// Forgets every font and the resources, so nothing is loaded until the next resetFontLibrary(), and lets go of the
/// fonts' bytes. Call when the font atlas is cleared or destroyed (it points into those bytes), before the resources
/// go away.
void clearFontLibrary();

/// Loads every font of `set`, with its fallbacks merged in, into the atlas, reusing fonts already loaded from the
/// same bytes; a resource that now returns other bytes (its file changed) is loaded again. Returns one message per
/// font or fallback that couldn't be loaded (missing, not a font, damaged: see checkFont()). Safe inside a frame: it
/// only adds fonts.
std::vector<std::string> loadFontSet(const FontSet& set);

/// Makes `set` the fonts in use (loading what's missing, failures logged; a face that fails falls back to the
/// built-in one) and removes from the atlas, with their bytes, the fonts replaced by newer bytes and the ones that
/// neither `set` nor the set used before it needs (nor a loadFontSet() since then). Call between frames.
void useFontSet(const FontSet& set);

/// The type scale's Regular / Medium face in use; nullptr before resetFontLibrary() (e.g. a bare ImGui context).
[[nodiscard]] ImFont* regularFace();
[[nodiscard]] ImFont* mediumFace();

/// The face in use named `name`: a FontSet::named key, or "regular" / "medium". nullptr when the set in use
/// doesn't declare it or it couldn't be loaded (and then also when `name` is empty).
[[nodiscard]] ImFont* namedFont(std::string_view name);

/// Whether the set in use declares `name` (true also when that font failed to load: the error was reported then).
[[nodiscard]] bool declaresFont(std::string_view name);

/// `face` (a font of this library) on lines `lines` times its size apart, for ImGui's multi-line input, whose lines are
/// as high as the font size: pushed at `lines` times a text size, it draws what `face` draws at that text size,
/// centered in its higher line. Loaded on first use (safe inside a frame) and kept as long as `face`. nullptr when
/// `face` isn't the library's or `lines` isn't above 1.
[[nodiscard]] ImFont* faceOnLines(ImFont* face, float lines);

/// Atlas fonts the library holds (cached and replaced-but-not-yet-removed); for tests. Bounded by the fonts of the
/// last two sets used and of the loadFontSet() calls since the last useFontSet().
[[nodiscard]] std::size_t libraryFontCount();

/// How many times checkFont() ran since the last resetFontLibrary(); for tests. Each font's bytes are checked once
/// while they live: loading a set again, or the same file as a face and as a fallback, reuses the result.
[[nodiscard]] std::size_t fontCheckCount();

/// The face that replaces the type scale's faces in the current scope (see FontFaceScope); nullptr: none.
[[nodiscard]] ImFont* faceOverride();
/// Sets the face override; returns the previous one, to restore.
ImFont* setFaceOverride(ImFont* face);

} // namespace imlui

module :private;

namespace imlui {

// checkFont() checks the glyphs of code points up to font_check's lastCodepoint: ImGui must reach none beyond it.
static_assert(sizeof(ImWchar) == 4 && lastCodepoint == 0x10FFFF, "font_check's lastCodepoint assumes a 32-bit ImWchar");

namespace {

/// The size the fonts are added at. They are rasterized at the size they are drawn at; a GlyphOffset is in pixels of
/// it.
constexpr float referencePixels = 16.0f;

/// One loaded source: identifies the bytes a font was built from.
struct SourceBytes {
    const std::byte* data = nullptr;
    std::size_t size = 0;
    bool operator==(const SourceBytes&) const = default;
};

struct FontEntry {
    ImFont* font = nullptr;
    std::vector<SourceBytes> sources; ///< the face, then each fallback (empty span: missing)
    /// The bytes the atlas font points into (FontDataOwnedByAtlas = false): kept alive with it. While they are, a
    /// newer read of a changed file can't land at the same address, so `sources` tell the versions apart.
    std::vector<ResourceData> data;
    /// The useFontSet() call (`setsUsed`) that last needed it, or that a loadFontSet() since needed it for.
    std::uint64_t lastUse = 0;
    std::vector<ImWchar> excluded; ///< what the companions replace of the face: ranges, as ImGui's (no end mark)
    std::map<float, ImFont*> onLines; ///< faceOnLines()'s, by line height; a design has one or two
    /// The emoji fonts merged into it (its sources point to them: kept alive as long as they are).
    std::vector<std::shared_ptr<DeferredColorFont>> emoji;
};

const Resources* library = nullptr;
/// The emoji fonts of the fonts loaded since resetFontLibrary(), in emojiFonts()' order, and their names.
std::vector<std::shared_ptr<DeferredColorFont>> emojiSources;
std::vector<std::string> emojiSourceNames;
std::map<std::string, FontEntry, std::less<>> cache; ///< by cacheKey()
std::vector<FontEntry> replaced;                     ///< removed from the atlas (and their bytes released) at useFontSet()
ImFont* defaultFont = nullptr;                   ///< ImGui's own, when the built-in Regular face is missing
/// How many times useFontSet() ran since the last resetFontLibrary(): what FontEntry::lastUse counts in.
std::uint64_t setsUsed = 0;

ImFont* currentRegular = nullptr;
ImFont* currentMedium = nullptr;
std::map<std::string, ImFont*, std::less<>> currentNamed;
ImFont* currentOverride = nullptr;
std::set<std::string> loggedErrors; ///< useFontSet() logs each failure once

/// A font's bytes with its glyph boxes corrected (withWholeBoxes()), and the ones they were made from: kept alive with
/// them, so a newer read of a changed file can't land at the same address.
struct CorrectedFont {
    ResourceData original;
    std::vector<std::byte> bytes;
};

/// checkFont()'s verdict on bytes that are still alive. Keyed by their address and size: while they live, no other
/// bytes can be at that address.
struct CheckedFont {
    std::weak_ptr<const void> owner; ///< the bytes' owner; once it expired, the address may hold other bytes
    bool owned = false;              ///< false: memory of an immutable mount, valid for as long as it is mounted
    std::optional<std::string> problem;
    bool wholeBoxes = false;                ///< atlasBytes() found no glyph box it can correct
    std::weak_ptr<const CorrectedFont> corrected{}; ///< atlasBytes()'s copy, while a font uses it
};
std::map<std::pair<const std::byte*, std::size_t>, CheckedFont> checked;
std::size_t checks = 0;

/// checkFont(bytes), once per bytes while they live (a font is checked again when its file changed).
std::optional<std::string> checkOnce(const ResourceData& bytes) {
    std::erase_if(checked, [](const auto& e) { return e.second.owned && e.second.owner.expired(); });
    const std::pair key{bytes.data(), bytes.size()};
    if (const auto it = checked.find(key); it != checked.end()) return it->second.problem;
    ++checks;
    auto problem = checkFont(bytes.bytes());
    checked.emplace(key, CheckedFont{bytes.owner(), bytes.owner() != nullptr, problem});
    return problem;
}

/// The bytes the atlas draws `bytes` from, which checkOnce() passed: `bytes`, or a copy with the glyph boxes the file
/// has wrong corrected, the same copy for as long as a font uses it.
ResourceData atlasBytes(const ResourceData& bytes) {
    const auto it = checked.find({bytes.data(), bytes.size()});
    if (it == checked.end() || it->second.wholeBoxes) return bytes;
    auto corrected = it->second.corrected.lock();
    if (!corrected) {
        auto whole = withWholeBoxes(bytes.bytes());
        // The copy is checked too: in a font made to harm, whose tables overlap, a box may be another table's data.
        if (!whole || checkFont(*whole)) {
            it->second.wholeBoxes = true;
            return bytes;
        }
        corrected = std::make_shared<const CorrectedFont>(bytes, std::move(*whole));
        it->second.corrected = corrected;
    }
    return ResourceData{corrected->bytes, corrected};
}

/// The face and its fallbacks by their normalized names (an invalid one as given), so `app:/fonts/Inter.ttf` and
/// `app://fonts/Inter.ttf`, one file, are one atlas font.
std::string cacheKey(std::string_view name, std::span<const std::string> fallback) {
    const auto append = [](std::string& key, std::string_view n) {
        const auto normalized = normalizeName(n);
        key.append(normalized ? std::string_view{*normalized} : n);
    };
    std::string key;
    append(key, name);
    for (const auto& f : fallback) {
        key.append("\n");
        append(key, f);
    }
    return key;
}

/// Reads font `name`; nullopt and a message in `error` when it is invalid, missing, not a font or damaged.
std::optional<ResourceData> readFont(std::string_view name, std::string& error) {
    const auto canonical = normalizeName(name);
    if (!canonical) {
        error = "invalid font resource name '" + std::string{name} + "' (expected e.g. 'app:/fonts/Inter.ttf')";
        return std::nullopt;
    }
    // `system:/fonts/...`: a font installed with the OS (imlui.theme.system_fonts), not an app resource.
    auto bytes = isSystemFont(*canonical) ? readSystemFont(*canonical) : library->read(*canonical);
    if (!bytes || bytes->empty()) {
        error = "font '" + *canonical + "' not found";
        return std::nullopt;
    }
    // stb_truetype trusts the data and aborts (or reads out of bounds) on a damaged font.
    if (const auto problem = checkOnce(*bytes)) {
        error = *problem == notAFont ? "'" + *canonical + "' is not a TrueType/OpenType font"
                                     : "font '" + *canonical + "' is damaged: " + *problem;
        return std::nullopt;
    }
    return bytes;
}

/// readFont() of a text font: its atlasBytes().
std::optional<ResourceData> readTextFont(std::string_view name, std::string& error) {
    auto bytes = readFont(name, error);
    if (bytes) bytes = atlasBytes(*bytes);
    return bytes;
}

/// `joiners`: the emoji font follows, and draws isInvisibleJoiner()'s characters in place of this font. `excluded`: more
/// that this font doesn't draw (FontEntry::excluded).
ImFont* addFont(const ResourceData& bytes, ImFont* mergeInto, float lines, float offset, bool joiners,
                std::span<const ImWchar> excluded = {}) {
    ImFontConfig cfg;
    std::vector<ImWchar> ranges{excluded.begin(), excluded.end()};
    if (joiners)
        for (const ImWchar* c = invisibleJoinerRanges(); *c != 0; ++c)
            ranges.push_back(*c);
    if (!ranges.empty()) {
        ranges.push_back(0);
        cfg.GlyphExcludeRanges = ranges.data(); // copied by the atlas
    }
    // A font with color glyphs is loaded by the color loader (none in a terminal, whose cells ignore the fonts).
    if (hasColorGlyphs(bytes.bytes())) cfg.FontLoader = colorFontLoader(*ImGui::GetIO().Fonts);
    // The cache entry keeps the bytes' handle as long as the atlas font, so the atlas needn't own a copy. ImGui
    // only reads them, but its API takes a non-const pointer.
    cfg.FontDataOwnedByAtlas = false;
    // The em is as large as the size asked for, not the font's height (ascender to descender): each font by its own
    // ratio, so a merged fallback's letters are as large as the face's. ImGui's line stays as high as the size.
    cfg.ExtraSizeScale = fontMetrics(bytes.bytes()).emScale / lines;
    cfg.GlyphOffset.y = offset;
    if (mergeInto) {
        cfg.MergeMode = true;
        cfg.DstFont = mergeInto;
    }
    return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<std::byte*>(bytes.data()),
                                                      static_cast<int>(bytes.size()), referencePixels, &cfg);
}

/// Adds the atlas font of a face and its fallbacks (`data` and `excluded`, as FontEntry's; empty fonts left out), its em
/// the font size over `lines` (see faceOnLines()); nullptr when the face can't be added.
ImFont* addFace(std::span<const ResourceData> data, std::span<const ImWchar> excluded, float lines = 1.0f) {
    // ImGui puts the baseline at the same fraction of a line of any height: moved to where it is in a line of the em's
    // height centered in this one. One offset for all, as the fallbacks share the face's baseline.
    const float offset = (0.5f - fontMetrics(data.front().bytes()).baseline) * (1.0f - 1.0f / lines) * referencePixels;
    // The emoji fonts last (none in a terminal, whose cells ignore the fonts).
    const bool emoji = !emojiSources.empty() && colorFontLoader(*ImGui::GetIO().Fonts);
    ImFont* font = addFont(data.front(), nullptr, lines, offset, emoji, excluded);
    if (!font) return nullptr;
    for (const ResourceData& fallback : data.subspan(1))
        if (!fallback.empty()) addFont(fallback, font, lines, offset, emoji);
    // In order: ImGui asks the next one only for what the one before lacks. Each one's em scale is applied when it is
    // read (makeDeferredSource()).
    for (const auto& source : emojiSources) {
        if (!emoji) break;
        ImFontConfig cfg;
        cfg.MergeMode = true;
        cfg.DstFont = font;
        cfg.SizePixels = referencePixels;
        cfg.ExtraSizeScale = 1.0f / lines;
        cfg.GlyphOffset.y = offset;
        if (makeDeferredSource(cfg, *source, *ImGui::GetIO().Fonts)) ImGui::GetIO().Fonts->AddFont(&cfg);
    }
    return font;
}

/// setFontRemovedHook()'s.
FontRemovedHook fontRemovedHook = nullptr;

/// setEmojiFonts()'s. Function-local, as builtinFaces(): the linked features add theirs at static initialization.
std::vector<std::string>& emojiFontNames() {
    static std::vector<std::string> names{"system:/fonts/seguiemj.ttf"};
    return names;
}

/// The bytes of emoji font `name`, checked; nullopt when there is none or it can't be loaded (logged once, but for a
/// system font the OS doesn't have). Through the library's resources, the ones it had when it was named: clearFontLibrary()
/// stops a font being read after.
std::optional<ResourceData> readEmojiFont(const std::string& name) {
    if (name.empty() || (!library && !isSystemFont(name))) return std::nullopt;
    if (isSystemFont(name) && !fontFileExists(name)) return std::nullopt;
    std::string error;
    auto bytes = readFont(name, error);
    if (!bytes && loggedErrors.insert(error).second) log::warn("the emoji font: {}", error);
    return bytes;
}

/// A font set's fallbacks, read once for all of its faces (each face merges every fallback in).
struct Fallbacks {
    std::span<const std::string> names;
    std::vector<ResourceData> bytes; ///< one per name; empty when it can't be read
    std::vector<std::string> errors; ///< "fallback: <why>" for each that can't be read
};

Fallbacks readFallbacks(const FontSet& set) {
    Fallbacks f;
    f.names = set.fallback;
    if (!library) return f; // fontFor() loads nothing then
    for (const auto& name : set.fallback) {
        std::string error;
        auto bytes = readTextFont(name, error);
        if (!bytes) f.errors.push_back("fallback: " + error);
        f.bytes.push_back(bytes ? std::move(*bytes) : ResourceData{});
    }
    return f;
}

/// setFaceCompanions()'s. Function-local, as builtinFaces().
std::map<std::string, std::vector<FaceCompanion>, std::less<>>& companions() {
    static std::map<std::string, std::vector<FaceCompanion>, std::less<>> byFace;
    return byFace;
}

/// Adds the companions of face `name` to `entry`; one that can't be loaded is left out (logged once).
void addCompanions(std::string_view name, FontEntry& entry) {
    const auto canonical = normalizeName(name);
    const auto it = canonical ? companions().find(*canonical) : companions().end();
    if (it == companions().end()) return;
    for (const FaceCompanion& companion : it->second) {
        std::string error;
        auto bytes = readTextFont(companion.font, error);
        if (!bytes) {
            if (loggedErrors.insert(error).second) log::warn("a companion of {}: {}", *canonical, error);
            continue;
        }
        entry.sources.push_back({bytes->data(), bytes->size()});
        entry.data.push_back(std::move(*bytes));
        if (companion.replacesFrom != 0)
            entry.excluded.append_range(std::array{static_cast<ImWchar>(companion.replacesFrom),
                                                   static_cast<ImWchar>(companion.replacesTo)});
    }
}

/// The atlas font for face `name` with `fallback` merged in, loading or reloading it as needed; nullptr when the
/// face itself can't be loaded, with the reason in `error`. Fallbacks that can't be read are left out (reported
/// once, in Fallbacks::errors).
ImFont* fontFor(std::string_view name, const Fallbacks& fallback, std::string& error) {
    if (!library) return nullptr;
    auto face = readTextFont(name, error);
    if (!face) return nullptr;
    FontEntry entry;
    entry.sources.push_back({face->data(), face->size()});
    entry.data.push_back(std::move(*face));
    for (const ResourceData& bytes : fallback.bytes) {
        entry.sources.push_back({bytes.data(), bytes.size()});
        entry.data.push_back(bytes);
    }
    addCompanions(name, entry);

    const std::string key = cacheKey(name, fallback.names);
    entry.lastUse = setsUsed;
    auto it = cache.find(key);
    if (it != cache.end()) {
        if (it->second.sources == entry.sources) {
            it->second.lastUse = setsUsed;
            return it->second.font;
        }
        // Its file changed: build a new font. The old one may be pushed in this frame; it goes at useFontSet().
        replaced.push_back(std::move(it->second));
        cache.erase(it);
    }
    entry.emoji = emojiSources;
    entry.font = addFace(entry.data, entry.excluded);
    if (!entry.font) {
        error = "font '" + std::string{name} + "' could not be loaded";
        return nullptr;
    }
    ImFont* font = entry.font;
    cache.emplace(key, std::move(entry));
    return font;
}

/// Loads the face of `role` ("regular", "medium" or a named font) from `name`, adding a message to `errors` on
/// failure.
ImFont* loadFace(std::string_view role, std::string_view name, const Fallbacks& fallback,
                 std::vector<std::string>& errors) {
    std::string error;
    ImFont* font = fontFor(name, fallback, error);
    if (!font) errors.push_back(std::string{role} + ": " + error);
    return font;
}

/// setBuiltinFaces()'s. Function-local: the default design may be registered at static initialization, before this
/// module's globals are made.
std::pair<std::string, std::string>& builtinFaces() {
    static std::pair<std::string, std::string> faces;
    return faces;
}

/// The type scale face `role` declared as `name` (empty: the built-in `builtin`), falling back to the built-in face;
/// nullptr when there is none or it fails too (the caller falls back to ImGui's default font). Failures of the built-in
/// face are logged, not added to `errors`: they are the default design's, not the script's.
ImFont* typeScaleFace(std::string_view role, const std::string& name, const std::string& builtin,
                      const Fallbacks& fallback, std::vector<std::string>& errors) {
    if (!name.empty() && name != builtin)
        if (ImFont* f = loadFace(role, name, fallback, errors)) return f;
    if (builtin.empty()) return nullptr;
    std::string error;
    if (ImFont* f = fontFor(builtin, fallback, error)) return f;
    log::warn("{}", error);
    return nullptr;
}

} // namespace

void setBuiltinFaces(std::string regular, std::string medium) {
    builtinFaces() = {std::move(regular), std::move(medium)};
}

void setEmojiFonts(std::vector<std::string> names) { emojiFontNames() = std::move(names); }

const std::vector<std::string>& emojiFonts() { return emojiFontNames(); }

bool emojiFontRead(std::string_view name) {
    for (std::size_t i = 0; i < emojiSourceNames.size(); ++i)
        if (emojiSourceNames[i] == name) return wasRead(*emojiSources[i]);
    return false;
}

void setFaceCompanions(std::string face, std::vector<FaceCompanion> fonts) {
    companions().insert_or_assign(std::move(face), std::move(fonts));
}

bool fontFileExists(std::string_view name) {
    const auto canonical = normalizeName(name);
    if (!canonical) return false;
    const std::size_t slash = canonical->rfind('/');
    const std::string_view folder = std::string_view{*canonical}.substr(0, slash + 1);
    const std::string_view file = std::string_view{*canonical}.substr(slash + 1);
    if (file.empty()) return false;
    if (isSystemFont(*canonical)) return folder == systemFontPrefix && systemFont(file).has_value();
    // A file, not a folder: exists() is true for both, list() names a folder with a trailing '/'.
    return library == nullptr || std::ranges::contains(library->list(folder), file);
}

void resetFontLibrary(const Resources& resources) {
    clearFontLibrary();
    library = &resources;
    emojiSourceNames = emojiFontNames();
    for (const std::string& name : emojiSourceNames)
        emojiSources.push_back(deferColorFont([name] { return readEmojiFont(name); }));
    // None: one without a file, which still draws the joiners as nothing.
    if (emojiSources.empty()) emojiSources.push_back(deferColorFont(nullptr));
}

void setFontRemovedHook(FontRemovedHook hook) { fontRemovedHook = hook; }

void clearFontLibrary() {
    if (fontRemovedHook) fontRemovedHook(nullptr);
    library = nullptr;
    // The fonts still in the atlas keep theirs, never read from now on: the resources it would be read through may go.
    for (const auto& source : emojiSources)
        stopReading(*source);
    emojiSources.clear();
    emojiSourceNames.clear();
    cache.clear();
    replaced.clear();
    defaultFont = nullptr;
    setsUsed = 0;
    currentRegular = currentMedium = currentOverride = nullptr;
    currentNamed.clear();
    loggedErrors.clear();
    checked.clear(); // the next resources' mounts may reuse the memory
    checks = 0;
}

std::vector<std::string> loadFontSet(const FontSet& set) {
    Fallbacks fallback = readFallbacks(set);
    std::vector<std::string> errors = std::move(fallback.errors);
    typeScaleFace("regular", set.regular, builtinFaces().first, fallback, errors);
    typeScaleFace("medium", set.medium, builtinFaces().second, fallback, errors);
    for (const auto& [name, resource] : set.named)
        loadFace(name, resource, fallback, errors);
    return errors;
}

void useFontSet(const FontSet& set) {
    if (!library) return;
    ++setsUsed; // every font `set` needs is marked with this call below (fontFor())
    Fallbacks fallback = readFallbacks(set);
    std::vector<std::string> errors = std::move(fallback.errors);
    currentRegular = typeScaleFace("regular", set.regular, builtinFaces().first, fallback, errors);
    currentMedium = typeScaleFace("medium", set.medium, builtinFaces().second, fallback, errors);
    if (!currentRegular) {
        if (!defaultFont) defaultFont = ImGui::GetIO().Fonts->AddFontDefault();
        currentRegular = defaultFont;
    }
    if (!currentMedium) currentMedium = currentRegular;
    currentNamed.clear();
    for (const auto& [name, resource] : set.named)
        currentNamed.emplace(name, loadFace(name, resource, fallback, errors));
    for (auto& e : errors)
        if (loggedErrors.insert(e).second) log::warn("theme.fonts.{}", e);
    ImGui::GetIO().FontDefault = currentRegular;

    // Fonts no set needs any more: each theme with other faces or fallbacks added atlas fonts (and kept their
    // bytes) for good, so cycling through themes grew the atlas and the memory until the next resetFontLibrary().
    // The fonts of the set used before this one stay, so switching back and forth between two themes (light and
    // dark, a theme picker) reuses them instead of reading, checking and rasterizing them again; so do the fonts a
    // loadFontSet() needed since that set was made current, which a theme still pending (set but not yet applied)
    // will use. An entry not needed by this call nor the one before it goes.
    for (auto it = cache.begin(); it != cache.end();) {
        if (it->second.lastUse + 1 < setsUsed) {
            replaced.push_back(std::move(it->second));
            it = cache.erase(it);
        } else {
            ++it;
        }
    }
    // Between frames nothing is pushed (the face override is a FontFaceScope's, inside a frame), no widget keeps a
    // font across frames, and the faces in use were just looked up again, so the fonts replaced by newer bytes and
    // the ones no set needs are unused now.
    for (const FontEntry& e : replaced) {
        if (fontRemovedHook) fontRemovedHook(e.font);
        ImGui::GetIO().Fonts->RemoveFont(e.font);
        for (const auto& [lines, font] : e.onLines) {
            if (fontRemovedHook) fontRemovedHook(font);
            ImGui::GetIO().Fonts->RemoveFont(font);
        }
    }
    replaced.clear(); // and with them the last handles to their bytes, unless another font shares them
}

ImFont* regularFace() { return currentRegular; }
ImFont* mediumFace() { return currentMedium; }

ImFont* namedFont(std::string_view name) {
    if (const auto it = currentNamed.find(name); it != currentNamed.end()) return it->second;
    if (name == "regular") return currentRegular;
    if (name == "medium") return currentMedium;
    return nullptr;
}

bool declaresFont(std::string_view name) {
    return currentNamed.contains(name) || name == "regular" || name == "medium";
}

ImFont* faceOnLines(ImFont* face, float lines) {
    if (!face || !(lines > 1.0f) || !std::isfinite(lines)) return nullptr;
    const auto it = std::ranges::find(cache, face, [](const auto& e) { return e.second.font; });
    if (it == cache.end()) return nullptr;
    const auto [font, added] = it->second.onLines.try_emplace(lines, nullptr);
    if (added) font->second = addFace(it->second.data, it->second.excluded, lines);
    return font->second;
}

std::size_t libraryFontCount() { return cache.size() + replaced.size(); }

std::size_t fontCheckCount() { return checks; }

ImFont* faceOverride() { return currentOverride; }
ImFont* setFaceOverride(ImFont* face) { return std::exchange(currentOverride, face); }

namespace {

// The cache registry (imlui.diag.cache_registry): its size and bound.
/// One entry per font set the themes used (dropped at useFontSet() when no longer needed), the faces checked while
/// their bytes live, the errors logged once.
const bool registeredFonts =
    diag::registerCache("font.library", diag::Bound::perState(),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = libraryFontCount()}; }) &&
    diag::registerCache("font.named", diag::Bound::perState(),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = currentNamed.size()}; }) &&
    diag::registerCache("font.checked", diag::Bound::perState(),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = checked.size()}; }) &&
    diag::registerCache("font.loggedErrors", diag::Bound::perState(),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = loggedErrors.size()}; });

} // namespace

} // namespace imlui
