// The system's FFmpeg as the decoder loaded it (platform/linux.cpp), for tests that call it themselves, and the device
// a test on a real GPU opens. Linux only.
module;

#include <dlfcn.h>
#include <stdlib.h>

export module imlui.test.linux_ffmpeg;

import std;

import imlui.features.video.linux_gpu;

export namespace imlui::test {

/// A function of libavutil's by its name; nullptr before a decoder loaded it.
template <class Fn>
Fn* ffmpeg(const char* name) {
    void* util = nullptr;
    for (int major = 61; major >= 56 && !util; --major) // the decoder's order
        util = dlopen(std::format("libavutil.so.{}", major).c_str(), RTLD_NOW | RTLD_NOLOAD);
    return util ? reinterpret_cast<Fn*>(dlsym(util, name)) : nullptr;
}

/// FFmpeg's number of a type of device ("vaapi").
int deviceType(const char* name) { return ffmpeg<int(const char*)>("av_hwdevice_find_type_by_name")(name); }

/// Why there is no picture: FFmpeg was built with its own decoder of AV1 alone, which is for a GPU's.
bool isWithoutSoftware(std::string_view error) { return error.contains("Function not implemented"); }

/// What this machine has: with IMLUI_TEST_GPU_NODE=<node> VA-API opens that one, whatever the decoder asks for.
video::GpuSeam realGpu();

/// The videos of IMLUI_TEST_GPU_CLIPS=<folder>, whole paths; none without it.
std::vector<std::string> clipsOfTheUsers();

} // namespace imlui::test

module :private;

namespace imlui::test {

namespace {

int openTheNode(void** device, int type, const char* name, void* options, int flags) {
    if (type == deviceType("vaapi")) name = getenv("IMLUI_TEST_GPU_NODE");
    return ffmpeg<int(void**, int, const char*, void*, int)>("av_hwdevice_ctx_create")(device, type, name, options,
                                                                                       flags);
}

} // namespace

video::GpuSeam realGpu() { return {.createDevice = getenv("IMLUI_TEST_GPU_NODE") ? &openTheNode : nullptr}; }

std::vector<std::string> clipsOfTheUsers() {
    std::vector<std::string> clips;
    if (const char* const folder = getenv("IMLUI_TEST_GPU_CLIPS"))
        for (const auto& entry : std::filesystem::directory_iterator{folder})
            clips.push_back(entry.path().string());
    std::ranges::sort(clips);
    return clips;
}

} // namespace imlui::test
