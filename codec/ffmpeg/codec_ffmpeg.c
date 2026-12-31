#define _GNU_SOURCE
#define _POSIX_C_SOURCE 200809L

#include "codec_ffmpeg.h"

#include <dlfcn.h>
#include <errno.h>
#include <limits.h>

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wconversion"
#pragma clang diagnostic ignored "-Wsign-conversion"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#endif

#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
#include <libavutil/buffer.h>
#include <libavutil/channel_layout.h>
#include <libavutil/error.h>
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
#include <libavutil/mem.h>
#include <libavutil/pixfmt.h>
#include <libavutil/samplefmt.h>

#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include <link.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define BOBINE_FFMPEG_PATH_MAX 4096u
#define BOBINE_FFMPEG_MAX_EXTRADATA (16u * 1024u * 1024u)
#define BOBINE_FFMPEG_MAX_PACKET (32u * 1024u * 1024u)
#define BOBINE_FFMPEG_MAX_DIM 8192u
#define BOBINE_FFMPEG_MAX_SAMPLE_RATE 768000u
#define BOBINE_FFMPEG_MAX_CHANNELS 64u
#define BOBINE_FFMPEG_MAX_REPLAY_PACKETS 64u
#define BOBINE_FFMPEG_MAX_REPLAY_BYTES (8u * 1024u * 1024u)

static_assert(LIBAVCODEC_VERSION_MAJOR == 62, "expected FFmpeg 8.0.1 libavcodec major 62");
static_assert(LIBAVUTIL_VERSION_MAJOR == 60, "expected FFmpeg 8.0.1 libavutil major 60");
static_assert(AV_INPUT_BUFFER_PADDING_SIZE == 64, "expected FFmpeg 64-byte packet padding");
static_assert(sizeof(void *) == sizeof(void (*)(void)), "expected POSIX dlsym function pointer size");
static_assert(sizeof(bobine_ffmpeg_status_t) == 4u, "status enum must match Blood i32");

static_assert(sizeof(bobine_ffmpeg_video_info_t) == 40u, "video info size must match Blood");
static_assert(_Alignof(bobine_ffmpeg_video_info_t) == 8u, "video info alignment must match Blood");
static_assert(offsetof(bobine_ffmpeg_video_info_t, pts) == 0u, "video info pts offset");
static_assert(offsetof(bobine_ffmpeg_video_info_t, width) == 8u, "video info width offset");
static_assert(offsetof(bobine_ffmpeg_video_info_t, height) == 12u, "video info height offset");
static_assert(offsetof(bobine_ffmpeg_video_info_t, y_bytes) == 16u, "video info y_bytes offset");
static_assert(offsetof(bobine_ffmpeg_video_info_t, u_bytes) == 20u, "video info u_bytes offset");
static_assert(offsetof(bobine_ffmpeg_video_info_t, v_bytes) == 24u, "video info v_bytes offset");
static_assert(offsetof(bobine_ffmpeg_video_info_t, has_pts) == 28u, "video info has_pts offset");
static_assert(offsetof(bobine_ffmpeg_video_info_t, matrix) == 29u, "video info matrix offset");
static_assert(offsetof(bobine_ffmpeg_video_info_t, range) == 30u, "video info range offset");
static_assert(offsetof(bobine_ffmpeg_video_info_t, chroma) == 31u, "video info chroma offset");
static_assert(offsetof(bobine_ffmpeg_video_info_t, pix_fmt) == 32u, "video info pix_fmt offset");
static_assert(offsetof(bobine_ffmpeg_video_info_t, hwdec_active) == 33u, "video info hwdec_active offset");
static_assert(offsetof(bobine_ffmpeg_video_info_t, reserved) == 34u, "video info reserved offset");
static_assert(offsetof(bobine_ffmpeg_video_info_t, reserved2) == 36u, "video info reserved2 offset");

static_assert(sizeof(bobine_ffmpeg_audio_info_t) == 24u, "audio info size must match Blood");
static_assert(_Alignof(bobine_ffmpeg_audio_info_t) == 8u, "audio info alignment must match Blood");
static_assert(offsetof(bobine_ffmpeg_audio_info_t, pts) == 0u, "audio info pts offset");
static_assert(offsetof(bobine_ffmpeg_audio_info_t, sample_rate) == 8u, "audio info sample_rate offset");
static_assert(offsetof(bobine_ffmpeg_audio_info_t, frames) == 12u, "audio info frames offset");
static_assert(offsetof(bobine_ffmpeg_audio_info_t, src_channels) == 16u, "audio info src_channels offset");
static_assert(offsetof(bobine_ffmpeg_audio_info_t, has_pts) == 18u, "audio info has_pts offset");
static_assert(offsetof(bobine_ffmpeg_audio_info_t, reserved) == 19u, "audio info reserved offset");
static_assert(offsetof(bobine_ffmpeg_audio_info_t, reserved2) == 20u, "audio info reserved2 offset");

static_assert(sizeof(bobine_ffmpeg_runtime_meta_t) == 24u, "runtime meta size must match Blood");
static_assert(_Alignof(bobine_ffmpeg_runtime_meta_t) == 4u, "runtime meta alignment must match Blood");
static_assert(offsetof(bobine_ffmpeg_runtime_meta_t, avcodec_version) == 0u, "runtime meta avcodec_version offset");
static_assert(offsetof(bobine_ffmpeg_runtime_meta_t, avutil_version) == 4u, "runtime meta avutil_version offset");
static_assert(offsetof(bobine_ffmpeg_runtime_meta_t, avcodec_path_len) == 8u, "runtime meta avcodec_path_len offset");
static_assert(offsetof(bobine_ffmpeg_runtime_meta_t, avutil_path_len) == 12u, "runtime meta avutil_path_len offset");
static_assert(offsetof(bobine_ffmpeg_runtime_meta_t, avcodec_license_len) == 16u, "runtime meta avcodec_license_len offset");
static_assert(offsetof(bobine_ffmpeg_runtime_meta_t, avutil_license_len) == 20u, "runtime meta avutil_license_len offset");

typedef struct bobine_ffmpeg_libs {
    void *avutil_so;
    void *avcodec_so;

    unsigned (*avutil_version)(void);
    const char *(*avutil_license)(void);
    void *(*av_malloc)(size_t);
    void (*av_free)(void *);
    AVFrame *(*av_frame_alloc)(void);
    void (*av_frame_free)(AVFrame **);
    void (*av_frame_unref)(AVFrame *);
    void (*av_channel_layout_default)(AVChannelLayout *, int);
    void (*av_channel_layout_uninit)(AVChannelLayout *);

    // Optional VA-API hwaccel symbols; absent on builds without hwcontext support.
    bool has_hwdec;
    int (*av_hwdevice_ctx_create)(AVBufferRef **, enum AVHWDeviceType, const char *, AVDictionary *, int);
    int (*av_hwframe_transfer_data)(AVFrame *, const AVFrame *, int);
    AVBufferRef *(*av_buffer_ref)(const AVBufferRef *);
    void (*av_buffer_unref)(AVBufferRef **);

    unsigned (*avcodec_version)(void);
    const char *(*avcodec_license)(void);
    const AVCodec *(*avcodec_find_decoder)(enum AVCodecID);
    const AVCodec *(*avcodec_find_decoder_by_name)(const char *);
    AVCodecContext *(*avcodec_alloc_context3)(const AVCodec *);
    int (*avcodec_open2)(AVCodecContext *, const AVCodec *, AVDictionary **);
    void (*avcodec_free_context)(AVCodecContext **);
    int (*avcodec_send_packet)(AVCodecContext *, const AVPacket *);
    int (*avcodec_receive_frame)(AVCodecContext *, AVFrame *);
    void (*avcodec_flush_buffers)(AVCodecContext *);
    AVPacket *(*av_packet_alloc)(void);
    void (*av_packet_free)(AVPacket **);
    void (*av_packet_unref)(AVPacket *);
    int (*av_new_packet)(AVPacket *, int);
} bobine_ffmpeg_libs_t;

typedef struct bobine_replay_pkt {
    uint8_t *data;
    size_t len;
    int64_t pts;
    int64_t dts;
    uint64_t gop_id;
    uint8_t has_pts;
    uint8_t has_dts;
    uint8_t is_keyframe;
    uint8_t is_closed_anchor;
} bobine_replay_pkt_t;

typedef struct bobine_param_nal {
    uint8_t *data;
    size_t len;
} bobine_param_nal_t;

static constexpr size_t BOBINE_FFMPEG_MAX_PARAM_NALS = 64u;
static constexpr size_t BOBINE_FFMPEG_MAX_PARAM_BYTES = 65536u;

struct bobine_ffmpeg {
    bobine_ffmpeg_libs_t libs;
    AVCodecContext *ctx;
    AVPacket *pkt;
    AVFrame *frame;
    AVFrame *sw_frame;
    AVBufferRef *hw_device_ctx;
    uint32_t codec_kind;
    uint32_t hwdec_mode;
    uint32_t width;
    uint32_t height;
    int32_t tb_num;
    int32_t tb_den;
    uint8_t *extradata_copy;
    size_t extradata_len;
    bool has_pending_frame;
    bool has_sw_frame;
    bool hwdec_ctx_active;
    bool vaapi_rejected;
    bool can_fallback;
    uint64_t next_gop_id;
    bool current_gop_has_packets;
    uint64_t active_emitted_gop;
    size_t active_emitted_gop_frames;
    bool active_emitted_gop_has_pts;
    int64_t active_emitted_gop_max_pts;
    size_t active_emitted_gop_max_pts_count;
    bool active_emitted_gop_had_no_pts;
    bool active_emitted_gop_pts_non_monotonic;
    bool opaque_tracking_broken;
    bool emitted_any_hw_frame;
    size_t fallback_skip_frames;
    bool drain_pending_before_fallback;
    bobine_replay_pkt_t *replay_pkts;
    size_t replay_count;
    size_t replay_cap;
    size_t replay_bytes;
    size_t replay_read_idx;
    bool replay_overflow;
    uint64_t overflow_max_gop;
    bool replay_barrier_active;
    uint64_t replay_barrier_gop;
    bool replay_eof_pending;
    bool replay_param_pkt_pending;
    bool replaying_sw;
    bobine_param_nal_t pruned_param_nals[BOBINE_FFMPEG_MAX_PARAM_NALS];
    size_t pruned_param_nal_count;
    size_t pruned_param_nal_bytes;
    bool pruned_param_nals_overflow;
};

static bool starts_with(const char *text, const char *prefix) {
    if (text == nullptr || prefix == nullptr) {
        return false;
    }
    size_t prefix_len = strlen(prefix);
    return strncmp(text, prefix, prefix_len) == 0;
}

static char ascii_lower(char c) {
    if (c >= 'A' && c <= 'Z') {
        return (char) (c - 'A' + 'a');
    }
    return c;
}

static bool contains_ascii_case_insensitive(const char *haystack, const char *needle) {
    if (haystack == nullptr || needle == nullptr) {
        return false;
    }
    size_t needle_len = strlen(needle);
    if (needle_len == 0u) {
        return true;
    }
    size_t haystack_len = strlen(haystack);
    if (needle_len > haystack_len) {
        return false;
    }
    for (size_t i = 0u; i + needle_len <= haystack_len; i += 1u) {
        size_t matched = 0u;
        while (matched < needle_len
            && ascii_lower(haystack[i + matched]) == ascii_lower(needle[matched])) {
            matched += 1u;
        }
        if (matched == needle_len) {
            return true;
        }
    }
    return false;
}

static bool license_is_approved(const char *license, const char *prefix) {
    if (license == nullptr) {
        return false;
    }
    // FFmpeg 8 returns the bare license text; accept the owner-prefixed form too.
    if (!starts_with(license, "LGPL version 2.1") && !starts_with(license, prefix)) {
        return false;
    }
    if (contains_ascii_case_insensitive(license, "nonfree")) {
        return false;
    }
    if (contains_ascii_case_insensitive(license, "version 3")) {
        return false;
    }
    return true;
}

static bool is_disallowed_system_path(const char *path) {
    if (path == nullptr || path[0] == '\0') {
        return true;
    }
    static const char *const exact[] = {
        "/usr/lib",
        "/usr/lib64",
        "/lib",
        "/lib64",
    };
    static const char *const prefixes[] = {
        "/usr/lib/",
        "/usr/lib64/",
        "/lib/",
        "/lib64/",
    };
    for (size_t i = 0u; i < sizeof exact / sizeof exact[0]; i += 1u) {
        if (strcmp(path, exact[i]) == 0) {
            return true;
        }
    }
    for (size_t i = 0u; i < sizeof prefixes / sizeof prefixes[0]; i += 1u) {
        if (starts_with(path, prefixes[i])) {
            return true;
        }
    }
    return false;
}

static bool join_path(char *out, size_t cap, const char *dir, const char *name) {
    size_t dir_len = strlen(dir);
    size_t name_len = strlen(name);
    bool needs_separator = dir_len > 0u && dir[dir_len - 1u] != '/';
    size_t total = dir_len + (needs_separator ? 1u : 0u) + name_len;
    if (total + 1u > cap) {
        return false;
    }
    memcpy(out, dir, dir_len);
    size_t at = dir_len;
    if (needs_separator) {
        out[at] = '/';
        at += 1u;
    }
    memcpy(out + at, name, name_len);
    out[at + name_len] = '\0';
    return true;
}

