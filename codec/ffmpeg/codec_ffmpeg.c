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
#endif

#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
#include <libavutil/channel_layout.h>
#include <libavutil/error.h>
#include <libavutil/frame.h>
#include <libavutil/mem.h>
#include <libavutil/pixfmt.h>
#include <libavutil/samplefmt.h>

#if defined(__clang__)
#pragma clang diagnostic pop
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

static_assert(LIBAVCODEC_VERSION_MAJOR == 62, "expected FFmpeg 8.0.1 libavcodec major 62");
static_assert(LIBAVUTIL_VERSION_MAJOR == 60, "expected FFmpeg 8.0.1 libavutil major 60");
static_assert(AV_INPUT_BUFFER_PADDING_SIZE == 64, "expected FFmpeg 64-byte packet padding");
static_assert(sizeof(void *) == sizeof(void (*)(void)), "expected POSIX dlsym function pointer size");
static_assert(sizeof(bobine_ffmpeg_status_t) == 4u, "status enum must match Blood i32");

static_assert(sizeof(bobine_ffmpeg_video_info_t) == 32u, "video info size must match Blood");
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

struct bobine_ffmpeg {
    bobine_ffmpeg_libs_t libs;
    AVCodecContext *ctx;
    AVPacket *pkt;
    AVFrame *frame;
    uint32_t codec_kind;
    bool has_pending_frame;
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
    return resolve_symbol(util, "avutil_version", &libs->avutil_version, sizeof libs->avutil_version)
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
    if (starts_with(base, "libdav1d.so") || starts_with(base, "libopus.so")) {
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

static int32_t map_send_result(int rc) {
    if (rc == 0) {
        return BOBINE_FFMPEG_OK;
    }
    if (rc == AVERROR(EAGAIN)) {
        return BOBINE_FFMPEG_AGAIN;
    }
    if (rc == AVERROR_EOF) {
        return BOBINE_FFMPEG_EOF;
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

static const AVCodec *find_decoder_for_kind(const bobine_ffmpeg_libs_t *libs, uint32_t kind) {
    switch (kind) {
        case BOBINE_FFMPEG_CODEC_H264:
            return libs->avcodec_find_decoder(AV_CODEC_ID_H264);
        case BOBINE_FFMPEG_CODEC_HEVC:
            return libs->avcodec_find_decoder(AV_CODEC_ID_HEVC);
        case BOBINE_FFMPEG_CODEC_VP9:
            return libs->avcodec_find_decoder(AV_CODEC_ID_VP9);
        case BOBINE_FFMPEG_CODEC_AV1: {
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
    if (out_status == nullptr) {
        return nullptr;
    }
    *out_status = BOBINE_FFMPEG_ERR_INVALID;

    bool is_video = is_video_codec(codec_kind);
    bool is_audio = is_audio_codec(codec_kind);
    if (!is_video && !is_audio) {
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

    const AVCodec *decoder = find_decoder_for_kind(&h->libs, codec_kind);
    if (decoder == nullptr) {
        status = BOBINE_FFMPEG_ERR_UNSUPPORTED;
        goto fail;
    }

    h->ctx = h->libs.avcodec_alloc_context3(decoder);
    if (h->ctx == nullptr) {
        status = BOBINE_FFMPEG_ERR_INTERNAL;
        goto fail;
    }

    h->ctx->thread_count = 1;
    h->ctx->time_base = (AVRational) { .num = tb_num, .den = tb_den };
    h->ctx->pkt_timebase = (AVRational) { .num = tb_num, .den = tb_den };
    if (is_video) {
        h->ctx->width = (int) width;
        h->ctx->height = (int) height;
    } else {
        if (sample_rate > 0u) {
            h->ctx->sample_rate = (int) sample_rate;
        }
        if (channels > 0u) {
            h->libs.av_channel_layout_default(&h->ctx->ch_layout, (int) channels);
        }
    }

    if (extradata_len > 0u) {
        size_t alloc_len = extradata_len + (size_t) AV_INPUT_BUFFER_PADDING_SIZE;
        if (alloc_len < extradata_len) {
            status = BOBINE_FFMPEG_ERR_INVALID;
            goto fail;
        }
        uint8_t *copy = h->libs.av_malloc(alloc_len);
        if (copy == nullptr) {
            status = BOBINE_FFMPEG_ERR_INTERNAL;
            goto fail;
        }
        memcpy(copy, extradata, extradata_len);
        memset(copy + extradata_len, 0, (size_t) AV_INPUT_BUFFER_PADDING_SIZE);
        h->ctx->extradata = copy;
        h->ctx->extradata_size = (int) extradata_len;
    }

    int rc = h->libs.avcodec_open2(h->ctx, decoder, nullptr);
    if (rc < 0) {
        if (rc == AVERROR(ENOMEM)) {
            status = BOBINE_FFMPEG_ERR_INTERNAL;
        } else if (rc == AVERROR_INVALIDDATA) {
            status = BOBINE_FFMPEG_ERR_INVALID;
        } else {
            status = BOBINE_FFMPEG_ERR_UNSUPPORTED;
        }
        goto fail;
    }

    h->pkt = h->libs.av_packet_alloc();
    h->frame = h->libs.av_frame_alloc();
    if (h->pkt == nullptr || h->frame == nullptr) {
        status = BOBINE_FFMPEG_ERR_INTERNAL;
        goto fail;
    }

    h->codec_kind = codec_kind;
    h->has_pending_frame = false;
    *out_status = BOBINE_FFMPEG_OK;
    return h;

fail:
    if (h->frame != nullptr) {
        h->libs.av_frame_free(&h->frame);
    }
    if (h->pkt != nullptr) {
        h->libs.av_packet_free(&h->pkt);
    }
    if (h->ctx != nullptr) {
        h->libs.av_channel_layout_uninit(&h->ctx->ch_layout);
        h->libs.avcodec_free_context(&h->ctx);
    }
    libs_close(&h->libs);
    free(h);
    *out_status = status;
    return nullptr;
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

    rc = handle->libs.avcodec_send_packet(handle->ctx, handle->pkt);
    handle->libs.av_packet_unref(handle->pkt);
    return map_send_result(rc);
}

int32_t bobine_ffmpeg_send_drain(bobine_ffmpeg_t *handle) {
    if (handle == nullptr || handle->ctx == nullptr) {
        return BOBINE_FFMPEG_ERR_INVALID;
    }
    int rc = handle->libs.avcodec_send_packet(handle->ctx, nullptr);
    return map_send_result(rc);
}

static void reset_pending_frame(bobine_ffmpeg_t *handle) {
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

    int32_t rc = receive_next_frame(handle);
    if (rc != BOBINE_FFMPEG_OK) {
        return rc;
    }

    AVFrame *frame = handle->frame;
    int format = frame->format;
    bool is_420 = format == AV_PIX_FMT_YUV420P || format == AV_PIX_FMT_YUVJ420P;
    bool is_422 = format == AV_PIX_FMT_YUV422P || format == AV_PIX_FMT_YUVJ422P;
    bool is_444 = format == AV_PIX_FMT_YUV444P || format == AV_PIX_FMT_YUVJ444P;
    if (!is_420 && !is_422 && !is_444) {
        reset_pending_frame(handle);
        return BOBINE_FFMPEG_ERR_UNSUPPORTED;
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
    out_info->width = (uint32_t) width;
    out_info->height = (uint32_t) height;
    out_info->y_bytes = y_bytes;
    out_info->u_bytes = c_bytes;
    out_info->v_bytes = c_bytes;

    int64_t pts = 0;
    if (frame_pts(frame, &pts)) {
        out_info->pts = pts;
        out_info->has_pts = 1u;
    }
    out_info->matrix = video_matrix_code(frame);
    out_info->range = video_range_code(frame, format);
    out_info->chroma = video_chroma_code(frame);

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

    reset_pending_frame(handle);
    return BOBINE_FFMPEG_OK;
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
    handle->libs.avcodec_flush_buffers(handle->ctx);
    return BOBINE_FFMPEG_OK;
}

void bobine_ffmpeg_close(bobine_ffmpeg_t *handle) {
    if (handle == nullptr) {
        return;
    }
    if (handle->frame != nullptr) {
        handle->libs.av_frame_free(&handle->frame);
    }
    if (handle->pkt != nullptr) {
        handle->libs.av_packet_free(&handle->pkt);
    }
    if (handle->ctx != nullptr) {
        handle->libs.av_channel_layout_uninit(&handle->ctx->ch_layout);
        handle->libs.avcodec_free_context(&handle->ctx);
    }
    libs_close(&handle->libs);
    free(handle);
}
