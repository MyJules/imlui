// The app's part of the lifecycle a phone's OS imposes (imlui.platform.window's Window::Lifecycle: SDL's app events),
// shared by the Engine and the test harness so both do the same:
//
//  * Background: the script's onBackground hooks (the app saves its own state), then saveNow()
//    (imlui.runtime.save_hooks: what imlui itself holds unsaved, a DockSpace's arrangement, and what the hooks left
//    pending), and the log is flushed. Android may kill a backgrounded app without any quit event, so this is the last
//    sure chance to save.
//  * Foreground: the script's onForeground hooks, the permissions asked again (imlui.app.permissions: the user may have
//    changed one in the settings) and a queued permission request started, and a frame. In the background a request
//    waits.
//  * LowMemory: the script's onLowMemory hooks (the app drops its own caches), then releaseMemory(): every cache that
//    can rebuild what it drops is trimmed (diag::trimCaches), the font atlas compacted, a full Lua collection and the
//    Lua pool's free chunks given back. Logged with what it freed.
//  * Terminating: saveNow(). The Engine also runs the onQuit callbacks then (the loop may not get to its end).
//
// And the script's part of the app's end, runQuitHooks(), for the Engine's end of the loop and the UI tests' t:quit().
//
// Main thread only, between frames.
export module imlui.app.lifecycle;

import std;

import imgui;
import lua;
import lua.stack_guard;
import imlui.app.permissions;
import imlui.diag.cache_registry;
import imlui.diag.memory_stats;
import imlui.features.linked;
import imlui.log;
import imlui.lua.errors;
import imlui.platform.window;
import imlui.runtime.frame_request;
import imlui.runtime.save_hooks;

export namespace imlui {

using Lifecycle = platform::Window::Lifecycle;

/// The event named `name` (lifecycleName's), nullopt for any other name.
[[nodiscard]] std::optional<Lifecycle> lifecycleNamed(std::string_view name);

/// What releaseMemory() freed: the memory before and after it.
struct MemoryRelease {
    std::size_t luaBefore = 0, luaAfter = 0;                ///< the Lua heap
    std::size_t cacheBytesBefore = 0, cacheBytesAfter = 0;  ///< the trimmed stores' bytes, where they know them
    std::size_t entriesBefore = 0, entriesAfter = 0;        ///< the trimmed stores' entries
    std::size_t atlasBefore = 0, atlasAfter = 0;            ///< the font atlas texture's pixels
    std::size_t luaReleased = 0;                            ///< bytes the Lua pool gave back to the OS
    std::optional<std::size_t> processBefore, processAfter; ///< the process's private bytes, where the OS tells
};

/// The app's part of `event` (see the module comment): the hooks, the saves, the trims. `state` as for
/// runLifecycleHooks (null: no script).
void handleLifecycle(lua::State* state, Lifecycle event);

/// The script's part of the app's end (`ui.__quit`): its onQuit callbacks in the order they were added, then the
/// savedStates written. A callback that raises an error is reported; the others still run. `state` as for
/// runLifecycleHooks (null: nothing). Runs them each time it is called: once per app is the caller's part.
void runQuitHooks(lua::State* state);

} // namespace imlui

module :private;