static void copy_optional_path(char *dst, size_t cap, const char *src) {
    if (dst == nullptr || cap == 0u || src == nullptr) {
        return;
    }
    size_t len = strlen(src);
    if (len + 1u > cap) {
        return;
    }
    memcpy(dst, src, len + 1u);
}

static bool resolve_symbol(void *handle, const char *name, void *out_fn, size_t out_size) {
    if (handle == nullptr || name == nullptr || out_fn == nullptr || out_size != sizeof(void *)) {
        return false;
    }
    void *symbol = dlsym(handle, name);
    if (symbol == nullptr) {
        return false;
    }
    memcpy(out_fn, &symbol, out_size);
    return true;
}

static bool resolve_symbols(bobine_ffmpeg_libs_t *libs) {
    void *util = libs->avutil_so;
    void *codec = libs->avcodec_so;
    bool ok = resolve_symbol(util, "avutil_version", &libs->avutil_version, sizeof libs->avutil_version)
        && resolve_symbol(util, "avutil_license", &libs->avutil_license, sizeof libs->avutil_license)
        && resolve_symbol(util, "av_malloc", &libs->av_malloc, sizeof libs->av_malloc)
        && resolve_symbol(util, "av_free", &libs->av_free, sizeof libs->av_free)
        && resolve_symbol(util, "av_frame_alloc", &libs->av_frame_alloc, sizeof libs->av_frame_alloc)
        && resolve_symbol(util, "av_frame_free", &libs->av_frame_free, sizeof libs->av_frame_free)
        && resolve_symbol(util, "av_frame_unref", &libs->av_frame_unref, sizeof libs->av_frame_unref)
        && resolve_symbol(util, "av_channel_layout_default", &libs->av_channel_layout_default, sizeof libs->av_channel_layout_default)
        && resolve_symbol(util, "av_channel_layout_uninit", &libs->av_channel_layout_uninit, sizeof libs->av_channel_layout_uninit)
        && resolve_symbol(codec, "avcodec_version", &libs->avcodec_version, sizeof libs->avcodec_version)
        && resolve_symbol(codec, "avcodec_license", &libs->avcodec_license, sizeof libs->avcodec_license)
        && resolve_symbol(codec, "avcodec_find_decoder", &libs->avcodec_find_decoder, sizeof libs->avcodec_find_decoder)
        && resolve_symbol(codec, "avcodec_find_decoder_by_name", &libs->avcodec_find_decoder_by_name, sizeof libs->avcodec_find_decoder_by_name)
        && resolve_symbol(codec, "avcodec_alloc_context3", &libs->avcodec_alloc_context3, sizeof libs->avcodec_alloc_context3)
        && resolve_symbol(codec, "avcodec_open2", &libs->avcodec_open2, sizeof libs->avcodec_open2)
        && resolve_symbol(codec, "avcodec_free_context", &libs->avcodec_free_context, sizeof libs->avcodec_free_context)
        && resolve_symbol(codec, "avcodec_send_packet", &libs->avcodec_send_packet, sizeof libs->avcodec_send_packet)
        && resolve_symbol(codec, "avcodec_receive_frame", &libs->avcodec_receive_frame, sizeof libs->avcodec_receive_frame)
        && resolve_symbol(codec, "avcodec_flush_buffers", &libs->avcodec_flush_buffers, sizeof libs->avcodec_flush_buffers)
        && resolve_symbol(codec, "av_packet_alloc", &libs->av_packet_alloc, sizeof libs->av_packet_alloc)
        && resolve_symbol(codec, "av_packet_free", &libs->av_packet_free, sizeof libs->av_packet_free)
        && resolve_symbol(codec, "av_packet_unref", &libs->av_packet_unref, sizeof libs->av_packet_unref)
        && resolve_symbol(codec, "av_new_packet", &libs->av_new_packet, sizeof libs->av_new_packet);
    if (!ok) {
        return false;
    }
    libs->has_hwdec =
        resolve_symbol(util, "av_hwdevice_ctx_create", &libs->av_hwdevice_ctx_create, sizeof libs->av_hwdevice_ctx_create)
        && resolve_symbol(util, "av_hwframe_transfer_data", &libs->av_hwframe_transfer_data, sizeof libs->av_hwframe_transfer_data)
        && resolve_symbol(util, "av_buffer_ref", &libs->av_buffer_ref, sizeof libs->av_buffer_ref)
        && resolve_symbol(util, "av_buffer_unref", &libs->av_buffer_unref, sizeof libs->av_buffer_unref);
    return true;
}

static void libs_close(bobine_ffmpeg_libs_t *libs) {
    if (libs == nullptr) {
        return;
    }
    if (libs->avcodec_so != nullptr) {
        dlclose(libs->avcodec_so);
        libs->avcodec_so = nullptr;
    }
    if (libs->avutil_so != nullptr) {
        dlclose(libs->avutil_so);
        libs->avutil_so = nullptr;
    }
}

static bool resolve_loaded_path(void *handle, void *symbol_address, char *out, size_t out_cap) {
    if (handle == nullptr || symbol_address == nullptr || out == nullptr || out_cap < 2u) {
        return false;
    }
    struct link_map *mapping = nullptr;
    if (dlinfo(handle, RTLD_DI_LINKMAP, &mapping) != 0
        || mapping == nullptr
        || mapping->l_name == nullptr
        || mapping->l_name[0] == '\0') {
        return false;
    }
    char link_path[BOBINE_FFMPEG_PATH_MAX];
    if (realpath(mapping->l_name, link_path) == nullptr) {
        return false;
    }

    Dl_info info = {0};
    if (dladdr(symbol_address, &info) == 0
        || info.dli_fname == nullptr
        || info.dli_fname[0] == '\0') {
        return false;
    }
    char symbol_path[BOBINE_FFMPEG_PATH_MAX];
    if (realpath(info.dli_fname, symbol_path) == nullptr) {
        return false;
    }

    // A preloaded system library can satisfy symbols even when dlopen targeted our path.
    if (strcmp(link_path, symbol_path) != 0) {
        return false;
    }
    size_t len = strlen(link_path);
    if (len + 1u > out_cap) {
        return false;
    }
    memcpy(out, link_path, len + 1u);
    return true;
}

static bool path_is_inside_dir(const char *path, const char *canonical_dir) {
    if (path == nullptr || canonical_dir == nullptr) {
        return false;
    }
    size_t dir_len = strlen(canonical_dir);
    if (dir_len == 0u || strncmp(path, canonical_dir, dir_len) != 0) {
        return false;
    }
    if (canonical_dir[dir_len - 1u] == '/') {
        return path[dir_len] != '\0';
    }
    return path[dir_len] == '/';
}

static bool symbol_resolves_to_path(void *symbol, const char *expected_path) {
    if (symbol == nullptr || expected_path == nullptr) {
        return false;
    }
    Dl_info info = {0};
    if (dladdr(symbol, &info) == 0
        || info.dli_fname == nullptr
        || info.dli_fname[0] == '\0') {
        return false;
    }
    char symbol_path[BOBINE_FFMPEG_PATH_MAX];
    if (realpath(info.dli_fname, symbol_path) == nullptr) {
        return false;
    }
    return strcmp(symbol_path, expected_path) == 0;
}

static bool codec_binds_expected_avutil(void *codec_handle, const char *resolved_avutil) {
    static const char *const symbols[] = {
        "avutil_version",
        "avutil_license",
        "av_malloc",
    };
    for (size_t i = 0u; i < sizeof symbols / sizeof symbols[0]; i += 1u) {
        void *symbol = dlsym(codec_handle, symbols[i]);
        if (!symbol_resolves_to_path(symbol, resolved_avutil)) {
            return false;
        }
    }
    return true;
}

static bool global_symbol_matches_path(const char *name, const char *expected_path) {
    void *symbol = dlsym(RTLD_DEFAULT, name);
    if (symbol == nullptr) {
        return true;
    }
    return symbol_resolves_to_path(symbol, expected_path);
}

static bool is_forbidden_gpl_soname(const char *name) {
    static const char *const forbidden[] = {
        "libx264.so",
        "libx265.so",
        "libfdk-aac.so",
        "libxvidcore.so",
        "libpostproc.so",
    };
    for (size_t i = 0u; i < sizeof forbidden / sizeof forbidden[0]; i += 1u) {
        if (starts_with(name, forbidden[i])) {
            return true;
        }
    }
    return false;
}

static int audit_loaded_object_cb(struct dl_phdr_info *info, size_t size, void *data) {
    (void) size;
    bool *ok = (bool *) data;
    if (info == nullptr || info->dlpi_name == nullptr || info->dlpi_name[0] == '\0') {
        return 0;
    }
    const char *path = info->dlpi_name;
    const char *slash = strrchr(path, '/');
    const char *base = slash != nullptr ? slash + 1 : path;
    if (is_forbidden_gpl_soname(base)) {
        *ok = false;
        return 1;
    }
    if (starts_with(base, "libdav1d.so")
        || starts_with(base, "libopus.so")
        || starts_with(base, "libva.so")
        || starts_with(base, "libva-drm.so")
        || starts_with(base, "libdrm.so")) {
        char resolved[BOBINE_FFMPEG_PATH_MAX];
        if (realpath(path, resolved) == nullptr || access(resolved, R_OK) != 0) {
            *ok = false;
            return 1;
        }
    }
    return 0;
}

// Confirm no forbidden GPL codec libraries are loaded and external decoders resolve to readable paths.
static bool loaded_deps_audit_ok(void) {
    bool ok = true;
    (void) dl_iterate_phdr(audit_loaded_object_cb, &ok);
    return ok;
}

static bool load_libs_from_dir(
    const char *dir,
    bobine_ffmpeg_libs_t *out,
    char *avc_path_out,
    char *avu_path_out,
    int32_t *out_status) {
    *out_status = BOBINE_FFMPEG_ERR_NOT_LOADED;

    char canonical_dir[BOBINE_FFMPEG_PATH_MAX];
    if (realpath(dir, canonical_dir) == nullptr) {
        return false;
    }

    char avutil_path[BOBINE_FFMPEG_PATH_MAX];
    char avcodec_path[BOBINE_FFMPEG_PATH_MAX];
    if (!join_path(avutil_path, sizeof avutil_path, canonical_dir, "libavutil.so.60")
        || !join_path(avcodec_path, sizeof avcodec_path, canonical_dir, "libavcodec.so.62")) {
        *out_status = BOBINE_FFMPEG_ERR_INVALID;
        return false;
    }

    void *util_handle = dlopen(avutil_path, RTLD_NOW | RTLD_LOCAL);
    if (util_handle == nullptr) {
        return false;
    }
    void *codec_handle = dlopen(avcodec_path, RTLD_NOW | RTLD_LOCAL);
    if (codec_handle == nullptr) {
        dlclose(util_handle);
        return false;
    }

    bobine_ffmpeg_libs_t libs = {0};
    libs.avutil_so = util_handle;
    libs.avcodec_so = codec_handle;

    if (!resolve_symbols(&libs)) {
        libs_close(&libs);
        *out_status = BOBINE_FFMPEG_ERR_VERSION;
        return false;
    }

    unsigned avutil_version = libs.avutil_version();
    unsigned avcodec_version = libs.avcodec_version();
    if ((avutil_version >> 16) != 60u || (avcodec_version >> 16) != 62u) {
        libs_close(&libs);
        *out_status = BOBINE_FFMPEG_ERR_VERSION;
        return false;
    }

    const char *avutil_license = libs.avutil_license();
    const char *avcodec_license = libs.avcodec_license();
    if (!license_is_approved(avutil_license, "libavutil license: LGPL version 2.1")
        || !license_is_approved(avcodec_license, "libavcodec license: LGPL version 2.1")) {
        libs_close(&libs);
        *out_status = BOBINE_FFMPEG_ERR_LICENSE;
        return false;
    }

    void *avcodec_license_addr = nullptr;
    void *avutil_license_addr = nullptr;
    memcpy(&avcodec_license_addr, &libs.avcodec_license, sizeof avcodec_license_addr);
    memcpy(&avutil_license_addr, &libs.avutil_license, sizeof avutil_license_addr);

    char resolved_avcodec[BOBINE_FFMPEG_PATH_MAX];
    char resolved_avutil[BOBINE_FFMPEG_PATH_MAX];
    bool paths_ok =
        resolve_loaded_path(codec_handle, avcodec_license_addr, resolved_avcodec, sizeof resolved_avcodec)
        && resolve_loaded_path(util_handle, avutil_license_addr, resolved_avutil, sizeof resolved_avutil);
    if (!paths_ok
        || is_disallowed_system_path(resolved_avcodec)
        || is_disallowed_system_path(resolved_avutil)
        || !path_is_inside_dir(resolved_avcodec, canonical_dir)
        || !path_is_inside_dir(resolved_avutil, canonical_dir)) {
        libs_close(&libs);
        *out_status = BOBINE_FFMPEG_ERR_LICENSE;
        return false;
    }

    // Verify libavcodec actually bound libavutil symbols to our resolved libavutil,
    // no global-scope FFmpeg symbols shadow local handles, and loaded deps pass audit.
    if (!codec_binds_expected_avutil(codec_handle, resolved_avutil)
        || !global_symbol_matches_path("avutil_version", resolved_avutil)
        || !global_symbol_matches_path("av_malloc", resolved_avutil)
        || !global_symbol_matches_path("avcodec_version", resolved_avcodec)
        || !loaded_deps_audit_ok()) {
        libs_close(&libs);
        *out_status = BOBINE_FFMPEG_ERR_LICENSE;
        return false;
    }

    copy_optional_path(avc_path_out, BOBINE_FFMPEG_PATH_MAX, resolved_avcodec);
    copy_optional_path(avu_path_out, BOBINE_FFMPEG_PATH_MAX, resolved_avutil);
    *out = libs;
    *out_status = BOBINE_FFMPEG_OK;
    return true;
}

