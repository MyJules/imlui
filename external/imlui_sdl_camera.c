/* SDL's camera drivers (external/SDL/src/camera), Media Foundation's on Windows and V4L2's on Linux, compiled into the
   sdl_camera library (external/CMakeLists.txt) for the camera feature: SDL itself is built without its cameras
   (SDL_CAMERA off), so that only a program with the feature has them.

   Only the drivers: in place of SDL's core (SDL_camera.c) is the little below. SDL's hands out frames to who polls for
   them, converted and copied on the way, tells no reason when a camera fails, and goes on with black pictures; here the
   thread that waits for a picture gets it from the driver, and the reason.

   This leans on SDL's internals (SDL_syscamera.h: struct SDL_Camera, SDL_CameraDriverImpl, what the drivers call): look
   at it again with every new SDL. The drivers are as released; what is different is said with macros around them:
     - the functions of SDL_camera.c they call are the ones here, by names of their own (SDL has its own in the program);
     - where they give up they call SDL_SetError or drop an HRESULT: what the system said is noted on the way;
     - the copy of a picture is made here, which tells its size;
     - SDL without YUV surfaces (SDL_LEAN_AND_MEAN) can't tell the size of a YUV picture, which V4L2's driver asks. */
#include "SDL_internal.h"

#define SDL_AddCamera imlui_sdl_add_camera
#define SDL_CameraDisconnected imlui_sdl_camera_disconnected
#define SDL_FindPhysicalCameraByCallback imlui_sdl_find_camera
#define SDL_CameraPermissionOutcome imlui_sdl_camera_permission
#define SDL_AddCameraFormat imlui_sdl_add_camera_format

#include "imlui_sdl_camera.h"

/* What the system said when something failed last on this thread: an HRESULT, or errno. */
static _Thread_local long last_code;

#ifdef SDL_PLATFORM_WINDOWS

#define SDL_CAMERA_DRIVER_MEDIAFOUNDATION 1
/* As the driver includes them. */
#define COBJMACROS
#define __IMFVideoProcessorControl3_INTERFACE_DEFINED__
#include "core/windows/SDL_windows.h"

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

static HRESULT noted_read(IMFSourceReader* reader, DWORD stream, DWORD control, DWORD* actual, DWORD* flags,
                          LONGLONG* time, IMFSample** sample) {
    const HRESULT result = reader->lpVtbl->ReadSample(reader, stream, control, actual, flags, time, sample);
    last_code = result;
    return result;
}
static bool noted_error(const char* prefix, HRESULT result) {
    last_code = result;
    return WIN_SetErrorFromHRESULT(prefix, result);
}
static _Thread_local size_t copied_bytes;
static void* noted_alloc(size_t alignment, size_t size) {
    copied_bytes = size;
    return SDL_aligned_alloc(alignment, size);
}

#undef IMFSourceReader_ReadSample
#define IMFSourceReader_ReadSample noted_read
#define WIN_SetErrorFromHRESULT noted_error
#define SDL_aligned_alloc noted_alloc
#include "SDL/src/camera/mediafoundation/SDL_camera_mediafoundation.c"
#undef SDL_aligned_alloc
#undef WIN_SetErrorFromHRESULT

#define DRIVER MEDIAFOUNDATION_bootstrap

static void* copy_handle(const void* handle) { return SDL_strdup((const char*)handle); }
static const char* id_of(const void* handle) { return (const char*)handle; }
static size_t picture_bytes(const SDL_Camera* device, const SDL_Surface* frame) {
    (void)device;
    (void)frame;
    return copied_bytes;
}

static int row_pitch(const SDL_Camera* device, const SDL_Surface* frame) {
    (void)device;
    return frame->pitch;
}

static _Thread_local bool com_ready;
static void prepare_thread(void) {
    if (!com_ready) com_ready = SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED));
}
static void leave_thread(void) {
    if (com_ready) CoUninitialize();
    com_ready = false;
}

