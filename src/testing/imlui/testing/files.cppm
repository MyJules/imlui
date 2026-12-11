// The UI test library's own files (resources/: the Lua side of the tests at imlui:/uitest/, `require "uitest"`),
// mounted by the harness and the runner. Declared here, in imlui_testing's modules, and defined (files.cpp, an
// implementation unit of this module) by the target that embeds the files: imlui_testing in the build tree (its source
// folder in a dev build), imlui_testing_files_install in an install (always embedded). So the modules never import the
// generated module, and one compiled set of them serves both variants, as imlui_core and imlui.app.config's
// defaultConfig() do.
export module imlui.testing.files;

import imlui.resources;

export namespace imlui::testing {

/// Mounts the UI test library's files (imlui:/uitest/) into `resources`.
void mountTestingFiles(Resources& resources);

} // namespace imlui::testing
