// The definitions of imlui.features.twemoji.linked. Compiled into the target that holds the feature's files
// (imlui_feature_twemoji in the build tree, imlui_feature_twemoji_files_install for an install), not with the module, as
// a skin's linked.cpp is. Module-only translation unit.
module imlui.features.twemoji.linked;

import std;

import imlui.embedded.imlui_feature_twemoji;
import imlui.resources;
import imlui.resources.package;

namespace imlui::twemoji {

std::vector<ResourcePackage> packages() { return embedded::imlui_feature_twemoji::packages(); }

void mount(Resources& resources) { embedded::imlui_feature_twemoji::mount(resources); }

} // namespace imlui::twemoji
