// SDL's pen, finger and pinch events, handed to imlui.input.pointer_input; and the pen's mouse events marked as the pen's
// for ImGui.
//
// SDL turns a pen into a mouse too (SDL_PEN_MOUSEID: the tip is the left button), and the first finger on a touch
// screen (SDL_TOUCH_MOUSEID). The ImGui backend tells the touch mouse apart (ImGuiMouseSource_TouchScreen) but calls
// the pen's a mouse, so the mouse events it queued for a pen are marked ImGuiMouseSource_Pen here: widgets that treat
// touch differently (touch scrolling) leave the pen alone, and a Canvas knows the pen's strokes from the mouse's.
// SDL also makes a pen into a finger (SDL_PEN_TOUCHID); those fingers aren't passed on, the pen events are.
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
//
// A finger lifted from a touch screen leaves nothing hovered: after the touch mouse's button-up (SDL_TOUCH_MOUSEID),
// ImGui's mouse goes away (touchMouseLifted(): no position), as a finger that left the screen points at nothing.
// ImGui takes one change of each kind per frame (its input queue trickles), so the release is still handled where the
// finger was (the click lands, a drag flings) and the mouse leaves on the next frame. A mouse or a pen keeps its
// position, where it still is. The next finger down brings the mouse back where it touches (touchMousePressed(),
// before the backend queues the press): SDL sends its touch mouse's motion only when the position changed, so a tap on
// the very spot of the last one would press with no position, and land nowhere.
module;

#include <SDL3/SDL.h>

#include <float.h> // FLT_MAX: ImGui's "no mouse position"

#include "imgui.h"
#include "imgui_internal.h" // ImGuiContext::InputEventsQueue: the events the backend just queued

export module imlui.platform.pointer_events;

import std;

import imlui.input.pointer_input;

