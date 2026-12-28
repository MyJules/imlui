// What the browser tests' apps share: the scripts beside them (run.mjs) have the app run Lua and read what comes back.
module;

#include <emscripten/emscripten.h>

export module imlui.test.web.lua_runner;

import std;
import imlui;

export namespace imlui::test {

/// The Lua global `test`: the app's script sets `test.onRun` to what runs the code and calls `test:answer(text)`.
class LuaRunner final : public ScriptObject {
public:
    static void declare(TypeBuilder<LuaRunner>& type) {
        type.method("answer", &LuaRunner::answer).signal<std::string>("onRun", {"code"});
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

LuaRunner& luaRunner() {
    static LuaRunner runner;
    return runner;
}

} // namespace imlui::test

/// Runs `code` as a Lua function's body; what it returns, as text. Good until the next call.
extern "C" EMSCRIPTEN_KEEPALIVE const char* imlui_test_run(const char* code) {
    return imlui::test::luaRunner().run(code).c_str();
}
