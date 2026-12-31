#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct bobine_mpris bobine_mpris_t;

typedef enum bobine_mpris_status : int32_t {
    BOBINE_MPRIS_OK = 0,
    BOBINE_MPRIS_UNAVAILABLE = 1,
    BOBINE_MPRIS_ERR_INVALID = 2,
    BOBINE_MPRIS_ERR_BUF_SMALL = 3,
    BOBINE_MPRIS_ERR_INTERNAL = 4,
} bobine_mpris_status_t;

typedef enum bobine_mpris_playback : uint8_t {
    BOBINE_MPRIS_STOPPED = 0,
    BOBINE_MPRIS_PLAYING = 1,
    BOBINE_MPRIS_PAUSED = 2,
} bobine_mpris_playback_t;

typedef enum bobine_mpris_cmd_kind : int32_t {
    BOBINE_MPRIS_CMD_NONE = 0,
    BOBINE_MPRIS_CMD_PLAY = 1,
    BOBINE_MPRIS_CMD_PAUSE = 2,
    BOBINE_MPRIS_CMD_PLAY_PAUSE = 3,
    BOBINE_MPRIS_CMD_STOP = 4,
    BOBINE_MPRIS_CMD_NEXT = 5,
    BOBINE_MPRIS_CMD_PREVIOUS = 6,
    BOBINE_MPRIS_CMD_SEEK = 7,
    BOBINE_MPRIS_CMD_SET_POSITION = 8,
    BOBINE_MPRIS_CMD_SET_VOLUME = 9,
    BOBINE_MPRIS_CMD_SET_RATE = 10,
    BOBINE_MPRIS_CMD_RAISE = 11,
    BOBINE_MPRIS_CMD_QUIT = 12,
} bobine_mpris_cmd_kind_t;

typedef struct bobine_mpris_scalars {
    int64_t position_us;
    int64_t length_us;
    double rate;
    double volume;
    uint8_t playback_status;
    uint8_t can_go_next;
    uint8_t can_go_previous;
    uint8_t can_play;
    uint8_t can_pause;
    uint8_t can_seek;
    uint8_t is_private;
    uint8_t has_length;
} bobine_mpris_scalars_t;

typedef struct bobine_mpris_cmd {
    int32_t kind;
    int32_t reserved;
    int64_t arg_i64;
} bobine_mpris_cmd_t;

[[nodiscard]] bobine_mpris_t *bobine_mpris_open(int32_t *out_status);

[[nodiscard]] bobine_mpris_t *bobine_mpris_open_at(
    const uint8_t *addr,
    size_t addr_len,
    int32_t *out_status);

[[nodiscard]] int32_t bobine_mpris_bus_name(
    bobine_mpris_t *handle,
    uint8_t *out_buf,
    size_t out_cap,
    uint32_t *out_len);

[[nodiscard]] int32_t bobine_mpris_update(
    bobine_mpris_t *handle,
    const bobine_mpris_scalars_t *scalars,
    const uint8_t *track_id,
    size_t track_id_len,
    const uint8_t *title,
    size_t title_len,
    const uint8_t *artist,
    size_t artist_len,
    const uint8_t *album,
    size_t album_len,
    const uint8_t *url,
    size_t url_len,
    const uint8_t *art_url,
    size_t art_url_len);

[[nodiscard]] int32_t bobine_mpris_emit_seeked(
    bobine_mpris_t *handle,
    int64_t position_us);

[[nodiscard]] int32_t bobine_mpris_poll(
    bobine_mpris_t *handle,
    bobine_mpris_cmd_t *out_cmd);

void bobine_mpris_close(bobine_mpris_t *handle);

#ifdef __cplusplus
}
#endif
