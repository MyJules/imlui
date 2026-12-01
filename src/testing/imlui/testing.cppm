// Umbrella module of the UI test support (imlui_testing, imlui::testing): `import imlui.testing;` gives a UI test
// executable the runner and the headless frame harness, and C++ tests the CPU rasterizer of ImGui's draw data and its
// PNG files (the screenshots' parts). Only test executables link it, never a shipping app.
export module imlui.testing;

export import imlui.testing.headless_frame;
export import imlui.testing.png;
export import imlui.testing.rasterizer;
export import imlui.testing.ui_tests;
