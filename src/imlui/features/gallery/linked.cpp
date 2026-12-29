// The definitions of imlui.features.gallery.linked. Compiled into the target that holds the feature's files
// (imlui_feature_gallery in the build tree, imlui_feature_gallery_files_install for an install:
// cmake/ImluiFeatures.cmake's imlui_feature()), not with the modules, so one compiled set of modules serves both, as a
// skin's linked.cpp does. Module-only translation unit.
module imlui.features.gallery.linked;

import std;

import imlui.embedded.imlui_feature_gallery;
import imlui.features.gallery;
import imlui.resources;
import imlui.resources.package;

namespace imlui::gallery {

void newState() { setInjected(false); }

std::vector<ResourcePackage> packages() { return embedded::imlui_feature_gallery::packages(); }

void mount(Resources& resources) { embedded::imlui_feature_gallery::mount(resources); }

} // namespace imlui::gallery
