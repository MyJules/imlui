// Screenshot comparison (t:snapshot in the uitest library): the frame a test asks for is drawn on the CPU
// (imlui.testing.rasterizer) and compared with a golden PNG kept with the test files. The headless runner
// (imlui.testing.ui_tests) registers a Snapshots object for every test as the Lua global `__uitest_snapshots`, and
// calls captured() right after the frame's ImGui::Render when wantsCapture() says the test asked for it. The watch mode
// registers none: t:snapshot is skipped there (the window's own scale, fonts and GPU make other pixels).
//
// The protocol: t:snapshot calls `capture()`, renders a frame (the runner captures it), then `check(name, x, y, width,
// height, tolerance, maxDiffRatio)` with the rect to compare in framebuffer pixels (width < 0: the whole frame), which
// returns "" when the image matches (or was written, with Settings::update) and the failure's message otherwise.
//
// In a backend that shows characters (the terminal) the frame is text: captured() takes what each cell shows, the golden
// image is a text file (`.txt` for `.png`), compared exactly, and `text(x, y, width, height)` gives the frame captured
// to t:screen.
//
// Files: the golden image of snapshot `name` in test `<file>::<test>` is
// `<goldenDir>/<file without .lua>/<test>-<name>.png` (the test's name with every character other than letters,
// digits, `.`, `-` and `_` replaced by `_`). Two tests' snapshots that come to the same file (`a b` and `a/b`) are an
// error for the second one of the run (Settings::taken). When it doesn't match, `<name>.actual.png` and
// `<name>.diff.png` (the differing pixels red over the golden image faded) are written under `<outputDir>` at the same
// relative path, and the message names them; when it matches, those files are removed.
export module imlui.testing.snapshots;

import std;

import imlui.resources.path_text;
import imlui.testing.png;
import imlui.testing.rasterizer;
import imlui.types.script_object;
import imlui.types.type_builder;

export namespace imlui::testing {

/// A frame in characters: what each cell shows, row after row (UTF-8; nothing: the right half of a wide character).
struct TextFrame {
    int columns = 0, rows = 0;
    float cellWidth = 0.0f, cellHeight = 0.0f; ///< in framebuffer pixels
    std::vector<std::string> cells;

    /// The cells a rect of framebuffer pixels touches (width < 0: all), a line per row, without trailing spaces.
    [[nodiscard]] std::string text(double x, double y, double width, double height) const;
};

class Snapshots final : public ScriptObject {
public:
    /// The golden images the tests of a run took so far: by path (in lower case), what took it.
    using Taken = std::map<std::string, std::string>;

    struct Settings {
        /// Where the golden images are read and written (the test files' source folder's `__snapshots__`). Empty:
        /// unknown, every t:snapshot fails saying so.
        std::filesystem::path goldenDir;
        /// Where a mismatch's actual and diff images go (in the build tree).
        std::filesystem::path outputDir;
        /// Writes the golden images instead of comparing: a missing one, or one that doesn't match (one that matches
        /// within the tolerance is left as it is, so its file doesn't change for nothing). The test passes.
        bool update = false;
        std::string testFile; ///< the test file, relative to test:/ (`nested/list_test.lua`)
        std::string testName;
        /// Shared by the tests of a run; nullptr: no check that two tests' golden images are different files.
        std::shared_ptr<Taken> taken = nullptr;
        bool characters = false; ///< the frames are TextFrames, and so are the golden images
    };

    explicit Snapshots(Settings settings);

    static void declare(TypeBuilder<Snapshots>& type);

    /// The next frame is captured (the runner calls captured() with it).
    void capture();
    /// Compares the captured frame's rect (x, y, width, height: framebuffer pixels; width < 0: the whole frame) with
    /// snapshot `name`'s golden image. A pixel differs when one of its channels does by more than `tolerance` (0..255);
    /// the images match when at most `maxDiffRatio` (0..1) of the pixels differ. Returns "" when they match (or with
    /// Settings::update), else why not.
    [[nodiscard]] std::string check(std::string name, double x, double y, double width, double height,
                                    double tolerance, double maxDiffRatio);
    /// The captured frame's rect as text (TextFrame::text()); nothing when the app is drawn in pixels.
    [[nodiscard]] std::optional<std::string> text(double x, double y, double width, double height) const;

    /// Whether the frame being rendered should be captured.
    [[nodiscard]] bool wantsCapture() const { return m_wantsCapture; }
    /// The frame drawn, after capture().
    void captured(RasterImage image);
    void captured(TextFrame frame);

