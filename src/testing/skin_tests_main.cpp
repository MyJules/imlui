// The main() of a skin test program (imlui_add_skin_tests, cmake/ImluiSkinTests.cmake, compiles this file into it): the
// skin test kit (imlui.testing.skin_tests) as GoogleTest tests, one per check and skin, `SkinTest.<Check>/<skin>`, for
// every skin the program links (skinsUnderTest(): the SKINS it was given) and every Lua design its DESIGNS scripts
// register (IMLUI_SKIN_TEST_DESIGNS, the scripts' paths joined by '?': loadDesignScripts()); the features whose look
// each skin must have of its own (IMLUI_SKIN_TEST_REQUIRE_OWN, space-separated: requireOwnLooks()). A check's failures are
// GoogleTest failures, its notes are printed. `--gtest_filter=*/<skin>` runs one skin, `--gtest_filter=SkinTest.<Check>/*` one check.
//
// A test file: it includes <gtest/gtest.h> (its macros can't cross a module boundary) and imports the rest
// (CODE_STYLE.md). Shipped with the CMake helpers, as the program's own source, so an installed imlui needs no library
// built against a GoogleTest of its own.
#include <gtest/gtest.h>

import std;
import imlui.testing.skin_tests;

namespace {

/// One check on one skin.
class SkinKitTest : public ::testing::Test {
public:
    SkinKitTest(const imlui::testing::SkinTest& check, std::string skin) : m_check{check}, m_skin{std::move(skin)} {}

    void TestBody() override {
        imlui::testing::SkinTestReport report;
        imlui::testing::runSkinTest(m_check, m_skin, report);
        for (const std::string& note : report.notes())
            std::println("[ note     ] {}", note);
        for (const std::string& failure : report.failures())
            ADD_FAILURE() << failure;
    }

private:
    const imlui::testing::SkinTest& m_check;
    std::string m_skin;
};

} // namespace

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    std::vector<std::string> skins = imlui::testing::skinsUnderTest();
    if (skins.empty()) {
        std::println(stderr, "no skin to test: the program links none (imlui_add_skin_tests SKINS)");
        return 1;
    }
#ifdef IMLUI_SKIN_TEST_DESIGNS
    std::vector<std::filesystem::path> files;
    for (const auto part : std::string_view{IMLUI_SKIN_TEST_DESIGNS} | std::views::split('?'))
        files.emplace_back(std::string_view{part.begin(), part.end()});
    const auto designs = imlui::testing::loadDesignScripts(std::move(files));
    if (!designs) {
        std::println(stderr, "the DESIGNS scripts failed: {}", designs.error());
        return 1;
    }
    skins.insert(skins.end(), designs->begin(), designs->end());
#endif
#ifdef IMLUI_SKIN_TEST_REQUIRE_OWN
    std::vector<std::string> own;
    for (const auto part : std::string_view{IMLUI_SKIN_TEST_REQUIRE_OWN} | std::views::split(' '))
        if (!part.empty()) own.emplace_back(std::string_view{part.begin(), part.end()});
    imlui::testing::requireOwnLooks(std::move(own));
#endif
    for (const imlui::testing::SkinTest& check : imlui::testing::skinTests())
        for (const std::string& skin : skins) {
            const std::string name = std::format("{}/{}", check.name, skin);
            ::testing::RegisterTest("SkinTest", name.c_str(), nullptr, nullptr, __FILE__, __LINE__,
                                    [&check, skin]() -> SkinKitTest* { return new SkinKitTest{check, skin}; });
        }
    return RUN_ALL_TESTS();
}
