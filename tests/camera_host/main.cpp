// imlui_camera_host: the computer's own cameras in a window, by hand. Built with the tests and in none of them: it is
// the one program here that can turn a real camera on, and only when told to (main.lua).
//
//   imlui_camera_host [list [seconds]]   lists the cameras and their formats, none is turned on
//   imlui_camera_host on [seconds] [id]  shows one for that long (default 5), then exits
//   imlui_camera_host on <seconds> <id> photo <path>
//                                        and takes a photo ("default" is an id too): <path> as shown, .png or .jpg, and
//                                        next to it one that isn't mirrored
//   imlui_camera_host on <seconds> <id> record <path> [sound [microphone]]
//                                        and records that long to <path>, an .mp4; with `sound` it turns the default
//                                        microphone on too, or the one of that id (imlui_microphone_host lists them)
//   imlui_camera_host on <seconds> <id> look
//                                        and says once a second what the app's own C++ sees in the pictures
//                                        (light_finder.cppm): how bright they are, and where the brightest place is
//   ... photo gallery | ... record gallery ...
//                                        `gallery` as the <path>: into the user's own Pictures or Videos folder, in an
//                                        album `camera_host` (IMLUI_GALLERY_DIR=<folder>: into that one's instead)
//
// For Android it is an app (imlui_camera_host_app), which shows the phone's until it is left, and
// saves to the phone's gallery.
import std;
import imlui;
import imlui.embedded.camera_host;
import imlui.test.light_finder;

int main(int argc, char** argv) {
    imlui::Engine engine{imlui::defaultConfig(argc, argv, imlui::embedded::camera_host::packages())};
    engine.registerSingleton("light", std::make_shared<imlui::test::LightFinder>());
    return engine.run();
}