static bool try_explicit_dir(
    const char *dir_raw,
    bobine_ffmpeg_libs_t *out,
    char *avc_path_out,
    char *avu_path_out,
    int32_t *out_status) {
    // Reject system library directories before realpath so absent paths still fail as license errors.
    if (is_disallowed_system_path(dir_raw)) {
        *out_status = BOBINE_FFMPEG_ERR_LICENSE;
        return false;
    }
    char canonical[BOBINE_FFMPEG_PATH_MAX];
    if (realpath(dir_raw, canonical) == nullptr) {
        *out_status = BOBINE_FFMPEG_ERR_NOT_LOADED;
        return false;
    }
    // Also reject system paths reached through symlinks before opening.
    if (is_disallowed_system_path(canonical)) {
        *out_status = BOBINE_FFMPEG_ERR_LICENSE;
        return false;
    }
    return load_libs_from_dir(canonical, out, avc_path_out, avu_path_out, out_status);
}

static int32_t try_auto_candidate(
    const char *candidate,
    bobine_ffmpeg_libs_t *out,
    char *avc_path_out,
    char *avu_path_out) {
    char canonical[BOBINE_FFMPEG_PATH_MAX];
    if (realpath(candidate, canonical) == nullptr) {
        return BOBINE_FFMPEG_ERR_NOT_LOADED;
    }
    if (is_disallowed_system_path(canonical)) {
        return BOBINE_FFMPEG_ERR_NOT_LOADED;
    }
    int32_t status = BOBINE_FFMPEG_ERR_NOT_LOADED;
    if (load_libs_from_dir(canonical, out, avc_path_out, avu_path_out, &status)) {
        return BOBINE_FFMPEG_OK;
    }
    return status;
}

static bool libs_open(
    const uint8_t *lib_dir,
    size_t lib_dir_len,
    bobine_ffmpeg_libs_t *out,
    char *avc_path_out,
    char *avu_path_out,
    int32_t *out_status) {
    *out_status = BOBINE_FFMPEG_ERR_NOT_LOADED;

    if (lib_dir_len > 0u) {
        if (lib_dir == nullptr || lib_dir_len >= BOBINE_FFMPEG_PATH_MAX) {
            *out_status = BOBINE_FFMPEG_ERR_INVALID;
            return false;
        }
        char raw[BOBINE_FFMPEG_PATH_MAX];
        for (size_t i = 0u; i < lib_dir_len; i += 1u) {
            if (lib_dir[i] == 0u) {
                *out_status = BOBINE_FFMPEG_ERR_INVALID;
                return false;
            }
        }
        memcpy(raw, lib_dir, lib_dir_len);
        raw[lib_dir_len] = '\0';
        return try_explicit_dir(raw, out, avc_path_out, avu_path_out, out_status);
    }

    const char *env_dir = getenv("BOBINE_FFMPEG_LIB_DIR");
    if (env_dir != nullptr && env_dir[0] != '\0') {
        if (strlen(env_dir) >= BOBINE_FFMPEG_PATH_MAX) {
            *out_status = BOBINE_FFMPEG_ERR_INVALID;
            return false;
        }
        // An explicit environment override must fail closed; never fall back to <exe_dir>/lib.
        return try_explicit_dir(env_dir, out, avc_path_out, avu_path_out, out_status);
    }

    char exe_path[BOBINE_FFMPEG_PATH_MAX];
    ssize_t exe_len = readlink("/proc/self/exe", exe_path, sizeof exe_path - 1u);
    if (exe_len > 0) {
        exe_path[(size_t) exe_len] = '\0';
        char *slash = strrchr(exe_path, '/');
        if (slash != nullptr) {
            if (slash == exe_path) {
                slash[1] = '\0';
            } else {
                *slash = '\0';
            }
            char candidate[BOBINE_FFMPEG_PATH_MAX];
            if (join_path(candidate, sizeof candidate, exe_path, "lib")) {
                int32_t status = try_auto_candidate(candidate, out, avc_path_out, avu_path_out);
                if (status == BOBINE_FFMPEG_OK) {
                    *out_status = BOBINE_FFMPEG_OK;
                    return true;
                }
                if (status != BOBINE_FFMPEG_ERR_NOT_LOADED) {
                    *out_status = status;
                    return false;
                }
            }
            if (join_path(candidate, sizeof candidate, exe_path, "../lib")) {
                int32_t status = try_auto_candidate(candidate, out, avc_path_out, avu_path_out);
                if (status == BOBINE_FFMPEG_OK) {
                    *out_status = BOBINE_FFMPEG_OK;
                    return true;
                }
                if (status != BOBINE_FFMPEG_ERR_NOT_LOADED) {
                    *out_status = status;
                    return false;
                }
            }
        }
    }

#ifdef BOBINE_FFMPEG_DEFAULT_LIB_DIR
    const char *default_dir = BOBINE_FFMPEG_DEFAULT_LIB_DIR;
    if (default_dir[0] != '\0') {
        int32_t status = try_auto_candidate(default_dir, out, avc_path_out, avu_path_out);
        if (status == BOBINE_FFMPEG_OK) {
            *out_status = BOBINE_FFMPEG_OK;
            return true;
        }
        if (status != BOBINE_FFMPEG_ERR_NOT_LOADED) {
            *out_status = status;
            return false;
        }
    }
#endif

    *out_status = BOBINE_FFMPEG_ERR_NOT_LOADED;
    return false;
}

static int32_t record_string(
    const char *src,
    uint8_t *dst,
    size_t cap,
    uint32_t *out_len,
    bool *fits) {
    if (src == nullptr || out_len == nullptr || fits == nullptr) {
        return BOBINE_FFMPEG_ERR_INTERNAL;
    }
    size_t src_len = strlen(src);
    if (src_len >= (size_t) UINT32_MAX) {
        return BOBINE_FFMPEG_ERR_INTERNAL;
    }
    uint32_t needed = (uint32_t) src_len + 1u;
    if ((size_t) needed > cap || dst == nullptr) {
        *out_len = needed;
        *fits = false;
        return BOBINE_FFMPEG_OK;
    }
    memcpy(dst, src, src_len + 1u);
    *out_len = needed;
    return BOBINE_FFMPEG_OK;
}

int32_t bobine_ffmpeg_probe_runtime(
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
    bobine_ffmpeg_runtime_meta_t *out_meta) {
    if (out_meta == nullptr) {
        return BOBINE_FFMPEG_ERR_INVALID;
    }
    *out_meta = (bobine_ffmpeg_runtime_meta_t) {0};
    if (lib_dir_len > 0u && lib_dir == nullptr) {
        return BOBINE_FFMPEG_ERR_INVALID;
    }

    bobine_ffmpeg_libs_t libs = {0};
    char avcodec_path[BOBINE_FFMPEG_PATH_MAX];
    char avutil_path[BOBINE_FFMPEG_PATH_MAX];
    int32_t status = BOBINE_FFMPEG_ERR_NOT_LOADED;
    if (!libs_open(lib_dir, lib_dir_len, &libs, avcodec_path, avutil_path, &status)) {
        return status;
    }

    const char *avcodec_license = libs.avcodec_license();
    const char *avutil_license = libs.avutil_license();
    if (avcodec_license == nullptr || avutil_license == nullptr) {
        libs_close(&libs);
        return BOBINE_FFMPEG_ERR_LICENSE;
    }

    out_meta->avcodec_version = (uint32_t) libs.avcodec_version();
    out_meta->avutil_version = (uint32_t) libs.avutil_version();

    bool all_fit = true;
    int32_t rc = record_string(avcodec_path, avc_path_buf, avc_path_cap, &out_meta->avcodec_path_len, &all_fit);
    if (rc == BOBINE_FFMPEG_OK) {
        rc = record_string(avutil_path, avu_path_buf, avu_path_cap, &out_meta->avutil_path_len, &all_fit);
    }
    if (rc == BOBINE_FFMPEG_OK) {
        rc = record_string(avcodec_license, avc_lic_buf, avc_lic_cap, &out_meta->avcodec_license_len, &all_fit);
    }
    if (rc == BOBINE_FFMPEG_OK) {
        rc = record_string(avutil_license, avu_lic_buf, avu_lic_cap, &out_meta->avutil_license_len, &all_fit);
    }

    libs_close(&libs);
    if (rc != BOBINE_FFMPEG_OK) {
        return rc;
    }
    if (!all_fit) {
        return BOBINE_FFMPEG_ERR_BUF_SMALL;
    }
    return BOBINE_FFMPEG_OK;
}

static int32_t map_send_result_for(const bobine_ffmpeg_t *h, int rc) {
    if (rc == 0) {
        return BOBINE_FFMPEG_OK;
    }
    if (rc == AVERROR(EAGAIN)) {
        return BOBINE_FFMPEG_AGAIN;
    }
    if (rc == AVERROR_EOF) {
        return BOBINE_FFMPEG_EOF;
    }
    if (rc == AVERROR(ENOSYS)) {
        return BOBINE_FFMPEG_ERR_UNSUPPORTED;
    }
    if (h != nullptr
        && h->hwdec_mode == BOBINE_FFMPEG_HWDEC_VAAPI
        && h->vaapi_rejected) {
        return BOBINE_FFMPEG_ERR_UNSUPPORTED;
    }
    if (rc == AVERROR_INVALIDDATA) {
        return BOBINE_FFMPEG_ERR_CORRUPT;
    }
    return BOBINE_FFMPEG_ERR_INTERNAL;
}

static bool is_video_codec(uint32_t kind) {
    return kind == BOBINE_FFMPEG_CODEC_H264
        || kind == BOBINE_FFMPEG_CODEC_HEVC
        || kind == BOBINE_FFMPEG_CODEC_VP9
        || kind == BOBINE_FFMPEG_CODEC_AV1
        || kind == BOBINE_FFMPEG_CODEC_MJPEG;
}

static bool is_audio_codec(uint32_t kind) {
    return kind == BOBINE_FFMPEG_CODEC_AAC
        || kind == BOBINE_FFMPEG_CODEC_MP3
        || kind == BOBINE_FFMPEG_CODEC_VORBIS
        || kind == BOBINE_FFMPEG_CODEC_OPUS;
}

static const AVCodec *find_decoder_for_kind(
    const bobine_ffmpeg_libs_t *libs,
    uint32_t kind,
    bool prefer_hw_av1) {
    switch (kind) {
        case BOBINE_FFMPEG_CODEC_H264:
            return libs->avcodec_find_decoder(AV_CODEC_ID_H264);
        case BOBINE_FFMPEG_CODEC_HEVC:
            return libs->avcodec_find_decoder(AV_CODEC_ID_HEVC);
        case BOBINE_FFMPEG_CODEC_VP9:
            return libs->avcodec_find_decoder(AV_CODEC_ID_VP9);
        case BOBINE_FFMPEG_CODEC_AV1: {
            // Native av1 attaches to av1_vaapi; software fallback uses libdav1d.
            if (prefer_hw_av1) {
                const AVCodec *hw_dec = libs->avcodec_find_decoder_by_name("av1");
                if (hw_dec != nullptr) {
                    return hw_dec;
                }
            }
            const AVCodec *dec = libs->avcodec_find_decoder_by_name("libdav1d");
            return dec != nullptr ? dec : libs->avcodec_find_decoder(AV_CODEC_ID_AV1);
        }
        case BOBINE_FFMPEG_CODEC_MJPEG:
            return libs->avcodec_find_decoder(AV_CODEC_ID_MJPEG);
        case BOBINE_FFMPEG_CODEC_AAC:
            return libs->avcodec_find_decoder(AV_CODEC_ID_AAC);
        case BOBINE_FFMPEG_CODEC_MP3: {
            const AVCodec *dec = libs->avcodec_find_decoder_by_name("mp3float");
            return dec != nullptr ? dec : libs->avcodec_find_decoder(AV_CODEC_ID_MP3);
        }
        case BOBINE_FFMPEG_CODEC_VORBIS:
            return libs->avcodec_find_decoder(AV_CODEC_ID_VORBIS);
        case BOBINE_FFMPEG_CODEC_OPUS: {
            const AVCodec *dec = libs->avcodec_find_decoder_by_name("libopus");
            return dec != nullptr ? dec : libs->avcodec_find_decoder(AV_CODEC_ID_OPUS);
        }
        default:
            return nullptr;
    }
}