    /// The golden image of snapshot `name` (Settings: the test's file and name).
    [[nodiscard]] std::filesystem::path goldenPath(std::string_view name) const;

private:
    /// Where a snapshot that doesn't match writes what was taken, without the extension.
    [[nodiscard]] std::filesystem::path outputStem(const std::filesystem::path& golden) const;
    [[nodiscard]] std::string checkImage(const std::string& what, const std::filesystem::path& golden,
                                         RasterImage actual, int tolerance, double maxDiffRatio) const;
    [[nodiscard]] std::string checkText(const std::string& what, const std::filesystem::path& golden,
                                        const std::string& actual) const;

    Settings m_settings;
    bool m_wantsCapture = false;
    std::optional<RasterImage> m_frame;
    std::optional<TextFrame> m_text;
    std::set<std::string> m_names; ///< the snapshots the test took: a name is used once per test
};

} // namespace imlui::testing

module :private;

namespace imlui::testing {

namespace {

namespace fs = std::filesystem;

/// `text` with every character but letters, digits, `.`, `-` and `_` replaced by `_`: a file name on every platform.
std::string fileName(std::string_view text) {
    std::string out;
    for (const char c : text) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
                        c == '-' || c == '_';
        out += ok ? c : '_';
    }
    return out;
}

struct Difference {
    std::size_t pixels = 0;   ///< pixels with a channel off by more than the tolerance
    int largest = 0;          ///< the largest difference of a channel
    RasterImage diff;         ///< the differing pixels red, over the golden image faded
};

/// Compares the color channels (the alpha is dropped: PNGs are RGB) of two images of the same size.
Difference compare(const RasterImage& golden, const RasterImage& actual, int tolerance) {
    Difference out;
    out.diff.width = golden.width;
    out.diff.height = golden.height;
    out.diff.rgba.resize(golden.rgba.size());
    for (std::size_t i = 0; i + 3 < golden.rgba.size(); i += 4) {
        int worst = 0;
        for (std::size_t c = 0; c < 3; ++c)
            worst = std::max(worst, std::abs(int{golden.rgba[i + c]} - int{actual.rgba[i + c]}));
        out.largest = std::max(out.largest, worst);
        std::uint8_t* d = out.diff.rgba.data() + i;
        if (worst > tolerance) {
            ++out.pixels;
            d[0] = 255;
            d[1] = 0;
            d[2] = 0;
        } else {
            for (std::size_t c = 0; c < 3; ++c)
                d[c] = static_cast<std::uint8_t>((int{golden.rgba[i + c]} + 2 * 255) / 3);
        }
        d[3] = 255;
    }
    return out;
}

/// `path` as the message shows it.
std::string show(const fs::path& path) { return pathToUtf8Lossy(path.lexically_normal()); }

std::vector<std::string_view> linesOf(std::string_view text) {
    std::vector<std::string_view> lines;
    for (const auto line : std::views::split(text, '\n'))
        lines.emplace_back(line);
    return lines;
}

/// The text file at `path`, with `\n` for the `\r\n` a checkout may have made of it; nothing when there is none.
std::optional<std::string> readText(const fs::path& path) {
    std::ifstream in{path, std::ios::binary};
    if (!in) return std::nullopt;
    std::string text{std::istreambuf_iterator<char>{in}, {}};
    std::erase(text, '\r');
    return text;
}

/// Writes `text`, with its folders. Returns the error, "" when it was written.
std::string writeText(const fs::path& path, std::string_view text) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    std::ofstream out{path, std::ios::binary};
    out << text;
    out.close();
    return out ? std::string{} : "can't write " + show(path);
}

/// The rows in which two pictures of characters differ, each as it should be and as it is; the first few.
std::string differingRows(std::string_view expected, std::string_view actual) {
    constexpr std::size_t most = 5;
    const std::vector<std::string_view> want = linesOf(expected), have = linesOf(actual);
    std::string out;
    std::size_t count = 0;
    for (std::size_t i = 0; i < std::max(want.size(), have.size()); ++i) {
        const std::string_view a = i < want.size() ? want[i] : "", b = i < have.size() ? have[i] : "";
        if (a == b || ++count > most) continue;
        out += std::format("\n  row {}\n    expected: |{}|\n    shown:    |{}|", i + 1, a, b);
    }
    if (count > most) out += std::format("\n  and {} more rows", count - most);
    return out;
}

} // namespace

