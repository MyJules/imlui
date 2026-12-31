# imlui's own variables and the clang bug

Which of imlui's internal variables does a consumer of an *installed* imlui get a copy of (the bug in
[README.md](README.md))? Checked on Windows with clang 22.1.7 at 6449f2f6, all skins, icon packs and features. Lines are
as of that commit.

**Answer: a consumer is affected, without harm.** 71 variables in 45 modules are copied into a file that uses one of the
functions listed with them. The module's functions never use the copy, and it stays as it was made.

- What a copy costs: a constructor call at the start, a destructor call at the end, and some code and memory, in each
  such file. The copies are containers, strings, `std::function`s and structs of them.
- The one effect outside the copy: a `lua::Key` takes a slot of the key table for good. Two such variables are copied
  (`instanceMetaSlot`, `typeMetaSlot`), one slot each per file, and only by a file that calls `registry_detail`.
- Nothing is registered twice: no `registerCache()` variable and none that registers a skin is copied (group C).
- No lock is doubled: the `std::mutex` variables at namespace scope need no code at the start or the end, with the MSVC
  STL, libstdc++, or in the Android and web builds.
- No two copies meet: one file that uses all of the functions below compiles, with one copy per variable, and its
  program starts and ends normally.

| Group | Variables | A consumer gets a copy |
|---|---|---|
| A: used in the body of a function an importer can call | 71 | yes |
| B: used only by helpers, lambdas and private members | 25 | no |
| L: used by such a function, but only to initialize a local variable or reference | 4 | no (a detail of clang) |
| M: module linkage, not internal (`drop::state`) | 1 | no |
| C: no function uses it (`const bool ... = registerCache(...)`) | 58 | no |

## How it was checked

- *The variables*: every module's object file (debug build), the internal symbols with an initializer function
  (`??__E...`), which clang also makes for a variable with only a destructor. So variables that are constants or plain
  data aren't counted, and neither are function-local statics, which the bug doesn't touch (about 110 functions begin
  with one).
- *The functions*: the relocations against each variable in the same object files.
- *Group A*: programs built against the installed package that take the address of, or call, each function. `llvm-nm`
  shows a copy of each of the 71 in the program's own object file, and of no other variable.
- *Groups B and L*: absent from those object files. Functions that reach the variable were in them for `capCenters`,
  `fittedTexts`, `animated`, `anchorsSlot`, `noImageCache` and all of group L; the rest of B follows from the rule.
- *A real consumer*: of the package test's programs, only `skins_check.cpp` gets copies: the 7 of `font_library.cppm`,
  and `active` too in `consumer_plain`. The app's `main.cpp` and its skin get none.
- *Android and the web*: object files of older builds have no variable of the kind that Windows lacks. The Linux-only
  modules were only read.

## Group A

