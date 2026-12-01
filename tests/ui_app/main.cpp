// The sample app's UI test executable, as an app writes its own (docs/ui-tests.md): the app's files, the tests, and a
// setUp that gives every test a fresh `backend` singleton and a resource mount of its own, as an app's host would.
import std;
import imlui;
import imlui.testing;
import imlui.embedded.ui_app;
import imlui.embedded.ui_app_tests;

namespace {

/// A stand-in for an app's C++ backend: one value, written by the tests.
class Backend final : public imlui::ScriptObject {
public:
    static void declare(imlui::TypeBuilder<Backend>& type) {
        type.property("value", &Backend::value, &Backend::setValue).method("work", &Backend::work, {"ms"});
    }
    ~Backend() override { m_work.cancel(); } // its `then` must not run on a destroyed backend
    [[nodiscard]] double value() const { return m_value; }
    void setValue(double v) {
        m_value = v;
        notify("value");
    }

    /// Sets `value` to 1 after `ms` milliseconds of real time on a worker thread: background work, which the
    /// simulated clock doesn't hurry.
    void work(int ms) {
        m_work = runAsyncThen(
            [ms] {
                std::this_thread::sleep_for(std::chrono::milliseconds{ms});
                return 1;
            },
            [this](int done) {
                setValue(done);
                return done;
            });
    }

private:
    double m_value = 0.0;
    imlui::Future<int> m_work;
};

/// The host's part, a template so the app's own host (an imlui::Engine) could call it too.
template <class Host> std::shared_ptr<Backend> install(Host& host) {
    auto backend = std::make_shared<Backend>();
    host.registerSingleton("backend", backend);
    host.resources().mount("extra:/", std::make_shared<imlui::DirectoryMount>(IMLUI_UI_APP_EXTRA_DIR));
    return backend;
}

} // namespace

int main(int argc, char** argv) {
    imlui::testing::UiTests tests{imlui::testing::defaultConfig(argc, argv, imlui::embedded::ui_app::packages(),
                                                                imlui::embedded::ui_app_tests::packages())};
    tests.setUp([](imlui::testing::TestHost& host) {
        auto backend = install(host);
        // A test prepared differently by its id (as an app points the tests of one file at other data).
        if (host.test().ends_with("::a test can be prepared on its own")) backend->setValue(7);
    });
    return tests.run();
}
