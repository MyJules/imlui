// The demo app: the same program for the terminal, and, linked with both backends, for a window too
// (`--backend window`). Nothing in it knows which.
import std;

import imlui;
import imlui.embedded.terminal_demo;

int main(int argc, char** argv) {
    const auto config = imlui::defaultConfig(argc, argv, imlui::embedded::terminal_demo::packages());
    imlui::Engine engine{config};
    return engine.run();
}