static imlui_camera_problem problem_of(long code) {
    switch ((unsigned long)code) {
    case 0x80070005ul: /* E_ACCESSDENIED: the privacy settings */ return IMLUI_CAMERA_DENIED;
    case 0xC00D3704ul: /* MF_E_HW_MFT_FAILED_START_STREAMING: another program has it */
    case 0xC00D3EA3ul: /* MF_E_VIDEO_RECORDING_DEVICE_PREEMPTED: another took it */
    case 0x80070020ul: /* ERROR_SHARING_VIOLATION */
    case 0x800700AAul: /* ERROR_BUSY */ return IMLUI_CAMERA_BUSY;
    case 0xC00D3EA2ul: /* MF_E_VIDEO_RECORDING_DEVICE_INVALIDATED */
    case 0x8007001Ful: /* ERROR_GEN_FAILURE */
    case 0x8007048Ful: /* ERROR_DEVICE_NOT_CONNECTED */
    case 0x80070002ul: /* ERROR_FILE_NOT_FOUND */
    case 0x80070003ul: /* ERROR_PATH_NOT_FOUND */
    case 0ul: /* the stream ended */ return IMLUI_CAMERA_UNPLUGGED;
    default: return IMLUI_CAMERA_FAILED;
    }
}

#else

#define SDL_CAMERA_DRIVER_V4L2 1
#include <errno.h>
#include <stdarg.h>

#include "core/linux/SDL_udev.h"
#undef SDL_USE_LIBUDEV /* the feature looks at /dev itself, and lists again when it changes */

static bool noted_error(const char* format, ...) {
    va_list args;
    last_code = errno;
    va_start(args, format);
    SDL_SetErrorV(format, args);
    va_end(args);
    return false;
}
/* Room for a picture that is read() or written into our memory: no layout here takes more. */
static bool enough_room(SDL_PixelFormat format, int width, int height, size_t* size, size_t* pitch, bool minimal) {
    (void)format;
    (void)minimal;
    *pitch = (size_t)width * 4;
    *size = *pitch * (size_t)height;
    return true;
}

#include "SDL/src/camera/SDL_syscamera.h"
#include "SDL/src/video/SDL_pixels_c.h"
#include "SDL/src/video/SDL_surface_c.h"
#undef SDL_SetError
#define SDL_SetError noted_error
#define SDL_CalculateSurfaceSize enough_room
#include "SDL/src/camera/v4l2/SDL_camera_v4l2.c"
#undef SDL_CalculateSurfaceSize
#undef SDL_SetError

#define DRIVER V4L2_bootstrap

static void* copy_handle(const void* handle) {
    const V4L2DeviceHandle* from = (const V4L2DeviceHandle*)handle;
    V4L2DeviceHandle* to = (V4L2DeviceHandle*)SDL_calloc(1, sizeof(*to));
    if (!to) return NULL;
    to->path = SDL_strdup(from->path);
    to->bus_info = SDL_strdup(from->bus_info);
    return to;
}
static const char* id_of(const void* handle) { return ((const V4L2DeviceHandle*)handle)->bus_info; }
static size_t picture_bytes(const SDL_Camera* device, const SDL_Surface* frame) {
    for (int i = 0; i < device->hidden->nb_buffers; ++i)
        if (device->hidden->buffers[i].start == frame->pixels) return device->hidden->buffers[i].length;
    return 0;
}

/* Not the frame's: the driver puts the picture's length there when it has no pitch. 0: rows without padding. */
static int row_pitch(const SDL_Camera* device, const SDL_Surface* frame) {
    (void)frame;
    return device->hidden->driver_pitch;
}

static void prepare_thread(void) {}
static void leave_thread(void) {}

static imlui_camera_problem problem_of(long code) {
    switch (code) {
    case EACCES:
    case EPERM: return IMLUI_CAMERA_DENIED;
    case EBUSY: return IMLUI_CAMERA_BUSY;
    case ENODEV:
    case ENOENT:
    case ENXIO: return IMLUI_CAMERA_UNPLUGGED;
    default: return IMLUI_CAMERA_FAILED;
    }
}

