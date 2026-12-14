// The picker's UI tests: the app that asks for files, and the files of every test, in a temp folder of its own.
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

import std;
import imlui;
import imlui.testing;
import imlui.embedded.picker_demo;
import imlui.embedded.picker_ui_tests;

namespace {

namespace fs = std::filesystem;

/// `files` in the tests: a fresh temp folder, removed with the test. Its paths are `/`-separated, relative to it.
class Files final : public imlui::ScriptObject {
public:
    static void declare(imlui::TypeBuilder<Files>& type) {
        type.method("path", &Files::path, {"name"})
            .method("write", &Files::write, {"name", "bytes"})
            .method("folder", &Files::folder, {"name"})
            .method("hide", &Files::hide, {"name"})
            .method("remove", &Files::remove, {"name"})
            .method("exists", &Files::exists, {"name"});
    }
    Files() {
        static int made = 0;
        const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
        m_root = fs::temp_directory_path() / std::format("imlui_picker_{}_{}", now, ++made);
        fs::create_directories(m_root);
    }
    ~Files() override {
        std::error_code ignored;
        fs::remove_all(m_root, ignored);
    }

    /// The system's path of `name` ("": the temp folder), as a dialog answers it.
    [[nodiscard]] std::string path(const std::string& name) const {
        const std::u8string text = at(name).make_preferred().u8string();
        return {text.begin(), text.end()};
    }
    void write(const std::string& name, int bytes) {
        fs::create_directories(at(name).parent_path());
        std::ofstream{at(name), std::ios::binary} << std::string(static_cast<std::size_t>(bytes), 'x');
    }
    void folder(const std::string& name) { fs::create_directories(at(name)); }
    /// The attribute; elsewhere than on Windows a name with a dot is hidden as it is.
    void hide([[maybe_unused]] const std::string& name) {
#ifdef _WIN32
        SetFileAttributesW(at(name).c_str(), FILE_ATTRIBUTE_HIDDEN);
#endif
    }
    void remove(const std::string& name) { fs::remove_all(at(name)); }
    [[nodiscard]] bool exists(const std::string& name) const { return fs::exists(at(name)); }

private:
    [[nodiscard]] fs::path at(const std::string& name) const {
        return name.empty() ? m_root : m_root / fs::path{std::u8string{name.begin(), name.end()}};
    }

    fs::path m_root;
};

} // namespace

int main(int argc, char** argv) {
    imlui::testing::UiTests tests{imlui::testing::defaultConfig(argc, argv, imlui::embedded::picker_demo::packages(),
                                                                imlui::embedded::picker_ui_tests::packages())};
    tests.setUp([](imlui::testing::TestHost& host) { host.registerSingleton("files", std::make_shared<Files>()); });
    return tests.run();
}
