/* The stb_image implementation, compiled into the stb_image library. Its configuration (PNG and JPEG only, no
   stdio, a size limit) comes from the library's compile definitions, so the wrapper module sees the same
   declarations (see external/CMakeLists.txt).

   Its allocations go through the functions below, so that a decode can limit them: stb_image inflates all the image
   data of a PNG, doubling its buffer as it goes, before it compares it with the size the header declares. */
#include <stddef.h>
#include <stdlib.h>

/* The most bytes one allocation of this thread may have, and whether one wanted more; 0: no limit. The wrapper module
   (src/wrap/stb_image.cppm) declares the functions that set and read them. */
static _Thread_local size_t allocation_limit;
static _Thread_local int limit_exceeded;

void imlui_stbi_set_allocation_limit(size_t bytes);
int imlui_stbi_limit_exceeded(void);

void imlui_stbi_set_allocation_limit(size_t bytes) {
    allocation_limit = bytes;
    if (bytes) limit_exceeded = 0;
}

int imlui_stbi_limit_exceeded(void) { return limit_exceeded; }

static int refused(size_t size) {
    if (!allocation_limit || size <= allocation_limit) return 0;
    limit_exceeded = 1;
    return 1;
}

static void* limited_malloc(size_t size) { return refused(size) ? NULL : malloc(size); }
static void* limited_realloc(void* p, size_t size) { return refused(size) ? NULL : realloc(p, size); }

#define STBI_MALLOC(size) limited_malloc(size)
#define STBI_REALLOC(p, size) limited_realloc(p, size)
#define STBI_FREE(p) free(p)
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
