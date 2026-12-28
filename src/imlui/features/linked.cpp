// The definitions of imlui.features.linked, except linkedFeatures(), which the build generates for each program
// (cmake/ImluiFeatures.cmake). An implementation unit rather than the interface's private module fragment: a module
// with a private fragment can have no other unit ([module.private.frag]). Module-only translation unit.
module imlui.features.linked;

import std;

import imlui.platform.window;
import imlui.resources;
import imlui.resources.package;
import imlui.theme.font_library;
import imlui.theme.theme;
import imlui.types.registry;

namespace imlui {

const LinkedFeature* linkedFeature(std::string_view name) {
    for (const LinkedFeature& f : linkedFeatures())
        if (f.name == name) return &f;
    return nullptr;
}

const platform::Backend* linkedBackend(std::string_view name) {
    for (const platform::Backend& b : linkedBackends())
        if (name.empty() || b.name == name) return &b;
    return nullptr;
}

const FeatureBackendPart* linkedBackendPart(std::string_view feature, std::string_view backend) {
    for (const FeatureBackendPart& p : linkedBackendParts())
        if (p.feature == feature && p.backend == backend) return &p;
    return nullptr;
}

void useBackendParts(std::string_view name) {
    for (const FeatureBackendPart& p : linkedBackendParts())
        if (p.use && p.backend != name) p.use(false);
    for (const FeatureBackendPart& p : linkedBackendParts()) // after: a feature with a part for each has the right one
        if (p.use && p.backend == name) p.use(true);
}

namespace {
bool screenshotRun = false;
} // namespace

void setScreenshotRun(bool on) { screenshotRun = on; }
bool isScreenshotRun() { return screenshotRun; }

const FeaturePermission* linkedFeaturePermission(std::string_view name) {
    for (const LinkedFeature& f : linkedFeatures())
        for (const FeaturePermission& p : f.permissions)
            if (p.name == name) return &p;
    return nullptr;
}

std::string_view declaredFeatureOf(FeatureName::Kind kind, std::string_view name) {
    for (const FeatureName& n : declaredFeatureNames())
        if (n.kind == kind && n.name == name) return n.feature;
    return {};
}

std::vector<ResourcePackage> linkedFeaturePackages() {
    std::vector<ResourcePackage> all;
    for (const LinkedFeature& f : linkedFeatures()) {
        if (!f.packages) continue;
        std::vector<ResourcePackage> packages = f.packages();
        all.insert(all.end(), std::make_move_iterator(packages.begin()), std::make_move_iterator(packages.end()));
    }
    return all;
}

void mountLinkedFeatures(Resources& resources) {
    for (const LinkedFeature& f : linkedFeatures())
        if (f.mount) f.mount(resources);
}

void featuresNewState() {
    for (const LinkedFeature& f : linkedFeatures())
        if (f.newState) f.newState();
}

void featuresShutdown() {
    for (const LinkedFeature& f : linkedFeatures())
        if (f.shutdown) f.shutdown();
}

void featuresForeground(bool on) {
    for (const LinkedFeature& f : linkedFeatures())
        if (f.foreground) f.foreground(on);
}

void featuresAppIcon(std::span<const std::byte> png) {
    for (const LinkedFeature& f : linkedFeatures())
        if (f.appIcon) f.appIcon(png);
}

bool featuresBlockPermission(std::string_view name) {
    return std::ranges::any_of(
        linkedFeatures(), [&](const LinkedFeature& f) { return f.permissionBlocked && f.permissionBlocked(name); });
}

void registerLinkedFeatureTypes(TypeRegistry& types) {
    types.releaseNames(); // a second call registers the features' types again
    for (const LinkedFeature& f : linkedFeatures())
        if (f.registerTypes) f.registerTypes(types);
    // Then their names are theirs as element types: an app's type of one of them is an error, not a silent replacement.
    for (const FeatureName& name : declaredFeatureNames()) {
        if (name.kind != FeatureName::Kind::Lua) continue;
        const bool linked = std::ranges::any_of(linkedFeatures(), [&](const LinkedFeature& f) {
            return f.name == name.feature;
        });
        if (linked) types.reserveName(std::string{name.name}, std::string{name.feature});
    }
}

namespace {

/// The linked features' tokens, known to the theme layer before main() (a theme read from Lua checks its `tokens`
/// against them): at static initialization, as the skin registry registers the linked skins. linkedFeatures() is a
/// function-local constant of generated code, so it is there whatever the order of initialization.
[[maybe_unused]] const bool featureTokensRegistered = [] {
    for (const LinkedFeature& f : linkedFeatures())
        if (f.tokens) registerFeatureTokens(f.name, f.tokens(), f.tokenValues);
    return true;
}();

/// The linked features' emoji fonts, before the system's (setEmojiFonts()): at static initialization too, so every
/// harness's first resetFontLibrary() has them.
[[maybe_unused]] const bool featureEmojiFontsRegistered = [] {
    std::vector<std::string> fonts;
    for (const LinkedFeature& f : linkedFeatures())
        if (!f.emojiFont.empty()) fonts.emplace_back(f.emojiFont);
    if (fonts.empty()) return true;
    for (const std::string& f : emojiFonts())
        fonts.push_back(f);
    setEmojiFonts(std::move(fonts));
    return true;
}();

} // namespace

std::string featureDefinitionsResource(std::string_view name) {
    return std::format("imlui:/definitions/features/{}.lua", name);
}

} // namespace imlui
