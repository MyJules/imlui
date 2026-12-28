/* A camera behind the real drivers' code (made_up_device.c): external/imlui_sdl_camera.c with SDL's driver for this
   system as programs have it, on a system whose only camera is made up. There is no way from here to a real one. */
#ifndef IMLUI_TEST_MADE_UP_DEVICE_H
#define IMLUI_TEST_MADE_UP_DEVICE_H

#include "imlui_sdl_camera.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Plugs it in: imlui_cameras_list() finds it, with every format the driver has. False: the system has no cameras
   (Windows N without its media pack). */
bool made_up_device_start(void);
/* What it films from now on, for a format of this size: the driver's bytes, copied, and how far their rows are apart,
   0 for a JPEG. */
void made_up_device_show(const void* bytes, size_t size, int pitch, int width, int height);
/* Windows: its pictures come in two-dimensional buffers, whose rows are apart as the system likes it. */
void made_up_device_use_2d_buffers(bool on);
/* How many times it was opened and not closed again. */
int made_up_device_open_count(void);
void made_up_device_stop(void);

#ifdef __cplusplus
}
#endif

#endif