#endif

/* ---- the driver's side: what SDL_camera.c does for it */

/* A camera found, kept from one listing to the next: the drivers ask for it, and then don't look at it again. */
typedef struct known_camera {
    SDL_Camera device; /* its name, handle and specs alone */
    bool found;        /* by the listing that runs */
    struct known_camera* next;
} known_camera;

static SDL_CameraDriverImpl driver;
static bool driver_ready;
static SDL_SpinLock known_lock; /* for `known`: cameras are opened while others are listed */
static known_camera* known;

struct imlui_camera {
    SDL_Camera device;
    SDL_Surface* frame;
    bool held; /* `frame` has the driver's picture */
};

bool SDL_AddCameraFormat(CameraFormatAddData* data, SDL_PixelFormat format, SDL_Colorspace colorspace, int w, int h,
                         int framerate_numerator, int framerate_denominator) {
    if (data->num_specs >= data->allocated_specs) {
        const int room = data->allocated_specs ? data->allocated_specs * 2 : 16;
        void* specs = SDL_realloc(data->specs, sizeof(SDL_CameraSpec) * (size_t)room);
        if (!specs) return false;
        data->specs = (SDL_CameraSpec*)specs;
        data->allocated_specs = room;
    }
    data->specs[data->num_specs++] = (SDL_CameraSpec){.format = format,
                                                      .colorspace = colorspace,
                                                      .width = w,
                                                      .height = h,
                                                      .framerate_numerator = framerate_numerator,
                                                      .framerate_denominator = framerate_denominator};
    return true;
}

SDL_Camera* SDL_AddCamera(const char* name, SDL_CameraPosition position, int num_specs, const SDL_CameraSpec* specs,
                          void* handle) {
    known_camera* camera = (known_camera*)SDL_calloc(1, sizeof(*camera));
    if (!camera) return NULL;
    camera->device.name = SDL_strdup(name);
    camera->device.position = position;
    camera->device.handle = handle;
    camera->device.all_specs = (SDL_CameraSpec*)SDL_malloc(sizeof(SDL_CameraSpec) * (size_t)num_specs);
    if (camera->device.all_specs) {
        SDL_memcpy(camera->device.all_specs, specs, sizeof(SDL_CameraSpec) * (size_t)num_specs);
        camera->device.num_specs = num_specs;
    }
    camera->found = true;
    /* At the end: the first one found stays the first. */
    SDL_LockSpinlock(&known_lock);
    known_camera** last = &known;
    while (*last) last = &(*last)->next;
    *last = camera;
    SDL_UnlockSpinlock(&known_lock);
    return &camera->device;
}

/* Asked by the driver for each camera it finds, whether it is known: so it is still there. */
SDL_Camera* SDL_FindPhysicalCameraByCallback(bool (*callback)(SDL_Camera* device, void* userdata), void* userdata) {
    for (known_camera* camera = known; camera; camera = camera->next) {
        if (!callback(&camera->device, userdata)) continue;
        camera->found = true;
        return &camera->device;
    }
    return NULL;
}

void SDL_CameraDisconnected(SDL_Camera* device) { (void)device; }
void SDL_CameraPermissionOutcome(SDL_Camera* device, bool approved) {
    (void)device;
    (void)approved;
}

/* ---- imlui's side */

static bool layout_of(SDL_PixelFormat format, imlui_camera_layout* layout) {
    switch (format) {
    case SDL_PIXELFORMAT_NV12: *layout = IMLUI_CAMERA_NV12; return true;
    case SDL_PIXELFORMAT_IYUV: *layout = IMLUI_CAMERA_I420; return true;
    case SDL_PIXELFORMAT_YV12: *layout = IMLUI_CAMERA_YV12; return true;
    case SDL_PIXELFORMAT_YUY2: *layout = IMLUI_CAMERA_YUY2; return true;
    case SDL_PIXELFORMAT_MJPG: *layout = IMLUI_CAMERA_MJPG; return true;
#ifndef SDL_PLATFORM_WINDOWS /* its driver reads past a picture whose rows are bottom up, as RGB ones are there */
    case SDL_PIXELFORMAT_RGBX32: *layout = IMLUI_CAMERA_RGBX; return true;
#endif
    default: return false;
    }
}

