// What the headless runner tells the uitest library besides the frames (the Lua global `__uitest_host`, registered in
// every test's state by imlui.testing.ui_tests): the real clock, so a wait doesn't give up on background work (which
// takes real time) after a budget of the simulated clock that frames rendered in milliseconds used up. Watch mode
// has no host: its clock is the real one.
export module imlui.testing.runner_host;

import std;

import imlui.types.script_object;
import imlui.types.type_builder;

export namespace imlui::testing {

class RunnerHost final : public ScriptObject {
public:
    static void declare(TypeBuilder<RunnerHost>& type) {
        type.method("realTime", &RunnerHost::realTime);
    }

    /// Seconds of the real (steady) clock since the host was made.
    [[nodiscard]] double realTime() const {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - m_start).count();
    }

private:
    std::chrono::steady_clock::time_point m_start = std::chrono::steady_clock::now();
};

} // namespace imlui::testing
