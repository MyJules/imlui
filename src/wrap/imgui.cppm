// Module wrapper around Dear ImGui (imgui.h).
//
// Re-exports the subset of the ImGui API that imlui (and apps written against
// it) use: types, flag enumerators and the ImGui:: functions. Macros such as
// IM_COL32 are replaced with constexpr functions. If you need something that
// is not exported yet, add a `using` line below.
module;

#include "imgui.h"
#include "imgui_internal.h" // RegisterUserTexture / UnregisterUserTexture (images), ErrorRecovery* (Lua errors),
                            // ImGuiContext popup stacks (Dialog)

export module imgui;

import std;

// ------------------------------------------------------------------- types
export using ::ImVec2;
export using ::ImVec4;
export using ::ImU32;
export using ::ImS64;
export using ::ImGuiID;
export using ::ImWchar;
export using ::ImTextureID;
export using ::ImFont;
export using ::ImFontBaked;
export using ::ImFontGlyph;
export using ::ImTextureRef;
export using ::ImTextureData;
export using ::ImTextureStatus;
export using ::ImTextureFormat;
export using ::ImTextureRect;
/// Queues an upload of a rect of a texture's pixels (the image cache's atlas pages); imgui_internal.h.
export using ::ImTextureDataQueueUpload;
export using ::ImGuiPlatformIO;
export using ::ImGuiPlatformMonitor;
export using ::ImDrawCallback;
export using ::ImFontAtlas;
export using ::ImFontConfig;
// internals: a font loader of imlui's own, the one that draws color glyphs (imlui.theme.color_font): its callbacks,
// ImGui's stb_truetype loader it hands ordinary glyphs to, and the atlas calls a loader makes to place a glyph's bitmap
export using ::ImFontLoader;
export using ::ImFontAtlasRectId;
export using ::ImFontAtlasPackAddRect;
export using ::ImFontAtlasPackGetRect;
export using ::ImFontAtlasBakedSetFontGlyphBitmap;
export using ::ImFontAtlasGetFontLoaderForStbTruetype;
export using ::ImDrawList;
export using ::ImDrawData;
export using ::ImGuiIO;
export using ::ImGuiStyle;
export using ::ImGuiStorage;
export using ::ImGuiViewport;
// internals: the safe area insets the main viewport's work rect (imlui.runtime.safe_area)
export using ::ImGuiViewportP;
export using ::ImGuiContext;
export using ::ImGuiErrorRecoveryState;
export using ::ImGuiListClipper;
// internals: a Dialog reads the popup stacks (another modal open at its level)
export using ::ImGuiWindow;
export using ::ImGuiInputEvent;
export using ::ImGuiInputEventType;
export using ::ImGuiInputEventType_MouseWheel;
export using ::ImGuiPopupData;
export using ::ImGuiTable; // culling: a Grid row's top and height (imlui.ui.culling)
export using ::ImGuiDockNode; // DockSpace: its layout, built with the DockBuilder functions (the docking feature)
// a dock node's tabs: a DockSpace saves and restores their order and the selected one (imlui.ui.elements.dock_space)
export using ::ImGuiTabBar;
export using ::ImGuiTabItem;
// draw lists' vertices and commands, and a window's child windows: the common visual props (imlui.runtime.draw_transform)
export using ::ImDrawVert;
export using ::ImDrawCmd;
export using ::ImGuiWindowFlags_ChildWindow;
export using ::ImGuiWindowFlags_Popup;
export using ::ImGuiWindowFlags_Tooltip;
export using ::ImGuiWindowFlags_Modal;
// ImGui's string and data hashes: the id of an element's animated prop, its name hashed with the element's id as the
// seed (imlui.types.transition), and of a color's channel (imlui.runtime.animation)
export using ::ImHashStr;
export using ::ImHashData;
// internal: a card's first-frame content height (SetNextWindowContentSize) grows by the padding inside its window
// (imlui.widgets.card)
export using ::ImGuiNextWindowDataFlags_HasContentSize;

// flag typedefs
export using ::ImGuiCol;
export using ::ImGuiCond;
export using ::ImGuiStyleVar;
export using ::ImGuiWindowFlags;
export using ::ImGuiChildFlags;
export using ::ImGuiTreeNodeFlags;
export using ::ImGuiSelectableFlags;
export using ::ImGuiTableFlags;
export using ::ImGuiTableColumnFlags;
export using ::ImGuiTableColumnFlags_WidthFixed;
export using ::ImGuiTableColumnFlags_WidthStretch;
export using ::ImGuiTabBarFlags;
export using ::ImGuiTabItemFlags;
export using ::ImGuiComboFlags;
export using ::ImGuiHoveredFlags;
export using ::ImGuiPopupFlags;
export using ::ImGuiConfigFlags;
export using ::ImGuiMouseButton;
export using ::ImDrawFlags;
export using ::ImGuiDataType;
export using ::ImGuiKey;
export using ::ImGuiTableBgTarget;
export using ::ImGuiItemFlags;
export using ::ImGuiButtonFlags;
export using ::ImGuiMouseSource;

// ------------------------------------------------------------------- enums
export using ::ImGuiCol_;
export using ::ImGuiCol_Text;
export using ::ImGuiCol_TextDisabled;
export using ::ImGuiCol_WindowBg;
export using ::ImGuiCol_ChildBg;
export using ::ImGuiCol_PopupBg;
export using ::ImGuiCol_Border;
export using ::ImGuiCol_BorderShadow;
export using ::ImGuiCol_FrameBg;
export using ::ImGuiCol_FrameBgHovered;
export using ::ImGuiCol_FrameBgActive;
export using ::ImGuiCol_TitleBg;
export using ::ImGuiCol_TitleBgActive;
export using ::ImGuiCol_TitleBgCollapsed;
export using ::ImGuiCol_MenuBarBg;
export using ::ImGuiCol_ScrollbarBg;
export using ::ImGuiCol_ScrollbarGrab;
export using ::ImGuiCol_ScrollbarGrabHovered;
export using ::ImGuiCol_ScrollbarGrabActive;
export using ::ImGuiCol_CheckMark;
export using ::ImGuiCol_CheckboxSelectedBg;
export using ::ImGuiCol_SliderGrab;
export using ::ImGuiCol_SliderGrabActive;
export using ::ImGuiCol_Button;
export using ::ImGuiCol_ButtonHovered;
export using ::ImGuiCol_ButtonActive;
export using ::ImGuiCol_Header;
export using ::ImGuiCol_HeaderHovered;
export using ::ImGuiCol_HeaderActive;
export using ::ImGuiCol_Separator;
export using ::ImGuiCol_SeparatorHovered;
export using ::ImGuiCol_SeparatorActive;
export using ::ImGuiCol_ResizeGrip;
export using ::ImGuiCol_ResizeGripHovered;
export using ::ImGuiCol_ResizeGripActive;
export using ::ImGuiCol_InputTextCursor;
export using ::ImGuiCol_TabHovered;
export using ::ImGuiCol_Tab;
export using ::ImGuiCol_TabSelected;
export using ::ImGuiCol_TabSelectedOverline;
export using ::ImGuiCol_TabDimmed;
export using ::ImGuiCol_TabDimmedSelected;
export using ::ImGuiCol_TabDimmedSelectedOverline;
export using ::ImGuiCol_PlotLines;
export using ::ImGuiCol_PlotLinesHovered;
export using ::ImGuiCol_PlotHistogram;
export using ::ImGuiCol_PlotHistogramHovered;
export using ::ImGuiCol_TableHeaderBg;
export using ::ImGuiCol_TableBorderStrong;
export using ::ImGuiCol_TableBorderLight;
export using ::ImGuiCol_TableRowBg;
export using ::ImGuiCol_TableRowBgAlt;
export using ::ImGuiCol_TextLink;
export using ::ImGuiCol_TextSelectedBg;
export using ::ImGuiCol_TreeLines;
export using ::ImGuiCol_DragDropTarget;
export using ::ImGuiCol_DragDropTargetBg;
export using ::ImGuiCol_UnsavedMarker;
export using ::ImGuiCol_NavCursor;
export using ::ImGuiCol_NavWindowingHighlight;
export using ::ImGuiCol_NavWindowingDimBg;
export using ::ImGuiCol_ModalWindowDimBg;
export using ::ImGuiCol_DockingPreview;
export using ::ImGuiCol_DockingEmptyBg;
export using ::ImGuiCol_COUNT;