export namespace imlui::platform {

/// The length of ImGui's input event queue: take it before ImGui_ImplSDL3_ProcessEvent(), for forwardPointerEvent().
[[nodiscard]] int imguiQueuedEvents();

/// Call after the ImGui backend handled `event`, with imguiQueuedEvents() from before: marks the mouse events it
/// queued for a pen as the pen's, and hands the pen, finger and pinch events of `window` (the app's main window) to
/// imlui.input.pointer_input. Returns true for those: input the frame loop wakes up for.
bool forwardPointerEvent(const SDL_Event& event, SDL_Window* window, int queuedBefore);

/// A touch screen's finger lifted (the touch mouse's button went up): queues ImGui's mouse away (no position), after
/// the release, so nothing stays hovered. Native.injectTouch calls it too.
void touchMouseLifted();
/// Call before the ImGui backend handles `event`: a touch mouse's press (SDL_TOUCH_MOUSEID) first queues ImGui's
/// mouse at the press, which touchMouseLifted() took away (SDL sends no motion to the spot it lifted from).
void touchMousePressed(const SDL_Event& event);

/// Injected input moved ImGui's mouse (native.injectMouse, injectTouch, injectPen): it owns the mouse until the next
/// real pointer event (see the top of this file).
void pointerInjected();
/// Whether injected input owns ImGui's mouse.
[[nodiscard]] bool pointerIsInjected();
/// Call after ImGui_ImplSDL3_NewFrame(), with imguiQueuedEvents() from before it: while injected input owns the mouse,
/// drops the mouse positions and the hovered viewport the backend queued from the OS pointer, and lets ImGui find the
/// hovered viewport from the injected position (clears ImGuiBackendFlags_HasMouseHoveredViewport for this frame; the
/// backend sets it again at its next NewFrame). Does nothing otherwise.
void dropOsPointerReadings(int queuedBefore);

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace {

bool isPenMouse(const SDL_Event& event) {
    switch (event.type) {
    case SDL_EVENT_MOUSE_MOTION: return event.motion.which == SDL_PEN_MOUSEID;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: return event.button.which == SDL_PEN_MOUSEID;
    case SDL_EVENT_MOUSE_WHEEL: return event.wheel.which == SDL_PEN_MOUSEID;
    default: return false;
    }
}

/// The mouse events from `from` on in ImGui's queue come from the pen.
void markPen(int from) {
    ImGuiContext* g = ImGui::GetCurrentContext();
    if (!g) return;
    for (int i = std::max(0, from); i < g->InputEventsQueue.Size; ++i) {
        ImGuiInputEvent& e = g->InputEventsQueue[i];
        switch (e.Type) {
        case ImGuiInputEventType_MousePos: e.MousePos.MouseSource = ImGuiMouseSource_Pen; break;
        case ImGuiInputEventType_MouseButton: e.MouseButton.MouseSource = ImGuiMouseSource_Pen; break;
        case ImGuiInputEventType_MouseWheel: e.MouseWheel.MouseSource = ImGuiMouseSource_Pen; break;
        default: break;
        }
    }
}

/// Whether injected input owns ImGui's mouse (pointerInjected()). Main thread only, like ImGui.
bool injected = false;

/// A real pointer event of the app: the mouse's (the backend queued something for it: it is one of the app's windows),
/// a pen's or a finger's.
bool isRealPointer(const SDL_Event& event, bool backendQueued) {
    switch (event.type) {
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_WHEEL: return backendQueued;
    default: return false;
    }
}

std::optional<pointer::PenAxis> penAxis(SDL_PenAxis axis) {
    switch (axis) {
    case SDL_PEN_AXIS_PRESSURE: return pointer::PenAxis::Pressure;
    case SDL_PEN_AXIS_XTILT: return pointer::PenAxis::TiltX;
    case SDL_PEN_AXIS_YTILT: return pointer::PenAxis::TiltY;
    case SDL_PEN_AXIS_DISTANCE: return pointer::PenAxis::Distance;
    case SDL_PEN_AXIS_ROTATION: return pointer::PenAxis::Rotation;
    case SDL_PEN_AXIS_SLIDER: return pointer::PenAxis::Slider;
    case SDL_PEN_AXIS_TANGENTIAL_PRESSURE: return pointer::PenAxis::TangentialPressure;
    default: return std::nullopt;
    }
}

} // namespace

int imguiQueuedEvents() {
    const ImGuiContext* g = ImGui::GetCurrentContext();
    return g ? g->InputEventsQueue.Size : 0;
}

void pointerInjected() { injected = true; }

bool pointerIsInjected() { return injected; }

void dropOsPointerReadings(int queuedBefore) {
    ImGuiContext* g = ImGui::GetCurrentContext();
    if (!injected || !g) return;
    ImVector<ImGuiInputEvent>& queue = g->InputEventsQueue;
    for (int i = queue.Size - 1; i >= std::max(0, queuedBefore); --i)
        if (queue[i].Type == ImGuiInputEventType_MousePos || queue[i].Type == ImGuiInputEventType_MouseViewport)
            queue.erase(queue.Data + i);
    g->IO.BackendFlags &= ~ImGuiBackendFlags_HasMouseHoveredViewport;
}

namespace {

/// forwardPointerEvent()'s pen, finger and pinch events.
bool forwardPenOrTouch(const SDL_Event& event, SDL_Window* window) {
    if (!window) return false;
    const SDL_WindowID id = SDL_GetWindowID(window);
    switch (event.type) {
    case SDL_EVENT_PEN_PROXIMITY_IN:
    case SDL_EVENT_PEN_PROXIMITY_OUT:
        if (event.pproximity.windowID != id) return false;
        pointer::penProximity(event.type == SDL_EVENT_PEN_PROXIMITY_IN);
        return true;
    case SDL_EVENT_PEN_DOWN:
    case SDL_EVENT_PEN_UP:
        if (event.ptouch.windowID != id) return false;
        pointer::penMotion(event.ptouch.x, event.ptouch.y, event.ptouch.timestamp);
        pointer::penTouch(event.ptouch.down, event.ptouch.eraser, event.ptouch.timestamp);
        return true;
    case SDL_EVENT_PEN_MOTION:
        if (event.pmotion.windowID != id) return false;
        pointer::penMotion(event.pmotion.x, event.pmotion.y, event.pmotion.timestamp);
        return true;
    case SDL_EVENT_PEN_BUTTON_DOWN:
    case SDL_EVENT_PEN_BUTTON_UP:
        if (event.pbutton.windowID != id) return false;
        pointer::penButton(event.pbutton.button, event.pbutton.down, event.pbutton.timestamp);
        return true;
    case SDL_EVENT_PEN_AXIS:
        if (event.paxis.windowID != id) return false;
        if (const auto axis = penAxis(event.paxis.axis))
            pointer::penAxis(*axis, event.paxis.value, event.paxis.timestamp);
        return true;
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_CANCELED: {
        const SDL_TouchFingerEvent& f = event.tfinger;
        // The pen's and the mouse's fingers (SDL's emulation) aren't fingers; another window's aren't this one's.
        if (f.touchID == SDL_PEN_TOUCHID || f.touchID == SDL_MOUSE_TOUCHID || f.windowID != id) return false;
        int w = 0, h = 0;
        SDL_GetWindowSize(window, &w, &h);
        const pointer::TouchPhase phase = event.type == SDL_EVENT_FINGER_DOWN     ? pointer::TouchPhase::Down
                                          : event.type == SDL_EVENT_FINGER_UP     ? pointer::TouchPhase::Up
                                          : event.type == SDL_EVENT_FINGER_MOTION ? pointer::TouchPhase::Move
                                                                                  : pointer::TouchPhase::Cancel;
        pointer::touch(phase, f.fingerID, f.x * static_cast<float>(w), f.y * static_cast<float>(h), f.pressure);
        return true;
    }
    case SDL_EVENT_PINCH_UPDATE:
        if (event.pinch.windowID != id) return false;
        pointer::pinch(event.pinch.scale);
        return true;
    case SDL_EVENT_PINCH_BEGIN:
    case SDL_EVENT_PINCH_END: return event.pinch.windowID == id;
    default: return false;
    }
}

} // namespace

void touchMouseLifted() {
    if (!ImGui::GetCurrentContext()) return;
    ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX);
}

