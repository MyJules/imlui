cmake_minimum_required(VERSION 4.5)
project(imlui_unchosen_subdir LANGUAGES C CXX)

# An app whose installed imlui is found in a subdirectory (app/), not at the top: imlui's imported targets are visible
# only there, and app/'s program links imlui::imlui without choosing a skin. Only configured, by tests/package/run.cmake
# in the find_package mode: the configure must stop with the error that names the program (cmake/ImluiSkins.cmake's
# check, deferred to the end of app/ by imluiConfig.cmake).
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_subdirectory(app)