| Module | Variable (line): type | Functions |
|---|---|---|
| `imlui/calendar/date_locale.cppm` | `app` (78): `LocaleOptions`<br>`current` (79): `Locale`<br>`injected` (77): `std::optional<Preferences>`<br>`platform` (76): `Preferences` | `appLocaleOptions`, `setAppLocale`, `appLocale`, `injectPreferences`, `setPlatformPreferences` |
| `imlui/draw/gradient.cppm` | `polygon` (136): `std::vector<ImVec2>` | `fillPolygon` |
| `imlui/draw/primitives.cppm` | `clipOutline` (609): `std::vector<ImVec2>`<br>`clipScratch` (609): `std::vector<ImVec2>`<br>`clipped` (609): `std::vector<ImVec2>` | `fillRoundRectCircle` |
| `imlui/image/shader_picture.cppm` | `contextShaderPictures` (116): `std::vector<ContextShaderPictures>` | `ShaderPictures::ShaderPictures`, `ShaderPictures::~ShaderPictures`, `shaderPictures` |
| `imlui/image/stream_texture.cppm` | `retiredStreams` (90): `std::vector<RetiredStream>`<br>`streamContexts` (96): `std::vector<StreamContext>` | `StreamTexture::clear`, `StreamTexture::retiredCount` |
| `imlui/input/text_edit_state.cppm` | `composed` (95): `Composition` | `cancelComposition`, `composition`, `endComposition`, `setComposition`, `takeCompositionCancel` |
| `imlui/language/language.cppm` | `chosen` (46): `Choice`<br>`injected` (45): `std::optional<std::vector<std::string>>`<br>`platform` (44): `std::vector<std::string>`<br>`translations` (47): `OwnTranslations` | `choice`, `setChoice`, `injectSystemLanguages`, `setSystemLanguages`, `systemLanguages`, `ownTranslations`, `setOwnTranslations`, `text` |
| `imlui/lua/painter.cppm` | `painterFault` (66): `std::function<void(std::string_view)>`<br>`saves` (98): `std::vector<Affine>` | `setPainterFaultForTesting`, `beginPaint`, `endPaint` |
| `imlui/runtime/clock.cppm` | `clockSource` (63): `std::function<double()>` | `clockTime`, `setClockSource` |
| `imlui/runtime/context_key.cppm` | `keyed` (41): `std::vector<Keyed>` | `contextKey` |
| `imlui/runtime/frame_request.cppm` | `pending` (113): `std::vector<double>`<br>`wakeHandler` (114): `std::function<void()>` | `beginFrameRequests`, `clearFrameRequests`, `requestFrameAfter`, `secondsUntilFrame`, `setFrameWakeHandler` |
| `imlui/runtime/layout_box.cppm` | `boxes` (126): `std::vector<BoxEntry>` | `BoxScope::BoxScope`, `popBox`, `pushBox` |
| `imlui/runtime/layout_cache.cppm` | `cache` (159): `Cache` | `elementRect` |
| `imlui/runtime/touch_scroll.cppm` | `gesture` (239): `Gesture` | `heldTap`, `reset` |
| `imlui/skin/registry.cppm` | `active` (283): `Active` | `activeSkinName`, `skin` |
| `imlui/theme/font_face_scope.cppm` | `warnedFonts` (35): `std::set<std::string, std::less<>>` | `FontFaceScope::FontFaceScope` |
| `imlui/theme/font_library.cppm` | `cache` (177): `std::map<std::string, FontEntry, std::less<>>`<br>`checked` (205): `std::map<std::pair<const std::byte*, std::size_t>, CheckedFont>`<br>`currentNamed` (185): `std::map<std::string, ImFont*, std::less<>>`<br>`emojiSourceNames` (176): `std::vector<std::string>`<br>`emojiSources` (175): `std::vector<std::shared_ptr<DeferredColorFont>>`<br>`loggedErrors` (187): `std::set<std::string>`<br>`replaced` (178): `std::vector<FontEntry>` | `clearFontLibrary`, `libraryFontCount`, `useFontSet`, `declaresFont`, `namedFont`, `emojiFontRead`, `resetFontLibrary` |
| `imlui/theme/theme.cppm` | `appliedSkinTokens` (345): `AppliedSkinTokens`<br>`pendingTheme` (336): `std::optional<Theme>` | `applyPendingTheme`, `skinTokenValues`, `registerDesign`, `setDefaultDesign`, `setTheme`, `unregisterDesign` |
| `imlui/types/instances.cppm` | `instanceMetaSlot` (89): `lua::Key`<br>`typeMetaSlot` (90): `lua::Key` | `attachInstance`, `pushTypeMeta` |
| `imlui/types/presence.cppm` | `enterScopes` (168): `std::vector<bool>` | `EnterScope::EnterScope`, `EnterScope::~EnterScope`, `motion` |
| `imlui/types/props.cppm` | `memos` (172): `Memos` | `propMemoEntries` |
| `imlui/types/transition.cppm` | `cache` (134): `Cache` | `cacheEntries`, `dropSize`, `setMinSweepForTesting`, `transitionedSize`, `transitionsOf` |
| `imlui/ui/culling.cppm` | `pins` (102): `Pins` | `pin` |
| `imlui/ui/elements/canvas.cppm` | `canvasDots` (103): `draw::DotGrid` | `Canvas::render` |
| `imlui/ui/scroll_link.cppm` | `links` (68): `std::vector<Link>` | `Level::~Level`, `dropBar`, `openBar`, `openBars`, `openLinks`, `report` |
| `imlui/ui/window_controls.cppm` | `actionHandler` (89): `std::function<void(WindowAction)>` | `requestWindowAction`, `setWindowActionHandler` |
| `imlui/widgets/bottom_sheet.cppm` | `openSheets` (83): `std::vector<OpenSheet>` | `beginBottomSheetContent`, `endBottomSheet` |
| `imlui/widgets/card.cppm` | `cards` (68): `std::vector<CardFrame>` | `beginCard`, `cardDepth`, `endCard`, `restoreCardDepth` |
| `imlui/widgets/color_field.cppm` | `hexEdit` (80): `HexEdit` | `colorHexBox` |
| `imlui/widgets/menu.cppm` | `menuChecks` (92): `std::vector<MenuChecks>` | `menuHasChecks`, `noteMenuCheck`, `popMenuBox`, `pushMenuBox` |
| `imlui/widgets/slider.cppm` | `reportedFormats` (83): `std::unordered_set<std::string>` | `checkedSliderFormat` |
| `imlui/widgets/spin_box.cppm` | `spinEdit` (100): `SpinEdit`<br>`spinShown` (103): `std::string` | `spinBoxInput` |
| `imlui/widgets/surface.cppm` | `surfaces` (34): `std::vector<Surface>` | `popSurface`, `pushSurface`, `restoreSurfaceDepth`, `surfaceColor`, `surfaceDepth` |
| `imlui/widgets/text_editor.cppm` | `areaLayouts` (258): `std::vector<std::unique_ptr<AreaLayout>>`<br>`editorState` (227): `std::unique_ptr<EditorState>` | `textAreaParagraphsMeasured`, `forgetTextEditor` |
| `imlui/widgets/theme_access.cppm` | `inertScopes` (80): `std::vector<InertScope>` | `beginInert`, `disabledDimmed`, `endInert`, `inertDepth`, `inertOnly`, `restoreInertDepth` |
| `imlui/features/charts/draw.cppm` | `linePoints` (126): `std::vector<ImVec2>` | `drawChart` |
| `imlui/features/gui/drop_events.cppm` | `dropContent` (65): `drop::Content` | `forwardDropEvent` |
| `imlui/features/textshaping/layout.cppm` | `glyphFontEntries` (139): `std::vector<std::unique_ptr<GlyphFontEntry>>` | `forgetGlyphFonts`, `glyphFontCount`, `glyphFontOf`, `glyphOfCode` |
| `imlui/features/textshaping/shaper.cppm` | `shapedCurrent` (110): `ShapedGeneration`<br>`shapedLarge` (112): `std::optional<std::pair<ShapedKey, ShapedEntry>>`<br>`shapedPrevious` (110): `ShapedGeneration`<br>`wrapWalk` (186): `WrapWalk` | `faceRemoved` |
| `imlui/features/video/picture_draw.cppm` | `movingQuads` (53): `std::vector<ImageQuad>` | `drawMovingPicture` |
| `imlui/skin/fluent/motion.cppm` | `pending` (140): `std::vector<PendingMotion>` | `endSurfaceMotion`, `surfaceProgress` |
| `imlui/skin/fluent/shadow.cppm` | `meshes` (132): `std::unordered_map<MeshKey, CachedMesh, MeshKeyHash>` | `shadowCacheSize` |
| `imlui/skin/material/nested_controls.cppm` | `stack` (65): `std::vector<const NestedControls*>` | `NestedControls::current`, `NestedControls::depth`, `NestedControls::pop`, `NestedControls::push`, `NestedControls::restoreDepth` |
| `imlui/skin/material/tokens.cppm` | `tokenStack` (94): `std::vector<MaterialTokenScope>` | `look`, `popTokens`, `pushTokens`, `restoreTokenDepth`, `tokenDepth`, `tokens` |
| `testing/imlui/testing/skin_tests.cppm` | `kitDesignScripts` (144): `std::vector<std::filesystem::path>`<br>`kitDesigns` (145): `std::vector<std::string>`<br>`kitRequireOwn` (1403): `std::vector<std::string>` | `loadDesignScripts`, `designsUnderTest`, `requireOwnLooks` |

