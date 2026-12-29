// The recording feature as an add-on (imlui.features.linked): what a program that links it (the CMake target
// imlui_feature_recording, named by imlui_add_app's FEATURES or imlui_set_features: `recording`, which brings `camera`)
// lists in its generated linkedFeatures(). It has no files and no names of its own: when the program registers its
// element types, after the camera feature did (a feature comes after those it depends on), it registers a `Camera` that
// records in place of the plain one, and with it the editor definitions of record() and what it gives.
export module imlui.features.recording.linked;

import std;

import imlui.features.camera.cameras;
import imlui.features.linked;
import imlui.features.recording.recorder;
import imlui.features.recording.recording_camera;
import imlui.types.registry;

export namespace imlui::recording {

/// How long the app's way to the background is held up for its recordings: Android asks its user whether to close an
/// app that takes five.
inline constexpr std::chrono::seconds backgroundWait{2};

/// Registers the Camera that records.
inline void registerTypes(TypeRegistry& types) { types.registerType<RecordingCamera>("Camera"); }
/// Called last before a phone may stop the app: it waits a moment for what was recorded to be a whole file, once the
/// cameras are off, which ends the recordings.
inline void foregroundHook(bool on) {
    camera::setForeground(on); // the camera feature's hook, in whichever order they are called
    if (!on) waitForRecordings(backgroundWait);
}

/// The recording feature in a program's list of linked features.
inline constexpr LinkedFeature linkedFeature{
    .name = "recording",
    .permissions = {},
    .shutdown = &shutdownRecordings,
    .registerTypes = &registerTypes,
    .foreground = &foregroundHook,
};

} // namespace imlui::recording
