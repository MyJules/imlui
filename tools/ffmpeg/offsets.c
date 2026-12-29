// Prints FFmpeg's rows of the two offset tables, in src/imlui/features/video/platform/linux_ffmpeg.cppm and in
// src/imlui/features/recording/platform/linux_encoder.cpp, for a new major version:
//   curl -fsSLO https://ffmpeg.org/releases/ffmpeg-9.0.tar.xz && tar xf ffmpeg-9.0.tar.xz && cd ffmpeg-9.0
//   printf '#define AV_HAVE_BIGENDIAN 0\n#define AV_HAVE_FAST_UNALIGNED 1\n' > libavutil/avconfig.h
//   clang -w -I. <imlui>/tools/ffmpeg/offsets.c -o offsets && ./offsets
// Not part of any build. What no version has moved yet, the decoder and the encoder have as constants; the assertions
// here say when one did.
#include <stddef.h>
#include <stdio.h>

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/display.h>
#include <libavutil/dovi_meta.h>
#include <libavutil/hwcontext.h>
#include <libavutil/mastering_display_metadata.h>
#include <libavutil/opt.h>

#define SAME(type, field, offset) _Static_assert(offsetof(type, field) == (offset), #type "." #field " has moved")
SAME(AVFormatContext, iformat, 8);
SAME(AVFormatContext, pb, 32);
SAME(AVFormatContext, ctx_flags, 40);
SAME(AVFormatContext, nb_streams, 44);
SAME(AVFormatContext, streams, 48);
SAME(AVIOContext, buffer, 8);
SAME(AVIOContext, seekable, 144);
SAME(AVInputFormat, name, 0);
SAME(AVProgram, stream_index, 16);
SAME(AVProgram, nb_stream_indexes, 24);
SAME(AVPacket, pts, 8);
SAME(AVPacket, dts, 16);
SAME(AVPacket, size, 32);
SAME(AVPacket, stream_index, 36);
SAME(AVPacket, flags, 40);
SAME(AVPacket, duration, 64);
SAME(AVBufferRef, data, 8);
SAME(AVFrame, data, 0);
SAME(AVFrame, linesize, 64);
SAME(AVFrame, extended_data, 96);
SAME(AVFrame, width, 104);
SAME(AVFrame, height, 108);
SAME(AVFrame, nb_samples, 112);
SAME(AVFrame, format, 116);
SAME(AVFrame, pts, 136);
SAME(AVCodecParameters, codec_type, 0);
SAME(AVCodecParameters, codec_id, 4);
#if LIBAVUTIL_VERSION_MAJOR >= 59
SAME(AVChannelLayout, nb_channels, 4);
#endif
SAME(AVFrameSideData, data, 8);
SAME(AVDictionaryEntry, value, 8);
SAME(AVCodecHWConfig, pix_fmt, 0);
SAME(AVCodecHWConfig, methods, 4);
SAME(AVCodecHWConfig, device_type, 8);
SAME(AVMasteringDisplayMetadata, max_luminance, 72);
SAME(AVMasteringDisplayMetadata, has_luminance, 84);
SAME(AVContentLightMetadata, MaxCLL, 0);
SAME(AVDOVIDecoderConfigurationRecord, dv_profile, 2);
SAME(AVDOVIDecoderConfigurationRecord, dv_bl_signal_compatibility_id, 7);

_Static_assert(AVMEDIA_TYPE_VIDEO == 0 && AVMEDIA_TYPE_AUDIO == 1, "media types");
_Static_assert(AV_SAMPLE_FMT_U8 == 0 && AV_SAMPLE_FMT_DBL == 4 && AV_SAMPLE_FMT_U8P == 5 && AV_SAMPLE_FMT_DBLP == 9,
               "sample formats");
_Static_assert(AVCOL_SPC_UNSPECIFIED == 2 && AVCOL_SPC_FCC == 4 && AVCOL_SPC_BT470BG == 5 && AVCOL_SPC_SMPTE170M == 6 &&
                   AVCOL_SPC_BT2020_NCL == 9 && AVCOL_SPC_BT2020_CL == 10 && AVCOL_TRC_SMPTE2084 == 16 &&
                   AVCOL_TRC_ARIB_STD_B67 == 18 && AVCOL_RANGE_JPEG == 2,
               "colors");
_Static_assert(AV_PKT_DATA_DOVI_CONF == 29 && AV_FRAME_DATA_MASTERING_DISPLAY_METADATA == 11 &&
                   AV_FRAME_DATA_CONTENT_LIGHT_LEVEL == 14,
               "side data");
