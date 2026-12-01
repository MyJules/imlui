// Expected script errors (t:expectError in the uitest library): while a test expects an error, the errors the app
// reports that contain the expected text are taken off the error list instead of failing the test. Both runners
// (imlui.testing.ui_tests headless, imlui.testing.watch_session in watch mode) check the error list through
// unexpectedErrors() after every frame, and register the ExpectedErrors object as the Lua global `__uitest_errors`
// that the uitest library talks to. Main thread only, like the error list (imlui.lua.errors); one test at a time.
export module imlui.testing.expected_errors;

import std;

import imlui.lua.errors;
import imlui.types.script_object;
import imlui.types.type_builder;

export namespace imlui::testing {

/// The Lua face of the expectation (`__uitest_errors`): `begin(text)` starts expecting errors containing `text`,
/// `finish()` stops and returns the errors it took. The state is global (one test runs at a time): the runners reset
/// it before every test.
class ExpectedErrors final : public ScriptObject {
public:
    static void declare(TypeBuilder<ExpectedErrors>& type);

    /// Expects errors containing `text` from now on (until finish()). An expectation already open is replaced.
    void begin(std::string text);
    /// Stops expecting; the errors taken since begin(), in order (empty: none was reported).
    std::vector<std::string> finish();
};

/// No expectation, nothing taken: before every test.
void resetExpectedErrors();
/// The script errors reported so far that the test didn't expect. While an expectation is open and every reported
/// error contains its text, they are taken (finish() returns them) and the list is cleared; when one doesn't, all of
/// them stay reported (the test fails with them).
[[nodiscard]] const std::vector<std::string>& unexpectedErrors();

} // namespace imlui::testing

module :private;

namespace imlui::testing {

namespace {

struct State {
    std::optional<std::string> text; ///< the open expectation's text
    std::vector<std::string> taken;
};

State& state() {
    static State s;
    return s;
}

} // namespace

void ExpectedErrors::declare(TypeBuilder<ExpectedErrors>& type) {
    type.method("begin", &ExpectedErrors::begin, {"text"}).method("finish", &ExpectedErrors::finish);
}

void ExpectedErrors::begin(std::string text) {
    state().text = std::move(text);
    state().taken.clear();
}

std::vector<std::string> ExpectedErrors::finish() {
    (void)unexpectedErrors(); // what was reported up to now still counts
    state().text.reset();
    return std::exchange(state().taken, {});
}

void resetExpectedErrors() { state() = {}; }

const std::vector<std::string>& unexpectedErrors() {
    const std::vector<std::string>& errors = luaui::errors();
    State& s = state();
    if (!s.text || errors.empty()) return errors;
    for (const std::string& e : errors)
        if (e.find(*s.text) == std::string::npos) return errors;
    s.taken.insert(s.taken.end(), errors.begin(), errors.end());
    luaui::clearErrors();
    return errors;
}

} // namespace imlui::testing
