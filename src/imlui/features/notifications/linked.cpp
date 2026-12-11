// The definitions of imlui.features.notifications.linked. Compiled into the target that holds the feature's files
// (imlui_feature_notifications in the build tree, imlui_feature_notifications_files_install for an install:
// cmake/ImluiFeatures.cmake's imlui_feature()), not with the modules, so one compiled set of modules serves both, as a
// skin's linked.cpp does. Module-only translation unit.
module imlui.features.notifications.linked;

import std;

import imlui.embedded.imlui_feature_notifications;
import imlui.features.notifications;
import imlui.features.notifications.platform;
import imlui.resources;
import imlui.resources.package;

namespace imlui::notifications {

void newState() { clearInjected(); }

void shutdownFeature() { shutdown(); }

void appIcon(std::span<const std::byte> png) { setIconPng(std::vector<std::byte>(png.begin(), png.end())); }

bool permissionBlocked(std::string_view name) {
    return name == "notifications" &&
           platform::notifications::availability() == platform::notifications::Availability::Blocked;
}

std::vector<ResourcePackage> packages() { return embedded::imlui_feature_notifications::packages(); }

void mount(Resources& resources) { embedded::imlui_feature_notifications::mount(resources); }

} // namespace imlui::notifications
