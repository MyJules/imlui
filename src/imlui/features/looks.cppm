// The looks of the optional features (docs/extending.md, "Feature looks"): a feature with controls (the charts' Plot)
// draws them through a skin interface of its own (a FeatureLook subclass: ChartLook), not through Skin, so the Skin
// base class knows no feature and a skin's drawing of a feature is linked only into a program that has both. A look is
// registered per skin name: the ones the build links (imlui_feature_look: features/<name>/looks/<skin>.cppm, listed by
// the program's generated linkedLooks()), and an app's own (registerLook(), an app skin's from its LinkedSkin::add).
//
// The look a control draws with is found for the active skin (activeSkinName(): an alias's skin, the registered name)
// in order: the skin's own, then its base's (imlui_skin(<name> BASE <base>): linkedSkinBases(), registerSkinBase()),
// then the base's base's, ...; none: the feature's neutral look, which it ships and which draws only through the
// active skin's core controls and the shared tokens, so a skin written from scratch still draws the feature in its
// own style. resolveLook() also says which it was (LookSource), for the skin test kit's report. Main thread only.
export module imlui.features.looks;

import std;

import imlui.features.linked;
import imlui.log;
import imlui.skin.registry;

export namespace imlui {

/// Makes a look; registered per feature and skin with registerLook().
using LookFactory = std::function<std::unique_ptr<FeatureLook>()>;

/// Registers `make` as feature `feature`'s look for the skin registered as `skin`, replacing one of that pair (a linked
/// one included): an app's skin draws a feature its own way (a subclass of the base skin's look, or of the feature's
/// interface). The look is made when first looked up.
void registerLook(std::string feature, std::string skin, LookFactory make);

/// Declares `base` as the skin `skin` builds on, for the looks (replacing an earlier base): a feature `skin` has no
/// look for draws with `base`'s. The build declares the bases of the skins it knows (imlui_skin's BASE); this is for a
/// skin registered from C++ only. A base that leads back to `skin` is ignored (logged).
void registerSkinBase(std::string skin, std::string base);
/// The skin `skin` builds on, or nothing.
[[nodiscard]] std::optional<std::string> skinBase(std::string_view skin);

/// Where a skin's look for a feature comes from.
enum class LookSource {
    Own,       ///< the skin's own
    Inherited, ///< a base skin's (LookResolution::from)
    Neutral,   ///< the feature's neutral look: neither the skin nor its bases have one
};
/// "own", "inherited", "neutral".
[[nodiscard]] std::string_view lookSourceName(LookSource source);

/// The look found for a feature and a skin.
struct LookResolution {
    const FeatureLook* look = nullptr; ///< null: the feature's neutral look (Neutral)
    LookSource source = LookSource::Neutral;
    std::string from; ///< the skin whose look it is (Own: the skin itself; Neutral: empty)
};
/// The look of `feature` for the skin registered as `skin`: its own, else its bases' in order, else none.
[[nodiscard]] LookResolution resolveLook(std::string_view feature, std::string_view skin);
/// resolveLook() for the active skin (activeSkinName()).
[[nodiscard]] LookResolution activeLook(std::string_view feature);

/// The active skin's look of `feature` cast by `cast` (a dynamic_cast to the feature's interface, `type`), null when
/// there is none or it isn't one: lookOf()'s lookup. Kept per feature and type until a look or a skin base is
/// registered or the active skin changes, since a control drawn per cell (a table's) asks for it every time: a few
/// compares, not two map lookups, a dynamic_cast and a string.
[[nodiscard]] const void* activeLookAs(std::string_view feature, const std::type_info& type,
                                       const void* (*cast)(const FeatureLook*));

/// The active skin's look of `feature` as `L` (the feature's interface), else `neutral`: what a feature's controls
/// draw with. A registered look that isn't an `L` (another feature's registered under this name) counts as none.
template <class L>
[[nodiscard]] const L& lookOf(std::string_view feature, const L& neutral) {
    const void* look = activeLookAs(feature, typeid(L),
                                    [](const FeatureLook* l) -> const void* { return dynamic_cast<const L*>(l); });
    return look ? *static_cast<const L*>(look) : neutral;
}

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// A look registered for a feature and a skin: how to make it, and the one made (when first looked up).
struct LookSlot {
    LookFactory make;
    std::unique_ptr<FeatureLook> made;
};

/// activeLookAs()'s answer for a feature and an interface.
struct LookCacheEntry {
    std::string feature;
    const std::type_info* type = nullptr; ///< compared by address: another address of one type only asks again
    const void* look = nullptr;           ///< the cast look, null: none
};

struct LookRegistry {
    /// feature -> skin -> its look.
    std::map<std::string, std::map<std::string, LookSlot, std::less<>>, std::less<>> looks;
    /// skin -> its base.
    std::map<std::string, std::string, std::less<>> bases;
    /// Moves on every registerLook() and registerSkinBase(): what activeLookAs() keeps is from before (a look it
    /// points to may be gone).
    std::uint64_t version = 0;
    /// activeLookAs()'s answers, for the skin `cachedSkin` at `cachedVersion`: one per feature and interface asked for
    /// (as many as the program has), dropped when either moves.
    std::vector<LookCacheEntry> cached;
    std::string cachedSkin;
    std::uint64_t cachedVersion = 0;
};

/// The registry, with the build's looks and bases registered on first use (linkedLooks(), linkedSkinBases():
/// generated with the program's list of features), before an app's own, which replace them.
LookRegistry& lookRegistry() {
    static LookRegistry r = [] {
        LookRegistry made;
        for (const LinkedSkinBase& b : linkedSkinBases())
            made.bases.insert_or_assign(std::string{b.skin}, std::string{b.base});
        for (const LinkedLook& l : linkedLooks())
            if (l.make)
                made.looks[std::string{l.feature}].insert_or_assign(
                    std::string{l.skin}, LookSlot{[make = l.make] { return make(); }, nullptr});
        return made;
    }();
    return r;
}

/// The look registered for (`feature`, `skin`), made on first use; null when none is (or its factory makes none).
const FeatureLook* registeredLook(std::string_view feature, std::string_view skin) {
    LookRegistry& reg = lookRegistry();
    const auto skins = reg.looks.find(feature);
    if (skins == reg.looks.end()) return nullptr;
    const auto it = skins->second.find(skin);
    if (it == skins->second.end()) return nullptr;
    if (!it->second.made && it->second.make) {
        it->second.made = it->second.make();
        it->second.make = nullptr; // made once; a failed one isn't asked again
    }
    return it->second.made.get();
}

} // namespace

