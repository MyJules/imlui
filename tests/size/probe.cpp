// The size probes' program (tests/size/CMakeLists.txt): the smallest app, as imlui_add_app makes it, with an Engine
// that runs whatever app it is given. Built once per set of features to weigh the core and each feature against the
// budget (tests/size/budget.cmake); never run by the check. The engine is static, as a web app's must be (in a browser
// run() returns at once and the page runs the frames), so the web probe also runs when opened as a page.
import std;
import imlui;

int main(int argc, char** argv) {
    static imlui::Engine engine{imlui::defaultConfig(argc, argv)};
    return engine.run();
}
