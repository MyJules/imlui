// SDL's pen, finger and pinch events, handed to imlui.ui.pointer_input; and the pen's mouse events marked as the pen's
// for ImGui.
//
// SDL turns a pen into a mouse too (SDL_PEN_MOUSEID: the tip is the left button), and the first finger on a touch
// screen (SDL_TOUCH_MOUSEID). The ImGui backend tells the touch mouse apart (ImGuiMouseSource_TouchScreen) but calls
// the pen's a mouse, so the mouse events it queued for a pen are marked ImGuiMouseSource_Pen here: widgets that treat
// touch differently (touch scrolling) leave the pen alone, and a Canvas knows the pen's strokes from the mouse's.
// SDL also makes a pen into a finger (SDL_PEN_TOUCHID); those fingers aren't passed on, the pen events are.
module;

#include <SDL3/SDL.h>

#include "imgui.h"
#include "imgui_internal.h" // ImGuiContext::InputEventsQueue: the events the backend just queued

export module imlui.platform.pointer_events;

import std;

import imlui.ui.pointer_input;

export namespace imlui::platform {

/// The length of ImGui's input event queue: take it before ImGui_ImplSDL3_ProcessEvent(), for forwardPointerEvent().
[[nodiscard]] int imguiQueuedEvents();

/// Call after the ImGui backend handled `event`, with imguiQueuedEvents() from before: marks the mouse events it
/// queued for a pen as the pen's, and hands the pen, finger and pinch events of `window` (the app's main window) to
/// imlui.ui.pointer_input. Returns true for those: input the frame loop wakes up for.
bool forwardPointerEvent(const SDL_Event& event, SDL_Window* window, int queuedBefore);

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

bool forwardPointerEvent(const SDL_Event& event, SDL_Window* window, int queuedBefore) {
    if (isPenMouse(event)) markPen(queuedBefore);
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

} // namespace imlui::platform