static enum AVPixelFormat select_vaapi_format(
    AVCodecContext *ctx,
    const enum AVPixelFormat *pix_fmts) {
    bobine_ffmpeg_t *h = (bobine_ffmpeg_t *) ctx->opaque;
    for (const enum AVPixelFormat *p = pix_fmts; p != nullptr && *p != AV_PIX_FMT_NONE; p += 1) {
        if (*p == AV_PIX_FMT_VAAPI) {
            return AV_PIX_FMT_VAAPI;
        }
    }
    if (h != nullptr && h->hwdec_mode == BOBINE_FFMPEG_HWDEC_VAAPI) {
        h->vaapi_rejected = true;
        return AV_PIX_FMT_NONE;
    }
    if (pix_fmts != nullptr && pix_fmts[0] != AV_PIX_FMT_NONE) {
        return pix_fmts[0];
    }
    return AV_PIX_FMT_NONE;
}

static void free_param_nals(bobine_ffmpeg_t *h) {
    if (h == nullptr) {
        return;
    }
    for (size_t i = 0u; i < h->pruned_param_nal_count; i += 1u) {
        free(h->pruned_param_nals[i].data);
        h->pruned_param_nals[i].data = nullptr;
        h->pruned_param_nals[i].len = 0u;
    }
    h->pruned_param_nal_count = 0u;
    h->pruned_param_nal_bytes = 0u;
    h->pruned_param_nals_overflow = false;
    h->replay_param_pkt_pending = false;
}

static void free_replay_queue(bobine_ffmpeg_t *h) {
    if (h == nullptr) {
        return;
    }
    for (size_t i = 0u; i < h->replay_count; i += 1u) {
        free(h->replay_pkts[i].data);
    }
    free(h->replay_pkts);
    h->replay_pkts = nullptr;
    h->replay_count = 0u;
    h->replay_cap = 0u;
    h->replay_bytes = 0u;
    h->replay_read_idx = 0u;
    h->replay_overflow = false;
    h->overflow_max_gop = 0u;
    h->replay_eof_pending = false;
    h->drain_pending_before_fallback = false;
}

static void save_param_nal(bobine_ffmpeg_t *h, const uint8_t *data, size_t len) {
    if (h == nullptr || data == nullptr || len == 0u || h->pruned_param_nals_overflow) {
        return;
    }
    // Keep chronological order while deduplicating repeated in-band SPS/PPS NALs.
    for (size_t i = 0u; i < h->pruned_param_nal_count; i += 1u) {
        if (h->pruned_param_nals[i].len == len
            && memcmp(h->pruned_param_nals[i].data, data, len) == 0) {
            bobine_param_nal_t existing = h->pruned_param_nals[i];
            for (size_t j = i + 1u; j < h->pruned_param_nal_count; j += 1u) {
                h->pruned_param_nals[j - 1u] = h->pruned_param_nals[j];
            }
            h->pruned_param_nals[h->pruned_param_nal_count - 1u] = existing;
            return;
        }
    }
    if (h->pruned_param_nal_count >= BOBINE_FFMPEG_MAX_PARAM_NALS
        || len > BOBINE_FFMPEG_MAX_PARAM_BYTES
        || h->pruned_param_nal_bytes > BOBINE_FFMPEG_MAX_PARAM_BYTES - len) {
        h->pruned_param_nals_overflow = true;
        return;
    }
    uint8_t *copy = malloc(len);
    if (copy == nullptr) {
        h->pruned_param_nals_overflow = true;
        return;
    }
    memcpy(copy, data, len);
    h->pruned_param_nals[h->pruned_param_nal_count] = (bobine_param_nal_t) {
        .data = copy,
        .len = len,
    };
    h->pruned_param_nal_count += 1u;
    h->pruned_param_nal_bytes += len;
}

static size_t find_annexb_start_code(
    const uint8_t *data,
    size_t len,
    size_t from,
    size_t *out_sc_len) {
    size_t i = from;
    while (i + 3u <= len) {
        if (data[i] == 0u && data[i + 1u] == 0u) {
            if (data[i + 2u] == 1u) {
                *out_sc_len = 3u;
                return i;
            }
            if (i + 4u <= len && data[i + 2u] == 0u && data[i + 3u] == 1u) {
                *out_sc_len = 4u;
                return i;
            }
        }
        i += 1u;
    }
    *out_sc_len = 0u;
    return len;
}

static void collect_param_nals_from_pkt(bobine_ffmpeg_t *h, const uint8_t *data, size_t len) {
    if (h == nullptr || data == nullptr || len == 0u) {
        return;
    }
    if (h->codec_kind == BOBINE_FFMPEG_CODEC_H264) {
        if (h->extradata_copy != nullptr && h->extradata_len >= 7u && h->extradata_copy[0] == 1u) {
            size_t nal_len_size = (size_t) (h->extradata_copy[4] & 0x03u) + 1u;
            size_t pos = 0u;
            while (pos <= len && len - pos > nal_len_size) {
                size_t nal_start = pos;
                uint64_t nal_len = 0u;
                for (size_t b = 0u; b < nal_len_size; b += 1u) {
                    nal_len = (nal_len << 8) | (uint64_t) data[pos + b];
                }
                pos += nal_len_size;
                if (nal_len == 0u || nal_len > (uint64_t) (len - pos)) {
                    return;
                }
                uint8_t nal_type = data[pos] & 0x1Fu;
                size_t nal_end = pos + (size_t) nal_len;
                if (nal_type == 7u || nal_type == 8u || nal_type == 13u) {
                    save_param_nal(h, data + nal_start, nal_end - nal_start);
                }
                pos = nal_end;
            }
            return;
        }
        size_t sc_len = 0u;
        size_t pos = find_annexb_start_code(data, len, 0u, &sc_len);
        while (pos < len && sc_len > 0u) {
            size_t hdr = pos + sc_len;
            size_t next_sc = 0u;
            size_t next_pos = find_annexb_start_code(data, len, hdr, &next_sc);
            if (hdr < next_pos) {
                uint8_t nal_type = data[hdr] & 0x1Fu;
                if (nal_type == 7u || nal_type == 8u || nal_type == 13u) {
                    save_param_nal(h, data + pos, next_pos - pos);
                }
            }
            pos = next_pos;
            sc_len = next_sc;
        }
        return;
    }
    if (h->codec_kind == BOBINE_FFMPEG_CODEC_HEVC) {
        if (h->extradata_copy != nullptr && h->extradata_len >= 23u && h->extradata_copy[0] == 1u) {
            size_t nal_len_size = (size_t) (h->extradata_copy[21] & 0x03u) + 1u;
            size_t pos = 0u;
            while (pos <= len && len - pos > nal_len_size) {
                size_t nal_start = pos;
                uint64_t nal_len = 0u;
                for (size_t b = 0u; b < nal_len_size; b += 1u) {
                    nal_len = (nal_len << 8) | (uint64_t) data[pos + b];
                }
                pos += nal_len_size;
                if (nal_len < 2u || nal_len > (uint64_t) (len - pos)) {
                    return;
                }
                uint8_t nal_type = (data[pos] >> 1) & 0x3Fu;
                size_t nal_end = pos + (size_t) nal_len;
                if (nal_type == 32u || nal_type == 33u || nal_type == 34u) {
                    save_param_nal(h, data + nal_start, nal_end - nal_start);
                }
                pos = nal_end;
            }
            return;
        }
        size_t sc_len = 0u;
        size_t pos = find_annexb_start_code(data, len, 0u, &sc_len);
        while (pos < len && sc_len > 0u) {
            size_t hdr = pos + sc_len;
            size_t next_sc = 0u;
            size_t next_pos = find_annexb_start_code(data, len, hdr, &next_sc);
            if (hdr + 1u < next_pos) {
                uint8_t nal_type = (data[hdr] >> 1) & 0x3Fu;
                if (nal_type == 32u || nal_type == 33u || nal_type == 34u) {
                    save_param_nal(h, data + pos, next_pos - pos);
                }
            }
            pos = next_pos;
            sc_len = next_sc;
        }
    }
}

static bool h264_packet_is_idr(const bobine_ffmpeg_t *h, const uint8_t *data, size_t len) {
    if (data == nullptr || len == 0u) {
        return false;
    }
    if (h->extradata_copy != nullptr && h->extradata_len >= 7u && h->extradata_copy[0] == 1u) {
        size_t nal_len_size = (size_t) (h->extradata_copy[4] & 0x03u) + 1u;
        size_t pos = 0u;
        while (pos <= len && len - pos > nal_len_size) {
            uint64_t nal_len = 0u;
            for (size_t b = 0u; b < nal_len_size; b += 1u) {
                nal_len = (nal_len << 8) | (uint64_t) data[pos + b];
            }
            pos += nal_len_size;
            if (nal_len == 0u || nal_len > (uint64_t) (len - pos)) {
                return false;
            }
            if ((data[pos] & 0x1Fu) == 5u) {
                return true;
            }
            pos += (size_t) nal_len;
        }
        return false;
    }
    size_t sc_len = 0u;
    size_t pos = find_annexb_start_code(data, len, 0u, &sc_len);
    while (pos < len && sc_len > 0u) {
        size_t hdr = pos + sc_len;
        if (hdr < len && (data[hdr] & 0x1Fu) == 5u) {
            return true;
        }
        pos = find_annexb_start_code(data, len, hdr, &sc_len);
    }
    return false;
}

static bool hevc_packet_is_idr(const bobine_ffmpeg_t *h, const uint8_t *data, size_t len) {
    if (data == nullptr || len < 2u) {
        return false;
    }
    if (h->extradata_copy != nullptr && h->extradata_len >= 23u && h->extradata_copy[0] == 1u) {
        size_t nal_len_size = (size_t) (h->extradata_copy[21] & 0x03u) + 1u;
        size_t pos = 0u;
        while (pos <= len && len - pos > nal_len_size) {
            uint64_t nal_len = 0u;
            for (size_t b = 0u; b < nal_len_size; b += 1u) {
                nal_len = (nal_len << 8) | (uint64_t) data[pos + b];
            }
            pos += nal_len_size;
            if (nal_len < 2u || nal_len > (uint64_t) (len - pos)) {
                return false;
            }
            uint8_t nal_type = (data[pos] >> 1) & 0x3Fu;
            if (nal_type == 19u || nal_type == 20u) {
                return true;
            }
            pos += (size_t) nal_len;
        }
        return false;
    }
    size_t sc_len = 0u;
    size_t pos = find_annexb_start_code(data, len, 0u, &sc_len);
    while (pos < len && sc_len > 0u) {
        size_t hdr = pos + sc_len;
        if (hdr + 1u < len) {
            uint8_t nal_type = (data[hdr] >> 1) & 0x3Fu;
            if (nal_type == 19u || nal_type == 20u) {
                return true;
            }
        }
        pos = find_annexb_start_code(data, len, hdr, &sc_len);
    }
    return false;
}

// Open-GOP keyframes (H.264 non-IDR / HEVC CRA) cannot prune prior reference GOPs.
static bool packet_is_closed_gop_anchor(
    const bobine_ffmpeg_t *h,
    const uint8_t *data,
    size_t len,
    uint8_t is_keyframe) {
    if (is_keyframe == 0u) {
        return false;
    }
    if (h->codec_kind == BOBINE_FFMPEG_CODEC_H264) {
        return h264_packet_is_idr(h, data, len);
    }
    if (h->codec_kind == BOBINE_FFMPEG_CODEC_HEVC) {
        return hevc_packet_is_idr(h, data, len);
    }
    return true;
}

static void arm_replay_barrier_for_gop(bobine_ffmpeg_t *h, uint64_t gop_id) {
    if (gop_id == 0u || h->active_emitted_gop > gop_id) {
        return;
    }
    if (!h->replay_barrier_active || gop_id > h->replay_barrier_gop) {
        h->replay_barrier_gop = gop_id;
    }
    h->replay_barrier_active = true;
}

static bool active_gop_prefix_complete(const bobine_ffmpeg_t *h, size_t end_idx) {
    if (h->opaque_tracking_broken
        || h->active_emitted_gop == 0u
        || !h->active_emitted_gop_has_pts
        || h->active_emitted_gop_had_no_pts
        || h->active_emitted_gop_pts_non_monotonic) {
        return false;
    }
    size_t pkt_count = 0u;
    bool has_max_pts = false;
    int64_t max_pts = 0;
    size_t max_pts_count = 0u;
    for (size_t i = 0u; i < end_idx; i += 1u) {
        if (h->replay_pkts[i].gop_id != h->active_emitted_gop) {
            continue;
        }
        if (h->replay_pkts[i].has_pts == 0u) {
            return false;
        }
        pkt_count += 1u;
        if (!has_max_pts || h->replay_pkts[i].pts > max_pts) {
            max_pts = h->replay_pkts[i].pts;
            max_pts_count = 1u;
            has_max_pts = true;
        } else if (h->replay_pkts[i].pts == max_pts) {
            max_pts_count += 1u;
        }
    }
    if (!has_max_pts || pkt_count != h->active_emitted_gop_frames) {
        return false;
    }
    if (h->active_emitted_gop_max_pts > max_pts) {
        return true;
    }
    return h->active_emitted_gop_max_pts == max_pts
        && h->active_emitted_gop_max_pts_count >= max_pts_count;
}

