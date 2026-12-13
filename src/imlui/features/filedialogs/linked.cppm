// The filedialogs feature as an add-on (imlui.features.linked): what a program that links it (imlui_add_app's FEATURES
// filedialogs) lists in its generated linkedFeatures(), so `imlui.native` gets its functions, the DSL runs its part
// (pickFile, pickFiles, pickSaveFile, pickFolder, readFile, writeFile) and the core calls its hooks. Declarations only:
// linked.cpp defines them in the target that holds the feature's files (imlui.embedded.imlui_feature_filedialogs).
export module imlui.features.filedialogs.linked;

import std;

import imlui.features.linked;
import imlui.features.filedialogs.lua_functions;
import imlui.resources;
import imlui.resources.package;

export namespace imlui::filedialogs {

/// A new Lua state: the last one's injected dialogs (native.injectFileDialogs) and its open picker go.
void newState();
/// Engine::run ends: a dialog still open is abandoned and its future cancelled.
void shutdownFeature();
/// The feature's files: its Lua part (imlui:/imlui/_features/filedialogs.lua) and its editor definitions
/// (imlui:/definitions/features/filedialogs.lua), from resources.lua.
[[nodiscard]] std::vector<ResourcePackage> packages();
/// Mounts those files (their source folder in a dev build, the embedded copy or the archive otherwise).
void mount(Resources& resources);

/// The file dialogs in a program's list of linked features.
inline constexpr LinkedFeature linkedFeature{
    .name = "filedialogs",
    .permissions = {},
    .functions = &luaFunctions,
    .newState = &newState,
    .shutdown = &shutdownFeature,
    .packages = &packages,
    .mount = &mount,
};

} // namespace imlui::filedialogs
