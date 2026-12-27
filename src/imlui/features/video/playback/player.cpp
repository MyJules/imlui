// Where imlui plays videos itself: every platform but a browser.
module imlui.features.video.playback;

import std;

import imlui.features.video.decode_threads;
import imlui.features.video.player;

namespace imlui::video {

std::unique_ptr<Playback> openPlayback(MediaSource source, const Playback::Options& options) {
    return std::make_unique<Player>(std::move(source), options);
}

void shutdownPlaybacks() { shutdownPlayers(); }

} // namespace imlui::video
