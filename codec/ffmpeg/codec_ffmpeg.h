#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct bobine_ffmpeg bobine_ffmpeg_t;

typedef enum bobine_ffmpeg_status : int32_t {
    BOBINE_FFMPEG_OK = 0,
    BOBINE_FFMPEG_AGAIN = 1,
    BOBINE_FFMPEG_EOF = 2,
    BOBINE_FFMPEG_ERR_NOT_LOADED = 3,
    BOBINE_FFMPEG_ERR_LICENSE = 4,
    BOBINE_FFMPEG_ERR_VERSION = 5,
    BOBINE_FFMPEG_ERR_INVALID = 6,
    BOBINE_FFMPEG_ERR_UNSUPPORTED = 7,
    BOBINE_FFMPEG_ERR_CORRUPT = 8,
    BOBINE_FFMPEG_ERR_BUF_SMALL = 9,
    BOBINE_FFMPEG_ERR_INTERNAL = 10,
} bobine_ffmpeg_status_t;

enum bobine_ffmpeg_codec_kind : uint32_t {
    BOBINE_FFMPEG_CODEC_H264 = 0,
    BOBINE_FFMPEG_CODEC_AAC = 1,
    BOBINE_FFMPEG_CODEC_HEVC = 2,
    BOBINE_FFMPEG_CODEC_VP9 = 3,
    BOBINE_FFMPEG_CODEC_AV1 = 4,
    BOBINE_FFMPEG_CODEC_MJPEG = 5,
    BOBINE_FFMPEG_CODEC_MP3 = 6,
    BOBINE_FFMPEG_CODEC_VORBIS = 7,
    BOBINE_FFMPEG_CODEC_OPUS = 8,
};

enum bobine_ffmpeg_pix_fmt : uint8_t {
    BOBINE_FFMPEG_PIX_FMT_YUV420P = 0,
    BOBINE_FFMPEG_PIX_FMT_NV12 = 1,
};

enum bobine_ffmpeg_hwdec_mode : uint32_t {
    BOBINE_FFMPEG_HWDEC_OFF = 0,
    BOBINE_FFMPEG_HWDEC_AUTO = 1,
    BOBINE_FFMPEG_HWDEC_VAAPI = 2,
};

typedef struct bobine_ffmpeg_video_info {
    int64_t pts;
    uint32_t width;
    uint32_t height;
    uint32_t y_bytes;
    uint32_t u_bytes;
    uint32_t v_bytes;
    uint8_t has_pts;
    /* 0 = unspecified, 1 = BT.601, 2 = BT.709 */
    uint8_t matrix;
    /* 0 = unspecified, 1 = limited, 2 = full */
    uint8_t range;
    /* 0 = unspecified, 1 = left, 2 = center */
    uint8_t chroma;
    /* 0 = YUV420P, 1 = NV12 (UV packed into u_dst, v_bytes = 0) */
    uint8_t pix_fmt;
    /* 0 = software, 1 = VA-API */
    uint8_t hwdec_active;
    uint16_t reserved;
    uint32_t reserved2;
} bobine_ffmpeg_video_info_t;

typedef struct bobine_ffmpeg_audio_info {
    int64_t pts;
    uint32_t sample_rate;
    uint32_t frames;
    uint16_t src_channels;
    uint8_t has_pts;
    uint8_t reserved;
    uint32_t reserved2;
} bobine_ffmpeg_audio_info_t;

typedef struct bobine_ffmpeg_runtime_meta {
    uint32_t avcodec_version;
    uint32_t avutil_version;
    uint32_t avcodec_path_len;
    uint32_t avutil_path_len;
    uint32_t avcodec_license_len;
    uint32_t avutil_license_len;
} bobine_ffmpeg_runtime_meta_t;

[[nodiscard]] int32_t bobine_ffmpeg_probe_runtime(
    const uint8_t *lib_dir,
    size_t lib_dir_len,
    uint8_t *avc_path_buf,
    size_t avc_path_cap,
    uint8_t *avu_path_buf,
    size_t avu_path_cap,
    uint8_t *avc_lic_buf,
    size_t avc_lic_cap,
    uint8_t *avu_lic_buf,
    size_t avu_lic_cap,
    bobine_ffmpeg_runtime_meta_t *out_meta);

[[nodiscard]] bobine_ffmpeg_t *bobine_ffmpeg_open(
    uint32_t codec_kind,
    const uint8_t *extradata,
    size_t extradata_len,
    uint32_t width,
    uint32_t height,
    int32_t tb_num,
    int32_t tb_den,
    uint32_t sample_rate,
    uint32_t channels,
    const uint8_t *lib_dir,
    size_t lib_dir_len,
    int32_t *out_status);

[[nodiscard]] bobine_ffmpeg_t *bobine_ffmpeg_open_video_ex(
    uint32_t codec_kind,
    const uint8_t *extradata,
    size_t extradata_len,
    uint32_t width,
    uint32_t height,
    int32_t tb_num,
    int32_t tb_den,
    uint32_t hwdec_mode,
    const uint8_t *lib_dir,
    size_t lib_dir_len,
    int32_t *out_status);

[[nodiscard]] int32_t bobine_ffmpeg_send_packet(
    bobine_ffmpeg_t *handle,
    const uint8_t *data,
    size_t len,
    int64_t pts,
    int64_t dts,
    uint8_t has_pts,
    uint8_t has_dts,
    uint8_t is_keyframe);

[[nodiscard]] int32_t bobine_ffmpeg_send_drain(bobine_ffmpeg_t *handle);

[[nodiscard]] int32_t bobine_ffmpeg_receive_video(
    bobine_ffmpeg_t *handle,
    uint8_t *y_dst,
    size_t y_cap,
    uint8_t *u_dst,
    size_t u_cap,
    uint8_t *v_dst,
    size_t v_cap,
    bobine_ffmpeg_video_info_t *out_info);

[[nodiscard]] int32_t bobine_ffmpeg_receive_audio_f32(
    bobine_ffmpeg_t *handle,
    float *dst,
    size_t dst_cap_floats,
    bobine_ffmpeg_audio_info_t *out_info);

[[nodiscard]] int32_t bobine_ffmpeg_flush(bobine_ffmpeg_t *handle);

void bobine_ffmpeg_close(bobine_ffmpeg_t *handle);

#ifdef __cplusplus
}
#endif