void touchMousePressed(const SDL_Event& event) {
    if (event.type != SDL_EVENT_MOUSE_BUTTON_DOWN || event.button.which != SDL_TOUCH_MOUSEID ||
        !ImGui::GetCurrentContext())
        return;
    SDL_Window* window = SDL_GetWindowFromID(event.button.windowID);
    if (!window) return;
    // In ImGui's coordinates, as the backend maps the touch mouse's motion (screen ones with multi-viewports). Queued
    // whether or not the mouse still has a position: a lift's "none" may still be in the queue.
    ImGuiIO& io = ImGui::GetIO();
    ImVec2 pos{event.button.x, event.button.y};
    if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
        int x = 0, y = 0;
        SDL_GetWindowPosition(window, &x, &y);
        pos.x += static_cast<float>(x);
        pos.y += static_cast<float>(y);
    }
    io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
    io.AddMousePosEvent(pos.x, pos.y);
}

bool forwardPointerEvent(const SDL_Event& event, SDL_Window* window, int queuedBefore) {
    if (isPenMouse(event)) markPen(queuedBefore);
    // The backend queued the touch mouse's release (it is one of the app's windows): the finger is gone.
    if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.which == SDL_TOUCH_MOUSEID &&
        imguiQueuedEvents() > queuedBefore)
        touchMouseLifted();
    const bool forwarded = forwardPenOrTouch(event, window);
    if (forwarded || isRealPointer(event, imguiQueuedEvents() > queuedBefore)) injected = false; // real input again
    return forwarded;
}

} // namespace imlui::platform
