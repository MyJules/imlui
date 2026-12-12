-- The UI test runner's sample app at app:/ (imlui_add_resources in tests/ui_app/CMakeLists.txt, module
-- imlui.embedded.ui_app). Its test scripts have manifests of their own (tests/, failing/).
return {
    { prefix = "app", files = { "main.lua", "translations/uk.lua" } },
}
