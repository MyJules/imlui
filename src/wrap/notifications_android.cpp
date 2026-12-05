// imlui.platform.notifications on android: a placeholder (unavailable) until its implementation lands.
module imlui.platform.notifications;

import std;

namespace imlui::platform::notifications {

bool initialize(const AppIdentity&, TapHandler) { return false; }
void shutdown() {}
Availability availability() { return Availability::Unavailable; }
bool show(const Notification&) { return false; }
void cancel(std::string_view) {}

} // namespace imlui::platform::notifications
