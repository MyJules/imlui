// The app that asks for files: imlui's own picker in a terminal.
import std;

import imlui;
import imlui.embedded.picker_demo;

int main(int argc, char** argv) {
    const auto config = imlui::defaultConfig(argc, argv, imlui::embedded::picker_demo::packages());
    imlui::Engine engine{config};
    return engine.run();
}
