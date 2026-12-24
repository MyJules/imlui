// The browser test's app (tests/web/CMakeLists.txt): run.mjs has it run Lua and reads what comes back.
#include <emscripten/emscripten.h>

import std;
import imlui;
import imlui.embedded.imlui_web_video_page;

namespace {

/// The Lua global `test`.
class Test final : public imlui::ScriptObject {
public:
    static void declare(imlui::TypeBuilder<Test>& type) {
        type.method("answer", &Test::answer).signal<std::string>("onRun", {"code"});
    }
    const std::string& run(const std::string& code) {
        m_answer = "no answer";
        emit("onRun", code);
        return m_answer;
    }
    void answer(std::string text) { m_answer = std::move(text); }

private:
    std::string m_answer;
};

Test& testObject() {
    static Test object;
    return object;
}

} // namespace

/// Runs `code` as a Lua function's body; what it returns, as text. Good until the next call.
extern "C" EMSCRIPTEN_KEEPALIVE const char* imlui_test_run(const char* code) { return testObject().run(code).c_str(); }

int main(int argc, char** argv) {
    static imlui::Engine engine{
        imlui::defaultConfig(argc, argv, imlui::embedded::imlui_web_video_page::packages())};
    engine.registerSingleton("test", testObject());
    return engine.run();
}