void registerLook(std::string feature, std::string skin, LookFactory make) {
    ++lookRegistry().version;
    lookRegistry().looks[std::move(feature)].insert_or_assign(std::move(skin), LookSlot{std::move(make), nullptr});
}

void registerSkinBase(std::string skin, std::string base) {
    LookRegistry& reg = lookRegistry();
    // A base whose chain leads back to the skin would make the lookup go round.
    for (std::string_view at = base;;) {
        if (at == skin) {
            log::warn("registerSkinBase('{}', '{}'): '{}' already builds on '{}': ignored", skin, base, base, skin);
            return;
        }
        const auto it = reg.bases.find(at);
        if (it == reg.bases.end()) break;
        at = it->second;
    }
    reg.bases.insert_or_assign(std::move(skin), std::move(base));
    ++reg.version;
}

std::optional<std::string> skinBase(std::string_view skin) {
    const LookRegistry& reg = lookRegistry();
    const auto it = reg.bases.find(skin);
    if (it == reg.bases.end()) return std::nullopt;
    return it->second;
}

std::string_view lookSourceName(LookSource source) {
    switch (source) {
    case LookSource::Own: return "own";
    case LookSource::Inherited: return "inherited";
    case LookSource::Neutral: return "neutral";
    }
    return "neutral";
}

LookResolution resolveLook(std::string_view feature, std::string_view skin) {
    const LookRegistry& reg = lookRegistry();
    std::string_view at = skin;
    // At most as many steps as there are bases: registerSkinBase() keeps the chains free of cycles.
    for (std::size_t step = 0; step <= reg.bases.size() && !at.empty(); ++step) {
        if (const FeatureLook* look = registeredLook(feature, at))
            return {look, step == 0 ? LookSource::Own : LookSource::Inherited, std::string{at}};
        const auto base = reg.bases.find(at);
        if (base == reg.bases.end()) break;
        at = base->second;
    }
    return {};
}

LookResolution activeLook(std::string_view feature) { return resolveLook(feature, activeSkinName()); }

const void* activeLookAs(std::string_view feature, const std::type_info& type,
                         const void* (*cast)(const FeatureLook*)) {
    const std::string_view skin = activeSkinName();
    LookRegistry& reg = lookRegistry();
    if (reg.cachedVersion != reg.version || reg.cachedSkin != skin) {
        reg.cached.clear();
        reg.cachedVersion = reg.version;
        reg.cachedSkin = skin;
    }
    for (const LookCacheEntry& e : reg.cached)
        if (e.type == &type && e.feature == feature) return e.look;
    const void* look = cast(resolveLook(feature, skin).look);
    reg.cached.push_back({std::string{feature}, &type, look});
    return look;
}

} // namespace imlui
