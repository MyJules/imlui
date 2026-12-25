// The definitions of imlui.features.video.linked. Compiled into the target that holds the feature's files
// (imlui_feature_video in the build tree, imlui_feature_video_files_install for an install: cmake/ImluiFeatures.cmake's
// imlui_feature()), not with the modules, so one compiled set of modules serves both, as a skin's linked.cpp does.
// Module-only translation unit.
module imlui.features.video.linked;

import std;

import imlui.embedded.imlui_feature_video;
import imlui.features.linked;
import imlui.features.video.picture_store;
import imlui.features.video.playback;
import imlui.features.video.video;
import imlui.resources;
import imlui.resources.package;
import imlui.types.registry;

namespace imlui::video {

void registerTypes(TypeRegistry& types) { types.registerType<Video>("Video"); }

void shutdownHook() { shutdownPlaybacks(); }

std::vector<ResourcePackage> packages() {
    std::vector<ResourcePackage> all = embedded::imlui_feature_video::packages();
    all.push_back({.mountPoint = std::string{pictureFolder}, .files = pictureMount(), .sourceDir = {}});
    return all;
}

void mount(Resources& resources) {
    embedded::imlui_feature_video::mount(resources);
    (void)resources.mount(pictureFolder, pictureMount());
}

} // namespace imlui::video
