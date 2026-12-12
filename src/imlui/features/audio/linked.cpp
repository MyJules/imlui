// The definitions of imlui.features.audio.linked. Compiled into the target that holds the feature's files
// (imlui_feature_audio in the build tree, imlui_feature_audio_files_install for an install: cmake/ImluiFeatures.cmake's
// imlui_feature()), not with the modules, so one compiled set of modules serves both, as a skin's linked.cpp does.
// Module-only translation unit.
module imlui.features.audio.linked;

import std;

import imlui.embedded.imlui_feature_audio;
import imlui.features.audio.service;
import imlui.resources;
import imlui.resources.package;

namespace imlui::audio {

void newStateHook() { newState(); }

void shutdownHook() { shutdown(); }

std::vector<ResourcePackage> packages() { return embedded::imlui_feature_audio::packages(); }

void mount(Resources& resources) { embedded::imlui_feature_audio::mount(resources); }

} // namespace imlui::audio
