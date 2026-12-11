// imlui.platform.notifications where the platform has none yet (macOS, iOS until they're ported): unavailable.
module imlui.platform.notifications;

import std;

namespace imlui::platform::notifications {

bool initialize(const AppIdentity&, TapHandler) { return false; }
void shutdown() {}
Availability availability() { return Availability::Unavailable; }
bool show(const Notification&) { return false; }
void cancel(std::string_view) {}
void dropConnection() {}

} // namespace imlui::platform::notifications
