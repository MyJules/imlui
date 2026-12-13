// Who owns ImGui's mouse: the OS pointer, or input injected by a script (the UI tests, an app's self-test).
//
// Injected input (native.injectMouse, injectTouch, injectPen: the UI tests, an app's self-test) owns ImGui's mouse
// until the next real pointer event: what the backend reads of the OS pointer on its own each frame
// (ImGui_ImplSDL3_UpdateMouseData) is dropped meanwhile (dropOsPointerReadings()). Without that, an injected click
// depends on where the real pointer is:
//   * with the app focused and the OS pointer outside its windows, the backend replaces the mouse position by the OS
//     pointer's (SDL_GetGlobalMouseState), with multi-viewports on or off;
//   * with multi-viewports on and the OS pointer over no window of the app, the backend reports as hovered the first
//     viewport without an OS window (its lookup of window id 0 matches a null PlatformHandle): ImGui's implicit
//     "Debug##Default" window's, which has a viewport of its own when it doesn't fit inside the app window (a window
//     smaller than about 460 x 460 pixels). ImGui then hit-tests only that viewport's windows, so nothing under the
//     injected position is hovered and the click never lands. While injected input owns the mouse, ImGui finds the
//     hovered viewport from the injected position itself (its fallback for backends that can't report it).
// Real input is unchanged: none of this happens until something is injected, and the first real mouse, pen or finger
// event of the app's windows ends it.
module;

#include <float.h> // FLT_MAX: ImGui's "no mouse position"

#include "imgui.h"
#include "imgui_internal.h" // ImGuiContext::InputEventsQueue: the events the backend just queued

export module imlui.platform.injected_pointer;

import std;

export namespace imlui::platform {

/// The length of ImGui's input event queue: take it before the ImGui backend queues events, to know which are its.
[[nodiscard]] int imguiQueuedEvents();

/// A touch screen's finger lifted (the touch mouse's button went up): queues ImGui's mouse away (no position), after
/// the release, so nothing stays hovered. Native.injectTouch calls it too.
void touchMouseLifted();
/// Injected input moved ImGui's mouse (native.injectMouse, injectTouch, injectPen): it owns the mouse until the next
/// real pointer event (see the top of this file).
void pointerInjected();
/// Call after ImGui_ImplSDL3_NewFrame(), with imguiQueuedEvents() from before it: while injected input owns the mouse,
/// drops the mouse positions and the hovered viewport the backend queued from the OS pointer, and lets ImGui find the
/// hovered viewport from the injected position (clears ImGuiBackendFlags_HasMouseHoveredViewport for this frame; the
/// backend sets it again at its next NewFrame). Does nothing otherwise.
void dropOsPointerReadings(int queuedBefore);
/// Real pointer input came: the mouse is the OS pointer's again.
void pointerReleased();

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace {

/// Whether injected input owns ImGui's mouse (pointerInjected()). Main thread only, like ImGui.
bool injected = false;

} // namespace

int imguiQueuedEvents() {
    const ImGuiContext* g = ImGui::GetCurrentContext();
    return g ? g->InputEventsQueue.Size : 0;
}

void pointerInjected() { injected = true; }
void pointerReleased() { injected = false; }

void dropOsPointerReadings(int queuedBefore) {
    ImGuiContext* g = ImGui::GetCurrentContext();
    if (!injected || !g) return;
    ImVector<ImGuiInputEvent>& queue = g->InputEventsQueue;
    for (int i = queue.Size - 1; i >= std::max(0, queuedBefore); --i)
        if (queue[i].Type == ImGuiInputEventType_MousePos || queue[i].Type == ImGuiInputEventType_MouseViewport)
            queue.erase(queue.Data + i);
    g->IO.BackendFlags &= ~ImGuiBackendFlags_HasMouseHoveredViewport;
}

void touchMouseLifted() {
    if (!ImGui::GetCurrentContext()) return;
    ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX);
}

} // namespace imlui::platform
