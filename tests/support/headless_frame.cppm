// test::HeadlessFrame: imlui's own tests' name for the headless frame harness, imlui::testing::HeadlessFrame
// (src/testing/imlui/testing/headless_frame.cppm, in imlui_testing), with the options the tests have always passed.
// The harness itself is documented there.
//
// The one difference is where the library's files come from: unless Options::embedded, from the source tree through
// the compile definitions IMLUI_RESOURCES_DIR (src/resources/ at imlui:/) and IMLUI_FONT_DIR (external/fonts at
// imlui:/fonts/: every font there, the add-on skins' and icon packs' too, as the tests link every skin and pack), which
// every target compiling this file sets; with it, the library's packages and the linked skins' and packs'
// (imlui.embedded.imlui's mount(), mountLinkedSkins(), mountLinkedIconPacks()), like a release build running without
// the source tree.
export module imlui.test.headless_frame;

import std;

import imlui.embedded.imlui;
import imlui.features.linked;
import imlui.resources;
import imlui.resources.directory_mount;
import imlui.skin.linked;
import imlui.theme.linked_icons;
import imlui.testing.headless_frame;

export namespace imlui::test {

class HeadlessFrame : public imlui::testing::HeadlessFrame {
public:
    /// imlui::testing::HeadlessFrame::Options with `embedded` instead of `mountLibrary`.
    struct Options {
        float width = 800.0f; ///< display size in pixels
        float height = 600.0f;
        float deltaTime = 1.0f / 60.0f; ///< seconds between frames
        /// Registers the built-in element types first, like the Engine does.
        bool builtins = false;
        /// Mounts the library's embedded files (imlui.embedded.imlui: imlui:/ and imlui:/fonts/) and the linked skins'
        /// instead of src/resources/ and external/fonts from the source tree, like a release build running without it.
        bool embedded = false;
        bool fullDebug = false;   ///< Options::fullDebug of the harness
        bool checkProps = false;  ///< Options::checkProps of the harness
        std::function<bool(std::string_view warning)> firstWarning{}; ///< Options::firstWarning of the harness
        bool systemFonts = false; ///< Options::systemFonts of the harness
        std::filesystem::path storageDir{};
        bool textureBackend = false; ///< Options::textureBackend of the harness
        bool overlays = false;       ///< Options::overlays of the harness
        /// Called inside each frame after the tree, before ImGui::Render.
        std::function<void()> afterTree{};
    };

    HeadlessFrame();
    explicit HeadlessFrame(Options options);
};

} // namespace imlui::test

module :private;

namespace imlui::test {

namespace {

imlui::testing::HeadlessFrame::Options harnessOptions(HeadlessFrame::Options o) {
    imlui::testing::HeadlessFrame::Options h{
        .width = o.width,
        .height = o.height,
        .deltaTime = o.deltaTime,
        .builtins = o.builtins,
        .fullDebug = o.fullDebug,
        .checkProps = o.checkProps,
        .firstWarning = std::move(o.firstWarning),
        .systemFonts = o.systemFonts,
        .storageDir = std::move(o.storageDir),
        .textureBackend = o.textureBackend,
        .overlays = o.overlays,
        // imlui's own tests apply a theme when they mean to (applyPendingTheme()), as they always have.
        .applyThemes = false,
        .afterTree = std::move(o.afterTree),
    };
    if (o.embedded) {
        h.mountLibrary = [](Resources& resources) {
            embedded::imlui::mount(resources);
            mountLinkedSkins(resources);
            mountLinkedIconPacks(resources);
            mountLinkedFeatures(resources);
        };
    } else {
        h.mountLibrary = [](Resources& resources) {
            resources.mount("imlui:/", std::make_shared<DirectoryMount>(IMLUI_RESOURCES_DIR));
            resources.mount("imlui:/fonts/", std::make_shared<DirectoryMount>(IMLUI_FONT_DIR));
            // The linked features' parts (their own files: the source folders in a dev build).
            mountLinkedFeatures(resources);
        };
    }
    return h;
}

} // namespace

HeadlessFrame::HeadlessFrame() : HeadlessFrame(Options{}) {}

HeadlessFrame::HeadlessFrame(Options options) : imlui::testing::HeadlessFrame{harnessOptions(std::move(options))} {}

} // namespace imlui::test
