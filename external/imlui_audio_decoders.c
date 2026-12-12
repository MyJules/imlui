/* The audio decoders' implementations, compiled into the audio decoders library (external/CMakeLists.txt): stb_vorbis
   (Ogg Vorbis), dr_wav, dr_mp3 and dr_flac, stock. Their configuration (memory only, no stdio) comes from the
   library's compile definitions, so the wrapper module (src/imlui/features/audio/decoders.cppm) sees the same
   declarations. */
#define DR_WAV_IMPLEMENTATION
#include "dr_wav.h"
#define DR_MP3_IMPLEMENTATION
#include "dr_mp3.h"
#define DR_FLAC_IMPLEMENTATION
#include "dr_flac.h"
#include "stb_vorbis.c"