std::string TextFrame::text(double x, double y, double width, double height) const {
    const auto cut = [](double from, double size, float cell, int count) {
        if (size < 0.0) return std::pair{0, count};
        // An element's edge on a cell's, give or take a float's rounding, doesn't take the cell beyond it.
        const double slack = 0.01;
        const auto inside = [&](double v) { return static_cast<int>(std::clamp(v, 0.0, static_cast<double>(count))); };
        return std::pair{inside(std::floor(from / static_cast<double>(cell) + slack)),
                         inside(std::ceil((from + size) / static_cast<double>(cell) - slack))};
    };
    const auto [left, right] = cut(x, width, cellWidth, columns);
    const auto [top, bottom] = cut(y, width < 0.0 ? -1.0 : height, cellHeight, rows);
    std::string out;
    for (int row = top; row < bottom; ++row) {
        std::string line;
        for (int column = left; column < right; ++column)
            line += cells[static_cast<std::size_t>(row) * static_cast<std::size_t>(columns) +
                          static_cast<std::size_t>(column)];
        line.erase(line.find_last_not_of(' ') + 1);
        if (row > top) out += '\n';
        out += line;
    }
    return out;
}

Snapshots::Snapshots(Settings settings) : m_settings{std::move(settings)} {}

void Snapshots::declare(TypeBuilder<Snapshots>& type) {
    type.method("capture", &Snapshots::capture)
        .method("check", &Snapshots::check, {"name", "x", "y", "width", "height", "tolerance", "maxDiffRatio"})
        .method("text", &Snapshots::text, {"x", "y", "width", "height"});
}

void Snapshots::capture() {
    m_wantsCapture = true;
    m_frame.reset();
    m_text.reset();
}

void Snapshots::captured(RasterImage image) {
    m_wantsCapture = false;
    m_frame = std::move(image);
}

void Snapshots::captured(TextFrame frame) {
    m_wantsCapture = false;
    m_text = std::move(frame);
}

std::optional<std::string> Snapshots::text(double x, double y, double width, double height) const {
    if (!m_text) return std::nullopt;
    return m_text->text(x, y, width, height);
}

fs::path Snapshots::goldenPath(std::string_view name) const {
    const std::string& testFile = m_settings.testFile; // UTF-8
    const fs::path file = fs::path{std::u8string{testFile.begin(), testFile.end()}}.replace_extension();
    return m_settings.goldenDir / file / (fileName(m_settings.testName) + "-" + std::string{name} +
                                           (m_settings.characters ? ".txt" : ".png"));
}

