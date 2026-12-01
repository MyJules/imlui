/* The stb_image_write implementation, compiled into the stb_image_write library that only the UI test library
   (imlui_testing) links. PNG to memory only (STBI_WRITE_NO_STDIO comes from the library's compile definitions, so the
   wrapper module sees the same declarations; see external/CMakeLists.txt). */
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
