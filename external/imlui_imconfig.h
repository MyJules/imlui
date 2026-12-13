// ImGui user config for imlui (passed via IMGUI_USER_CONFIG).
#pragma once

// Characters are 32-bit: text may hold any code point, emoji among them. (A 16-bit ImWchar turns one beyond U+FFFF into
// U+FFFD, typed text too.)
#define IMGUI_USE_WCHAR32

// Route ImGui assertions through a handler that reports the failing
// expression together with the ImGui window it happened in, then aborts.
void imlui_imgui_assert(const char* expr, const char* file, int line);
#define IM_ASSERT(_EXPR) ((_EXPR) ? (void)0 : imlui_imgui_assert(#_EXPR, __FILE__, __LINE__))
