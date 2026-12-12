# imlui_bench (main.cpp): a headless benchmark of big UIs, the stress scenarios of stress.lua rendered through the
# headless frame harness (support/headless_frame.cppm, in imlui_test_support). Not a test: ctest doesn't run it.
# Numbers come from a Release build (docs/development.md, "Benchmark").
add_executable(imlui_bench main.cpp)
target_link_libraries(imlui_bench PRIVATE imlui_test_support imlui imlui_testing ext::lua ext::imgui)
imlui_set_skins(imlui_bench material fluent)
imlui_set_features(imlui_bench table) # stress.lua builds a Table
imlui_set_warnings(imlui_bench)
imlui_set_hardening(imlui_bench)
# The bench reads stress.lua from here.
target_compile_definitions(imlui_bench PRIVATE IMLUI_BENCH_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
imlui_tidy_depends(imlui_bench)