static void drop_replay_prefix(bobine_ffmpeg_t *h, size_t drop_until) {
    if (drop_until == 0u) {
        return;
    }
    for (size_t i = 0u; i < drop_until; i += 1u) {
        collect_param_nals_from_pkt(h, h->replay_pkts[i].data, h->replay_pkts[i].len);
        free(h->replay_pkts[i].data);
        h->replay_bytes -= h->replay_pkts[i].len;
    }
    size_t remain = h->replay_count - drop_until;
    if (remain > 0u) {
        memmove(h->replay_pkts, h->replay_pkts + drop_until, remain * sizeof *h->replay_pkts);
    }
    h->replay_count = remain;
}

static void prune_replay_gops_before(bobine_ffmpeg_t *h, uint64_t gop_id) {
    if (h == nullptr || h->replay_count == 0u || h->opaque_tracking_broken || gop_id == 0u) {
        return;
    }
    size_t drop_until = 0u;
    for (size_t i = 0u; i < h->replay_count; i += 1u) {
        if (h->replay_pkts[i].gop_id < gop_id) {
            drop_until = i + 1u;
        } else {
            break;
        }
    }
    drop_replay_prefix(h, drop_until);
}

static void prune_completed_replay_gops(bobine_ffmpeg_t *h, bool incoming_closed_anchor) {
    if (h == nullptr || h->replay_count == 0u || h->opaque_tracking_broken || h->active_emitted_gop == 0u) {
        return;
    }
    // Every closed GOP strictly older than active_emitted_gop is guaranteed complete.
    prune_replay_gops_before(h, h->active_emitted_gop);
    if (incoming_closed_anchor && h->replay_count > 0u
        && h->replay_pkts[h->replay_count - 1u].gop_id == h->active_emitted_gop
        && active_gop_prefix_complete(h, h->replay_count)) {
        drop_replay_prefix(h, h->replay_count);
    }
}

static bool evict_oldest_gops_for_space(bobine_ffmpeg_t *h, size_t incoming_len) {
    if (h == nullptr || h->replay_count < 2u || incoming_len > BOBINE_FFMPEG_MAX_REPLAY_BYTES) {
        return false;
    }
    size_t dropped_bytes = 0u;
    size_t cut = 0u;
    for (size_t i = 1u; i < h->replay_count; i += 1u) {
        dropped_bytes += h->replay_pkts[i - 1u].len;
        if (h->replay_pkts[i].is_closed_anchor == 0u) {
            continue;
        }
        size_t remain = h->replay_count - i;
        size_t remain_bytes = h->replay_bytes - dropped_bytes;
        if (remain < BOBINE_FFMPEG_MAX_REPLAY_PACKETS
            && remain_bytes <= BOBINE_FFMPEG_MAX_REPLAY_BYTES - incoming_len) {
            cut = i;
            break;
        }
    }
    if (cut == 0u) {
        return false;
    }
    uint64_t max_gop = 0u;
    for (size_t i = 0u; i < cut; i += 1u) {
        if (h->replay_pkts[i].gop_id > max_gop) {
            max_gop = h->replay_pkts[i].gop_id;
        }
    }
    arm_replay_barrier_for_gop(h, max_gop);
    drop_replay_prefix(h, cut);
    return true;
}

static void evict_replay_queue_with_barrier(bobine_ffmpeg_t *h) {
    uint64_t max_gop = h->overflow_max_gop;
    for (size_t i = 0u; i < h->replay_count; i += 1u) {
        collect_param_nals_from_pkt(h, h->replay_pkts[i].data, h->replay_pkts[i].len);
        if (h->replay_pkts[i].gop_id > max_gop) {
            max_gop = h->replay_pkts[i].gop_id;
        }
    }
    arm_replay_barrier_for_gop(h, max_gop);
    free_replay_queue(h);
}

static void enter_replay_overflow(bobine_ffmpeg_t *h, const uint8_t *data, size_t len, uint64_t gop_id) {
    uint64_t max_gop = h->overflow_max_gop;
    if (!h->replay_overflow) {
        for (size_t i = 0u; i < h->replay_count; i += 1u) {
            collect_param_nals_from_pkt(h, h->replay_pkts[i].data, h->replay_pkts[i].len);
            if (h->replay_pkts[i].gop_id > max_gop) {
                max_gop = h->replay_pkts[i].gop_id;
            }
        }
        free_replay_queue(h);
        h->replay_overflow = true;
    }
    if (gop_id > max_gop) {
        max_gop = gop_id;
    }
    h->overflow_max_gop = max_gop;
    collect_param_nals_from_pkt(h, data, len);
}

static void record_replay_packet(
    bobine_ffmpeg_t *h,
    const uint8_t *data,
    size_t len,
    int64_t pts,
    int64_t dts,
    uint8_t has_pts,
    uint8_t has_dts,
    uint8_t is_keyframe,
    bool is_closed_anchor,
    uint64_t gop_id) {
    if (is_closed_anchor) {
        if (h->replay_overflow) {
            evict_replay_queue_with_barrier(h);
        } else {
            prune_completed_replay_gops(h, true);
        }
    }
    if (h->replay_overflow) {
        enter_replay_overflow(h, data, len, gop_id);
        return;
    }
    bool fits = h->replay_count < BOBINE_FFMPEG_MAX_REPLAY_PACKETS
        && len <= BOBINE_FFMPEG_MAX_REPLAY_BYTES
        && h->replay_bytes <= BOBINE_FFMPEG_MAX_REPLAY_BYTES - len;
    if (!fits && evict_oldest_gops_for_space(h, len)) {
        fits = true;
    }
    if (!fits && is_closed_anchor && h->replay_count > 0u && len <= BOBINE_FFMPEG_MAX_REPLAY_BYTES) {
        // Evict prior incomplete GOP under a barrier so the incoming IDR can re-arm replay.
        evict_replay_queue_with_barrier(h);
        fits = true;
    }
    if (!fits) {
        enter_replay_overflow(h, data, len, gop_id);
        return;
    }
    if (h->replay_count == h->replay_cap) {
        size_t next_cap = h->replay_cap == 0u ? 8u : h->replay_cap * 2u;
        if (next_cap > BOBINE_FFMPEG_MAX_REPLAY_PACKETS) {
            next_cap = BOBINE_FFMPEG_MAX_REPLAY_PACKETS;
        }
        bobine_replay_pkt_t *grown = realloc(h->replay_pkts, next_cap * sizeof *grown);
        if (grown == nullptr) {
            enter_replay_overflow(h, data, len, gop_id);
            return;
        }
        h->replay_pkts = grown;
        h->replay_cap = next_cap;
    }
    uint8_t *copy = nullptr;
    if (len > 0u) {
        copy = malloc(len);
        if (copy == nullptr) {
            enter_replay_overflow(h, data, len, gop_id);
            return;
        }
        memcpy(copy, data, len);
    }
    h->replay_pkts[h->replay_count] = (bobine_replay_pkt_t) {
        .data = copy,
        .len = len,
        .pts = pts,
        .dts = dts,
        .gop_id = gop_id,
        .has_pts = has_pts,
        .has_dts = has_dts,
        .is_keyframe = is_keyframe,
        .is_closed_anchor = is_closed_anchor ? 1u : 0u,
    };
    h->replay_count += 1u;
    h->replay_bytes += len;
}

static bool create_vaapi_device(const bobine_ffmpeg_libs_t *libs, AVBufferRef **out_ctx) {
    *out_ctx = nullptr;
    if (!libs->has_hwdec) {
        return false;
    }
    const char *env_dev = getenv("BOBINE_VAAPI_DEVICE");
    if (env_dev != nullptr) {
        if (env_dev[0] == '\0') {
            return false;
        }
        return libs->av_hwdevice_ctx_create(out_ctx, AV_HWDEVICE_TYPE_VAAPI, env_dev, nullptr, 0) >= 0;
    }
    char path[32];
    for (int idx = 128; idx <= 135; idx += 1) {
        int written = snprintf(path, sizeof path, "/dev/dri/renderD%d", idx);
        if (written <= 0 || (size_t) written >= sizeof path) {
            continue;
        }
        if (access(path, R_OK | W_OK) != 0) {
            continue;
        }
        if (libs->av_hwdevice_ctx_create(out_ctx, AV_HWDEVICE_TYPE_VAAPI, path, nullptr, 0) >= 0) {
            return true;
        }
    }
    return false;
}

static void release_decoder_state(bobine_ffmpeg_t *h) {
    if (h->sw_frame != nullptr) {
        h->libs.av_frame_free(&h->sw_frame);
    }
    if (h->frame != nullptr) {
        h->libs.av_frame_unref(h->frame);
    }
    if (h->ctx != nullptr) {
        h->libs.av_channel_layout_uninit(&h->ctx->ch_layout);
        h->libs.avcodec_free_context(&h->ctx);
    }
    if (h->hw_device_ctx != nullptr && h->libs.av_buffer_unref != nullptr) {
        h->libs.av_buffer_unref(&h->hw_device_ctx);
    }
    h->has_pending_frame = false;
    h->has_sw_frame = false;
    h->hwdec_ctx_active = false;
    h->vaapi_rejected = false;
}

static int32_t open_decoder_context(
    bobine_ffmpeg_t *h,
    uint32_t sample_rate,
    uint32_t channels,
    bool use_vaapi) {
    bool is_video = is_video_codec(h->codec_kind);
    const AVCodec *decoder = find_decoder_for_kind(&h->libs, h->codec_kind, use_vaapi);
    if (decoder == nullptr) {
        return BOBINE_FFMPEG_ERR_UNSUPPORTED;
    }

    h->ctx = h->libs.avcodec_alloc_context3(decoder);
    if (h->ctx == nullptr) {
        return BOBINE_FFMPEG_ERR_INTERNAL;
    }

    h->ctx->thread_count = 1;
    h->ctx->time_base = (AVRational) { .num = h->tb_num, .den = h->tb_den };
    h->ctx->pkt_timebase = (AVRational) { .num = h->tb_num, .den = h->tb_den };
    h->ctx->opaque = h;
    if (is_video) {
        h->ctx->flags |= AV_CODEC_FLAG_COPY_OPAQUE;
        h->ctx->width = (int) h->width;
        h->ctx->height = (int) h->height;
    } else {
        if (sample_rate > 0u) {
            h->ctx->sample_rate = (int) sample_rate;
        }
        if (channels > 0u) {
            h->libs.av_channel_layout_default(&h->ctx->ch_layout, (int) channels);
        }
    }

    if (h->extradata_len > 0u) {
        size_t alloc_len = h->extradata_len + (size_t) AV_INPUT_BUFFER_PADDING_SIZE;
        if (alloc_len < h->extradata_len) {
            release_decoder_state(h);
            return BOBINE_FFMPEG_ERR_INVALID;
        }
        uint8_t *copy = h->libs.av_malloc(alloc_len);
        if (copy == nullptr) {
            release_decoder_state(h);
            return BOBINE_FFMPEG_ERR_INTERNAL;
        }
        memcpy(copy, h->extradata_copy, h->extradata_len);
        memset(copy + h->extradata_len, 0, (size_t) AV_INPUT_BUFFER_PADDING_SIZE);
        h->ctx->extradata = copy;
        h->ctx->extradata_size = (int) h->extradata_len;
    }

    if (use_vaapi) {
        if (!create_vaapi_device(&h->libs, &h->hw_device_ctx)) {
            release_decoder_state(h);
            return BOBINE_FFMPEG_ERR_UNSUPPORTED;
        }
        h->ctx->hw_device_ctx = h->libs.av_buffer_ref(h->hw_device_ctx);
        if (h->ctx->hw_device_ctx == nullptr) {
            release_decoder_state(h);
            return BOBINE_FFMPEG_ERR_INTERNAL;
        }
        h->ctx->get_format = select_vaapi_format;
        h->sw_frame = h->libs.av_frame_alloc();
        if (h->sw_frame == nullptr) {
            release_decoder_state(h);
            return BOBINE_FFMPEG_ERR_INTERNAL;
        }
        h->hwdec_ctx_active = true;
    }

    int rc = h->libs.avcodec_open2(h->ctx, decoder, nullptr);
    if (rc < 0) {
        release_decoder_state(h);
        if (rc == AVERROR(ENOMEM)) {
            return BOBINE_FFMPEG_ERR_INTERNAL;
        }
        if (rc == AVERROR_INVALIDDATA) {
            return BOBINE_FFMPEG_ERR_INVALID;
        }
        return BOBINE_FFMPEG_ERR_UNSUPPORTED;
    }
    return BOBINE_FFMPEG_OK;
}

