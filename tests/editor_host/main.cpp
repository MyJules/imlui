// imlui_editor_host: the program whose Lua definitions the editor reads in imlui's own repo (tests/CMakeLists.txt,
// imlui_add_lua_definitions(... LUARC)). It links every feature, backend and skin imlui ships, as the tests' scripts use
// them all, and registers nothing of its own; it is only ever run with --lua-defs.
import std;
import imlui;

int main(int argc, char** argv) {
    imlui::Engine engine{imlui::defaultConfig(argc, argv)};
    return engine.run();
}
