// imlui_camera_host: the computer's own cameras in a window, by hand. Built with the tests and in none of them: it is
// the one program here that can turn a real camera on, and only when told to (main.lua).
//
//   imlui_camera_host [list [seconds]]   lists the cameras and their formats, none is turned on
//   imlui_camera_host on [seconds] [id]  shows one for that long (default 5), then exits
//
// For Android it is an app (imlui_camera_host_app), which shows the phone's until it is left.
import std;
import imlui;
import imlui.embedded.camera_host;

int main(int argc, char** argv) {
    imlui::Engine engine{imlui::defaultConfig(argc, argv, imlui::embedded::camera_host::packages())};
    return engine.run();
}
