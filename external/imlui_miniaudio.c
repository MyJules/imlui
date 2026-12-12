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

/* Each format's decoding backend, for the audio feature's formats (src/imlui/features/audio/formats.cppm): the
   feature decodes through these, never through ma_decoder (whose init calls every format's), so a program that names
   only some formats (AUDIO_FORMATS) keeps only their decoders: the linker drops the rest. */
const ma_decoding_backend_vtable* imlui_miniaudio_wav(void) { return &g_ma_decoding_backend_vtable_wav; }
const ma_decoding_backend_vtable* imlui_miniaudio_vorbis(void) { return &g_ma_decoding_backend_vtable_stbvorbis; }
const ma_decoding_backend_vtable* imlui_miniaudio_mp3(void) { return &g_ma_decoding_backend_vtable_mp3; }
const ma_decoding_backend_vtable* imlui_miniaudio_flac(void) { return &g_ma_decoding_backend_vtable_flac; }
