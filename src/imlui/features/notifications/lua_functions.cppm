// The notifications feature's functions in `imlui.native` (imlui.features.linked's FeatureFunction): what its Lua part
// (resources/imlui/_features/notifications.lua: notify, cancelNotification, onNotification) and UI tests call. Added to
// every Lua state's `imlui.native` when the program links the feature.
export module imlui.features.notifications.lua_functions;

import std;

import lua;
import imlui.features.linked;
import imlui.features.notifications;
import imlui.log;
import imlui.lua.storage;
import imlui.storage;

export namespace imlui::notifications {

/// notify, cancelNotification, notificationTaps, injectNotifications, injectNotificationTap, shownNotifications.
[[nodiscard]] std::span<const FeatureFunction> luaFunctions();

} // namespace imlui::notifications

module :private;

namespace imlui::notifications {

namespace {

/// Pushes nil and `message`, a failure the Lua part raises at its caller's line. Returns 2.
int pushFailure(lua::State* state, std::string_view message) {
    lua::pushnil(state);
    lua::pushstring(state, message);
    return 2;
}

void setString(lua::State* state, const char* key, std::string_view v) {
    lua::pushstring(state, v);
    lua::setfield(state, -2, key);
}

// notify{ title, text?, payload?, id? } -> id | nil [, message]: shows a notification. nil alone when it can't be shown
// (the permission not granted, none on this platform, blocked, refused); nil and the message for a bad argument, an
// unknown or undeclared permission, an app not named yet: the Lua part's notify() raises it at the caller's line.
int notifyFn(lua::State* state) {
    if (!lua::istable(state, 1))
        return pushFailure(state, "notify: a table expected ({ title = ..., text = ... }), got " +
                                      std::string{lua::typeName(state, 1)});
    Options options;
    std::string problem;
    lua::pushnil(state);
    while (lua::next(state, 1) != 0) {
        const bool known = lua::type(state, -2) == lua::Type::String && [&] {
            const std::string_view k = lua::tostring(state, -2);
            return k == "title" || k == "text" || k == "payload" || k == "id";
        }();
        if (problem.empty() && !known)
            problem =
                lua::type(state, -2) == lua::Type::String
                    ? std::format("notify: unknown field '{}' (title, text, payload, id)", lua::tostring(state, -2))
                    : std::format("notify: unknown field of type {} (title, text, payload, id)",
                                  lua::typeName(state, -2));
        lua::pop(state);
    }
    if (!problem.empty()) return pushFailure(state, problem);
    // Field `key` as a string: nullopt when nil (and not required), else the problem.
    const auto field = [&](const char* key, bool required) -> std::expected<std::optional<std::string>, std::string> {
        const lua::Type t = lua::getfield(state, 1, key);
        std::expected<std::optional<std::string>, std::string> r{std::nullopt};
        if (t == lua::Type::String)
            r = std::optional<std::string>{std::string{lua::tostring(state, -1)}};
        else if (t != lua::Type::Nil || required)
            r = std::unexpected{std::format("notify: `{}` must be a string, got {}", key, lua::typeName(state, -1))};
        lua::pop(state);
        return r;
    };
    const auto title = field("title", true);
    if (!title) return pushFailure(state, title.error());
    if ((*title)->empty()) return pushFailure(state, "notify: `title` must not be empty");
    const auto text = field("text", false);
    if (!text) return pushFailure(state, text.error());
    const auto payload = field("payload", false);
    if (!payload) return pushFailure(state, payload.error());
    const auto id = field("id", false);
    if (!id) return pushFailure(state, id.error());
    if (*id && (*id)->empty()) return pushFailure(state, "notify: `id` must not be empty");
    options.title = std::move(**title);
    options.text = text->value_or("");
    options.payload = *payload;
    options.id = *id;

    Storage* storage = luaui::storageOf(state);
    if (!storage || !storage->hasApp())
        return pushFailure(state, "notify: the app has no name yet: name it first, with ui.app { app = \"MyApp\" } "
                                  "(or ApplicationWindow { app = \"MyApp\" })");
    std::string folderError;
    std::filesystem::path folder = storage->folder(&folderError).value_or(std::filesystem::path{});
    if (folder.empty()) log::warn("notify: the app's storage folder: {}", folderError);
    const auto shown = notify(identity(storage->org(), storage->app(), std::move(folder)), std::move(options));
    if (!shown) return pushFailure(state, "notify: " + shown.error());
    if (!*shown) {
        lua::pushnil(state);
        return 1;
    }
    lua::pushstring(state, **shown);
    return 1;
}

// cancelNotification(id) [-> nil, message]: removes the notification `id` (notify's).
int cancelNotificationFn(lua::State* state) {
    if (lua::type(state, 1) != lua::Type::String)
        return pushFailure(state, "cancelNotification: an id (a string) expected, got " +
                                      std::string{lua::typeName(state, 1)});
    cancel(lua::tostring(state, 1));
    return 0;
}

// notificationTaps() -> nil | { payload or false, ... }: the taps since the last call (the Lua part's tick hook runs
// the onNotification handlers with them). nil when there are none: no table each frame.
int notificationTapsFn(lua::State* state) {
    if (!hasTaps()) return 0;
    const std::vector<std::optional<std::string>> taps = takeTaps();
    lua::createtable(state, static_cast<int>(taps.size()), 0);
    lua::Integer i = 0;
    for (const std::optional<std::string>& p : taps) {
        if (p)
            lua::pushstring(state, *p);
        else
            lua::pushboolean(state, false);
        lua::rawseti(state, -2, ++i);
    }
    return 1;
}

// injectNotifications(on): an in-memory platform for the notifications (UI tests), true until
// injectNotifications(false) or a new Lua state.
int injectNotificationsFn(lua::State* state) {
    setInjected(lua::toboolean(state, 1));
    return 0;
}

// injectNotificationTap(id) -> bool: the user taps the notification `id`, as the platform reports it; false when this
// run doesn't show one with that id.
int injectNotificationTapFn(lua::State* state) {
    if (lua::type(state, 1) != lua::Type::String) lua::error(state, "injectNotificationTap expects an id");
    lua::pushboolean(state, tapped(lua::tostring(state, 1)));
    return 1;
}

// shownNotifications() -> { { id, title, text, payload? }, ... }: the notifications this run shows, oldest first.
int shownNotificationsFn(lua::State* state) {
    const std::vector<Shown> list = shown();
    lua::createtable(state, static_cast<int>(list.size()), 0);
    lua::Integer i = 0;
    for (const Shown& n : list) {
        lua::createtable(state, 0, 4);
        setString(state, "id", n.id);
        setString(state, "title", n.title);
        setString(state, "text", n.text);
        if (n.payload) setString(state, "payload", *n.payload);
        lua::rawseti(state, -2, ++i);
    }
    return 1;
}

constexpr std::array functions{
    FeatureFunction{.name = "notify", .fn = &notifyFn},
    FeatureFunction{.name = "cancelNotification", .fn = &cancelNotificationFn},
    FeatureFunction{.name = "notificationTaps", .fn = &notificationTapsFn},
    FeatureFunction{.name = "injectNotifications", .fn = &injectNotificationsFn},
    FeatureFunction{.name = "injectNotificationTap", .fn = &injectNotificationTapFn},
    FeatureFunction{.name = "shownNotifications", .fn = &shownNotificationsFn},
};

} // namespace

std::span<const FeatureFunction> luaFunctions() { return functions; }

} // namespace imlui::notifications
