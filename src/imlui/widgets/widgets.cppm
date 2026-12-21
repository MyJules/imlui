// Umbrella module: the skin-neutral toolkit the skins build their controls on (namespace imlui::widgets), with the
// drawing (imlui.draw.*) and text (imlui.text.*) modules: the behaviour every skin shares (a text field's input, a
// slider's value handling, a calendar's days, the modal, sheet and drawer machinery, a card's window, a menu's box)
// and no look. A skin draws its controls around it: Material's are the add-on imlui_skin_material
// (imlui.skin.material, namespace md), Fluent's imlui_skin_fluent.
export module imlui.widgets;

export import imlui.widgets.common;
export import imlui.widgets.surface;
export import imlui.text.text;
export import imlui.text.text_span;
export import imlui.text.markdown_format;
export import imlui.text.rich_text;
export import imlui.widgets.slider;
export import imlui.widgets.field;
export import imlui.widgets.text_field;
export import imlui.widgets.text_editor;
export import imlui.widgets.anchored_popup;
export import imlui.widgets.menu;
export import imlui.widgets.spin_box;
export import imlui.widgets.color_field;
export import imlui.widgets.calendar_view;
export import imlui.widgets.navigation_drawer;
export import imlui.widgets.bottom_sheet;
export import imlui.widgets.card;
export import imlui.widgets.window_padding;
export import imlui.widgets.dialog;
export import imlui.widgets.snackbar;
