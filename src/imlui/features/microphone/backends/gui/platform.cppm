// The system's own microphones: miniaudio's capture devices (miniaudio.cpp), in a browser its own (web.cpp). One unit
// per kind of platform, chosen by the feature's CMakeLists.txt.
export module imlui.features.microphone.backends.gui.platform;

import std;

import imlui.features.microphone.backend;

export namespace imlui::microphone::backends::gui {

/// Turns nothing on, and looks for nothing before its watch().
[[nodiscard]] std::unique_ptr<MicrophoneBackend> platformMicrophones();

#if !defined(__EMSCRIPTEN__)
/// Tests: the same with miniaudio's null backend, whose one microphone gives silence in real time.
[[nodiscard]] std::unique_ptr<MicrophoneBackend> nullMicrophones();
#endif

} // namespace imlui::microphone::backends::gui
