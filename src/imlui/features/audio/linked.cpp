// The definitions of imlui.features.audio.linked. Compiled into the target that holds the feature's files
// (imlui_feature_audio in the build tree, imlui_feature_audio_files_install for an install: cmake/ImluiFeatures.cmake's
// imlui_feature()), not with the modules, so one compiled set of modules serves both, as a skin's linked.cpp does.
// Module-only translation unit.
module imlui.features.audio.linked;

import std;

import imgui;
import imlui.app.permission_question;
import imlui.controls;
import imlui.embedded.imlui_feature_audio;
import imlui.features.audio.microphone;
import imlui.features.audio.microphones;
import imlui.features.audio.player;
import imlui.features.audio.service;
import imlui.features.audio.transport;
import imlui.features.linked;
import imlui.runtime.placement;
import imlui.resources;
import imlui.resources.package;
import imlui.types.registry;

namespace imlui::audio {

namespace {

/// The kit's transport: paused a third of the way through a 3:05 track, with a video's buttons; `on`: playing, muted,
/// with subtitles, in full screen. Its width as the kit asks (0: natural).
TransportState kitTransport(const FeatureControlArgs& a) {
    return {.playing = a.on,
            .position = 61.0,
            .duration = 185.0,
            .enabled = true,
            .volume = 0.6,
            .muted = a.on,
            .subtitles = a.on,
            .fullscreen = a.on};
}
/// The same after an error: the button works, the slider doesn't.
TransportState kitFailedTransport(const FeatureControlArgs& a) {
    TransportState s = kitTransport(a);
    s.seekable = false;
    return s;
}
float kitWidth(const FeatureControlArgs& a) { return layout::itemWidth(a.width, transportNaturalWidth()); }

constexpr std::array<FeatureControl, 2> kitControls{{
    {.name = "transport",
     .draw = [](const FeatureControlArgs& a) { (void)transport("##transport", kitTransport(a), kitWidth(a)); },
     .size = [](const FeatureControlArgs& a) { return transportSize(kitWidth(a)); },
     .outset = [] { return transportOutset(); }},
    {.name = "transport after an error",
     .draw = [](const FeatureControlArgs& a) { (void)transport("##failed", kitFailedTransport(a), kitWidth(a)); },
     .size = [](const FeatureControlArgs& a) { return transportSize(kitWidth(a)); },
     .outset = [] { return transportOutset(); }},
}};

} // namespace

void registerTypes(TypeRegistry& types) {
    types.registerType<AudioPlayer>("AudioPlayer");
    types.registerType<Microphone>("Microphone");
}

std::span<const FeatureControl> controls() { return kitControls; }

void newStateHook() {
    newState();
    microphonePermission().forget();
}

void foregroundHook(bool on) { setMicrophonesForeground(on); }

void shutdownHook() {
    setMicrophoneBackend(nullptr);
    shutdown();
}

std::vector<ResourcePackage> packages() { return embedded::imlui_feature_audio::packages(); }

void mount(Resources& resources) { embedded::imlui_feature_audio::mount(resources); }

} // namespace imlui::audio
