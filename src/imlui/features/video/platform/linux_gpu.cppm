// imlui.features.video.linux_gpu: where a test takes hold of decoding on the GPU (linux.cpp), and of the recording
// feature's encoding there, to have it fail at any step, or to run it on a machine whose GPU has no decoder. An app
// changes nothing here.
export module imlui.features.video.linux_gpu;

import std;

export namespace imlui::video {

/// AVCodecHWConfig: a way a codec of FFmpeg's decodes on a GPU.
struct HwConfig {
    int pixelFormat;
    int methods;
    int deviceType;
};

/// Set before a decoder or an encoder opens, and not while one is in use: its thread reads it. A function that is there
/// is called in place of FFmpeg's.
struct GpuSeam {
    int (*createDevice)(void** device, int type, const char* name, void* options, int flags) = nullptr;
    const HwConfig* (*codecConfig)(const void* codec, int index) = nullptr;
    int (*transfer)(void* to, const void* from, int flags) = nullptr;
    int (*encode)(void* codec, const void* frame) = nullptr; ///< a picture to an encoder of the GPU's
    /// Hears what the log is told: a video's pictures come from the GPU (`how`: which), or from software (`how`: why);
    /// a recording's are encoded by the one or the other (`how`: the encoder).
    std::function<void(bool gpu, std::string_view how)> decided{};
};
[[nodiscard]] GpuSeam& gpuSeam();

} // namespace imlui::video

module :private;

namespace imlui::video {

GpuSeam& gpuSeam() {
    static GpuSeam seam;
    return seam;
}

} // namespace imlui::video
