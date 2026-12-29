// The browser test's app (tests/web/CMakeLists.txt), which run.mjs drives (imlui.test.web.lua_runner).
import std;
import imlui;
import imlui.embedded.imlui_web_recording_page;
import imlui.test.web.lua_runner;

int main(int argc, char** argv) {
    static imlui::Engine engine{imlui::defaultConfig(argc, argv, imlui::embedded::imlui_web_recording_page::packages())};
    engine.registerSingleton("test", imlui::test::luaRunner());
    return engine.run();
}