export using ::ImGuiCond_;
export using ::ImGuiCond_None;
export using ::ImGuiCond_Always;
export using ::ImGuiCond_Once;
export using ::ImGuiCond_FirstUseEver;
export using ::ImGuiCond_Appearing;

export using ::ImGuiStyleVar_;
export using ::ImGuiStyleVar_Alpha;
export using ::ImGuiStyleVar_WindowPadding;
export using ::ImGuiStyleVar_WindowRounding;
export using ::ImGuiStyleVar_WindowBorderSize;
export using ::ImGuiStyleVar_WindowMinSize;
export using ::ImGuiStyleVar_ChildRounding;
export using ::ImGuiStyleVar_ChildBorderSize;
export using ::ImGuiStyleVar_PopupRounding;
export using ::ImGuiStyleVar_FramePadding;
export using ::ImGuiStyleVar_FrameRounding;
export using ::ImGuiStyleVar_FrameBorderSize;
export using ::ImGuiStyleVar_ItemSpacing;
export using ::ImGuiStyleVar_ItemInnerSpacing;
export using ::ImGuiStyleVar_IndentSpacing;
export using ::ImGuiStyleVar_CellPadding;
export using ::ImGuiStyleVar_GrabRounding;
export using ::ImGuiStyleVar_TabRounding;
export using ::ImGuiStyleVar_ButtonTextAlign;
export using ::ImGuiStyleVar_SelectableTextAlign;
export using ::ImGuiStyleVar_ScrollbarSize;
export using ::ImGuiStyleVar_ScrollbarRounding;
export using ::ImGuiStyleVar_PopupBorderSize;
export using ::ImGuiStyleVar_TabBarBorderSize;
export using ::ImGuiStyleVar_DockingSeparatorSize;

export using ::ImGuiWindowFlags_;
export using ::ImGuiWindowFlags_None;
export using ::ImGuiWindowFlags_NoTitleBar;
export using ::ImGuiWindowFlags_NoResize;
export using ::ImGuiWindowFlags_NoMove;
export using ::ImGuiWindowFlags_NoScrollbar;
export using ::ImGuiWindowFlags_NoCollapse;
export using ::ImGuiWindowFlags_AlwaysAutoResize;
export using ::ImGuiWindowFlags_NoBackground;
export using ::ImGuiWindowFlags_NoScrollWithMouse;
export using ::ImGuiWindowFlags_NoSavedSettings;
export using ::ImGuiWindowFlags_MenuBar;
export using ::ImGuiWindowFlags_HorizontalScrollbar;
export using ::ImGuiWindowFlags_NoBringToFrontOnFocus;
export using ::ImGuiWindowFlags_NoDecoration;
export using ::ImGuiWindowFlags_NoNav;
export using ::ImGuiWindowFlags_NoFocusOnAppearing;
export using ::ImGuiWindowFlags_NoMouseInputs;
export using ::ImGuiWindowFlags_NoInputs;
export using ::ImGuiWindowFlags_NoDocking;

// docking (DockSpace, Window { dock }): the dock node flags and the split directions
export using ::ImGuiDockNodeFlags;
export using ::ImGuiDockNodeFlags_;
export using ::ImGuiDockNodeFlags_None;
export using ::ImGuiDockNodeFlags_NoDockingOverCentralNode;
export using ::ImGuiDockNodeFlags_PassthruCentralNode;
export using ::ImGuiDockNodeFlags_NoDockingSplit;
export using ::ImGuiDockNodeFlags_NoResize;
export using ::ImGuiDockNodeFlags_AutoHideTabBar;
export using ::ImGuiDockNodeFlags_NoUndocking;
export using ::ImGuiDockNodeFlags_DockSpace;
export using ::ImGuiDockNodeFlags_NoResizeX; // a splitter that doesn't move shows no handle (the dock look's pass)
export using ::ImGuiDockNodeFlags_NoResizeY;
export using ::ImGuiDir;
export using ::ImGuiDir_None;
export using ::ImGuiScrollFlags;
export using ::ImGuiDir_Left;
export using ::ImGuiDir_Right;
export using ::ImGuiDir_Up;
export using ::ImGuiDir_Down;

export using ::ImGuiChildFlags_;
export using ::ImGuiChildFlags_None;
export using ::ImGuiChildFlags_Borders;
export using ::ImGuiChildFlags_AlwaysUseWindowPadding;
export using ::ImGuiChildFlags_AutoResizeX;
export using ::ImGuiChildFlags_AutoResizeY;
export using ::ImGuiChildFlags_NavFlattened;

export using ::ImGuiTreeNodeFlags_;
export using ::ImGuiTreeNodeFlags_None;
export using ::ImGuiTreeNodeFlags_DefaultOpen;
export using ::ImGuiTreeNodeFlags_SpanAvailWidth;
export using ::ImGuiTreeNodeFlags_Framed;

export using ::ImGuiSelectableFlags_;
export using ::ImGuiSelectableFlags_None;
export using ::ImGuiSelectableFlags_AllowOverlap;
export using ::ImGuiSelectableFlags_NoAutoClosePopups;
export using ::ImGuiSelectableFlags_SpanAllColumns;

export using ::ImGuiTableFlags_;
export using ::ImGuiTableFlags_None;
export using ::ImGuiTableFlags_SizingStretchSame;
export using ::ImGuiTableFlags_Borders;
export using ::ImGuiTableFlags_RowBg;
export using ::ImGuiTableFlags_SizingFixedFit;
export using ::ImGuiTableFlags_PadOuterX;
export using ::ImGuiTableFlags_BordersInnerH;
export using ::ImGuiTableFlags_BordersOuterH;
export using ::ImGuiTableFlags_BordersH;
export using ::ImGuiTableFlags_NoPadOuterX;
export using ::ImGuiTableFlags_ScrollY;
export using ::ImGuiTableFlags_Resizable;
export using ::ImGuiTableFlags_NoSavedSettings;
export using ::ImGuiTableFlags_NoBordersInBodyUntilResize;
export using ::ImGuiTableRowFlags_;
export using ::ImGuiTableRowFlags_Headers;