## Group B

| Variable | Type | Used by |
|---|---|---|
| `imlui/diag/memory_stats.cppm:124` `dslCounts` | `DslCounts` | internal helpers and lambdas |
| `imlui/draw/gradient.cppm:135` `splitOut` | `std::vector<Corner>` | `shadeGradient()`, which isn't exported |
| `imlui/draw/gradient.cppm:134` `toSplit` | `std::vector<std::array<Corner, 3>>` | `shadeGradient()`, which isn't exported |
| `imlui/draw/primitives.cppm:378` `capCenters` | `std::unordered_map<CapKey, float, CapKeyHash>` | internal helpers and lambdas |
| `imlui/draw/primitives.cppm:196` `fittedTexts` | `std::unordered_map<FitKey, std::string, FitKeyHash, FitKeyEqual>` | internal helpers and lambdas |
| `imlui/lua/painter.cppm:450` `curve` | `std::vector<ImVec2>` | internal helpers and lambdas |
| `imlui/lua/painter.cppm:167` `specCache` | `SpecCache` | internal helpers and lambdas |
| `imlui/runtime/animation.cppm:173` `animated` | `AnimatedValues` | internal helpers and lambdas |
| `imlui/runtime/key_layers.cppm:47` `keyLayerModals` | `ModalSurfaces` | internal helpers and lambdas |
| `imlui/types/instances.cppm:91` `anchorsSlot` | `lua::Key` | internal helpers and lambdas |
| `imlui/types/registry.cppm:393` `idKey` | `lua::Key` | internal helpers and lambdas |
| `imlui/types/registry.cppm:394` `inlineKey` | `lua::Key` | internal helpers and lambdas |
| `imlui/types/registry.cppm:389` `notPlainKeys` | `std::array<lua::Key, 11>` | internal helpers and lambdas |
| `imlui/types/registry.cppm:406` `parentsSlot` | `lua::Key` | internal helpers and lambdas |
| `imlui/types/registry.cppm:411` `propNamesSlot` | `lua::Key` | internal helpers and lambdas |
| `imlui/types/script_object.cppm:539` `linksSlot` | `lua::Key` | internal helpers and lambdas |
| `imlui/ui/elements/image.cppm:154` `noImageCache` | `std::string` | `Image::lookup()`, private |
| `imlui/ui/text_span.cppm:70` `noLook` | `TextSpan` | internal helpers and lambdas |
| `imlui/features/charts/looks/terminal.cppm:90` `scratch` | `Scratch` | internal helpers and lambdas |
| `imlui/features/tui/cell_renderer.cppm:78` `cellGlyphMap` | `CellGlyphMap` | internal helpers and lambdas |
| `imlui/features/tui/window.cppm:90` `copied` | `std::string` | internal helpers and lambdas |
| `imlui/features/video/video.cppm:319` `videoQuads` | `std::vector<ImageQuad>` | `Video::drawPicture()`, private |
| `testing/imlui/testing/skin_tests.cppm:349` `icons` | `std::array<std::string, 3>` | internal helpers and lambdas |
| `testing/imlui/testing/skin_tests.cppm:304` `kitImGuiErrors` | `std::vector<std::string>` | internal helpers and lambdas |
| `testing/imlui/testing/skin_tests.cppm` `KitComposite::body` | `std::function` | a static member of an internal class |

