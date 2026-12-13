# ui_tests_app_imported: the stand-ins as imported targets, seen only here and below, as an installed imlui's are when a
# find_package() in a subdirectory finds it; the skin beta's target links alpha's (a skin deriving from another). The
# UI tests (tests_dir/) and the app (app_dir/) below, the UI tests first.
add_library(imlui::imlui INTERFACE IMPORTED)
_imlui_set_core_target(imlui::imlui)
add_library(imlui::testing INTERFACE IMPORTED)
target_link_libraries(imlui::testing INTERFACE imlui::imlui)
foreach(pack alpha beta gamma)
    add_library(pack_${pack} INTERFACE IMPORTED)
    imlui_add_icon_pack(${pack} TARGET pack_${pack} MODULE ${pack}.icons ENTRY ::${pack}::linkedIconPack)
endforeach()
add_library(backend_window INTERFACE IMPORTED)
imlui_add_feature(window BACKEND TARGET backend_window MODULE window.linked ENTRY ::window::linkedBackend)
foreach(skin alpha beta)
    add_library(skin_${skin} INTERFACE IMPORTED)
    imlui_add_skin(${skin} TARGET skin_${skin} MODULE ${skin}.skin ENTRY ::${skin}::linkedSkin ICONS ${skin})
endforeach()
target_link_libraries(skin_beta INTERFACE skin_alpha)
_imlui_defer_skins_check() # as imluiConfig.cmake does in a subdirectory
add_subdirectory(../tests_dir tests_dir)
add_subdirectory(../app_dir app_dir)