// Feed queued replay packets incrementally so EAGAIN never drops or duplicates data.
static int32_t pump_sw_replay(bobine_ffmpeg_t *h) {
    while (h->replaying_sw && h->replay_read_idx < h->replay_count) {
        const bobine_replay_pkt_t *rp = &h->replay_pkts[h->replay_read_idx];
        // Prepend cached SPS/PPS onto replay_pkts[0]; H.264 rejects standalone param packets.
        bool prepend_params = h->replay_read_idx == 0u
            && h->replay_param_pkt_pending
            && h->pruned_param_nal_bytes > 0u;
        size_t prefix_len = prepend_params ? h->pruned_param_nal_bytes : 0u;
        if (rp->len > (size_t) INT_MAX - prefix_len) {
            return BOBINE_FFMPEG_ERR_INTERNAL;
        }
        size_t total_len = prefix_len + rp->len;
        int rc = h->libs.av_new_packet(h->pkt, (int) total_len);
        if (rc < 0) {
            return BOBINE_FFMPEG_ERR_INTERNAL;
        }
        if (prepend_params) {
            size_t off = 0u;
            for (size_t i = 0u; i < h->pruned_param_nal_count; i += 1u) {
                memcpy(
                    h->pkt->data + off,
                    h->pruned_param_nals[i].data,
                    h->pruned_param_nals[i].len);
                off += h->pruned_param_nals[i].len;
            }
        }
        if (rp->len > 0u) {
            memcpy(h->pkt->data + prefix_len, rp->data, rp->len);
        }
        h->pkt->pts = rp->has_pts != 0u ? rp->pts : AV_NOPTS_VALUE;
        h->pkt->dts = rp->has_dts != 0u ? rp->dts : AV_NOPTS_VALUE;
        h->pkt->flags = rp->is_keyframe != 0u ? AV_PKT_FLAG_KEY : 0;
        h->pkt->opaque = (void *) (uintptr_t) rp->gop_id;
        rc = h->libs.avcodec_send_packet(h->ctx, h->pkt);
        h->libs.av_packet_unref(h->pkt);
        if (rc == AVERROR(EAGAIN)) {
            return BOBINE_FFMPEG_AGAIN;
        }
        if (prepend_params) {
            h->replay_param_pkt_pending = false;
        }
        if (rc == AVERROR_EOF) {
            h->replay_read_idx = h->replay_count;
            h->replay_eof_pending = false;
            break;
        }
        if (rc < 0) {
            return map_send_result_for(h, rc);
        }
        h->replay_read_idx += 1u;
    }
    if (h->replaying_sw && h->replay_read_idx == h->replay_count && h->replay_eof_pending) {
        int drc = h->libs.avcodec_send_packet(h->ctx, nullptr);
        if (drc == AVERROR(EAGAIN)) {
            return BOBINE_FFMPEG_AGAIN;
        }
        if (drc < 0 && drc != AVERROR_EOF) {
            return map_send_result_for(h, drc);
        }
        h->replay_eof_pending = false;
    }
    if (h->replaying_sw && h->replay_read_idx == h->replay_count && !h->replay_eof_pending) {
        free_replay_queue(h);
        h->replaying_sw = false;
    }
    return BOBINE_FFMPEG_OK;
}

static bool fallback_to_software(bobine_ffmpeg_t *h) {
    if (!h->can_fallback
        || !h->hwdec_ctx_active
        || h->hwdec_mode != BOBINE_FFMPEG_HWDEC_AUTO
        || h->replay_overflow
        || h->replay_barrier_active
        || h->pruned_param_nals_overflow) {
        return false;
    }
    if (h->opaque_tracking_broken && h->emitted_any_hw_frame) {
        return false;
    }
    if (h->replay_count == 0u && !h->drain_pending_before_fallback) {
        return false;
    }

    size_t skip_frames = 0u;
    if (h->active_emitted_gop > 0u) {
        if (h->replay_count == 0u) {
            return false;
        }
        uint64_t queue_base_gop = h->replay_pkts[0].gop_id;
        if (queue_base_gop < h->active_emitted_gop) {
            return false;
        }
        if (queue_base_gop == h->active_emitted_gop) {
            skip_frames = h->active_emitted_gop_frames;
        }
    }

    bool replay_drain = h->drain_pending_before_fallback;
    release_decoder_state(h);
    h->can_fallback = false;
    if (open_decoder_context(h, 0u, 0u, false) != BOBINE_FFMPEG_OK) {
        free_replay_queue(h);
        h->replaying_sw = false;
        return false;
    }

    h->replaying_sw = true;
    h->replay_read_idx = 0u;
    h->replay_eof_pending = replay_drain;
    h->replay_param_pkt_pending = h->pruned_param_nal_count > 0u && h->replay_count > 0u;
    h->drain_pending_before_fallback = false;
    h->fallback_skip_frames = skip_frames;

    int32_t prc = pump_sw_replay(h);
    if (prc == BOBINE_FFMPEG_OK || prc == BOBINE_FFMPEG_AGAIN) {
        return true;
    }
    free_replay_queue(h);
    h->replaying_sw = false;
    return false;
}

static bobine_ffmpeg_t *open_internal(
    uint32_t codec_kind,
    const uint8_t *extradata,
    size_t extradata_len,
    uint32_t width,
    uint32_t height,
    int32_t tb_num,
    int32_t tb_den,
    uint32_t sample_rate,
    uint32_t channels,
    uint32_t hwdec_mode,
    const uint8_t *lib_dir,
    size_t lib_dir_len,
    int32_t *out_status) {
    if (out_status == nullptr) {
        return nullptr;
    }
    *out_status = BOBINE_FFMPEG_ERR_INVALID;

    bool is_video = is_video_codec(codec_kind);
    bool is_audio = is_audio_codec(codec_kind);
    if (!is_video && !is_audio) {
        return nullptr;
    }
    if (hwdec_mode > BOBINE_FFMPEG_HWDEC_VAAPI) {
        return nullptr;
    }
    if (extradata_len > BOBINE_FFMPEG_MAX_EXTRADATA) {
        return nullptr;
    }
    if (extradata_len > 0u && extradata == nullptr) {
        return nullptr;
    }
    if (tb_num <= 0 || tb_den <= 0) {
        return nullptr;
    }
    if (is_video) {
        if (width == 0u || width > BOBINE_FFMPEG_MAX_DIM
            || height == 0u || height > BOBINE_FFMPEG_MAX_DIM) {
            return nullptr;
        }
    } else {
        if (sample_rate > BOBINE_FFMPEG_MAX_SAMPLE_RATE || channels > BOBINE_FFMPEG_MAX_CHANNELS) {
            return nullptr;
        }
        hwdec_mode = BOBINE_FFMPEG_HWDEC_OFF;
    }

    bobine_ffmpeg_libs_t libs = {0};
    int32_t status = BOBINE_FFMPEG_ERR_NOT_LOADED;
    if (!libs_open(lib_dir, lib_dir_len, &libs, nullptr, nullptr, &status)) {
        *out_status = status;
        return nullptr;
    }

    bobine_ffmpeg_t *h = calloc(1u, sizeof *h);
    if (h == nullptr) {
        libs_close(&libs);
        *out_status = BOBINE_FFMPEG_ERR_INTERNAL;
        return nullptr;
    }
    h->libs = libs;
    h->codec_kind = codec_kind;
    h->hwdec_mode = hwdec_mode;
    h->width = width;
    h->height = height;
    h->tb_num = tb_num;
    h->tb_den = tb_den;

    if (extradata_len > 0u) {
        h->extradata_copy = malloc(extradata_len);
        if (h->extradata_copy == nullptr) {
            status = BOBINE_FFMPEG_ERR_INTERNAL;
            goto fail;
        }
        memcpy(h->extradata_copy, extradata, extradata_len);
        h->extradata_len = extradata_len;
    }

    h->pkt = h->libs.av_packet_alloc();
    h->frame = h->libs.av_frame_alloc();
    if (h->pkt == nullptr || h->frame == nullptr) {
        status = BOBINE_FFMPEG_ERR_INTERNAL;
        goto fail;
    }

    if (is_video && hwdec_mode != BOBINE_FFMPEG_HWDEC_OFF) {
        status = open_decoder_context(h, 0u, 0u, true);
        if (status != BOBINE_FFMPEG_OK) {
            if (hwdec_mode == BOBINE_FFMPEG_HWDEC_AUTO) {
                status = open_decoder_context(h, 0u, 0u, false);
            }
            if (status != BOBINE_FFMPEG_OK) {
                goto fail;
            }
        }
    } else {
        status = open_decoder_context(h, sample_rate, channels, false);
        if (status != BOBINE_FFMPEG_OK) {
            goto fail;
        }
    }

    h->next_gop_id = 1u;
    h->can_fallback = is_video && h->hwdec_mode == BOBINE_FFMPEG_HWDEC_AUTO && h->hwdec_ctx_active;
    *out_status = BOBINE_FFMPEG_OK;
    return h;

fail:
    release_decoder_state(h);
    free_replay_queue(h);
    free_param_nals(h);
    free(h->extradata_copy);
    if (h->frame != nullptr) {
        h->libs.av_frame_free(&h->frame);
    }
    if (h->pkt != nullptr) {
        h->libs.av_packet_free(&h->pkt);
    }
    libs_close(&h->libs);
    free(h);
    *out_status = status;
    return nullptr;
}

bobine_ffmpeg_t *bobine_ffmpeg_open(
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
    int32_t *out_status) {
    return open_internal(
        codec_kind,
        extradata,
        extradata_len,
        width,
        height,
        tb_num,
        tb_den,
        sample_rate,
        channels,
        BOBINE_FFMPEG_HWDEC_OFF,
        lib_dir,
        lib_dir_len,
        out_status);
}

bobine_ffmpeg_t *bobine_ffmpeg_open_video_ex(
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
    int32_t *out_status) {
    if (!is_video_codec(codec_kind)) {
        if (out_status != nullptr) {
            *out_status = BOBINE_FFMPEG_ERR_INVALID;
        }
        return nullptr;
    }
    return open_internal(
        codec_kind,
        extradata,
        extradata_len,
        width,
        height,
        tb_num,
        tb_den,
        0u,
        0u,
        hwdec_mode,
        lib_dir,
        lib_dir_len,
        out_status);
}

int32_t bobine_ffmpeg_send_packet(
    bobine_ffmpeg_t *handle,
    const uint8_t *data,
    size_t len,
    int64_t pts,
    int64_t dts,
    uint8_t has_pts,
    uint8_t has_dts,
    uint8_t is_keyframe) {
    if (handle == nullptr || handle->ctx == nullptr || handle->pkt == nullptr) {
        return BOBINE_FFMPEG_ERR_INVALID;
    }
    if (len > BOBINE_FFMPEG_MAX_PACKET || len > (size_t) INT_MAX) {
        return BOBINE_FFMPEG_ERR_INVALID;
    }
    if (len > 0u && data == nullptr) {
        return BOBINE_FFMPEG_ERR_INVALID;
    }

    if (handle->replaying_sw) {
        int32_t prc = pump_sw_replay(handle);
        if (prc == BOBINE_FFMPEG_AGAIN) {
            return BOBINE_FFMPEG_AGAIN;
        }
        if (prc != BOBINE_FFMPEG_OK) {
            return prc;
        }
    }

    bool track_replay = handle->can_fallback && handle->hwdec_ctx_active;
    bool is_closed_anchor = track_replay
        && packet_is_closed_gop_anchor(handle, data, len, is_keyframe);
    uint64_t pkt_gop_id = handle->next_gop_id;
    if (track_replay && is_closed_anchor && handle->current_gop_has_packets) {
        pkt_gop_id += 1u;
    }

    int rc = handle->libs.av_new_packet(handle->pkt, (int) len);
    if (rc < 0) {
        return BOBINE_FFMPEG_ERR_INTERNAL;
    }
    if (len > 0u) {
        memcpy(handle->pkt->data, data, len);
    }
    handle->pkt->pts = has_pts != 0u ? pts : AV_NOPTS_VALUE;
    handle->pkt->dts = has_dts != 0u ? dts : AV_NOPTS_VALUE;
    handle->pkt->flags = is_keyframe != 0u ? AV_PKT_FLAG_KEY : 0;
    handle->pkt->opaque = (void *) (uintptr_t) pkt_gop_id;

    rc = handle->libs.avcodec_send_packet(handle->ctx, handle->pkt);
    handle->libs.av_packet_unref(handle->pkt);

    if (track_replay && rc == 0) {
        handle->next_gop_id = pkt_gop_id;
        handle->current_gop_has_packets = true;
        record_replay_packet(
            handle,
            data,
            len,
            pts,
            dts,
            has_pts,
            has_dts,
            is_keyframe,
            is_closed_anchor,
            pkt_gop_id);
    } else if (track_replay && rc < 0 && rc != AVERROR(EAGAIN) && rc != AVERROR_EOF) {
        handle->next_gop_id = pkt_gop_id;
        handle->current_gop_has_packets = true;
        record_replay_packet(
            handle,
            data,
            len,
            pts,
            dts,
            has_pts,
            has_dts,
            is_keyframe,
            is_closed_anchor,
            pkt_gop_id);
        if (fallback_to_software(handle)) {
            return BOBINE_FFMPEG_OK;
        }
    }
    return map_send_result_for(handle, rc);
}

