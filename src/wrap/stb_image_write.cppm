// Module wrapper around stb_image_write (external/stb/stb_image_write.h), built without stdio (see
// external/CMakeLists.txt): imlui.image.encode writes PNGs and JPEGs with it.
module;

#include "stb_image_write.h"

export module stb_image_write;

export namespace stbiw {

using ::stbi_write_func;
using ::stbi_write_jpg_to_func;
using ::stbi_write_png_to_func;

} // namespace stbiw
