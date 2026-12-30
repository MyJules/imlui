// A feature lives in its folder: no source of the library outside src/imlui/features/<name>/ imports one of the
// feature's modules (imlui.features.<name>, imlui.features.<name>.*), so the core never refers to a feature and a
// program without it links without it (the core reaches a feature only through the generated linkedFeatures(),
// imlui.features.linked, and their looks through imlui.features.looks, which aren't a feature's). A feature may import
// another feature it declares (DEPENDS): listed below with the reason. The sources are read from the source tree
// (IMLUI_SOURCE_DIR). The link-map check (feature_isolation.link_map) covers what an import can't show: a feature's
// code compiled into the core.
#include <gtest/gtest.h>

import std;

namespace {

namespace fs = std::filesystem;

/// The feature a line imports (`import imlui.features.<name>...;`, exported or not), or "" for none (the core's own
/// imlui.features.linked and imlui.features.looks included).
std::string importedFeature(const std::string& line) {
    static const std::regex import{R"(^\s*(export\s+)?import\s+imlui\.features\.([a-z][a-z0-9_]*)\b)"};
    std::smatch m;
    if (!std::regex_search(line, m, import)) return {};
    const std::string name = m[2].str();
    return name == "linked" || name == "looks" ? std::string{} : name;
}

/// The made-up cameras and microphones for tests, and recordings that fail: each in a target of its own
/// (imlui_testing_camera, imlui_testing_microphone, imlui_testing_recording), which brings the feature, not in
/// imlui_testing.
const std::map<std::string, std::string, std::less<>> testSupportOf{
    {"testing/imlui/testing/fake_camera.cppm", "camera"},
    {"testing/imlui/testing/made_up_cameras.cppm", "camera"},
    {"testing/imlui/testing/fake_microphone.cppm", "microphone"},
    {"testing/imlui/testing/made_up_microphones.cppm", "microphone"},
    {"testing/imlui/testing/recording_trouble.cppm", "recording"},
};

/// The feature whose folder `relative` (to src/, '/' separators) is in, or whose tests it is for, or "".
std::string featureOfPath(std::string_view relative) {
    if (const auto it = testSupportOf.find(relative); it != testSupportOf.end()) return it->second;
    constexpr std::string_view prefix = "imlui/features/";
    if (!relative.starts_with(prefix)) return {};
    relative.remove_prefix(prefix.size());
    const std::size_t slash = relative.find('/');
    return slash == std::string_view::npos ? std::string{} : std::string{relative.substr(0, slash)};
}

/// Imports of one feature by another that declares it (DEPENDS), as "<importer>/<imported>".
const std::set<std::string, std::less<>> declaredDependencies{
    "camera/audio",     // a recording's sound is part of what a camera's stream may be asked for
    "camera/video",     // a camera's picture is shown and converted as a video's frames are
    "microphone/audio", // a microphone's sound becomes the mixer's format by its converter
    "recording/audio",  // a recording's sound comes through what audio has for that, whoever captures it
    "recording/camera", // it is a Camera's
    "recording/video",  // its pictures' formats, and Media Foundation as the decoder loads it
    "video/audio",      // a video's sound goes through the mixer, its controls are the transport
};

} // namespace

TEST(FeatureIsolationTest, NoSourceOutsideAFeatureImportsIt) {
    const fs::path root{IMLUI_SOURCE_DIR};
    ASSERT_TRUE(fs::is_directory(root)) << root;
    std::vector<std::string> problems;
    std::size_t files = 0;
    for (const fs::directory_entry& entry : fs::recursive_directory_iterator(root)) {
        if (!entry.is_regular_file()) continue;
        const std::string ext = entry.path().extension().string();
        if (ext != ".cppm" && ext != ".cpp") continue;
        ++files;
        const std::string relative = entry.path().lexically_relative(root).generic_string();
        const std::string owner = featureOfPath(relative);
        std::ifstream in{entry.path()};
        std::string line;
        int number = 0;
        while (std::getline(in, line)) {
            ++number;
            const std::string feature = importedFeature(line);
            if (feature.empty() || feature == owner) continue;
            if (!owner.empty() && declaredDependencies.contains(owner + "/" + feature)) continue;
            problems.push_back(std::format("{}:{}: imports the feature '{}': {}", relative, number, feature, line));
        }
    }
    EXPECT_GT(files, 100u) << "the source tree wasn't read";
    std::string all;
    for (const std::string& p : problems)
        all += "\n  " + p;
    EXPECT_TRUE(problems.empty()) << "a feature's modules imported outside its folder (the core must not refer to a "
                                     "feature: go through imlui.features.linked):"
                                  << all;
}

// The checker finds what it looks for (so a passing test isn't a regex that matches nothing).
TEST(FeatureIsolationTest, TheCheckerFindsImports) {
    EXPECT_EQ(importedFeature("import imlui.features.notifications;"), "notifications");
    EXPECT_EQ(importedFeature("export import imlui.features.notifications.platform;"), "notifications");
    EXPECT_EQ(importedFeature("import imlui.features.linked;"), "");
    EXPECT_EQ(importedFeature("import imlui.app.permissions;"), "");
    EXPECT_EQ(featureOfPath("imlui/features/notifications/linked.cpp"), "notifications");
    EXPECT_EQ(featureOfPath("imlui/features/linked.cppm"), "");
    EXPECT_EQ(featureOfPath("imlui/app/engine.cppm"), "");
}
