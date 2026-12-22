// The file dialogs in a program for the gui backend alone: it has no picker of imlui's own (the feature's part for
// tui), none of its functions, and without a window, as here, a dialog fails.
#include <gtest/gtest.h>

import std;

import imlui.features.filedialogs.dialogs;
import imlui.features.linked;
import imlui.runtime.main_thread;
import imlui.test.headless_frame;

using namespace imlui;

TEST(FileDialogsGuiOnlyTest, HasNoPicker) {
    EXPECT_NE(linkedBackendPart("filedialogs", "gui"), nullptr);
    EXPECT_EQ(linkedBackendPart("filedialogs", "tui"), nullptr);
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
    EXPECT_EQ(h.run(R"(
        for _, name in ipairs { "shownFileDialog", "shownFileDialogNumber", "closeFileDialog", "startFolder",
                                "listFolder", "folderPlaces", "resolvePath", "parentFolder" } do
            assert(native[name] == nil, name)
        end
        assert(native.openFileDialog and native.pickFile)
    )"),
              "");
}

TEST(FileDialogsGuiOnlyTest, WithoutAWindowADialogFails) {
    clearPosted();
    file_dialogs::reset();
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
    EXPECT_EQ(h.run("f = pickFile(); f:catch(function() end); assert(f.state == 'pending')"), "");
    EXPECT_TRUE(file_dialogs::isOpen());
    runPosted();
    EXPECT_FALSE(file_dialogs::isOpen());
    EXPECT_EQ(h.run("assert(f.state == 'failed')"), "");
    EXPECT_EQ(h.run("assert(tostring(f.error):find('there is no window to show it over', 1, true))"), "");

    // UI tests answer theirs as everywhere.
    EXPECT_EQ(h.run("native.injectFileDialogs(true); f = pickFile(); native.answerFileDialog('/x')"), "");
    EXPECT_EQ(h.run("assert(f.value == '/x')"), "");
    file_dialogs::reset();
    clearPosted();
}