std::string Snapshots::check(std::string name, double x, double y, double width, double height, double tolerance,
                             double maxDiffRatio) {
    const std::string what = "t:snapshot \"" + name + "\"";
    if (name.empty() || fileName(name) != name)
        return what + ": a snapshot's name is letters, digits, '.', '-' and '_' (it names a file)";
    if (!m_names.insert(name).second) return what + ": a test takes each snapshot once (the name is used already)";
    if (!m_frame && !m_text) return what + ": no frame was captured";
    if (m_settings.goldenDir.empty())
        return what + ": no folder for the golden images (the test files' package names no source folder, as in a "
                      "build without IMLUI_DEV_PATHS): pass --snapshots <dir>, or set UiTestsConfig::snapshotDir";

    const fs::path golden = goldenPath(name);
    if (m_settings.taken) {
        // Without case: on Windows and macOS names that differ only in it are the same file, wherever this run is.
        std::string key = show(golden);
        std::ranges::transform(key, key.begin(),
                               [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
        const std::string self =
            std::format("snapshot \"{}\" of {}::{}", name, m_settings.testFile, m_settings.testName);
        const auto [it, added] = m_settings.taken->try_emplace(std::move(key), self);
        if (!added && it->second != self)
            return std::format("{}: its golden image {} is the file of {} too (the characters a file name can't hold "
                               "become '_', and case doesn't count): rename the test or the snapshot",
                               what, show(golden), it->second);
    }

    if (m_text) {
        const std::string text = m_text->text(x, y, width, height);
        m_text.reset();
        if (text.empty() && width >= 0.0) return what + ": the target shows nothing, or is outside the window";
        return checkText(what, golden, text + "\n");
    }
    RasterImage actual = std::move(*m_frame);
    m_frame.reset();
    if (width >= 0.0) {
        const double x0 = std::floor(x);
        const double y0 = std::floor(y);
        const double x1 = std::ceil(x + width);
        const double y1 = std::ceil(y + height);
        actual = cropImage(actual, static_cast<int>(x0), static_cast<int>(y0), static_cast<int>(x1 - x0),
                           static_cast<int>(y1 - y0));
        if (actual.width == 0 || actual.height == 0) return what + ": the target is outside the window";
    }
    return checkImage(what, golden, std::move(actual), static_cast<int>(std::clamp(tolerance, 0.0, 255.0)),
                      maxDiffRatio);
}

fs::path Snapshots::outputStem(const fs::path& golden) const {
    const fs::path relative = golden.lexically_relative(m_settings.goldenDir);
    return m_settings.outputDir / relative.parent_path() / relative.stem();
}

std::string Snapshots::checkText(const std::string& what, const fs::path& golden, const std::string& actual) const {
    const fs::path actualPath = outputStem(golden).concat(".actual.txt");
    std::error_code ec;
    fs::remove(actualPath, ec);
    const std::optional<std::string> expected = readText(golden);
    if (expected == actual) return {};
    if (m_settings.update) {
        if (std::string error = writeText(golden, actual); !error.empty()) return what + ": " + error;
        std::cout << "[ SNAPSHOT ] wrote " << show(golden) << std::endl;
        return {};
    }
    if (std::string error = writeText(actualPath, actual); !error.empty()) return what + ": " + error;
    if (!expected)
        return std::format("{}: no golden image {}\n  what was shown: {}\n  run the tests with --update-snapshots to "
                           "make it the golden image",
                           what, show(golden), show(actualPath));
    return std::format("{} doesn't match its golden image:{}\n  golden: {}\n  actual: {}\n  (run the tests with "
                       "--update-snapshots to accept the new one)",
                       what, differingRows(*expected, actual), show(golden), show(actualPath));
}

std::string Snapshots::checkImage(const std::string& what, const fs::path& golden, RasterImage actual, int tolerance,
                                  double maxDiffRatio) const {
    const fs::path stem = outputStem(golden);
    const fs::path actualPath = fs::path{stem}.concat(".actual.png");
    const fs::path diffPath = fs::path{stem}.concat(".diff.png");
    std::error_code ec;
    fs::remove(actualPath, ec);
    fs::remove(diffPath, ec);

    std::string readError;
    const bool exists = fs::exists(golden, ec);
    const RasterImage expected = exists ? readPng(golden, readError) : RasterImage{};
    const auto writeGolden = [&]() -> std::string {
        if (std::string error = writePng(golden, actual); !error.empty()) return what + ": " + error;
        std::cout << "[ SNAPSHOT ] wrote " << show(golden) << std::endl;
        return {};
    };

    if (!exists || !readError.empty()) {
        if (m_settings.update) return writeGolden();
        if (std::string error = writePng(actualPath, actual); !error.empty()) return what + ": " + error;
        if (!exists)
            return std::format("{}: no golden image {}\n  the image taken: {}\n  run the tests with --update-snapshots "
                               "to make it the golden image",
                               what, show(golden), show(actualPath));
        return std::format("{}: can't read the golden image {}: {}\n  the image taken: {}", what, show(golden),
                           readError, show(actualPath));
    }

    std::string mismatch;
    std::optional<Difference> difference;
    if (expected.width != actual.width || expected.height != actual.height) {
        mismatch = std::format("the image is {} x {} pixels, the golden image {} x {}", actual.width, actual.height,
                               expected.width, expected.height);
    } else {
        difference = compare(expected, actual, tolerance);
        const auto total = static_cast<double>(expected.rgba.size() / 4);
        const double ratio = static_cast<double>(difference->pixels) / total;
        if (ratio > maxDiffRatio)
            mismatch = std::format("{} of {} pixels ({:.3f}%) differ by more than {}/255 (the most: {}/255); {:.3f}% "
                                   "may",
                                   difference->pixels, expected.rgba.size() / 4, ratio * 100.0, tolerance,
                                   difference->largest, maxDiffRatio * 100.0);
    }
    if (mismatch.empty()) return {};
    if (m_settings.update) return writeGolden();

    if (std::string error = writePng(actualPath, actual); !error.empty()) return what + ": " + error;
    std::string files = std::format("\n  golden: {}\n  actual: {}", show(golden), show(actualPath));
    if (difference) {
        if (std::string error = writePng(diffPath, difference->diff); !error.empty()) return what + ": " + error;
        files += std::format("\n  diff:   {}", show(diffPath));
    }
    return std::format("{} doesn't match its golden image: {}{}\n  (run the tests with --update-snapshots to accept "
                       "the new image)",
                       what, mismatch, files);
}

} // namespace imlui::testing