int32_t bobine_ffmpeg_send_drain(bobine_ffmpeg_t *handle) {
    if (handle == nullptr || handle->ctx == nullptr) {
        return BOBINE_FFMPEG_ERR_INVALID;
    }
    if (handle->replaying_sw) {
        handle->replay_eof_pending = true;
        int32_t prc = pump_sw_replay(handle);
        if (prc == BOBINE_FFMPEG_AGAIN) {
            // EOS stays deferred until receive_video finishes feeding replay packets.
            return BOBINE_FFMPEG_OK;
        }
        return prc;
    }
    bool track_replay = handle->can_fallback && handle->hwdec_ctx_active;
    if (track_replay) {
        handle->drain_pending_before_fallback = true;
    }
    int rc = handle->libs.avcodec_send_packet(handle->ctx, nullptr);
    if (track_replay && rc < 0 && rc != AVERROR(EAGAIN) && rc != AVERROR_EOF) {
        if (fallback_to_software(handle)) {
            return BOBINE_FFMPEG_OK;
        }
    }
    return map_send_result_for(handle, rc);
}

static void reset_pending_frame(bobine_ffmpeg_t *handle) {
    if (handle->has_sw_frame && handle->sw_frame != nullptr) {
        handle->libs.av_frame_unref(handle->sw_frame);
        handle->has_sw_frame = false;
    }
    handle->libs.av_frame_unref(handle->frame);
    handle->has_pending_frame = false;
}

static int32_t receive_next_frame(bobine_ffmpeg_t *handle) {
    if (handle->has_pending_frame) {
        return BOBINE_FFMPEG_OK;
    }
    int rc = handle->libs.avcodec_receive_frame(handle->ctx, handle->frame);
    if (rc == AVERROR(EAGAIN)) {
        return BOBINE_FFMPEG_AGAIN;
    }
    if (rc == AVERROR_EOF) {
        return BOBINE_FFMPEG_EOF;
    }
    if (rc == AVERROR(ENOSYS)) {
        return BOBINE_FFMPEG_ERR_UNSUPPORTED;
    }
    if (handle->hwdec_mode == BOBINE_FFMPEG_HWDEC_VAAPI
        && handle->vaapi_rejected) {
        return BOBINE_FFMPEG_ERR_UNSUPPORTED;
    }
    if (rc == AVERROR_INVALIDDATA) {
        return BOBINE_FFMPEG_ERR_CORRUPT;
    }
    if (rc < 0) {
        return BOBINE_FFMPEG_ERR_INTERNAL;
    }
    handle->has_pending_frame = true;
    return BOBINE_FFMPEG_OK;
}

static bool frame_pts(const AVFrame *frame, int64_t *out_pts) {
    int64_t pts = frame->pts;
    if (pts == AV_NOPTS_VALUE) {
        pts = frame->best_effort_timestamp;
    }
    if (pts == AV_NOPTS_VALUE) {
        return false;
    }
    *out_pts = pts;
    return true;
}

static uint8_t video_matrix_code(const AVFrame *frame) {
    if (frame->colorspace == AVCOL_SPC_BT709) {
        return 2u;
    }
    if (frame->colorspace == AVCOL_SPC_BT470BG || frame->colorspace == AVCOL_SPC_SMPTE170M) {
        return 1u;
    }
    return 0u;
}

static uint8_t video_range_code(const AVFrame *frame, int format) {
    if (format == AV_PIX_FMT_YUVJ420P
        || format == AV_PIX_FMT_YUVJ422P
        || format == AV_PIX_FMT_YUVJ444P
        || frame->color_range == AVCOL_RANGE_JPEG) {
        return 2u;
    }
    if (frame->color_range == AVCOL_RANGE_MPEG) {
        return 1u;
    }
    return 0u;
}

static uint8_t video_chroma_code(const AVFrame *frame) {
    if (frame->chroma_location == AVCHROMA_LOC_LEFT) {
        return 1u;
    }
    if (frame->chroma_location == AVCHROMA_LOC_CENTER) {
        return 2u;
    }
    return 0u;
}

static void copy_chroma_to_420(
    uint8_t *dst,
    const uint8_t *src,
    int src_stride,
    int format,
    int width,
    int height,
    int chroma_w,
    int chroma_h) {
    bool is_420 = format == AV_PIX_FMT_YUV420P || format == AV_PIX_FMT_YUVJ420P;
    bool is_422 = format == AV_PIX_FMT_YUV422P || format == AV_PIX_FMT_YUVJ422P;

    if (is_420) {
        for (int row = 0; row < chroma_h; row += 1) {
            memcpy(
                dst + (size_t) row * (size_t) chroma_w,
                src + (size_t) row * (size_t) src_stride,
                (size_t) chroma_w);
        }
        return;
    }

    if (is_422) {
        for (int row = 0; row < chroma_h; row += 1) {
            int y0 = row * 2;
            int y1 = (y0 + 1 < height) ? (y0 + 1) : y0;
            const uint8_t *r0 = src + (size_t) y0 * (size_t) src_stride;
            const uint8_t *r1 = src + (size_t) y1 * (size_t) src_stride;
            uint8_t *out = dst + (size_t) row * (size_t) chroma_w;
            for (int col = 0; col < chroma_w; col += 1) {
                uint32_t avg = ((uint32_t) r0[col] + (uint32_t) r1[col] + 1u) >> 1;
                out[col] = (uint8_t) avg;
            }
        }
        return;
    }

    for (int row = 0; row < chroma_h; row += 1) {
        int y0 = row * 2;
        int y1 = (y0 + 1 < height) ? (y0 + 1) : y0;
        const uint8_t *r0 = src + (size_t) y0 * (size_t) src_stride;
        const uint8_t *r1 = src + (size_t) y1 * (size_t) src_stride;
        uint8_t *out = dst + (size_t) row * (size_t) chroma_w;
        for (int col = 0; col < chroma_w; col += 1) {
            int x0 = col * 2;
            int x1 = (x0 + 1 < width) ? (x0 + 1) : x0;
            uint32_t sum = (uint32_t) r0[x0] + (uint32_t) r0[x1]
                + (uint32_t) r1[x0] + (uint32_t) r1[x1] + 2u;
            out[col] = (uint8_t) (sum >> 2);
        }
    }
}

int32_t bobine_ffmpeg_receive_video(
    bobine_ffmpeg_t *handle,
    uint8_t *y_dst,
    size_t y_cap,
    uint8_t *u_dst,
    size_t u_cap,
    uint8_t *v_dst,
    size_t v_cap,
    bobine_ffmpeg_video_info_t *out_info) {
    if (out_info != nullptr) {
        *out_info = (bobine_ffmpeg_video_info_t) {0};
    }
    if (handle == nullptr || handle->ctx == nullptr || handle->frame == nullptr || out_info == nullptr) {
        return BOBINE_FFMPEG_ERR_INVALID;
    }
    if (!is_video_codec(handle->codec_kind)) {
        return BOBINE_FFMPEG_ERR_INVALID;
    }

    bool fallback_attempted = false;
    for (;;) {
        if (handle->replaying_sw && !handle->has_pending_frame) {
            int32_t prc = pump_sw_replay(handle);
            if (prc != BOBINE_FFMPEG_OK && prc != BOBINE_FFMPEG_AGAIN) {
                return prc;
            }
        }

        int32_t rc = receive_next_frame(handle);
        if (rc != BOBINE_FFMPEG_OK) {
            if (rc == BOBINE_FFMPEG_AGAIN && handle->replaying_sw) {
                size_t before_idx = handle->replay_read_idx;
                bool before_eof = handle->replay_eof_pending;
                int32_t prc = pump_sw_replay(handle);
                if (prc != BOBINE_FFMPEG_OK && prc != BOBINE_FFMPEG_AGAIN) {
                    return prc;
                }
                if (handle->replay_read_idx > before_idx
                    || handle->replay_eof_pending != before_eof
                    || !handle->replaying_sw) {
                    continue;
                }
                return BOBINE_FFMPEG_AGAIN;
            }
            if (rc == BOBINE_FFMPEG_EOF && handle->replaying_sw) {
                free_replay_queue(handle);
                handle->replaying_sw = false;
                return BOBINE_FFMPEG_EOF;
            }
            if (rc != BOBINE_FFMPEG_AGAIN && rc != BOBINE_FFMPEG_EOF
                && !fallback_attempted && fallback_to_software(handle)) {
                fallback_attempted = true;
                continue;
            }
            return rc;
        }

        AVFrame *hw_frame = handle->frame;
        AVFrame *frame = hw_frame;
        if (handle->can_fallback && handle->hwdec_ctx_active && !handle->opaque_tracking_broken) {
            uint64_t recv_gop = (uint64_t) (uintptr_t) hw_frame->opaque;
            if (recv_gop > 0u && recv_gop >= handle->active_emitted_gop) {
                // Receiving a new closed GOP proves prior GOP frames finished draining.
                if (handle->replay_barrier_active && recv_gop > handle->replay_barrier_gop) {
                    handle->replay_barrier_active = false;
                }
                if (recv_gop > handle->active_emitted_gop) {
                    prune_replay_gops_before(handle, recv_gop);
                }
            }
        }
        bool is_hw_frame = false;
        if (hw_frame->format == AV_PIX_FMT_VAAPI) {
            is_hw_frame = true;
            if (!handle->has_sw_frame) {
                if (handle->sw_frame == nullptr || !handle->libs.has_hwdec) {
                    reset_pending_frame(handle);
                    if (!fallback_attempted && fallback_to_software(handle)) {
                        fallback_attempted = true;
                        continue;
                    }
                    return BOBINE_FFMPEG_ERR_UNSUPPORTED;
                }
                int trc = handle->libs.av_hwframe_transfer_data(handle->sw_frame, hw_frame, 0);
                if (trc < 0) {
                    reset_pending_frame(handle);
                    if (!fallback_attempted && fallback_to_software(handle)) {
                        fallback_attempted = true;
                        continue;
                    }
                    return BOBINE_FFMPEG_ERR_INTERNAL;
                }
                handle->has_sw_frame = true;
            }
            frame = handle->sw_frame;
        } else if (handle->hwdec_mode == BOBINE_FFMPEG_HWDEC_VAAPI) {
            reset_pending_frame(handle);
            return BOBINE_FFMPEG_ERR_UNSUPPORTED;
        }

        int format = frame->format;
        bool is_nv12 = format == AV_PIX_FMT_NV12;
        bool is_420 = format == AV_PIX_FMT_YUV420P || format == AV_PIX_FMT_YUVJ420P;
        bool is_422 = format == AV_PIX_FMT_YUV422P || format == AV_PIX_FMT_YUVJ422P;
        bool is_444 = format == AV_PIX_FMT_YUV444P || format == AV_PIX_FMT_YUVJ444P;
        if (!is_nv12 && !is_420 && !is_422 && !is_444) {
            reset_pending_frame(handle);
            if (is_hw_frame && !fallback_attempted && fallback_to_software(handle)) {
                fallback_attempted = true;
                continue;
            }
            return BOBINE_FFMPEG_ERR_UNSUPPORTED;
        }

        if (handle->fallback_skip_frames > 0u) {
            handle->fallback_skip_frames -= 1u;
            reset_pending_frame(handle);
            continue;
        }

        int width = frame->width;
        int height = frame->height;
        if (width < 1 || width > (int) BOBINE_FFMPEG_MAX_DIM
            || height < 1 || height > (int) BOBINE_FFMPEG_MAX_DIM) {
            reset_pending_frame(handle);
            return BOBINE_FFMPEG_ERR_CORRUPT;
        }
        int chroma_w = (width + 1) / 2;
        int chroma_h = (height + 1) / 2;

        int64_t pts = 0;
        if (frame_pts(hw_frame, &pts) || frame_pts(frame, &pts)) {
            out_info->pts = pts;
            out_info->has_pts = 1u;
        }
        uint8_t matrix = video_matrix_code(frame);
        if (matrix == 0u && is_hw_frame) {
            matrix = video_matrix_code(hw_frame);
        }
        uint8_t range = video_range_code(frame, format);
        if (range == 0u && is_hw_frame) {
            range = video_range_code(hw_frame, hw_frame->format);
        }
        uint8_t chroma = video_chroma_code(frame);
        if (chroma == 0u && is_hw_frame) {
            chroma = video_chroma_code(hw_frame);
        }
        out_info->width = (uint32_t) width;
        out_info->height = (uint32_t) height;
        out_info->matrix = matrix;
        out_info->range = range;
        out_info->chroma = chroma;
        out_info->hwdec_active = is_hw_frame ? 1u : 0u;

        if (is_nv12) {
            int uv_row_len = chroma_w * 2;
            if (frame->data[0] == nullptr || frame->data[1] == nullptr
                || frame->linesize[0] < width
                || frame->linesize[1] < uv_row_len) {
                reset_pending_frame(handle);
                return BOBINE_FFMPEG_ERR_CORRUPT;
            }
            uint32_t y_bytes = (uint32_t) ((uint64_t) width * (uint64_t) height);
            uint32_t uv_bytes = (uint32_t) ((uint64_t) uv_row_len * (uint64_t) chroma_h);
            out_info->y_bytes = y_bytes;
            out_info->u_bytes = uv_bytes;
            out_info->v_bytes = 0u;
            out_info->pix_fmt = BOBINE_FFMPEG_PIX_FMT_NV12;

            if (y_cap < (size_t) y_bytes || u_cap < (size_t) uv_bytes
                || y_dst == nullptr || u_dst == nullptr) {
                return BOBINE_FFMPEG_ERR_BUF_SMALL;
            }
            for (int row = 0; row < height; row += 1) {
                memcpy(
                    y_dst + (size_t) row * (size_t) width,
                    frame->data[0] + (size_t) row * (size_t) frame->linesize[0],
                    (size_t) width);
            }
            for (int row = 0; row < chroma_h; row += 1) {
                memcpy(
                    u_dst + (size_t) row * (size_t) uv_row_len,
                    frame->data[1] + (size_t) row * (size_t) frame->linesize[1],
                    (size_t) uv_row_len);
            }
        } else {
            int min_chroma_stride = is_444 ? width : chroma_w;
            if (frame->data[0] == nullptr || frame->data[1] == nullptr || frame->data[2] == nullptr
                || frame->linesize[0] < width
                || frame->linesize[1] < min_chroma_stride
                || frame->linesize[2] < min_chroma_stride) {
                reset_pending_frame(handle);
                return BOBINE_FFMPEG_ERR_CORRUPT;
            }
            uint32_t y_bytes = (uint32_t) ((uint64_t) width * (uint64_t) height);
            uint32_t c_bytes = (uint32_t) ((uint64_t) chroma_w * (uint64_t) chroma_h);
            out_info->y_bytes = y_bytes;
            out_info->u_bytes = c_bytes;
            out_info->v_bytes = c_bytes;
            out_info->pix_fmt = BOBINE_FFMPEG_PIX_FMT_YUV420P;

            if (y_cap < (size_t) y_bytes || u_cap < (size_t) c_bytes || v_cap < (size_t) c_bytes
                || y_dst == nullptr || u_dst == nullptr || v_dst == nullptr) {
                // Retain the decoded frame so callers can grow planes and retry without losing it.
                return BOBINE_FFMPEG_ERR_BUF_SMALL;
            }
            for (int row = 0; row < height; row += 1) {
                memcpy(
                    y_dst + (size_t) row * (size_t) width,
                    frame->data[0] + (size_t) row * (size_t) frame->linesize[0],
                    (size_t) width);
            }
            copy_chroma_to_420(u_dst, frame->data[1], frame->linesize[1], format, width, height, chroma_w, chroma_h);
            copy_chroma_to_420(v_dst, frame->data[2], frame->linesize[2], format, width, height, chroma_w, chroma_h);
        }

        handle->vaapi_rejected = false;
        if (handle->can_fallback && handle->hwdec_ctx_active) {
            handle->emitted_any_hw_frame = true;
            uint64_t frame_gop = (uint64_t) (uintptr_t) hw_frame->opaque;
            if (frame_gop == 0u || frame_gop < handle->active_emitted_gop) {
                handle->opaque_tracking_broken = true;
            } else {
                if (frame_gop > handle->active_emitted_gop) {
                    handle->active_emitted_gop = frame_gop;
                    handle->active_emitted_gop_frames = 1u;
                    handle->active_emitted_gop_has_pts = false;
                    handle->active_emitted_gop_max_pts = 0;
                    handle->active_emitted_gop_max_pts_count = 0u;
                    handle->active_emitted_gop_had_no_pts = false;
                    handle->active_emitted_gop_pts_non_monotonic = false;
                } else {
                    handle->active_emitted_gop_frames += 1u;
                }
                if (out_info->has_pts != 0u) {
                    if (!handle->active_emitted_gop_has_pts
                        || out_info->pts > handle->active_emitted_gop_max_pts) {
                        handle->active_emitted_gop_has_pts = true;
                        handle->active_emitted_gop_max_pts = out_info->pts;
                        handle->active_emitted_gop_max_pts_count = 1u;
                    } else if (out_info->pts == handle->active_emitted_gop_max_pts) {
                        handle->active_emitted_gop_max_pts_count += 1u;
                    } else {
                        handle->active_emitted_gop_pts_non_monotonic = true;
                    }
                } else {
                    handle->active_emitted_gop_had_no_pts = true;
                }
                if (handle->replay_barrier_active && frame_gop > handle->replay_barrier_gop) {
                    handle->replay_barrier_active = false;
                }
                prune_completed_replay_gops(handle, false);
            }
        }
        reset_pending_frame(handle);
        return BOBINE_FFMPEG_OK;
    }
}

