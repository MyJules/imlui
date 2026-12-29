// imlui_microphone_host: the computer's own microphones in a window, by hand. Built with the tests and in none of them:
// it is the one program here that can turn a real microphone on, and only when told to (main.lua). It plays nothing and
// keeps nothing of what it hears.
//
//   imlui_microphone_host [list [seconds]]   lists the microphones, none is turned on
//   imlui_microphone_host on [seconds] [id]  turns one on for that long (default 5) and logs its level, then exits
//
// For Android it is an app (imlui_microphone_host_app), with a button for it.
import std;
import imlui;
import imlui.embedded.microphone_host;

int main(int argc, char** argv) {
    imlui::Engine engine{imlui::defaultConfig(argc, argv, imlui::embedded::microphone_host::packages())};
    return engine.run();
}