_Static_assert(AV_PKT_DATA_DISPLAYMATRIX == 5 && AV_DISPOSITION_ATTACHED_PIC == 0x400 && AVDISCARD_ALL == 48 &&
                   AVDISCARD_DEFAULT == 0 && AVSEEK_FLAG_BACKWARD == 1 && AV_PKT_FLAG_KEY == 1 &&
                   AVSEEK_SIZE == 0x10000 && AVSEEK_FORCE == 0x20000 && AVFMTCTX_UNSEEKABLE == 2,
               "flags");

_Static_assert(AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX == 1 && AV_FRAME_CROP_UNALIGNED == 1 && AV_PIX_FMT_NONE == -1 &&
                   AV_HWDEVICE_TYPE_NONE == 0,
               "decoding on the GPU");

_Static_assert(AV_CODEC_ID_H264 == 27 && AV_CODEC_ID_AAC == 86018 && AV_SAMPLE_FMT_FLTP == 8 && AVIO_FLAG_WRITE == 2 &&
                   AV_OPT_SEARCH_CHILDREN == 1 && AVCOL_RANGE_MPEG == 1 && AVCOL_SPC_BT709 == 1 &&
                   AV_CH_LAYOUT_MONO == 4 && AV_CH_LAYOUT_STEREO == 3,
               "encoding");

// Next to one another in every version: one of them is in the row.
#define AFTER(type, field, other, bytes)                                                                               \
    _Static_assert(offsetof(type, field) == offsetof(type, other) + (bytes), #type "." #field " has moved")
AFTER(AVFormatContext, duration, start_time, 8);
AFTER(AVStream, duration, time_base, 16);
AFTER(AVStream, disposition, time_base, 32);
AFTER(AVStream, discard, time_base, 36);
AFTER(AVStream, metadata, time_base, 48);
AFTER(AVStream, avg_frame_rate, time_base, 56);
AFTER(AVCodecParameters, width, format, 28);
AFTER(AVCodecParameters, height, format, 32);
AFTER(AVFrame, color_trc, color_range, 8);
AFTER(AVFrame, colorspace, color_range, 12);
AFTER(AVHWFramesContext, sw_format, format, 4);
AFTER(AVHWFramesContext, width, format, 8);
AFTER(AVHWFramesContext, height, format, 12);
#if LIBAVUTIL_VERSION_MAJOR < 59
AFTER(AVFrame, channel_layout, sample_rate, 8);
#endif
#if LIBAVFORMAT_VERSION_MAJOR >= 61 // before, av_stream_get_side_data()
SAME(AVCodecParameters, coded_side_data, 32);
SAME(AVCodecParameters, nb_coded_side_data, 40);
SAME(AVPacketSideData, data, 0);
SAME(AVPacketSideData, size, 8);
#endif

int main(void) {
#if LIBAVUTIL_VERSION_MAJOR >= 59
    const size_t channels = offsetof(AVFrame, ch_layout) + offsetof(AVChannelLayout, nb_channels);
    const size_t storedChannels = offsetof(AVCodecParameters, ch_layout) + offsetof(AVChannelLayout, nb_channels);
#else
    const size_t channels = offsetof(AVFrame, channels);
    const size_t storedChannels = offsetof(AVCodecParameters, channels);
#endif
    printf(
        "The decoder's: {.major = %d, .util = %d, .start = %zu, .interrupt = %zu, .parameters = %zu, .timeBase = %zu, "
        ".pixelFormat = %zu, .storedChannels = %zu, .bestTime = %zu, .sampleRate = %zu, .channels = %zu, "
        ".colorRange = %zu, .gpu = %zu},\n",
        LIBAVFORMAT_VERSION_MAJOR, LIBAVUTIL_VERSION_MAJOR, offsetof(AVFormatContext, start_time),
        offsetof(AVFormatContext, interrupt_callback), offsetof(AVStream, codecpar), offsetof(AVStream, time_base),
        offsetof(AVCodecParameters, format), storedChannels, offsetof(AVFrame, best_effort_timestamp),
        offsetof(AVFrame, sample_rate), channels, offsetof(AVFrame, color_range),
        offsetof(AVCodecContext, hw_device_ctx));
    printf("The encoder's: {.major = %d, .frameRate = %zu, .gpuFrames = %zu, .gpuFormat = %zu},\n",
           LIBAVCODEC_VERSION_MAJOR, offsetof(AVCodecContext, framerate), offsetof(AVCodecContext, hw_frames_ctx),
           offsetof(AVHWFramesContext, format));
    return 0;
}