export using ::ImGuiTableBgTarget_;
export using ::ImGuiTableBgTarget_RowBg0;
export using ::ImGuiTableBgTarget_RowBg1;
export using ::ImGuiTableBgTarget_CellBg;

export using ::ImGuiDataType_;
export using ::ImGuiDataType_S32;
export using ::ImGuiDataType_Double;

export using ::ImGuiPopupFlags_;
export using ::ImGuiPopupFlags_None;
export using ::ImGuiPopupFlags_AnyPopupId;
export using ::ImGuiPopupFlags_AnyPopupLevel;
export using ::ImGuiPopupFlags_AnyPopup;

export using ::ImGuiFocusedFlags;
export using ::ImGuiFocusedFlags_;
export using ::ImGuiFocusedFlags_RootAndChildWindows;

export using ::ImGuiItemFlags_;
export using ::ImGuiItemFlags_Disabled;
export using ::ImGuiItemFlags_NoTabStop;
export using ::ImGuiItemFlags_NoNav;
// internals: imlui's text editor is an item as ImGui's InputText is (imlui.widgets.text_editor)
export using ::ImGuiItemFlags_Inputable;
export using ::ImGuiItemFlags_ReadOnly;
export using ::ImGuiItemFlags_NoNavDisableMouseHover;
export using ::ImGuiItemStatusFlags_HoveredWindow; // a multi-line editor's item, hovered through its child window
export using ::ImGuiActivateFlags_TryToPreserveState;
export using ::ImGuiPlatformImeData;
// internals: the press item of an element that asks for `pressed` or a common `onClicked` (imlui.ui.renderer)
export using ::ImRect;
export using ::ImTextCharToUtf8;   // internal: a typed character (imlui.ui.key_pane)
export using ::ImTextCharFromUtf8; // internal: the characters as ImGui reads them (rich text)
export using ::ImGuiInputSource;
export using ::ImGuiInputSource_Mouse;

export using ::ImGuiFocusRequestFlags_RestoreFocusedChild;
export using ::ImGuiButtonFlags_;
export using ::ImGuiButtonFlags_EnableNav; // keyboard navigation for an InvisibleButton (Fluent controls)
export using ::ImGuiButtonFlags_NoNavFocus; // a press that doesn't move the keyboard focus (the renderer's press item)

export using ::ImGuiKey_Escape;
export using ::ImGuiKey_Enter;
export using ::ImGuiKey_UpArrow;
export using ::ImGuiKey_DownArrow;
export using ::ImGuiKey_0;
export using ::ImGuiKey_Minus;
export using ::ImGuiKey_Equal;
export using ::ImGuiKey_Keypad0;
export using ::ImGuiKey_KeypadSubtract;
export using ::ImGuiKey_KeypadAdd;
export using ::ImGuiKey_None;
export using ::ImGuiKey_A;
export using ::ImGuiKey_C;
export using ::ImGuiKey_V; // a text editor's clipboard and undo keys
export using ::ImGuiKey_X;
export using ::ImGuiKey_Y;
export using ::ImGuiKey_Z;
export using ::ImGuiKey_Tab;
export using ::ImGuiKey_LeftArrow;
export using ::ImGuiKey_RightArrow;
export using ::ImGuiKey_Space;
export using ::ImGuiKey_Home;
export using ::ImGuiKey_End;
export using ::ImGuiKey_PageUp;
export using ::ImGuiKey_PageDown;
export using ::ImGuiKey_KeypadEnter;
export using ::ImGuiKey_Backspace;
export using ::ImGuiKey_Delete;
export using ::ImGuiKey_Insert;
export using ::ImGuiKey_F1;
export using ::ImGuiKey_F24;
export using ::ImGuiKey_AppBack; // Android's Back, a keyboard's Browser Back key (imlui.runtime.back_press)
export using ::ImGuiInputFlags;
export using ::ImGuiInputFlags_;
export using ::ImGuiMouseCursor_None;      // hidden, over a video in full screen
export using ::ImGuiMouseCursor_TextInput; // selectable text
export using ::ImGuiMouseCursor_Hand;      // a link in rich text
export using ::ImGuiInputFlags_RouteFocused; // Shortcut(): of the focused window (selectable text's Ctrl+C)
export using ::ImGuiInputFlags_None;
export using ::ImGuiInputFlags_LockUntilRelease; // internal: only the owner reads the key (Escape during a drag)
export using ::ImGuiInputFlags_Repeat; // a held key repeats (IsKeyPressed with an owner: a focused slider's steps)
export using ::ImGuiInputFlags_RepeatUntilKeyModsChange; // internal: what Shortcut() repeats with
export using ::ImGuiInputFlags_RouteGlobal; // Shortcut(): unless a focused window or active item claims it
export using ::ImGuiInputFlags_RouteOverFocused; // before a focused window's (a focused table's Ctrl+A)
export using ::ImGuiKey_NamedKey_BEGIN;
export using ::ImGuiKey_NamedKey_END;
export using ::ImGuiKey_MouseLeft;
export using ::ImGuiMod_Ctrl;
export using ::ImGuiMod_Shift;
export using ::ImGuiMod_Alt;
export using ::ImGuiMod_Super;
export using ::ImGuiMod_Mask_; // a chord's modifier bits (imlui.input.key_chord)
export using ::ImGuiKeyChord; // the memory overlay's hotkey (imlui.diag.memory_overlay)
export using ::ImGuiKey_M;
export using ::ImGuiKey_F9;
export using ::ImGuiKey_F10;
export using ::ImGuiKey_F12;

export using ::ImGuiTabBarFlags_;
export using ::ImGuiTabBarFlags_None;
export using ::ImGuiTabBarFlags_FittingPolicyScroll;
// a dock tab bar's tabs, which imlui draws itself (imlui.features.docking.dock_chrome): its buttons are skipped, and
// the colors each docked window keeps for its tab (DockStyle) are made transparent
export using ::ImGuiTabItemFlags_Button;
export using ::ImGuiWindowDockStyleCol_UnsavedMarker;
// the dock look's per-frame pass and the colors it swaps in while ImGui updates floating dock nodes (NewFrame)
export using ::ImGuiNavMoveFlags;
export using ::ImGuiNavMoveFlags_IsTabbing;
export using ::ImGuiNavMoveFlags_FocusApi;
export using ::ImGuiNavMoveFlags_NoSetNavCursorVisible;
// the arrow keys in a menu's split row (imlui.widgets.menu)
export using ::ImGuiNavMoveFlags_AllowCurrentNavId;
export using ::ImGuiNavMoveFlags_Forwarded;
export using ::ImGuiContextHook;
export using ::ImGuiContextHookType;
export using ::ImGuiContextHookCallback;
export using ::ImGuiStoragePair; // the dock context's nodes, walked by the pass
export using ::ImGuiContextHookType_NewFramePre;
export using ::ImGuiContextHookType_NewFramePost;
export using ::ImGuiContextHookType_EndFramePre;
export using ::ImGuiContextHookType_Shutdown;

