/* miniaudio's implementation (external/miniaudio/miniaudio.h), with stb_vorbis (external/stb/stb_vorbis.c) for Ogg
   Vorbis, the way miniaudio's documentation says: stb_vorbis's declarations first, so miniaudio compiles its Vorbis
   decoding backend, then miniaudio, then stb_vorbis's implementation. The options (what is compiled out) are the
   target's PUBLIC definitions, external/CMakeLists.txt. */
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#undef STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"
