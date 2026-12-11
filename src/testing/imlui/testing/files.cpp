// mountTestingFiles() (declared in imlui.testing.files): the generated module imlui.embedded.imlui_testing's mount().
// An implementation unit compiled into the target that holds that module (src/testing/CMakeLists.txt): the build tree's
// imlui_testing, or the installed imlui_testing_files_install. Module-only translation unit.
module imlui.testing.files;

import imlui.embedded.imlui_testing;
import imlui.resources;

namespace imlui::testing {

void mountTestingFiles(Resources& resources) { embedded::imlui_testing::mount(resources); }

} // namespace imlui::testing