export using ::ImGuiMouseSource_Mouse;
export using ::ImGuiMouseSource_TouchScreen;
export using ::ImGuiMouseSource_Pen;
// internal: touch scrolling asks whether a press is on a window's scrollbar (imlui.runtime.touch_scroll)
export using ::ImGuiAxis;
export using ::ImGuiAxis_X;
export using ::ImGuiAxis_Y;
export using ::ImGuiHoveredFlags_;
export using ::ImGuiHoveredFlags_None;
export using ::ImGuiHoveredFlags_AllowWhenDisabled;
export using ::ImGuiHoveredFlags_ForTooltip;
export using ::ImGuiHoveredFlags_ChildWindows;
export using ::ImGuiHoveredFlags_AllowWhenBlockedByActiveItem;
export using ::ImGuiHoveredFlags_NoPopupHierarchy;

export using ::ImGuiConfigFlags_;
export using ::ImGuiConfigFlags_NavEnableKeyboard;
export using ::ImGuiConfigFlags_DockingEnable;

export using ::ImGuiBackendFlags_;
export using ::ImGuiBackendFlags_RendererHasTextures; // headless frames in tests: no prebuilt font atlas needed

export using ::ImTextureStatus_OK;
export using ::ImTextureStatus_Destroyed;
export using ::ImTextureStatus_WantCreate;
export using ::ImTextureStatus_WantUpdates;
export using ::ImTextureStatus_WantDestroy;
export using ::ImTextureFormat_RGBA32;
export using ::ImTextureFormat_Alpha8;

export using ::ImGuiMouseButton_;
export using ::ImGuiMouseCursor_NotAllowed;
export using ::ImGuiMouseButton_Left;

export using ::ImDrawFlags_;
export using ::ImDrawFlags_None;
export using ::ImDrawFlags_RoundAll;
export using ::ImDrawFlags_RoundLeft;
export using ::ImDrawFlags_RoundRight;
export using ::ImDrawFlags_RoundTop;
export using ::ImDrawFlags_RoundBottom;
export using ::ImDrawFlags_RoundTopLeft;
export using ::ImDrawFlags_RoundTopRight;
export using ::ImDrawFlags_RoundBottomLeft;
export using ::ImDrawFlags_RoundBottomRight;
export using ::ImDrawFlags_RoundNone;
export using ::ImDrawFlags_RoundMask_;
export using ::ImDrawFlags_Closed;
export using ::ImDrawFlags_AALineEnds;
export using ::ImDrawFlags_TextNoPixelSnap; // a part of a line starts at a fraction of a pixel (rich text)
export using ::ImDrawFlags_StrokeInside;    // a text editor's caret, as InputText draws it

