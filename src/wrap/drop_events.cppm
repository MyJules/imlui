// SDL's drop events (files and text that another program drags over the app's windows), handed to
// imlui.input.drop_input.
//
// SDL sends SDL_EVENT_DROP_POSITION while something is dragged over a window; on a drop, an SDL_EVENT_DROP_FILE for
// each file or an SDL_EVENT_DROP_TEXT for each line; and SDL_EVENT_DROP_COMPLETE at the end, also when the drag only
// left the window (then nothing came before it). A file the system opens with the app ("Open with", a macOS dock icon)
// comes the same way without a window: it was dropped on nothing, and isn't passed on.
module;

#include <SDL3/SDL.h>

#include "imgui.h"

export module imlui.platform.drop_events;

import std;

import imlui.input.drop_input;

export namespace imlui::platform {

/// Hands `event` to imlui.input.drop_input when it is a drop event of one of the app's windows; whether a frame should
/// show it.
bool forwardDropEvent(const SDL_Event& event);

/// Whether the system lets the user drop on the app's windows: as drop::dropsWanted() says, from now on and whenever it
/// changes. Before the first window is made.
void followWantedDrops();

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace {

/// What the events of the drop under way brought.
drop::Content dropContent;
bool hasContent = false;

/// The event's position in ImGui's coordinates: in the window, or on the screen with multi-viewports on.
ImVec2 positionOf(const SDL_DropEvent& event) {
    ImVec2 at{event.x, event.y};
    if (ImGui::GetCurrentContext() && (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable) != 0) {
        int x = 0, y = 0;
        SDL_GetWindowPosition(SDL_GetWindowFromID(event.windowID), &x, &y);
        at.x += static_cast<float>(x);
        at.y += static_cast<float>(y);
    }
    return at;
}

void acceptDrops(bool accept) {
    // SDL registers its windows with the system as drop targets while one of these is enabled.
    SDL_SetEventEnabled(SDL_EVENT_DROP_FILE, accept);
    SDL_SetEventEnabled(SDL_EVENT_DROP_TEXT, accept);
}

} // namespace

bool forwardDropEvent(const SDL_Event& event) {
    switch (event.type) {
    case SDL_EVENT_DROP_BEGIN:
        dropContent = {};
        hasContent = false;
        return false; // its position follows
    case SDL_EVENT_DROP_POSITION:
        if (event.drop.windowID == 0) return false;
        drop::over(positionOf(event.drop));
        return true;
    case SDL_EVENT_DROP_FILE:
        if (event.drop.data) dropContent.files.emplace_back(event.drop.data);
        hasContent = hasContent || event.drop.data;
        return false; // until it is complete
    case SDL_EVENT_DROP_TEXT:
        if (hasContent) dropContent.text += '\n';
        if (event.drop.data) dropContent.text += event.drop.data;
        hasContent = hasContent || event.drop.data;
        return false;
    case SDL_EVENT_DROP_COMPLETE: {
        drop::Content content = std::exchange(dropContent, {});
        if (std::exchange(hasContent, false) && event.drop.windowID != 0)
            drop::dropped(positionOf(event.drop), std::move(content));
        else
            drop::leave();
        return true;
    }
    default: return false;
    }
}

void followWantedDrops() {
    acceptDrops(drop::dropsWanted());
    drop::setWantHandler(&acceptDrops);
}

} // namespace imlui::platform
