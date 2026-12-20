// The app's translations (imlui:/imlui/_dsl/language.lua, imlui.language): tr() and its plurals, which file a language
// takes, what is wrong in one, a change of the language, and imlui's own texts.
#include <gtest/gtest.h>

import std;

import lua;
import imlui.calendar;
import imlui.calendar.locale;
import imlui.language;
import imlui.language.own_texts;
import imlui.lua.errors;
import imlui.test.headless_frame;
import imlui.test.memory_mount;

using namespace imlui;

namespace {

constexpr std::string_view ukrainian = R"(return {
    ["Save"] = "Зберегти",
    ["Copy"] = "Копіювати",
    ["Hello, {name}"] = "Привіт, {name}",
    ["{n} files"] = { one = "{n} файл", few = "{n} файли", many = "{n} файлів", other = "{n} файлу" },
    ["Later"] = "",
})";

class LanguageTest : public ::testing::Test {
protected:
    using Files = std::map<std::string, std::string, std::less<>>;

    void mount(Files files) {
        files.emplace("main.lua", "return {}");
        ASSERT_TRUE(m_h.resources().mount("app:/", std::make_shared<test::MemoryMount>(std::move(files))));
        run("native = ui.native\nreloads = 0\nnative.reload = function() reloads = reloads + 1 end\n"
            "native.injectSystemLanguages({ 'en' })\nnative.setLanguageChoice(nil)");
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    /// The value of Lua expression `code` as a string.
    std::string eval(std::string_view code) {
        EXPECT_EQ(m_h.run(std::format("__v = tostring({})", code)), "") << code;
        m_h.pushName("__v");
        std::string v{lua::tostring(m_h.state(), -1)};
        lua::pop(m_h.state());
        return v;
    }
    /// The app's main script loaded, as the Engine does.
    void load() { run("ui.__load('app:/main.lua')"); }
    void TearDown() override {
        language::setChoice({});
        language::injectSystemLanguages(std::nullopt);
        language::setOwnTranslations({});
        calendar::languageChanged();
        luaui::clearErrors();
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

TEST_F(LanguageTest, WithoutTranslationsTheTextItself) {
    mount({});
    EXPECT_EQ(eval("tr 'Save'"), "Save");
    EXPECT_EQ(eval("tr('Hello, {name}. {other}', { name = 'Ada' })"), "Hello, Ada. {other}");
    EXPECT_EQ(eval("tr('{n} of {x}', { n = 3.0, x = 2.5 })"), "3 of 2.5");
    EXPECT_EQ(eval("tr('100% {name}', { name = '%1' })"), "100% %1");
    EXPECT_EQ(eval("language()"), "en");
    EXPECT_EQ(eval("table.concat(languages(), ' ')"), "en");
    EXPECT_TRUE(m_h.run("tr(nil)").contains("tr: the text in English expected"));
    EXPECT_TRUE(m_h.run("tr('a', 1)").contains("a table of values expected"));
    EXPECT_TRUE(m_h.run("setLanguage('../x')").contains("a language's tag"));
}

TEST_F(LanguageTest, TheSystemsLanguage) {
    mount({{"translations/uk.lua", std::string{ukrainian}}});
    run("native.injectSystemLanguages({ 'de-DE', 'uk-UA', 'en' })");
    load();
    EXPECT_EQ(eval("language()"), "uk"); // no German, and Ukrainian without the country
    EXPECT_EQ(eval("tr 'Save'"), "Зберегти");
    EXPECT_EQ(eval("tr('Hello, {name}', { name = 'Ada' })"), "Привіт, Ada");
    EXPECT_EQ(eval("tr 'Open'"), "Open");
    EXPECT_EQ(eval("tr 'Later'"), "Later"); // "": not translated yet
    EXPECT_EQ(eval("table.concat(languages(), ' ')"), "en uk");
    EXPECT_EQ(language::text("Copy"), "Копіювати");
    EXPECT_EQ(language::text("Close"), "Close");
}

TEST_F(LanguageTest, EnglishBeforeATranslationWhenTheUserPrefersIt) {
    mount({{"translations/uk.lua", std::string{ukrainian}}});
    run("native.injectSystemLanguages({ 'en-GB', 'uk-UA' })");
    EXPECT_EQ(eval("tr 'Save'"), "Save");
}

TEST_F(LanguageTest, AFileForEnglishGivesItsPlurals) {
    mount({{"translations/en.lua", "return { ['{n} files'] = { one = '{n} file', other = '{n} files' } }"}});
    EXPECT_EQ(eval("tr('{n} files', { n = 1 })"), "1 file");
    EXPECT_EQ(eval("tr('{n} files', { n = 0 })"), "0 files");
    EXPECT_EQ(eval("tr('{n} files', { n = -1 })"), "-1 file");
    EXPECT_EQ(eval("tr('{n} files')"), "{n} files"); // no number: the form for any
}

TEST_F(LanguageTest, TheCountrysFileFirst) {
    mount({{"translations/pt.lua", "return { Bus = 'Autocarro' }"},
           {"translations/pt-BR.lua", "return { Bus = 'Ônibus' }"}});
    run("native.injectSystemLanguages({ 'pt-BR' })");
    EXPECT_EQ(eval("tr 'Bus'"), "Ônibus");
    EXPECT_EQ(eval("language()"), "pt-BR");
    run("reloads = 0; setLanguage('pt_br')"); // the same one, however it is written
    EXPECT_EQ(eval("reloads"), "0");
    run("setLanguage('pt-PT')");
    EXPECT_EQ(eval("reloads"), "1");
}

// The categories of each rule, from Unicode CLDR's table (language_plural_rules).
TEST_F(LanguageTest, PluralsByTheRulesOfTheLanguage) {
    constexpr std::string_view forms = "return { x = { zero = 'zero', one = 'one', two = 'two', few = 'few', "
                                       "many = 'many', other = 'other' } }";
    const std::vector<std::pair<std::string, std::string>> expected{
        {"uk", "0:many 1:one 2:few 4:few 5:many 11:many 12:many 14:many 21:one 22:few 25:many 111:many 101:one 1.5:other"},
        {"pl", "0:many 1:one 2:few 5:many 12:many 21:many 22:few 1.5:other"},
        {"sr", "0:other 1:one 2:few 5:other 11:other 21:one 22:few"},
        {"cs", "0:other 1:one 2:few 4:few 5:other 1.5:many"},
        {"sl", "0:other 1:one 2:two 3:few 4:few 5:other 101:one 1.5:few"},
        {"lt", "0:other 1:one 2:few 9:few 10:other 11:other 21:one 1.5:many"},
        {"lv", "0:zero 1:one 2:other 10:zero 11:zero 21:one"},
        {"ro", "0:few 1:one 2:few 19:few 20:other 101:few 1.5:few"},
        {"ar", "0:zero 1:one 2:two 3:few 10:few 11:many 99:many 100:other 102:other 103:few"},
        {"he", "0:other 1:one 2:two 3:other 0.5:one"},
        {"fr", "0:one 1:one 1.5:one 2:other 1000000:many"},
        {"es", "0:other 1:one 2:other 1000000:many"},
        {"pt", "0:one 1:one 2:other"},
        {"pt-PT", "0:other 1:one 2:other"},
        {"hi", "0:one 1:one 2:other"},
        {"ja", "0:other 1:other 2:other"},
        {"de", "0:other 1:one 2:other 1.5:other"},
        {"is", "1:one 11:other 21:one 2:other"},
        {"ga", "1:one 2:two 3:few 6:few 7:many 10:many 11:other"},
        {"cy", "0:zero 1:one 2:two 3:few 6:many 4:other"},
        {"fil", "1:one 4:other 5:one 6:other 9:other 10:one"},
    };
    Files files;
    for (const auto& [tag, _] : expected)
        files["translations/" + tag + ".lua"] = forms;
    mount(files);
    for (const auto& [tag, numbers] : expected) {
        // A new language each time: nothing was translated since the last load, so it takes effect at once.
        ASSERT_EQ(m_h.reload(std::format("ui.native.setLanguageChoice('{}')", tag)), "");
        std::istringstream in{numbers};
        for (std::string pair; in >> pair;) {
            const std::size_t colon = pair.find(':');
            EXPECT_EQ(eval(std::format("tr('x', {{ n = {} }})", pair.substr(0, colon))), pair.substr(colon + 1))
                << tag << " " << pair;
        }
    }
}

TEST_F(LanguageTest, AFormThatIsNotThereFallsBack) {
    mount({{"translations/uk.lua", "return { a = { one = '1', many = 'm' }, b = { one = 'only' } }"}});
    run("native.injectSystemLanguages({ 'uk' })");
    EXPECT_EQ(eval("tr('a', { n = 2 })"), "m");
    EXPECT_EQ(eval("tr('b', { n = 5 })"), "only");
    EXPECT_EQ(eval("tr('a', { n = 0/0 })"), "m");
}

// What a wrong file does: an error that names it, and English for what is wrong; the app runs.
TEST_F(LanguageTest, WhatIsWrongInAFileIsReported) {
    const auto errorsOf = [&](std::string_view tag) {
        luaui::clearErrors();
        EXPECT_EQ(m_h.reload(std::format("ui.native.setLanguageChoice('{}')", tag)), "");
        EXPECT_EQ(eval("tr 'Save'"), tag == "fr" ? "Enregistrer" : "Save");
        std::string all;
        for (const std::string& e : luaui::errors())
            all += e + "\n";
        luaui::clearErrors();
        return all;
    };
    mount({{"translations/de.lua", "return { ['Save'] = "},
           {"translations/es.lua", "return 'Guardar'"},
           {"translations/it.lua", "return { Save = print('x') }"}, // no globals: data
           {"translations/fr.lua", "return { Save = 'Enregistrer', Open = 3, [1] = 'x', Files = { some = 'y' } }"}});
    EXPECT_TRUE(errorsOf("de").contains("app:/translations/de.lua:1:"));
    EXPECT_TRUE(errorsOf("es").contains("app:/translations/es.lua: must return a table"));
    EXPECT_TRUE(errorsOf("it").contains("print"));
    const std::string french = errorsOf("fr");
    EXPECT_TRUE(french.contains("\"Open\": a text or its plural forms expected, got a number")) << french;
    EXPECT_TRUE(french.contains("a number as a key")) << french;
    EXPECT_TRUE(french.contains("got some")) << french;
}

TEST_F(LanguageTest, AChangeReloadsTheScriptOnlyWhenItShowedATextAndTheLanguageDiffers) {
    mount({{"translations/uk.lua", std::string{ukrainian}}});
    load();
    run("setLanguage('uk')"); // nothing translated yet: at once
    EXPECT_EQ(eval("reloads"), "0");
    EXPECT_EQ(eval("language()"), "uk");
    EXPECT_EQ(language::text("Copy"), "Копіювати");
    EXPECT_EQ(eval("tr 'Save'"), "Зберегти");
    run("setLanguage('uk')");
    EXPECT_EQ(eval("reloads"), "0");
    run("setLanguage(nil)"); // the system's: English
    EXPECT_EQ(eval("reloads"), "1");
    EXPECT_EQ(eval("tr 'Save'"), "Зберегти"); // until the reload
    run("setLanguage('de')"); // no such file: the system's
    EXPECT_EQ(language::choice().tag, "de");
}

// An app starts in the language it saved (setLanguage at its top); what the user picks then isn't undone by that call
// when the script runs again, saved or not.
TEST_F(LanguageTest, AChoiceWhileTheAppRunsWinsOverTheScriptsOwn) {
    mount({{"translations/uk.lua", std::string{ukrainian}}, {"main.lua", "setLanguage 'uk'\ntext = tr 'Save'\nreturn {}"}});
    load();
    EXPECT_EQ(eval("text"), "Зберегти");
    run("setLanguage 'en'");
    EXPECT_EQ(eval("reloads"), "1");
    ASSERT_EQ(m_h.reload("ui.__load('app:/main.lua')"), "");
    EXPECT_EQ(eval("text"), "Save");
    // The system's, too.
    run("ui.native.injectSystemLanguages({ 'en' }); ui.native.reload = function() end; setLanguage(nil)");
    ASSERT_EQ(m_h.reload("ui.native.injectSystemLanguages({ 'en' }); ui.__load('app:/main.lua')"), "");
    EXPECT_EQ(eval("text"), "Save");
}

TEST_F(LanguageTest, TheSystemsChangeReloadsAnAppThatFollowsIt) {
    mount({{"translations/uk.lua", std::string{ukrainian}}});
    load();
    run("native.injectSystemLanguages({ 'de' })"); // the app has no German: English still
    EXPECT_EQ(eval("reloads"), "0");
    run("native.injectSystemLanguages({ 'uk' })");
    EXPECT_EQ(eval("reloads"), "1");
    run("setLanguage('en'); reloads = 0; native.injectSystemLanguages({ 'uk', 'en' })");
    EXPECT_EQ(eval("reloads"), "0"); // the app's choice counts
}

// The pickers' words and names: translated, under the OS's preferences and the script's dateLocale.
TEST_F(LanguageTest, ThePickersWords) {
    std::string file = "return { OK = 'Гаразд', Cancel = 'Скасувати', Sunday = 'Неділя',\n";
    constexpr std::array months{"Січень",  "Лютий",    "Березень", "Квітень", "Травень",  "Червень",
                                "Липень", "Серпень", "Вересень", "Жовтень", "Листопад", "Грудень"};
    for (std::size_t i = 0; i < months.size(); ++i)
        file += std::format("{} = '{}',\n", language::monthNames.at(i), months.at(i));
    mount({{"translations/uk.lua", file + "}"}});
    run("native.setLanguageChoice('uk'); native.injectDatePreferences({ dateFormat = 'dd.MM.yyyy' })");
    load();
    const calendar::Locale& l = calendar::appLocale();
    EXPECT_EQ(l.ok, "Гаразд");
    EXPECT_EQ(l.clear, "Clear");
    EXPECT_EQ(l.months[0], "Січень");
    EXPECT_EQ(l.monthsShort[4], "Тра"); // from the full ones: the short ones aren't all translated
    EXPECT_EQ(l.weekdays[0], "Sunday"); // one of seven: none
    EXPECT_EQ(l.dateFormat, "dd.MM.yyyy");
    run("dateLocale { ok = 'Так' }");
    EXPECT_EQ(calendar::appLocale().ok, "Так");
    EXPECT_EQ(calendar::appLocale().cancel, "Скасувати");
}

// "May" is a month's full name and its short one, with one text in a translation: with the short names translated too,
// May's short name is made from the full one, not the full one itself. Found by the audit of December 2026.
TEST_F(LanguageTest, TheShortNameOfMayIsNotItsFullName) {
    std::string file = "return {\n";
    constexpr std::array months{"Січень", "Лютий",   "Березень", "Квітень", "Травень",  "Червень",
                                "Липень", "Серпень", "Вересень", "Жовтень", "Листопад", "Грудень"};
    constexpr std::array shorts{"січ.", "лют.", "бер.", "кві.", "",     "чер.",
                                "лип.", "сер.", "вер.", "жов.", "лис.", "гру."};
    for (std::size_t i = 0; i < months.size(); ++i) {
        file += std::format("['{}'] = '{}',\n", language::monthNames.at(i), months.at(i));
        if (i != 4) file += std::format("['{}'] = '{}',\n", language::shortMonthNames.at(i), shorts.at(i));
    }
    mount({{"translations/uk.lua", file + "}"}});
    run("native.setLanguageChoice('uk')");
    load();
    const calendar::Locale& l = calendar::appLocale();
    EXPECT_EQ(l.months[4], "Травень");
    EXPECT_EQ(l.monthsShort[3], "кві.");
    EXPECT_EQ(l.monthsShort[4], "Тра");
}

// The list an app translates from holds every word of the English locale.
TEST(LanguageOwnTextsTest, HoldThePickersWords) {
    const std::vector<std::string_view> own = language::ownTexts();
    const calendar::Locale l;
    const auto has = [&](const std::string& s) { EXPECT_TRUE(std::ranges::contains(own, s)) << s; };
    for (const auto& names : {l.months, l.monthsShort})
        std::ranges::for_each(names, has);
    for (const auto& names : {l.weekdays, l.weekdaysShort})
        std::ranges::for_each(names, has);
    for (const std::string& s : {l.am, l.pm, l.ok, l.cancel, l.clear, l.goToToday, l.enterTime, l.hour, l.minute, l.second})
        has(s);
}
