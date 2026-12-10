# find_package() here, so imlui's imported targets exist in this directory and below only.
find_package(imlui 0.1 CONFIG REQUIRED)
add_executable(subdir_unchosen main.cpp)
target_link_libraries(subdir_unchosen PRIVATE imlui::imlui)
