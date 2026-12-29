// The definitions of imlui.features.camera.linked. Compiled into the target that holds the feature's files
// (imlui_feature_camera in the build tree, imlui_feature_camera_files_install for an install:
// cmake/ImluiFeatures.cmake's imlui_feature()), not with the modules, so one compiled set of modules serves both, as a
// skin's linked.cpp does. Module-only translation unit.
module imlui.features.camera.linked;

import std;

import imlui.app.permission_question;
import imlui.embedded.imlui_feature_camera;
import imlui.features.camera.camera;
import imlui.features.camera.cameras;
import imlui.features.camera.permission;
import imlui.features.linked;
import imlui.resources;
import imlui.resources.package;
import imlui.types.registry;

namespace imlui::camera {

void registerTypes(TypeRegistry& types) { types.registerType<Camera>("Camera"); }

void newStateHook() { permission().forget(); }

void foregroundHook(bool on) { setForeground(on); }

void shutdownHook() { setBackend(nullptr); }

std::vector<ResourcePackage> packages() { return embedded::imlui_feature_camera::packages(); }

void mount(Resources& resources) { embedded::imlui_feature_camera::mount(resources); }

} // namespace imlui::camera
