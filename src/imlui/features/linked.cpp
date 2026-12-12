// The definitions of imlui.features.linked, except linkedFeatures(), which the build generates for each program
// (cmake/ImluiFeatures.cmake). An implementation unit rather than the interface's private module fragment: a module
// with a private fragment can have no other unit ([module.private.frag]). Module-only translation unit.
module imlui.features.linked;

import std;

import imlui.resources;
import imlui.resources.package;

namespace imlui {

const LinkedFeature* linkedFeature(std::string_view name) {
    for (const LinkedFeature& f : linkedFeatures())
        if (f.name == name) return &f;
    return nullptr;
}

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

void featuresAppIcon(std::span<const std::byte> png) {
    for (const LinkedFeature& f : linkedFeatures())
        if (f.appIcon) f.appIcon(png);
}

bool featuresBlockPermission(std::string_view name) {
    return std::ranges::any_of(
        linkedFeatures(), [&](const LinkedFeature& f) { return f.permissionBlocked && f.permissionBlocked(name); });
}

std::string featureDefinitionsResource(std::string_view name) {
    return std::format("imlui:/definitions/features/{}.lua", name);
}

} // namespace imlui