static int matrix_of(SDL_Colorspace colorspace) {
    switch (SDL_COLORSPACEMATRIX(colorspace)) {
    case SDL_MATRIX_COEFFICIENTS_BT601:
    case SDL_MATRIX_COEFFICIENTS_BT470BG: return 601;
    case SDL_MATRIX_COEFFICIENTS_BT2020_NCL: return 2020;
    default: return 709;
    }
}

static void free_known(known_camera* camera) {
    driver.FreeDeviceHandle(&camera->device);
    SDL_free(camera->device.name);
    SDL_free(camera->device.all_specs);
    SDL_free(camera);
}

static void tell(const known_camera* camera,
                 void (*found)(void*, const char*, const char*, const imlui_camera_format*, int), void* user) {
    const SDL_Camera* device = &camera->device;
    imlui_camera_format* formats =
        (imlui_camera_format*)SDL_calloc((size_t)device->num_specs + 1, sizeof(imlui_camera_format));
    int count = 0;
    for (int i = 0; formats && i < device->num_specs; ++i) {
        const SDL_CameraSpec* spec = &device->all_specs[i];
        imlui_camera_format* format = &formats[count];
        if (!layout_of(spec->format, &format->layout)) continue;
        format->width = spec->width;
        format->height = spec->height;
        format->rate_numerator = spec->framerate_numerator;
        format->rate_denominator = spec->framerate_denominator;
        format->matrix = matrix_of(spec->colorspace);
        format->full_range = SDL_ISCOLORSPACE_FULL_RANGE(spec->colorspace);
        format->sdl_format = (uint32_t)spec->format;
        format->sdl_colorspace = (uint32_t)spec->colorspace;
        ++count;
    }
    found(user, id_of(device->handle), device->name ? device->name : "", formats, count);
    SDL_free(formats);
}

bool imlui_cameras_list(void (*found)(void* user, const char* id, const char* name, const imlui_camera_format* formats,
                                      int count),
                        void* user) {
    prepare_thread();
    if (!driver_ready && !DRIVER.init(&driver)) return false;
    driver_ready = true;
    for (known_camera* camera = known; camera; camera = camera->next) camera->found = false;
    driver.DetectDevices();
    known_camera* gone = NULL;
    SDL_LockSpinlock(&known_lock);
    for (known_camera** at = &known; *at;) {
        known_camera* camera = *at;
        if (camera->found) {
            at = &camera->next;
            continue;
        }
        *at = camera->next;
        camera->next = gone;
        gone = camera;
    }
    SDL_UnlockSpinlock(&known_lock);
    while (gone) {
        known_camera* next = gone->next;
        free_known(gone);
        gone = next;
    }
    for (const known_camera* camera = known; camera; camera = camera->next) tell(camera, found, user);
    return true;
}

void imlui_cameras_forget(void) {
    SDL_LockSpinlock(&known_lock);
    known_camera* camera = known;
    known = NULL;
    SDL_UnlockSpinlock(&known_lock);
    while (camera) {
        known_camera* next = camera->next;
        free_known(camera);
        camera = next;
    }
}

/* Where the driver says where its picture is: it reads the format and the size, and sets the pixels and the pitch. SDL
   without YUV makes no surface of a YUV format or of MJPG, so it is made as another, and named after. */
static SDL_Surface* frame_for(const SDL_CameraSpec* spec) {
    SDL_Surface* frame = SDL_CreateSurfaceFrom(spec->width, spec->height, SDL_PIXELFORMAT_RGBX32, NULL, 0);
    if (frame) frame->format = spec->format;
    return frame;
}

