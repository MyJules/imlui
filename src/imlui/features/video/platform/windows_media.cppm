// Media Foundation, for what decodes with it (platform/windows.cpp) and what encodes (the recording feature's
// platform/windows_encoder.cpp): its two DLLs, loaded the first time they are asked for and not linked, since Windows N
// has neither until its user installs the Media Feature Pack and an app must start there, and its one start in the
// program. No Windows header here: the callers know the functions' types.
module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mfapi.h>

export module imlui.features.video.windows_media;

import std;

export namespace imlui::video {

/// The function `name` of mfplat.dll or mfreadwrite.dll; null: this Windows has none.
[[nodiscard]] void* mediaFunction(const char* name);
template <class Fn>
void findMediaFunction(const char* name, Fn& fn) {
    fn = reinterpret_cast<Fn>(mediaFunction(name));
}

/// An HRESULT. On the thread that is to use it, not the main one: it takes tens of milliseconds the first time. Once
/// started, Media Foundation and COM's multithreaded apartment stay for the program's life (platform/windows.cpp says
/// why).
[[nodiscard]] long startMediaFoundation();

} // namespace imlui::video

module :private;

namespace imlui::video {

void* mediaFunction(const char* name) {
    static const std::array dlls{LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32),
                                 LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)};
    for (const HMODULE dll : dlls)
        if (const FARPROC found = dll ? GetProcAddress(dll, name) : nullptr) return reinterpret_cast<void*>(found);
    return nullptr;
}

long startMediaFoundation() {
    static const HRESULT started = [] {
        decltype(&::MFStartup) startup = nullptr;
        findMediaFunction("MFStartup", startup);
        if (!startup) return HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND);
        CO_MTA_USAGE_COOKIE cookie = nullptr; // never given back
        const HRESULT com = CoIncrementMTAUsage(&cookie);
        return FAILED(com) ? com : startup(MF_VERSION, MFSTARTUP_FULL);
    }();
    return started;
}

} // namespace imlui::video
