// The definitions of imlui.features.microphone.linked. Compiled into the target that holds the feature's files
// (imlui_feature_microphone in the build tree, imlui_feature_microphone_files_install for an install:
// cmake/ImluiFeatures.cmake's imlui_feature()), not with the modules, so one compiled set of modules serves both, as a
// skin's linked.cpp does. Module-only translation unit.
module imlui.features.microphone.linked;

import std;

import imlui.app.permission_question;
import imlui.embedded.imlui_feature_microphone;
import imlui.features.audio.capture;
import imlui.features.linked;
import imlui.features.microphone.microphone;
import imlui.features.microphone.microphones;
import imlui.features.microphone.recorded_microphone;
import imlui.resources;
import imlui.resources.package;
import imlui.types.registry;

namespace imlui::microphone {

namespace {

/// A program that links the feature can record sound: known before main(), as the features' tokens are
/// (imlui.features.linked).
[[maybe_unused]] const bool capturerRegistered = [] {
    audio::setSoundCapturer(&captureMicrophone);
    return true;
}();

} // namespace

void registerTypes(TypeRegistry& types) { types.registerType<Microphone>("Microphone"); }

void newStateHook() { microphonePermission().forget(); }

void foregroundHook(bool on) { setMicrophonesForeground(on); }

void shutdownHook() { setMicrophoneBackend(nullptr); }

std::vector<ResourcePackage> packages() { return embedded::imlui_feature_microphone::packages(); }

void mount(Resources& resources) { embedded::imlui_feature_microphone::mount(resources); }

} // namespace imlui::microphone