namespace imlui {

/// The event's name in Lua (`native.injectLifecycle`, `ui.__lifecycle`): "background", "foreground", "lowMemory",
/// "terminating".
[[nodiscard]] std::string_view lifecycleName(Lifecycle event);
/// Releases what can be rebuilt (see the module comment) and logs what it freed. `state`: the app's Lua state (null:
/// no Lua part). Between frames; with an ImGui context, its caches too.
MemoryRelease releaseMemory(lua::State* state);
/// Runs the script's hooks for `event` (`ui.__lifecycle(name)`: onBackground, onForeground, onLowMemory) on `state`,
/// which must be the running thread of the app's state. One that raises an error is reported; the others still run.
/// Nothing for Terminating, nor without a state.
void runLifecycleHooks(lua::State* state, Lifecycle event);

std::string_view lifecycleName(Lifecycle event) {
    switch (event) {
    case Lifecycle::Background: return "background";
    case Lifecycle::Foreground: return "foreground";
    case Lifecycle::LowMemory: return "lowMemory";
    case Lifecycle::Terminating: return "terminating";
    }
    return "?";
}

std::optional<Lifecycle> lifecycleNamed(std::string_view name) {
    for (const Lifecycle e :
         {Lifecycle::Background, Lifecycle::Foreground, Lifecycle::LowMemory, Lifecycle::Terminating})
        if (lifecycleName(e) == name) return e;
    return std::nullopt;
}

MemoryRelease releaseMemory(lua::State* state) {
    const MemoryStats before = memoryStats(state);
    MemoryRelease r;
    r.luaBefore = before.luaHeapBytes;
    r.atlasBefore = before.fontAtlasBytes;
    r.processBefore = before.privateBytes;
    for (const diag::CacheTrim& t : diag::trimCaches({.state = state})) {
        r.cacheBytesBefore += t.before.bytes.value_or(0);
        r.cacheBytesAfter += t.after.bytes.value_or(0);
        r.entriesBefore += t.before.entries;
        r.entriesAfter += t.after.entries;
    }
    // The glyphs baked at sizes no longer in use (a zoom long gone) go, the texture shrinks to what is left.
    if (ImGui::GetCurrentContext()) imgui::compactFontAtlas();
    if (state) {
        lua::collectGarbage(state); // what the hooks and the trims let go of, and the finalizers it runs
        r.luaReleased = lua::trimMemory(state, {.force = true});
    }
    const MemoryStats after = memoryStats(state);
    r.luaAfter = after.luaHeapBytes;
    r.atlasAfter = after.fontAtlasBytes;
    r.processAfter = after.privateBytes;

    const auto mib = [](std::size_t bytes) { return static_cast<double>(bytes) / (1024.0 * 1024.0); };
    std::string process;
    if (r.processBefore && r.processAfter)
        process = std::format("; process {:.1f} -> {:.1f} MiB", mib(*r.processBefore), mib(*r.processAfter));
    log::info("low memory: released Lua {:.1f} -> {:.1f} MiB ({:.1f} MiB back to the OS), caches {} -> {} entries "
              "({:.1f} -> {:.1f} MiB), font atlas {:.1f} -> {:.1f} MiB{}",
              mib(r.luaBefore), mib(r.luaAfter), mib(r.luaReleased), r.entriesBefore, r.entriesAfter,
              mib(r.cacheBytesBefore), mib(r.cacheBytesAfter), mib(r.atlasBefore), mib(r.atlasAfter), process);
    return r;
}

void runLifecycleHooks(lua::State* state, Lifecycle event) {
    if (!state || event == Lifecycle::Terminating) return;
    lua::StackGuard guard{state};
    constexpr std::string_view call = R"(local hooks = require("imlui").__lifecycle; if hooks then hooks(...) end)";
    if (lua::loadbuffer(state, call, "=imlui.lifecycle") != lua::ok) {
        luaui::reportError(std::string{lua::tostring(state, -1)});
        return;
    }
    lua::pushstring(state, lifecycleName(event));
    luaui::safeCall(state, 1, 0);
}

void runQuitHooks(lua::State* state) {
    if (!state) return;
    lua::StackGuard guard{state};
    constexpr std::string_view quit = R"(local quit = require("imlui").__quit; if quit then quit() end)";
    if (lua::loadbuffer(state, quit, "=imlui.quit") != lua::ok) {
        luaui::reportError(std::string{lua::tostring(state, -1)});
        return;
    }
    luaui::safeCall(state, 0, 0);
}

void handleLifecycle(lua::State* state, Lifecycle event) {
    switch (event) {
    case Lifecycle::Background: {
        permissions::setForeground(false); // a permission request now waits for the foreground
        featuresForeground(false);
        runLifecycleHooks(state, event);
        const std::size_t saved = saveNow();
        log::info("app: background: {} pending save{} flushed", saved, saved == 1 ? "" : "s");
        log::flush();
        break;
    }
    case Lifecycle::Foreground:
        runLifecycleHooks(state, event);
        // The user may have changed a permission in the settings meanwhile: asked again; a queued request starts.
        permissions::setForeground(true);
        featuresForeground(true);
        requestFrame();
        break;
    case Lifecycle::LowMemory:
        runLifecycleHooks(state, event);
        releaseMemory(state);
        break;
    case Lifecycle::Terminating:
        saveNow();
        log::flush();
        break;
    }
}

} // namespace imlui
