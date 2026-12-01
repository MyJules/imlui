// Module wrapper around stb_image_write (external/stb/stb_image_write.h), built without stdio (see
// external/CMakeLists.txt). Only the UI test library (imlui_testing) links it: imlui.testing.png writes the screenshot
// comparison's PNGs with it. Here and not in src/wrap/, whose modules are all compiled into the library an app ships.
module;

#include "stb_image_write.h"

export module stb_image_write;

export namespace stbiw {

using ::stbi_write_func;
using ::stbi_write_png_to_func;

} // namespace stbiw