imlui_camera* imlui_camera_open(const char* id, const imlui_camera_format* format, imlui_camera_problem* problem) {
    prepare_thread();
    imlui_camera* camera = (imlui_camera*)SDL_calloc(1, sizeof(*camera));
    *problem = IMLUI_CAMERA_FAILED;
    if (!camera) return NULL;
    SDL_LockSpinlock(&known_lock);
    for (const known_camera* k = known; k && !camera->device.handle; k = k->next)
        if (SDL_strcmp(id_of(k->device.handle), id) == 0) camera->device.handle = copy_handle(k->device.handle);
    SDL_UnlockSpinlock(&known_lock);
    if (!camera->device.handle) {
        SDL_SetError("the camera is gone");
        *problem = IMLUI_CAMERA_UNPLUGGED;
        SDL_free(camera);
        return NULL;
    }
    const SDL_CameraSpec spec = {.format = (SDL_PixelFormat)format->sdl_format,
                                 .colorspace = (SDL_Colorspace)format->sdl_colorspace,
                                 .width = format->width,
                                 .height = format->height,
                                 .framerate_numerator = format->rate_numerator,
                                 .framerate_denominator = format->rate_denominator};
    camera->device.spec = camera->device.actual_spec = spec;
    last_code = -1;
    camera->frame = frame_for(&spec);
    if (!camera->frame || !driver.OpenDevice(&camera->device, &spec)) {
        *problem = problem_of(last_code);
        imlui_camera_close(camera);
        return NULL;
    }
    return camera;
}

int imlui_camera_read(imlui_camera* camera, imlui_camera_picture* picture, imlui_camera_problem* problem) {
    Uint64 time = 0;
    float rotation = 0;
    if (SDL_GetAtomicInt(&camera->device.shutdown)) return 0;
    last_code = 0;
    if (!driver.WaitDevice(&camera->device)) {
#ifndef SDL_PLATFORM_WINDOWS
        last_code = errno; /* select()'s: this driver says nothing then */
#endif
        *problem = problem_of(last_code);
        return -1;
    }
    if (SDL_GetAtomicInt(&camera->device.shutdown)) return 0; /* the driver may have waited in vain */
    switch (driver.AcquireFrame(&camera->device, camera->frame, &time, &rotation)) {
    case SDL_CAMERA_FRAME_READY: break;
    case SDL_CAMERA_FRAME_SKIP: return 0;
    default: *problem = last_code ? problem_of(last_code) : IMLUI_CAMERA_FAILED; return -1;
    }
    camera->held = true;
    const size_t room = picture_bytes(&camera->device, camera->frame);
    const bool jpeg = camera->device.spec.format == SDL_PIXELFORMAT_MJPG;
    picture->pixels = camera->frame->pixels;
    picture->pitch = jpeg ? 0 : row_pitch(&camera->device, camera->frame);
    /* A JPEG's length is where the others have their pitch. */
    picture->bytes = jpeg && camera->frame->pitch > 0 ? SDL_min(room, (size_t)camera->frame->pitch) : room;
    picture->time_ns = time;
    return 1;
}

void imlui_camera_release(imlui_camera* camera) {
    if (!camera->held) return;
    driver.ReleaseFrame(&camera->device, camera->frame);
    camera->held = false;
    camera->frame->pixels = NULL;
    camera->frame->pitch = 0;
}

void imlui_camera_cancel(imlui_camera* camera) { SDL_SetAtomicInt(&camera->device.shutdown, 1); }

void imlui_camera_close(imlui_camera* camera) {
    if (!camera) return;
    imlui_camera_release(camera);
    driver.CloseDevice(&camera->device);
    if (camera->frame) SDL_DestroySurface(camera->frame);
    driver.FreeDeviceHandle(&camera->device);
    SDL_free(camera);
}

const char* imlui_camera_error(void) { return SDL_GetError(); }

void imlui_camera_thread_done(void) {
    leave_thread();
    SDL_CleanupTLS();
}
