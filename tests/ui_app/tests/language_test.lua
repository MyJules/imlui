-- The app's language: English for a test whatever the machine's is, unless the runner's --language says otherwise.
-- IMLUI_UI_APP_LANGUAGE: the one the CTest passed with --language (ui_tests.language, ui_tests.watch_language).
local asked = os.getenv("IMLUI_UI_APP_LANGUAGE") or "en"

test("the app is in the language asked for", function()
    expect(ui.language()):eq(asked)
    expect(saveLabel):eq(asked == "uk" and "Зберегти" or "Save")
    expect(tr("{n} files", { n = 22 })):eq(asked == "uk" and "22 файли" or "22 files")
end)
