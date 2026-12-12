// Tests for the check of an app's translations (imlui.tools.translation_scan, imlui_rc --translations): the texts a
// script gives tr(), the ones a translation file has, and a Lua string's value.
#include <gtest/gtest.h>

import std;
import imlui.tools.lua_tokens;
import imlui.tools.translation_scan;

using namespace imlui::tools;

namespace {

std::vector<std::string> uses(std::string_view source) {
    std::vector<std::string> out;
    for (const TranslationUse& use : translationUses(source))
        out.push_back(std::format("{}:{}", use.line, use.text));
    return out;
}

using Uses = std::vector<std::string>;

} // namespace

TEST(TranslationScanTest, TheTextsAScriptGivesTr) {
    EXPECT_EQ(uses("Text { text = tr(\"Save\") }\nprint(tr 'Open', ui.tr([[Close]]))\ntr('{n} files', { n = 1 })"),
              (Uses{"1:Save", "2:Open", "2:Close", "3:{n} files"}));
    EXPECT_EQ(uses("-- tr('a')\nlocal s = \"tr('b')\""), Uses{});
    EXPECT_EQ(uses("app.tr('a'); self:tr('b'); app.ui.tr('c')"), Uses{});
}

TEST(TranslationScanTest, WhatIsNoTextWrittenInPlace) {
    EXPECT_EQ(uses("tr(title)\ntr('a' .. b)"), (Uses{"1:", "2:"}));
}

TEST(TranslationScanTest, AScriptsOwnTr) {
    EXPECT_EQ(uses("local function tr(s) return s end\ntr('a')"), Uses{});
    EXPECT_EQ(uses("local tr = gettext\ntr('a')"), Uses{});
    EXPECT_EQ(uses("local tr = ui.tr\ntr('a')"), (Uses{"2:a"}));
}

TEST(TranslationScanTest, TheTextsAFileTranslates) {
    const auto texts = translatedTexts("return {\n  [\"Save\"] = \"Зберегти\", Open = 'Відкрити', ['Later'] = '',\n"
                                       "  ['{n} files'] = { one = 'файл', many = 'файлів' },\n}");
    EXPECT_EQ(texts, (std::set<std::string, std::less<>>{"Open", "Save", "{n} files"}));
}

TEST(TranslationScanTest, TheValueOfALuaString) {
    EXPECT_EQ(stringValue(R"("a\"b\\c\nd\te")"), "a\"b\\c\nd\te");
    EXPECT_EQ(stringValue(R"('\x41\66\u{20AC}\z   c')"), "AB\xE2\x82\xAC" "c");
    EXPECT_EQ(stringValue("[==[\nline]]]==]"), "line]]");
    EXPECT_EQ(stringValue("''"), "");
}