// --------------------------------------------------------------- functions
export namespace ImGui {
// context / frame
using ImGui::CreateContext;
using ImGui::DestroyContext;
using ImGui::GetCurrentContext;
using ImGui::SetCurrentContext; // tests: another context drawing with the same fonts
using ImGui::GetIO;
using ImGui::GetPlatformIO;
// user textures (images): ImGui's texture list, uploaded and destroyed by the renderer backend
using ImGui::RegisterUserTexture;
using ImGui::UnregisterUserTexture;

// recovery after a Lua error escaped mid-frame (imlui.lua.protected_render): unwinds Begin/Push left open
using ImGui::ErrorRecoveryStoreState;
using ImGui::ErrorRecoveryTryToRecoverState;
using ImGui::GetStyle;
using ImGui::NewFrame;
using ImGui::Render;
using ImGui::GetDrawData;
using ImGui::GetTime;
using ImGui::GetFrameCount;
using ImGui::ShowDemoWindow;
using ImGui::ShowMetricsWindow;
using ImGui::GetVersion;
// styles
using ImGui::StyleColorsDark;
using ImGui::StyleColorsLight;
using ImGui::StyleColorsClassic;
using ImGui::GetStyleColorName;
using ImGui::GetStyleColorVec4;
using ImGui::GetColorU32;
using ImGui::PushStyleColor;
using ImGui::PopStyleColor;
using ImGui::PushStyleVar;
using ImGui::PopStyleVar;
using ImGui::PushFont;
using ImGui::PopFont;
using ImGui::GetFont;
using ImGui::GetFontSize;
using ImGui::GetFontBaked;
using ImGui::GetFontTexUvWhitePixel;
using ImGui::ColorConvertFloat4ToU32;
using ImGui::ColorConvertHSVtoRGB;
using ImGui::ColorConvertRGBtoHSV;
using ImGui::ColorConvertU32ToFloat4;
// windows
using ImGui::Begin;
using ImGui::End;
using ImGui::BeginChild;
using ImGui::EndChild;
using ImGui::SetNextWindowPos;
using ImGui::SetNextWindowSize;
using ImGui::SetNextWindowSizeConstraints;
using ImGui::SetNextWindowBgAlpha;
using ImGui::GetMainViewport;
using ImGui::GetWindowViewport;
using ImGui::GetWindowDrawList;
using ImGui::GetForegroundDrawList;
using ImGui::GetBackgroundDrawList;
using ImGui::GetWindowPos;
using ImGui::GetWindowSize;
using ImGui::GetWindowWidth;
using ImGui::IsWindowAppearing;
using ImGui::GetScrollY;
using ImGui::GetScrollMaxY;
using ImGui::SetScrollHereY;
using ImGui::GetScrollX;
using ImGui::SetScrollY;
using ImGui::SetScrollX;
using ImGui::GetScrollMaxX;
using ImGui::SetNextWindowScroll;
using ImGui::SetNextWindowContentSize;
using ImGui::IsWindowHovered;
using ImGui::PushClipRect;
using ImGui::PopClipRect;
using ImGui::SetNextWindowFocus;
using ImGui::IsWindowFocused;
// docking
using ImGui::DockSpace;
using ImGui::SetNextWindowDockID;
using ImGui::IsWindowDocked;
using ImGui::GetWindowDockID;
using ImGui::DockBuilderGetNode;
using ImGui::DockBuilderGetCentralNode;
using ImGui::DockBuilderAddNode;
using ImGui::DockBuilderRemoveNode;
using ImGui::DockBuilderSetNodeSize;
using ImGui::DockBuilderSplitNode;
using ImGui::DockBuilderFinish;
using ImGui::DockContextQueueDock; // internal: a window moved to another area by the keyboard
using ImGui::DockBuilderDockWindow; // tests: moves a window as the user dragging it would
using ImGui::FindWindowByID; // a saved dock layout: where each Window is docked
using ImGui::FindWindowByName; // tests: a window by its name (owned_windows_test)
using ImGui::TableFindByID;    // a dead element's table (imlui.runtime.owned_windows)
using ImGui::TableRemove;
using ImGui::FocusWindow;    // a restored dock layout: the selected tab of the focused node
using ImGui::NavInitWindow;  // a modal sheet's focus (imlui.widgets.sheet_focus), with the next two
using ImGui::FocusTopMostWindowUnderOne;
using ImGui::BringWindowToDisplayBehind;
// layout
using ImGui::GetContentRegionAvail;
using ImGui::GetCursorScreenPos;
using ImGui::SetCursorScreenPos;
using ImGui::GetCursorPos;
using ImGui::SetCursorPos;
using ImGui::GetCursorPosX;
using ImGui::SetCursorPosX;
using ImGui::GetCursorPosY;
using ImGui::SetCursorPosY;
using ImGui::PushItemWidth;
using ImGui::PopItemWidth;
using ImGui::SetNextItemWidth;
using ImGui::CalcItemWidth;
using ImGui::PushTextWrapPos;
using ImGui::PopTextWrapPos;
using ImGui::Separator;
using ImGui::SeparatorText;
using ImGui::SameLine;
using ImGui::NewLine;
using ImGui::Spacing;
using ImGui::Dummy;
using ImGui::Indent;
using ImGui::Unindent;
using ImGui::BeginGroup;
using ImGui::EndGroup;
using ImGui::AlignTextToFramePadding;
using ImGui::GetTextLineHeight;
using ImGui::GetTextLineHeightWithSpacing;
using ImGui::GetFrameHeight;
using ImGui::GetFrameHeightWithSpacing;
using ImGui::CalcTextSize;
// ids
using ImGui::PushID;
using ImGui::PopID;
using ImGui::GetID;
using ImGui::PushOverrideID; // internal: an ID scope from an ID computed already (the Renderer's per-element scope)
using ImGui::GetStateStorage;
// widgets
using ImGui::TextUnformatted;
using ImGui::Text;
using ImGui::TextColored;
using ImGui::TextWrapped;
using ImGui::TextDisabled;
using ImGui::TextLinkOpenURL;
using ImGui::BulletText;
using ImGui::Button;
using ImGui::SmallButton;
using ImGui::InvisibleButton;
using ImGui::Checkbox;
using ImGui::RadioButton;
using ImGui::ProgressBar;
using ImGui::BeginCombo;
using ImGui::EndCombo;
using ImGui::Combo;
using ImGui::TreeNode;
using ImGui::TreeNodeEx;
using ImGui::TreePop;
using ImGui::CollapsingHeader;
using ImGui::SetNextItemOpen;
using ImGui::Selectable;
using ImGui::PlotLines;
using ImGui::PlotHistogram;
// menus / popups / tooltips
using ImGui::BeginMenuBar;
using ImGui::EndMenuBar;
using ImGui::BeginMainMenuBar;
using ImGui::EndMainMenuBar;
using ImGui::BeginMenu;
using ImGui::EndMenu;
using ImGui::MenuItem;
using ImGui::BeginTooltip;
using ImGui::EndTooltip;
using ImGui::SetTooltip;
using ImGui::SetItemTooltip;
using ImGui::BeginPopup;
using ImGui::BeginPopupModal;
using ImGui::EndPopup;
using ImGui::OpenPopup;
using ImGui::CloseCurrentPopup;
using ImGui::IsPopupOpen;
// tables / tabs
using ImGui::BeginTable;
using ImGui::EndTable;
using ImGui::TableNextColumn;
using ImGui::TableNextRow;
using ImGui::TableSetColumnIndex;
using ImGui::TableSetupColumn;
using ImGui::TableSetupScrollFreeze;
using ImGui::TableGetCellBgRect;
using ImGui::TableHeadersRow;
using ImGui::TableHeader;
using ImGui::TableSetBgColor;
using ImGui::TableGetRowIndex;
using ImGui::BeginTabBar;
using ImGui::EndTabBar;
using ImGui::BeginTabItem;
using ImGui::EndTabItem;
// state queries
using ImGui::BeginDisabled;
using ImGui::EndDisabled;
using ImGui::IsItemHovered;
using ImGui::IsItemActive;
using ImGui::IsItemClicked;
using ImGui::IsItemFocused;
using ImGui::IsItemEdited;
using ImGui::IsItemActivated;
using ImGui::IsItemDeactivated;
using ImGui::IsItemDeactivatedAfterEdit;
using ImGui::GetItemRectMin;
using ImGui::GetItemRectMax;
using ImGui::GetItemRectSize;
using ImGui::IsRectVisible;
using ImGui::IsMouseDown;
using ImGui::IsAnyMouseDown;
using ImGui::IsMouseClicked;
using ImGui::GetMousePos;
using ImGui::IsMousePosValid;
using ImGui::SetMouseCursor;
using ImGui::SetKeyboardFocusHere;
using ImGui::SetNavWindow;              // internal: a focus request no control took is dropped
using ImGui::GetTopMostPopupModal;      // internal
using ImGui::IsWindowWithinBeginStackOf; // internal
using ImGui::IsWindowChildOf;            // internal
using ImGui::FindWindowDisplayIndex;     // internal: the front-most modal surface (imlui.runtime.key_layers)
using ImGui::SetNextItemAllowOverlap;
using ImGui::IsMouseHoveringRect;
using ImGui::IsMouseReleased;
using ImGui::IsKeyPressed;
using ImGui::IsKeyChordPressed;
using ImGui::Shortcut;
using ImGui::SetShortcutRouting;
using ImGui::TestShortcutRouting; // internal: whether a route is held, without asking for it
using ImGui::IsKeyDown;
using ImGui::SetKeyOwner;
using ImGui::SetKeyOwnersForKeyChord; // internal: the modifiers of a chord that fired (imlui.ui.shortcuts)
using ImGui::GetKeyOwner; // internal: whether a Shortcut's route has a key (imlui.runtime.focus_keys)
using ImGui::GetKeyOwnerData;       // internal: who has a key on the next frame
using ImGui::GetShortcutRoutingData; // internal: and who a chord's route goes to
using ImGui::RenderTextClipped;
using ImGui::SetNavCursorVisible;
using ImGui::GetKeyName;
using ImGui::IsAnyItemActive;
using ImGui::SetItemDefaultFocus;
using ImGui::GetItemID;
using ImGui::GetItemFlags;
using ImGui::PushItemFlag;
using ImGui::PopItemFlag;
// internal: a touch drag that becomes a scroll takes the press from the item under the finger (imlui.runtime.touch_scroll)
using ImGui::GetActiveID;
using ImGui::SetActiveID;
using ImGui::ClearActiveID;
// internal: Back closes the top popup, as ImGui's Escape does (imlui.runtime.back_press)
using ImGui::ClosePopupToLevel;
using ImGui::KeepAliveID;
using ImGui::GetCurrentWindow;
using ImGui::GetWindowScrollbarID;
using ImGui::ScrollbarEx;
// internal: an element's press item, an item added over its rect without taking layout space (imlui.ui.renderer)
using ImGui::ItemAdd;
using ImGui::ButtonBehavior;
// internal: shaped text's item, as ImGui::TextUnformatted makes one (imlui.text.shaping)
using ImGui::CalcWrapWidthForPos;
using ImGui::ItemSize;
using ImGui::SetHoveredID;
// internal: selectable text and its links (imlui.text.rich_text)
using ImGui::ItemHoverable;
using ImGui::SetFocusID;
using ImGui::NavMoveRequestCancel;
using ImGui::NavMoveRequestResolveWithLastItem;
using ImGui::NavMoveRequestSubmit;
using ImGui::ScrollToRect;
using ImGui::SetMouseCursor;
using ImGui::SetClipboardText;
// internal: imlui's text editor, an item drawn as ImGui's InputText (imlui.widgets.text_editor)
using ImGui::BeginChildEx; // a multi-line editor's text scrolls in a child window of the item's ID, as InputText's
using ImGui::CalcItemSize;
using ImGui::GetClipboardText;
using ImGui::MarkItemEdited;
using ImGui::RenderFrame;
using ImGui::RenderNavCursor;
using ImGui::SetNavCursorVisibleAfterMove;
// internal: the dock look's per-frame pass (imlui.features.docking.dock_chrome)
using ImGui::AddContextHook;
} // namespace ImGui