static void convert_audio_to_stereo_f32(
    float *dst,
    const AVFrame *frame,
    int format,
    int channels,
    size_t nb_samples) {
    if (format == AV_SAMPLE_FMT_FLTP) {
        const float *left = (const float *) (const void *) frame->data[0];
        const float *right = channels == 2
            ? (const float *) (const void *) frame->data[1]
            : left;
        for (size_t i = 0u; i < nb_samples; i += 1u) {
            dst[i * 2u] = left[i];
            dst[i * 2u + 1u] = right[i];
        }
    } else if (format == AV_SAMPLE_FMT_FLT) {
        const float *src = (const float *) (const void *) frame->data[0];
        if (channels == 2) {
            memcpy(dst, src, nb_samples * 2u * sizeof(float));
        } else {
            for (size_t i = 0u; i < nb_samples; i += 1u) {
                float sample = src[i];
                dst[i * 2u] = sample;
                dst[i * 2u + 1u] = sample;
            }
        }
    } else if (format == AV_SAMPLE_FMT_S16) {
        const int16_t *src = (const int16_t *) (const void *) frame->data[0];
        const float scale = 1.0f / 32768.0f;
        if (channels == 2) {
            for (size_t i = 0u; i < nb_samples * 2u; i += 1u) {
                dst[i] = (float) src[i] * scale;
            }
        } else {
            for (size_t i = 0u; i < nb_samples; i += 1u) {
                float sample = (float) src[i] * scale;
                dst[i * 2u] = sample;
                dst[i * 2u + 1u] = sample;
            }
        }
    } else if (format == AV_SAMPLE_FMT_S16P) {
        const int16_t *left = (const int16_t *) (const void *) frame->data[0];
        const int16_t *right = channels == 2
            ? (const int16_t *) (const void *) frame->data[1]
            : left;
        const float scale = 1.0f / 32768.0f;
        for (size_t i = 0u; i < nb_samples; i += 1u) {
            dst[i * 2u] = (float) left[i] * scale;
            dst[i * 2u + 1u] = (float) right[i] * scale;
        }
    } else if (format == AV_SAMPLE_FMT_S32) {
        const int32_t *src = (const int32_t *) (const void *) frame->data[0];
        const float scale = 1.0f / 2147483648.0f;
        if (channels == 2) {
            for (size_t i = 0u; i < nb_samples * 2u; i += 1u) {
                dst[i] = (float) src[i] * scale;
            }
        } else {
            for (size_t i = 0u; i < nb_samples; i += 1u) {
                float sample = (float) src[i] * scale;
                dst[i * 2u] = sample;
                dst[i * 2u + 1u] = sample;
            }
        }
    } else {
        const int32_t *left = (const int32_t *) (const void *) frame->data[0];
        const int32_t *right = channels == 2
            ? (const int32_t *) (const void *) frame->data[1]
            : left;
        const float scale = 1.0f / 2147483648.0f;
        for (size_t i = 0u; i < nb_samples; i += 1u) {
            dst[i * 2u] = (float) left[i] * scale;
            dst[i * 2u + 1u] = (float) right[i] * scale;
        }
    }
}

int32_t bobine_ffmpeg_receive_audio_f32(
    bobine_ffmpeg_t *handle,
    float *dst,
    size_t dst_cap_floats,
    bobine_ffmpeg_audio_info_t *out_info) {
    if (out_info != nullptr) {
        *out_info = (bobine_ffmpeg_audio_info_t) {0};
    }
    if (handle == nullptr || handle->ctx == nullptr || handle->frame == nullptr || out_info == nullptr) {
        return BOBINE_FFMPEG_ERR_INVALID;
    }
    if (!is_audio_codec(handle->codec_kind)) {
        return BOBINE_FFMPEG_ERR_INVALID;
    }

    int32_t rc = receive_next_frame(handle);
    if (rc != BOBINE_FFMPEG_OK) {
        return rc;
    }

    AVFrame *frame = handle->frame;
    int nb_samples = frame->nb_samples;
    int channels = frame->ch_layout.nb_channels;
    int format = frame->format;
    if (nb_samples < 0 || frame->sample_rate <= 0) {
        reset_pending_frame(handle);
        return BOBINE_FFMPEG_ERR_CORRUPT;
    }
    if (channels != 1 && channels != 2) {
        reset_pending_frame(handle);
        return BOBINE_FFMPEG_ERR_UNSUPPORTED;
    }
    bool is_planar = format == AV_SAMPLE_FMT_FLTP
        || format == AV_SAMPLE_FMT_S16P
        || format == AV_SAMPLE_FMT_S32P;
    bool is_interleaved = format == AV_SAMPLE_FMT_FLT
        || format == AV_SAMPLE_FMT_S16
        || format == AV_SAMPLE_FMT_S32;
    if (!is_planar && !is_interleaved) {
        reset_pending_frame(handle);
        return BOBINE_FFMPEG_ERR_UNSUPPORTED;
    }

    bool planes_ok = is_planar
        ? (frame->data[0] != nullptr && (channels == 1 || frame->data[1] != nullptr))
        : (frame->data[0] != nullptr);
    if (!planes_ok) {
        reset_pending_frame(handle);
        return BOBINE_FFMPEG_ERR_CORRUPT;
    }

    uint64_t needed_u64 = (uint64_t) (uint32_t) nb_samples * 2u;
    if (needed_u64 > (uint64_t) SIZE_MAX) {
        reset_pending_frame(handle);
        return BOBINE_FFMPEG_ERR_CORRUPT;
    }
    size_t needed = (size_t) needed_u64;

    out_info->sample_rate = (uint32_t) frame->sample_rate;
    out_info->frames = (uint32_t) nb_samples;
    out_info->src_channels = (uint16_t) channels;

    int64_t pts = 0;
    if (frame_pts(frame, &pts)) {
        out_info->pts = pts;
        out_info->has_pts = 1u;
    }

    if (dst_cap_floats < needed || (needed > 0u && dst == nullptr)) {
        // Retain the decoded frame so callers can grow PCM and retry without losing it.
        return BOBINE_FFMPEG_ERR_BUF_SMALL;
    }

    if (needed > 0u) {
        convert_audio_to_stereo_f32(dst, frame, format, channels, (size_t) nb_samples);
    }

    reset_pending_frame(handle);
    return BOBINE_FFMPEG_OK;
}

int32_t bobine_ffmpeg_flush(bobine_ffmpeg_t *handle) {
    if (handle == nullptr || handle->ctx == nullptr || handle->frame == nullptr) {
        return BOBINE_FFMPEG_ERR_INVALID;
    }
    reset_pending_frame(handle);
    for (size_t i = 0u; i < handle->replay_count; i += 1u) {
        collect_param_nals_from_pkt(handle, handle->replay_pkts[i].data, handle->replay_pkts[i].len);
    }
    free_replay_queue(handle);
    handle->replaying_sw = false;
    handle->replay_param_pkt_pending = false;
    handle->fallback_skip_frames = 0u;
    handle->next_gop_id = 1u;
    handle->current_gop_has_packets = false;
    handle->active_emitted_gop = 0u;
    handle->active_emitted_gop_frames = 0u;
    handle->active_emitted_gop_has_pts = false;
    handle->active_emitted_gop_max_pts = 0;
    handle->active_emitted_gop_max_pts_count = 0u;
    handle->active_emitted_gop_had_no_pts = false;
    handle->active_emitted_gop_pts_non_monotonic = false;
    handle->opaque_tracking_broken = false;
    handle->emitted_any_hw_frame = false;
    handle->replay_barrier_active = false;
    handle->replay_barrier_gop = 0u;
    handle->vaapi_rejected = false;
    handle->can_fallback = handle->hwdec_mode == BOBINE_FFMPEG_HWDEC_AUTO && handle->hwdec_ctx_active;
    handle->libs.avcodec_flush_buffers(handle->ctx);
    return BOBINE_FFMPEG_OK;
}

void bobine_ffmpeg_close(bobine_ffmpeg_t *handle) {
    if (handle == nullptr) {
        return;
    }
    release_decoder_state(handle);
    free_replay_queue(handle);
    free_param_nals(handle);
    free(handle->extradata_copy);
    if (handle->frame != nullptr) {
        handle->libs.av_frame_free(&handle->frame);
    }
    if (handle->pkt != nullptr) {
        handle->libs.av_packet_free(&handle->pkt);
    }
    libs_close(&handle->libs);
    free(handle);
}
