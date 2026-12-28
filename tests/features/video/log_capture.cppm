// LogCapture: the log's lines while a test looks at them, wherever the platform's log goes: stderr, or on Android,
// where that is logcat, a file the log is written to as well.
module;

#include <gtest/gtest.h>

export module imlui.test.log_capture;

import std;

import imlui.log;

export namespace imlui::test {

/// One at a time, and take() ends it.
class LogCapture {
public:
    LogCapture();
    /// What was logged since it was made.
    [[nodiscard]] std::string take();
};

} // namespace imlui::test

module :private;

namespace imlui::test {

#if defined(__ANDROID__)
namespace {

/// The log's file, which has no name any more once it is open for both: a sink stays until the program ends.
std::ifstream& logFile() {
    static std::ifstream file = [] {
        const std::filesystem::path path =
            std::filesystem::temp_directory_path() /
            std::format("imlui_test_log_{}", std::chrono::steady_clock::now().time_since_epoch().count());
        (void)log::addFileSink(path);
        std::ifstream opened{path, std::ios::binary};
        std::filesystem::remove(path);
        return opened;
    }();
    return file;
}

} // namespace

LogCapture::LogCapture() { (void)take(); }

std::string LogCapture::take() {
    log::flush();
    std::ifstream& file = logFile();
    file.clear(); // the end it met before
    return {std::istreambuf_iterator<char>{file}, {}};
}
#else
LogCapture::LogCapture() { ::testing::internal::CaptureStderr(); }

std::string LogCapture::take() { return ::testing::internal::GetCapturedStderr(); }
#endif

} // namespace imlui::test
