// imlui.features.notifications.platform where the platform has none yet (macOS, iOS until they're ported): unavailable.
module imlui.features.notifications.platform;

import std;

namespace imlui::platform::notifications {

bool initialize(const AppIdentity&, TapHandler) { return false; }
void shutdown() {}
Availability availability() { return Availability::Unavailable; }
bool show(const Notification&) { return false; }
void cancel(std::string_view) {}
void dropConnection() {}

} // namespace imlui::platform::notifications
