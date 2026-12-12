// The definitions of imlui.features.filedialogs.linked. Compiled into the target that holds the feature's files
// (imlui_feature_filedialogs in the build tree, imlui_feature_filedialogs_files_install for an install:
// cmake/ImluiFeatures.cmake's imlui_feature()), not with the modules, so one compiled set of modules serves both.
// Module-only translation unit.
module imlui.features.filedialogs.linked;

import std;

import imlui.embedded.imlui_feature_filedialogs;
import imlui.features.filedialogs.dialogs;
import imlui.resources;
import imlui.resources.package;

namespace imlui::filedialogs {

void newState() { file_dialogs::clearInjected(); }

void shutdownFeature() { file_dialogs::shutdown(); }

std::vector<ResourcePackage> packages() { return embedded::imlui_feature_filedialogs::packages(); }

void mount(Resources& resources) { embedded::imlui_feature_filedialogs::mount(resources); }

} // namespace imlui::filedialogs