## Group L

| Variable | Type | Functions |
|---|---|---|
| `imlui/calendar/calendar.cppm:196` `timeListMemo` | `TimeListMemo` | `timeList` |
| `imlui/ui/elements/image.cppm:158` `drawQuads` | `std::vector<ImageQuad>` | `Image::render` |
| `imlui/features/charts/draw.cppm:128` `drawChartScratch` | `ChartCache` | `chartLabels`, `drawChart` |
| `imlui/skin/material/field.cppm:108` `fieldLabelScratch` | `std::string` | `drawFieldDecor` |

## Group C

Lines per module: `imlui/app/permissions.cppm` 149, 154, 157, 246; `imlui/diag/memory_stats.cppm` 161;
`imlui/draw/primitives.cppm` 720, 723; `imlui/image/stream_texture.cppm` 152; `imlui/input/pointer_input.cppm` 332;
`imlui/lua/errors.cppm` 311; `imlui/lua/painter.cppm` 1271; `imlui/runtime/animation.cppm` 507;
`imlui/runtime/background.cppm` 322; `imlui/runtime/frame_request.cppm` 124; `imlui/runtime/key_layers.cppm` 49;
`imlui/runtime/layout_cache.cppm` 335; `imlui/runtime/main_thread.cppm` 162; `imlui/runtime/main_timers.cppm` 151;
`imlui/runtime/owned_windows.cppm` 247; `imlui/runtime/save_hooks.cppm` 68; `imlui/runtime/touch_scroll.cppm` 764;
`imlui/skin/registry.cppm` 271; `imlui/theme/font_face_scope.cppm` 57; `imlui/theme/font_library.cppm` 621;
`imlui/theme/icons.cppm` 482; `imlui/types/carried_ui_states.cppm` 86; `imlui/types/element.cppm` 173;
`imlui/types/list_model.cppm` 558; `imlui/types/lua_function.cppm` 619; `imlui/types/presence.cppm` 489;
`imlui/types/props.cppm` 474; `imlui/types/registry.cppm` 1068, 1071; `imlui/types/script_object.cppm` 772;
`imlui/types/transition.cppm` 451; `imlui/ui/culling.cppm` 221; `imlui/ui/elements/text_field.cppm` 200;
`imlui/ui/shortcuts.cppm` 186; `imlui/ui/window_drag.cppm` 63; `imlui/widgets/bottom_sheet.cppm` 293;
`imlui/widgets/slider.cppm` 221; `imlui/widgets/text_editor.cppm` 229, 260; `wrap/startup.cppm` 83;
`imlui/features/camera/cameras.cppm` 168; `imlui/features/camera/driver_backend.cppm` 106;
`imlui/features/docking/docking.cppm` 403; `imlui/features/filedialogs/dialogs.cppm` 135;
`imlui/features/microphone/microphones.cppm` 138; `imlui/features/notifications/notifications.cppm` 158, 161;
`imlui/features/recording/recorder.cppm` 561; `imlui/features/textshaping/shaper.cppm` 415;
`imlui/features/video/decode_threads.cppm` 55, 58; `imlui/features/video/picture_store.cppm` 50;
`imlui/skin/fluent/motion.cppm` 241; `imlui/skin/fluent/shadow.cppm` 302.

## If a copy ever does harm

Nothing needs to change now. For a new variable whose initializer or destructor does something outside it (registers,
opens, starts a thread, locks), in the order of preference:

1. **A function-local static behind an internal function**, `Registry& registry() { static Registry r; return r; }`, as
   the registries do. It is never copied, and it is safe before its module is initialized.
2. **A `const bool` that no function uses**, for a registration, as every `registerCache()`.
3. **Module linkage**: the variable in the module's named namespace after `module :private;`, outside the anonymous one,
   as `drop::state`. Its name must then be unique in that namespace: two modules with one name don't compile together.
