// Umbrella module of the UI test support (imlui_testing, imlui::testing): `import imlui.testing;` gives a UI test
// executable the runner and the headless frame harness. Only test executables link it, never a shipping app.
export module imlui.testing;

export import imlui.testing.headless_frame;
export import imlui.testing.ui_tests;
