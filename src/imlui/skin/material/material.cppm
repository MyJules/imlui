// Umbrella module of the Material skin (the CMake target imlui_skin_material, a program links it when it chooses
// `material`): its controls (namespace md, imlui.skin.material.*), its skin class (MaterialSkin) and its design's data
// (material::design()). A skin that builds on Material's controls derives from MaterialSkin.
export module imlui.skin.material;

export import imlui.skin.material.common;
export import imlui.skin.material.design;
export import imlui.skin.material.material_skin;
export import imlui.skin.material.button;
export import imlui.skin.material.selection;
export import imlui.skin.material.slider;
export import imlui.skin.material.progress;
export import imlui.skin.material.field;
export import imlui.skin.material.text_field;
export import imlui.skin.material.menu;
export import imlui.skin.material.dropdown;
export import imlui.skin.material.spin_box;
export import imlui.skin.material.color_field;
export import imlui.skin.material.calendar;
export import imlui.skin.material.time_popup;
export import imlui.skin.material.tabs;
export import imlui.skin.material.navigation;
export import imlui.skin.material.navigation_drawer;
export import imlui.skin.material.bottom_sheet;
export import imlui.skin.material.list;
export import imlui.skin.material.card;
export import imlui.skin.material.dialog;
export import imlui.skin.material.snackbar;
export import imlui.skin.material.chart;
export import imlui.skin.material.table;
export import imlui.skin.material.divider;
export import imlui.skin.material.nested_controls;
