// Umbrella module: the helpers every skin's controls share, whatever their look (Material's, Fluent's, an app's own).
// Each family is a module of its own; importing this one brings them all: the theme as the controls read it and the
// inert scopes (imlui.widgets.theme_access, namespace widgets), labels and window names, keyboard navigation, popups,
// the drawing primitives (imlui.draw.primitives, namespace draw), placement (imlui.runtime.placement, namespace
// layout), a row's text fit (imlui.text.row_text, namespace text) and the animation core (imlui.runtime.animation,
// namespace motion).
export module imlui.widgets.common;

export import imlui.widgets.theme_access;
export import imlui.widgets.labels;
export import imlui.widgets.focus;
export import imlui.widgets.keys;
export import imlui.widgets.popup_over;
export import imlui.runtime.animation;
export import imlui.runtime.placement;
export import imlui.draw.primitives;
export import imlui.text.row_text;
