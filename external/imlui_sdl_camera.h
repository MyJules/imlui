/* SDL's camera drivers without SDL's camera subsystem (external/imlui_sdl_camera.c): the cameras there are, and one of
   them opened, its pictures handed over as the driver has them. Used by the camera feature alone
   (src/imlui/features/camera/backends/gui/sdl.cpp).

   Each function may block for a while, imlui_camera_read() until a picture comes: call them on a worker thread, one
   camera on one thread from its opening to its closing. */
#ifndef IMLUI_SDL_CAMERA_H
#define IMLUI_SDL_CAMERA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum imlui_camera_layout {
    IMLUI_CAMERA_NV12,
    IMLUI_CAMERA_I420,
    IMLUI_CAMERA_YV12,
    IMLUI_CAMERA_YUY2,
    IMLUI_CAMERA_RGBX,
    IMLUI_CAMERA_MJPG
} imlui_camera_layout;

typedef struct imlui_camera_format {
    int width;
    int height;
    int rate_numerator; /* pictures a second */
    int rate_denominator;
    imlui_camera_layout layout;
    int matrix; /* of a YUV one: 601, 709 or 2020 */
    bool full_range;
    uint32_t sdl_format; /* the driver's own names for it */
    uint32_t sdl_colorspace;
} imlui_camera_format;

typedef enum imlui_camera_problem {
    IMLUI_CAMERA_FAILED,
    IMLUI_CAMERA_BUSY,      /* another program has it */
    IMLUI_CAMERA_UNPLUGGED, /* it is gone */
    IMLUI_CAMERA_DENIED     /* the system's settings, or the file's rights */
} imlui_camera_problem;

typedef struct imlui_camera_picture {
    const void* pixels;
    size_t bytes;
    int pitch; /* bytes from a row to the next; nothing for MJPG */
    uint64_t time_ns;
} imlui_camera_picture;

typedef struct imlui_camera imlui_camera;

/* The cameras there are, without turning one on: `found` for each, on this thread. `id` stays the same while the camera
   is in the same place, `formats` are those above and only them. One call at a time. False where the system has no
   camera support (Windows N without its media pack). */
bool imlui_cameras_list(void (*found)(void* user, const char* id, const char* name, const imlui_camera_format* formats,
                                      int count),
                        void* user);

/* There won't be another listing: gives back what the last one left. On the thread that listed; the cameras that are on
   stay. */
void imlui_cameras_forget(void);

/* Turns the camera on. NULL, and why, when it can't. imlui_cameras_list() must have found something before. */
imlui_camera* imlui_camera_open(const char* id, const imlui_camera_format* format, imlui_camera_problem* problem);
/* Waits for the next picture, whose memory is good until imlui_camera_release(). 1: there it is; 0: none this time, or
   it was cancelled; -1: there won't be any more, and why. */
int imlui_camera_read(imlui_camera* camera, imlui_camera_picture* picture, imlui_camera_problem* problem);
void imlui_camera_release(imlui_camera* camera);
/* From any thread: imlui_camera_read() returns soon, from now on. */
void imlui_camera_cancel(imlui_camera* camera);
/* Turns it off. */
void imlui_camera_close(imlui_camera* camera);

/* What the last failure on this thread said, for the log. */
const char* imlui_camera_error(void);
/* The thread ends: gives back what SDL and the system keep for it. */
void imlui_camera_thread_done(void);

#ifdef __cplusplus
}
#endif

#endif