// ------------------------------------------------------- macro replacements
export namespace imgui {

constexpr ImU32 col32(unsigned r, unsigned g, unsigned b, unsigned a = 255) {
    return IM_COL32(r, g, b, a);
}

/// IM_COL32_A_SHIFT: where a packed color (ImU32, a vertex's `col`) keeps its alpha byte.
inline constexpr unsigned colAlphaShift = IM_COL32_A_SHIFT;
/// IM_COL32_A_MASK: a packed color's alpha byte.
inline constexpr ImU32 colAlphaMask = IM_COL32_A_MASK;

/// ImGui's `-FLT_MIN` idiom: "fill the remaining width" for item widths.
inline constexpr float fillWidth = -1.175494351e-38f;

/// ImTextureID_Invalid: the TexID of a texture the backend hasn't created (or has destroyed).
inline constexpr ImTextureID invalidTextureId = ImTextureID_Invalid;
/// ImGuiKeyOwner_NoOwner: what GetKeyOwner() gives for a key nobody owns.
inline constexpr ImGuiID noKeyOwner = ImGuiKeyOwner_NoOwner;
/// ImFontAtlasRectId_Invalid: ImFontAtlasPackAddRect() found no room.
inline constexpr ImFontAtlasRectId invalidAtlasRect = ImFontAtlasRectId_Invalid;

/// The current ID scope's seed: what ImGui::GetID() hashes with. ImGui::PushOverrideID(seed) inside another window (a
/// child window a layout opens) makes IDs there the ones they would be outside it.
ImGuiID currentIdSeed();

/// Deletes the windows `ids[0..*count)` of the current context (child windows, popups, menus, top-level windows),
/// each with the child windows under it, and the tables and tab bars in them. ImGui itself never deletes a window: one
/// whose ID is never submitted again (an element that died, whose IDs no other element will make) keeps its
/// ImGuiWindow, draw list and state for good, and every NewFrame walks it. Call between frames only (does nothing
/// inside one). A window is left alone, its ID kept in `ids` (compacted to the front, *count updated) to try again
/// later, while it or a child window under it is in use: drawn in the current or the previous frame, focused, hovered,
/// moved, active, holding an open popup, docked or a dock node's host, or a viewport's window. IDs with no window are
/// dropped. Other windows' links to the deleted ones (a popup's or tooltip's parent, the last child window the
/// navigation came from) are cleared. Returns how many windows were deleted.
int discardWindows(ImGuiID* ids, int* count);
/// The current context's windows (ImGui's g.Windows): what discardWindows() shrinks.
int windowCount();
/// Drops the entries ImGui's table and tab bar pools keep for removed ones (ImPool::Remove leaves the ID in its map, at
/// -1, for good: 16 bytes for every table ID it ever held, so a Grid or Table in a delegate rebuilt with new keys grew
/// it without end; found by the randomized leak suite). Between frames; discardWindows() does it too.
void compactPoolMaps();
/// The baked fonts (a font at one size) the current context's atlas holds, discarded ones excluded: what the leak
/// suite watches through zoom and font scale changes.
int bakedFontCount();
/// Those baked fonts themselves (each its font, its size and its glyphs, with where they are in the atlas): how the skin
/// test kit tells a glyph drawn into a draw list from other textured shapes, and which font and size drew it.
ImVector<const ImFontBaked*> bakedFonts();
/// Discards the baked fonts the current context's atlas didn't use in the last frame and repacks the atlas into the
/// texture size what is left needs (ImFontAtlasTextureCompact). Between frames. The randomized leak suite does it
/// before each sample: the sizes baked by a zoom long gone stay until the atlas is full, a bounded cache whose fill
/// level depends on what ran before.
void compactFontAtlas();
/// Moves the left and top edges of every command's clip rect in `data` (what ImGui::Render() made of a viewport) to
/// whole framebuffer pixels, truncated: where every renderer backend starts its scissor anyway. The OpenGL, SDL GPU and
/// Vulkan backends size the scissor from the clip rect's size, truncated on its own (`(int)(max - min)`), so a clip
/// rect starting at a fraction of a pixel lost the column of pixels before its right edge, and a row (at its bottom;
/// OpenGL's scissor, which counts from the bottom, at its top), which the Direct3D backends (`(int)max`) keep: an
/// outlined field's right edge where the clip rect of its notch (starting after the label, at a fraction of a pixel)
/// met the edge of a Grid's last column. With whole left and top edges every backend's scissor covers the same pixels,
/// from the edges truncated. Called between ImGui::Render() and a backend's drawing (platform::SdlWindow, for every
/// viewport), and by the headless harness before its screenshots.
void alignClipRects(ImDrawData& data);
/// Repairs the dock trees for what docks into them later in the frame. Called before each Window and DockSpace renders,
/// and after each frame (windows::collect).
/// Every root points at live nodes again: ImGui (docking branch, 1.92.9b to 1.93.1) merges a dock area a window leaves
/// empty into its sibling and deletes it in the middle of a frame (DockNodeRemoveWindow, DockNodeTreeMerge: a window
/// docked elsewhere by SetNextWindowDockID, or made NoDocking), but the root keeps the deleted node as its central node
/// (and as its only node with windows) until the next NewFrame, and a window that docks later in the same frame reads
/// it (DockContextBindNodeToWindow, DockNodeUpdateHasCentralNodeChild, DockBuilderGetCentralNode): a use after free.
/// Every split is at least a pixel large: ImGui leaves a split no size in a dock space (or a share of one) smaller than
/// its separators, and asserts on that when a window shows in an area of it (DockContextBindNodeToWindow).
/// A splitter with areas squeezed to nothing beside it doesn't move: dragging it, ImGui keeps the sizes of the areas
/// behind the ones it touches, and asserts that they have one (DockNodeTreeUpdatePosSize).
void repairDockRoots();
/// Takes window `id` out of its dock node now (DockContextProcessUndockWindow), then repairDockRoots(): before a
/// docked window's Begin docks it elsewhere.
void undockWindow(ImGuiID id);

/// DOCKING_HOST_DRAW_CHANNEL_BG / _FG: a dock host window's draw list is split in two while the frame is built, the
/// areas' backgrounds in the first channel and their tab bars (and splitters) in the second.
inline constexpr int dockHostChannelBackground = DOCKING_HOST_DRAW_CHANNEL_BG;
inline constexpr int dockHostChannelForeground = DOCKING_HOST_DRAW_CHANNEL_FG;
/// IMGUI_PAYLOAD_TYPE_WINDOW: the drag and drop payload of a window being docked.
inline constexpr const char* windowPayloadType = IMGUI_PAYLOAD_TYPE_WINDOW;

/// IM_ARRAYSIZE replacement.
template <class T, unsigned N>
constexpr int arraySize(const T (&)[N]) { return static_cast<int>(N); }

} // namespace imgui

