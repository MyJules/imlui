/* The camera of made_up_device.h: SDL's driver runs as it is, but what it asks the system for a device goes to the
   functions here. On Windows those are the two Media Foundation functions that make one; its buffers, media types and
   strides are the system's. On Linux: open(), ioctl() and mmap(). */
#include "SDL_internal.h"

static struct {
    void* bytes;
    size_t size;
    int pitch;
    int width;
    int height;
    bool in_2d;
    int open_count;
} device;

#ifndef SDL_PLATFORM_WINDOWS

#include <fcntl.h>
#include <linux/videodev2.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static int device_open(void);
static int device_ioctl(unsigned long request, void* arg);
static void* device_map(size_t length);
#define open(path, flags, mode) device_open()
#define ioctl(file, request, arg) device_ioctl((unsigned long)(unsigned)(request), arg)
#define mmap(at, length, protection, flags, file, offset) device_map(length)

#endif

#include "imlui_sdl_camera.c"

#include "made_up_device.h"

#ifdef SDL_PLATFORM_WINDOWS

typedef HRESULT(WINAPI* create_sample)(IMFSample**);
typedef HRESULT(WINAPI* create_buffer)(DWORD, IMFMediaBuffer**);
typedef HRESULT(WINAPI* create_2d_buffer)(DWORD, DWORD, DWORD, BOOL, IMFMediaBuffer**);

static DWORD asked_fourcc; /* the format the driver chose */

static HRESULT fill(IMFMediaBuffer* buffer) {
    BYTE* to = NULL;
    HRESULT result = IMFMediaBuffer_Lock(buffer, &to, NULL, NULL);
    if (FAILED(result)) return result;
    SDL_memcpy(to, device.bytes, device.size);
    IMFMediaBuffer_Unlock(buffer);
    return IMFMediaBuffer_SetCurrentLength(buffer, (DWORD)device.size);
}
static HRESULT fill_2d(IMFMediaBuffer* buffer) {
    IMF2DBuffer* rows = NULL;
    HRESULT result = IMFMediaBuffer_QueryInterface(buffer, &SDL_IID_IMF2DBuffer, (void**)&rows);
    if (FAILED(result)) return result;
    result = IMF2DBuffer_ContiguousCopyFrom(rows, (const BYTE*)device.bytes, (DWORD)device.size);
    IMF2DBuffer_Release(rows);
    return result;
}

static HRESULT STDMETHODCALLTYPE read_sample(IMFSourceReader* self, DWORD stream, DWORD control, DWORD* actual,
                                             DWORD* flags, LONGLONG* time, IMFSample** sample) {
    (void)self, (void)stream, (void)control, (void)actual, (void)time;
    const create_sample sample_of = (create_sample)GetProcAddress(libmfplat, "MFCreateSample");
    const create_buffer buffer_of = (create_buffer)GetProcAddress(libmfplat, "MFCreateMemoryBuffer");
    const create_2d_buffer buffer_2d_of = (create_2d_buffer)GetProcAddress(libmfplat, "MFCreate2DMediaBuffer");
    IMFMediaBuffer* buffer = NULL;
    *flags = 0;
    HRESULT result = device.in_2d
                         ? buffer_2d_of((DWORD)device.width, (DWORD)device.height, asked_fourcc, FALSE, &buffer)
                         : buffer_of((DWORD)device.size, &buffer);
    if (FAILED(result)) return result;
    result = device.in_2d ? fill_2d(buffer) : fill(buffer);
    if (SUCCEEDED(result)) result = sample_of(sample);
    if (SUCCEEDED(result)) {
        IMFSample_AddBuffer(*sample, buffer);
        IMFSample_SetSampleTime(*sample, 10000);
    }
    IMFMediaBuffer_Release(buffer);
    return result;
}
static HRESULT STDMETHODCALLTYPE set_type(IMFSourceReader* self, DWORD stream, DWORD* reserved, IMFMediaType* type) {
    (void)self, (void)stream, (void)reserved;
    GUID subtype;
    const HRESULT result = IMFMediaType_GetGUID(type, &SDL_MF_MT_SUBTYPE, &subtype);
    asked_fourcc = SUCCEEDED(result) ? subtype.Data1 : 0;
    return result;
}
static ULONG STDMETHODCALLTYPE release_reader(IMFSourceReader* self) {
    (void)self;
    return (ULONG)--device.open_count;
}
static ULONG STDMETHODCALLTYPE release_source(IMFMediaSource* self) {
    (void)self;
    return 0;
}
static HRESULT STDMETHODCALLTYPE shut_down(IMFMediaSource* self) {
    (void)self;
    return S_OK;
}

static IMFSourceReaderVtbl reader_functions = {
    .Release = release_reader, .SetCurrentMediaType = set_type, .ReadSample = read_sample};
static IMFSourceReader reader = {&reader_functions};
static IMFMediaSourceVtbl source_functions = {.Release = release_source, .Shutdown = shut_down};
static IMFMediaSource source = {&source_functions};

