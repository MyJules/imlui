---@meta imlui_feature_notifications
-- The notifications feature's editor definitions (imlui_add_app's FEATURES notifications): written next to imlui.lua as
-- feature_notifications.lua by the Lua definitions step when the program links the feature. Shipped with the feature's
-- files as imlui:/definitions/features/notifications.lua.

---What `notify` shows.
---@class NotificationOptions
---@field title string The notification's title (plain text, not empty).
---@field text? string Its text (plain text).
---@field payload? string What `onNotification`'s handlers get when the user taps it (in this run only).
---@field id? string Replaces the notification shown with this id; without one, a new id.

---Shows a notification (the `notifications` permission must be declared). Its id, or nil when it can't be shown: the
---permission isn't granted, the platform has none or the user turned them off. Raises for a bad argument.
---
---Needs `FEATURES notifications` (docs/features.md).
---@param options NotificationOptions
---@return string? id
function notify(options) end

---Removes the notification `id` (notify's).
---
---Needs `FEATURES notifications` (docs/features.md).
---@param id string
function cancelNotification(id) end

---Calls `fn(payload)` when the user taps a notification this run showed (`notify`'s payload, nil without one), at the
---start of the next frame. Scoped like onFrame. Returns a function that removes it.
---
---Needs `FEATURES notifications` (docs/features.md).
---@param fn fun(payload: string?)
---@return fun() stop
function onNotification(fn) end

ui.notify = notify
ui.cancelNotification = cancelNotification
ui.onNotification = onNotification

---@class imlui.native
---@field notify fun(options: NotificationOptions): string?, string? Backs `notify()`: nil alone when it can't show; nil and the message for a bad argument or permission.
---@field cancelNotification fun(id: string): nil, string? Backs `cancelNotification()`.
---@field notificationTaps fun(): (string|false)[]? The payloads of the notifications tapped since the last call (false: none), nil when none. Internal: the feature's tick hook takes them.
---@field injectNotifications fun(on: boolean) An in-memory platform for the notifications (UI tests): always available, shows nothing on the desktop; false or a new Lua state: the OS's again.
---@field injectNotificationTap fun(id: string): boolean The user taps the notification `id`, as the platform reports it; false when this run doesn't show it.
---@field shownNotifications fun(): { id: string, title: string, text: string, payload: string? }[] The notifications this run shows, oldest first.
