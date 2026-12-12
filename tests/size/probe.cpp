// The size probes' program (tests/size/CMakeLists.txt): the smallest app, as imlui_add_app makes it, with an Engine
// that runs whatever app it is given. Built once per set of features to weigh the core and each feature against the
// budget (tests/size/budget.cmake); never run.
import std;
import imlui;

int main(int argc, char** argv) {
    imlui::Engine engine{imlui::defaultConfig(argc, argv)};
    return engine.run();
}