static HRESULT WINAPI make_source(IMFAttributes* attributes, IMFMediaSource** made) {
    (void)attributes;
    *made = &source;
    return S_OK;
}
static HRESULT WINAPI make_reader(IMFMediaSource* of, IMFAttributes* attributes, IMFSourceReader** made) {
    (void)of, (void)attributes;
    ++device.open_count;
    *made = &reader;
    return S_OK;
}

static void put_in_place_of_devices(void) {
    pMFCreateDeviceSource = make_source;
    pMFCreateSourceReaderFromMediaSource = make_reader;
}
static bool driver_has(SDL_PixelFormat format) { return SDLFmtToMFVidFmtGuid(format) != NULL; }
static void* make_handle(void) { return SDL_strdup("made up"); }

#else

#undef open
#undef ioctl
#undef mmap

enum { buffer_count = 2 };
static struct {
    void* start[buffer_count];
    int mapped;
    unsigned next;
} memory;

/* A character device, as the driver wants it, that is always ready to be read. */
static int device_open(void) {
    ++device.open_count;
    SDL_zero(memory);
    return open("/dev/null", O_RDWR | O_CLOEXEC);
}
static void* device_map(size_t length) {
    void* const start = mmap(NULL, length, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (start != MAP_FAILED) memory.start[memory.mapped++] = start;
    return start;
}
static int device_ioctl(unsigned long request, void* arg) {
    struct v4l2_buffer* const buffer = (struct v4l2_buffer*)arg;
    switch (request) {
    case VIDIOC_QUERYCAP:
        ((struct v4l2_capability*)arg)->device_caps = V4L2_CAP_VIDEO_CAPTURE | V4L2_CAP_STREAMING;
        return 0;
    case VIDIOC_G_FMT: ((struct v4l2_format*)arg)->fmt.pix.bytesperline = (unsigned)device.pitch; return 0;
    case VIDIOC_REQBUFS: ((struct v4l2_requestbuffers*)arg)->count = buffer_count; return 0;
    case VIDIOC_QUERYBUF: buffer->length = (unsigned)device.size + 100; return 0; /* more than a picture takes */
    case VIDIOC_DQBUF:
        buffer->index = memory.next++ % buffer_count;
        buffer->bytesused = (unsigned)device.size;
        SDL_memcpy(memory.start[buffer->index], device.bytes, device.size);
        return 0;
    case VIDIOC_STREAMOFF: --device.open_count; return 0;
    case VIDIOC_S_FMT:
    case VIDIOC_QBUF:
    case VIDIOC_STREAMON: return 0;
    default: errno = EINVAL; return -1;
    }
}

static void put_in_place_of_devices(void) {}
static bool driver_has(SDL_PixelFormat format) { return format_sdl_to_v4l2(format) != 0; }
static void* make_handle(void) {
    V4L2DeviceHandle* const handle = (V4L2DeviceHandle*)SDL_calloc(1, sizeof(*handle));
    handle->path = SDL_strdup("made up");
    handle->bus_info = SDL_strdup("made up");
    return handle;
}

#endif

/* In place of the driver's look at the computer's cameras. */
static void detect(void) {
    static const SDL_PixelFormat formats[] = {SDL_PIXELFORMAT_NV12, SDL_PIXELFORMAT_IYUV, SDL_PIXELFORMAT_YV12,
                                              SDL_PIXELFORMAT_YUY2, SDL_PIXELFORMAT_MJPG, SDL_PIXELFORMAT_RGBX32};
    CameraFormatAddData data;
    SDL_zero(data);
    for (size_t i = 0; i < SDL_arraysize(formats); ++i)
        if (driver_has(formats[i]))
            SDL_AddCameraFormat(&data, formats[i], SDL_COLORSPACE_BT601_FULL, device.width, device.height, 30, 1);
    SDL_AddCamera("Made up", SDL_CAMERA_POSITION_UNKNOWN, data.num_specs, data.specs, make_handle());
    SDL_free(data.specs);
}

bool made_up_device_start(void) {
    prepare_thread();
    if (!DRIVER.init(&driver)) return false;
    driver_ready = true;
    driver.DetectDevices = detect;
    put_in_place_of_devices();
    return true;
}

void made_up_device_show(const void* bytes, size_t size, int pitch, int width, int height) {
    SDL_free(device.bytes);
    device.bytes = SDL_malloc(size + 1);
    SDL_memcpy(device.bytes, bytes, size);
    device.size = size;
    device.pitch = pitch;
    device.width = width;
    device.height = height;
}

void made_up_device_use_2d_buffers(bool on) { device.in_2d = on; }

int made_up_device_open_count(void) { return device.open_count; }

void made_up_device_stop(void) {
    imlui_cameras_forget();
    driver.Deinitialize();
    driver_ready = false;
    SDL_free(device.bytes);
    SDL_zero(device);
    imlui_camera_thread_done();
}