module :private;

namespace imgui {

ImGuiID currentIdSeed() { return ImGui::GetCurrentWindowRead()->IDStack.back(); }

namespace {

/// Whether `window` holds on to something that a deletion would leave dangling or cut short: it was drawn in the
/// current or the previous frame (draw data, items), or the context points at it (focus, hover, a move, an active
/// item, navigation, an open popup, a dock node, a viewport, a box selection).
bool windowInUse(const ImGuiContext& g, const ImGuiWindow* w) {
    if (w->Active || w->WasActive || w->LastFrameActive >= g.FrameCount - 1) return true;
    if (w->DockNode || w->DockNodeAsHost || w->DockIsActive) return true;
    if (w == g.CurrentWindow || w == g.HoveredWindow || w == g.HoveredWindowUnderMovingWindow ||
        w == g.HoveredWindowBeforeClear || w == g.MovingWindow || w == g.WheelingWindow || w == g.ActiveIdWindow ||
        w == g.NavWindow || w == g.NavWindowingTarget || w == g.NavWindowingTargetAnim ||
        w == g.NavWindowingListWindow || w == g.LogWindow || w == g.BoxSelectState.Window)
        return true;
    for (const ImGuiPopupData& p : g.OpenPopupStack)
        if (p.Window == w || p.RestoreNavWindow == w) return true;
    for (const ImGuiPopupData& p : g.BeginPopupStack)
        if (p.Window == w || p.RestoreNavWindow == w) return true;
    for (const ImGuiViewportP* v : g.Viewports)
        if (v->Window == w) return true;
    for (int i = 0; i < g.DockContext.Nodes.Data.Size; ++i) {
        const auto* node = static_cast<const ImGuiDockNode*>(g.DockContext.Nodes.Data[i].val_p);
        if (node &&
            (node->HostWindow == w || node->VisibleWindow == w || node->Windows.contains(const_cast<ImGuiWindow*>(w))))
            return true;
    }
    return false;
}

} // namespace

int discardWindows(ImGuiID* ids, int* count) {
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (!ctx || ctx->WithinFrameScope || *count <= 0) return 0;
    ImGuiContext& g = *ctx;

    // The windows to delete: each child window asked for, with the child windows under it (their parent chain of child
    // windows reaches it), all of them unused. A popup or tooltip begun from inside one isn't under it (ImGui shares
    // tooltips, and reuses a popup by its ID): only its links to it are cleared below.
    ImGuiStorage doomedSet; // window ID -> 1
    ImVector<ImGuiWindow*> doomed;
    ImVector<ImGuiWindow*> subtree;
    int kept = 0;
    for (int i = 0; i < *count; ++i) {
        ImGuiWindow* root = ImGui::FindWindowByID(ids[i]);
        if (!root || doomedSet.GetInt(root->ID) != 0) continue;
        subtree.resize(0);
        bool busy = false;
        for (ImGuiWindow* w : g.Windows) {
            bool under = false;
            for (ImGuiWindow* p = w; p; p = (p->Flags & ImGuiWindowFlags_ChildWindow) ? p->ParentWindow : nullptr)
                if (p == root) {
                    under = true;
                    break;
                }
            if (!under) continue;
            if (windowInUse(g, w)) {
                busy = true;
                break;
            }
            subtree.push_back(w);
        }
        if (busy) {
            ids[kept++] = ids[i];
            continue;
        }
        for (ImGuiWindow* w : subtree)
            if (doomedSet.GetInt(w->ID) == 0) {
                doomedSet.SetInt(w->ID, 1);
                doomed.push_back(w);
            }
    }
    *count = kept;
    if (doomed.empty()) return 0;
    const auto isDoomed = [&](const ImGuiWindow* w) { return w != nullptr && doomedSet.GetInt(w->ID) != 0; };

    // Tables and tab bars kept in the pools with a pointer to a window that goes: their IDs were made in that window,
    // so nothing will submit them again either.
    for (int i = 0; i < g.Tables.GetMapSize(); ++i)
        if (ImGuiTable* t = g.Tables.TryGetMapData(i); t && (isDoomed(t->OuterWindow) || isDoomed(t->InnerWindow)))
            ImGui::TableRemove(t);
    for (int i = 0; i < g.TabBars.GetMapSize(); ++i)
        if (ImGuiTabBar* b = g.TabBars.TryGetMapData(i); b && isDoomed(b->Window)) g.TabBars.Remove(b->ID, b);
    compactPoolMaps(); // the removed ones' IDs out of the pools' maps
    for (int i = 0; i < g.MultiSelectStorage.GetMapSize(); ++i)
        if (ImGuiMultiSelectState* s = g.MultiSelectStorage.TryGetMapData(i); s && isDoomed(s->Window))
            s->Window = nullptr;

    // The links of the windows that stay. A root link points at the window itself when its target goes (what it is for
    // a window with no parent); the others are nullable.
    for (ImGuiWindow* w : g.Windows) {
        if (isDoomed(w)) continue;
        if (isDoomed(w->ParentWindow)) w->ParentWindow = nullptr;
        if (isDoomed(w->ParentWindowInBeginStack)) w->ParentWindowInBeginStack = nullptr;
        if (isDoomed(w->ParentWindowForFocusRoute)) w->ParentWindowForFocusRoute = nullptr;
        if (isDoomed(w->NavLastChildNavWindow)) w->NavLastChildNavWindow = nullptr;
        if (isDoomed(w->RootWindow)) w->RootWindow = w;
        if (isDoomed(w->RootWindowPopupTree)) w->RootWindowPopupTree = w;
        if (isDoomed(w->RootWindowDockTree)) w->RootWindowDockTree = w;
        if (isDoomed(w->RootWindowForTitleBarHighlight)) w->RootWindowForTitleBarHighlight = w;
        if (isDoomed(w->RootWindowForNav)) w->RootWindowForNav = w;
        for (int j = w->DC.ChildWindows.Size - 1; j >= 0; --j)
            if (isDoomed(w->DC.ChildWindows[j])) w->DC.ChildWindows.erase(w->DC.ChildWindows.Data + j);
    }
    ImGuiNavItemData* const navResults[] = {&g.NavInitResult, &g.NavMoveResultLocal, &g.NavMoveResultLocalVisible,
                                            &g.NavMoveResultOther, &g.NavTabbingResultFirst};
    for (ImGuiNavItemData* r : navResults)
        if (isDoomed(r->Window)) r->Clear();
    if (isDoomed(g.TooltipPreviousWindow)) g.TooltipPreviousWindow = nullptr;

    // Out of the context's lists, then deleted. The ID map is rebuilt once, sorted (a removal per entry would move the
    // rest of it each time).
    int focusRemoved = 0;
    for (int i = g.WindowsFocusOrder.Size - 1; i >= 0; --i)
        if (isDoomed(g.WindowsFocusOrder[i])) {
            g.WindowsFocusOrder.erase(g.WindowsFocusOrder.Data + i);
            ++focusRemoved;
        }
    if (focusRemoved > 0)
        for (int i = 0; i < g.WindowsFocusOrder.Size; ++i)
            g.WindowsFocusOrder[i]->FocusOrder = static_cast<short>(i);
    int out = 0;
    for (ImGuiWindow* w : g.Windows)
        if (!isDoomed(w)) g.Windows[out++] = w;
    g.Windows.resize(out);
    g.WindowsTempSortBuffer.resize(0);
    g.WindowsById.Data.resize(0);
    for (ImGuiWindow* w : g.Windows)
        g.WindowsById.Data.push_back(ImGuiStoragePair(w->ID, static_cast<void*>(w)));
    g.WindowsById.BuildSortByKey();
    for (ImGuiWindow* w : doomed)
        IM_DELETE(w);
    return doomed.Size;
}

int windowCount() {
    const ImGuiContext* ctx = ImGui::GetCurrentContext();
    return ctx ? ctx->Windows.Size : 0;
}

void compactPoolMaps() {
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (!ctx || ctx->WithinFrameScope) return;
    ImVector<ImGuiStoragePair>* maps[] = {&ctx->Tables.Map.Data, &ctx->TabBars.Map.Data};
    for (ImVector<ImGuiStoragePair>* data : maps) { // sorted by ID: kept so
        int out = 0;
        for (int i = 0; i < data->Size; ++i)
            if ((*data)[i].val_i != -1) (*data)[out++] = (*data)[i];
        data->resize(out);
    }
}

int bakedFontCount() {
    const ImGuiContext* ctx = ImGui::GetCurrentContext();
    const ImFontAtlasBuilder* builder = ctx && ctx->IO.Fonts ? ctx->IO.Fonts->Builder : nullptr;
    return builder ? builder->BakedPool.Size - builder->BakedDiscardedCount : 0;
}

ImVector<const ImFontBaked*> bakedFonts() {
    ImVector<const ImFontBaked*> out;
    const ImGuiContext* ctx = ImGui::GetCurrentContext();
    const ImFontAtlasBuilder* builder = ctx && ctx->IO.Fonts ? ctx->IO.Fonts->Builder : nullptr;
    if (!builder) return out;
    for (int i = 0; i < builder->BakedPool.Size; ++i)
        if (const ImFontBaked& baked = builder->BakedPool[i]; !baked.WantDestroy) out.push_back(&baked);
    return out;
}

namespace {

/// Whether `target` is `node` or a node below it (compares pointers only: `target` may be freed).
bool inDockTree(const ImGuiDockNode* node, const ImGuiDockNode* target) {
    if (!node) return false;
    return node == target || inDockTree(node->ChildNodes[0], target) || inDockTree(node->ChildNodes[1], target);
}

/// The central node of the tree under `node`, by its flag.
ImGuiDockNode* centralIn(ImGuiDockNode* node) {
    if (!node) return nullptr;
    if (node->IsCentralNode()) return node;
    if (ImGuiDockNode* c = centralIn(node->ChildNodes[0])) return c;
    return centralIn(node->ChildNodes[1]);
}

/// Holds the splitters under `node` that have squeezed areas beside them, and lets go of the others. Returns the axes
/// (a bit each) along which areas under `node` are squeezed.
int holdSplitters(ImGuiDockNode* node) {
    if (!node || !node->IsSplitNode()) return 0;
    ImGuiDockNode* first = node->ChildNodes[0];
    ImGuiDockNode* second = node->ChildNodes[1];
    int squeezed = holdSplitters(first) | holdSplitters(second);
    const ImGuiAxis axis = node->SplitAxis;
    // The flag on either side holds the splitter between them, and no other.
    constexpr ImGuiDockNodeFlags both = ImGuiDockNodeFlags_NoResizeX | ImGuiDockNodeFlags_NoResizeY;
    const ImGuiDockNodeFlags held = axis == ImGuiAxis_X ? ImGuiDockNodeFlags_NoResizeX : ImGuiDockNodeFlags_NoResizeY;
    first->SetLocalFlags((first->LocalFlags & ~both) | (squeezed & 1 << axis ? held : 0));
    second->SetLocalFlags(second->LocalFlags & ~both);
    // A pixel may be repairDockRoots()'s.
    const ImVec2 least = ImMin(first->Size, second->Size);
    if (first->IsVisible && second->IsVisible && (axis == ImGuiAxis_X ? least.x : least.y) <= 1.0f)
        squeezed |= 1 << axis;
    return squeezed;
}

} // namespace

void repairDockRoots() {
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (!ctx) return;
    for (int i = 0; i < ctx->DockContext.Nodes.Data.Size; ++i) {
        auto* root = static_cast<ImGuiDockNode*>(ctx->DockContext.Nodes.Data[i].val_p);
        if (!root) continue;
        if (root->IsSplitNode()) root->Size = ImMax(root->Size, ImVec2{1.0f, 1.0f});
        if (root->ParentNode) continue;
        if (root->CentralNode && !inDockTree(root, root->CentralNode)) root->CentralNode = centralIn(root);
        if (root->OnlyNodeWithWindows && !inDockTree(root, root->OnlyNodeWithWindows))
            root->OnlyNodeWithWindows = nullptr;
        holdSplitters(root);
    }
}

void undockWindow(ImGuiID id) {
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    ImGuiWindow* window = ctx ? ImGui::FindWindowByID(id) : nullptr;
    if (!window || !window->DockNode) return;
    ImGui::DockContextProcessUndockWindow(ctx, window);
    repairDockRoots();
}

void compactFontAtlas() {
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (ctx && ctx->IO.Fonts && ctx->IO.Fonts->Builder) ImFontAtlasTextureCompact(ctx->IO.Fonts);
}

void alignClipRects(ImDrawData& data) {
    const ImVec2 origin = data.DisplayPos, scale = data.FramebufferScale;
    if (!(scale.x > 0.0f && scale.y > 0.0f)) return;
    // `v` moved to where the backends start the scissor, (v - origin) * scale truncated: computed back from that whole
    // number so that they, computing it forth, get the same one.
    const auto align = [](float v, float at, float by) {
        const float pixels = (v - at) * by;
        const float whole = std::trunc(pixels);
        if (whole == pixels || !std::isfinite(pixels)) return v;
        float out = at + whole / by;
        while ((out - at) * by < whole)
            out = std::nextafter(out, std::numeric_limits<float>::infinity());
        while ((out - at) * by >= whole + 1.0f)
            out = std::nextafter(out, -std::numeric_limits<float>::infinity());
        return out;
    };
    for (ImDrawList* list : data.CmdLists)
        for (ImDrawCmd& cmd : list->CmdBuffer) {
            cmd.ClipRect.x = align(cmd.ClipRect.x, origin.x, scale.x);
            cmd.ClipRect.y = align(cmd.ClipRect.y, origin.y, scale.y);
        }
}

} // namespace imgui
