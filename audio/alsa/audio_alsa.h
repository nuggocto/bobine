#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct bobine_alsa bobine_alsa_t;

typedef enum bobine_alsa_status : int32_t {
    BOBINE_ALSA_OK = 0,
    BOBINE_ALSA_ERR_UNAVAILABLE = 1,
    BOBINE_ALSA_ERR_DEVICE_LOST = 2,
    BOBINE_ALSA_ERR_UNDERRUN = 3,
    BOBINE_ALSA_ERR_INTERRUPTED = 4,
    BOBINE_ALSA_ERR_INVALID = 5,
    BOBINE_ALSA_ERR_AGAIN = 6,
    BOBINE_ALSA_ERR_TIMEOUT = 7,
    BOBINE_ALSA_ERR_REPREPARED = -8,
} bobine_alsa_status_t;

enum bobine_alsa_format : uint8_t {
    BOBINE_ALSA_FORMAT_F32 = 0,
    BOBINE_ALSA_FORMAT_S16 = 1,
};

typedef struct bobine_alsa_config {
    uint32_t sample_rate;
    uint16_t channels;
    uint8_t format;
    uint8_t can_pause;
    uint32_t buffer_frames;
    uint32_t period_frames;
} bobine_alsa_config_t;

[[nodiscard]] bobine_alsa_t *bobine_alsa_open(
    const uint8_t *device,
    size_t device_len,
    uint32_t sample_rate,
    uint16_t channels,
    uint32_t buffer_frames,
    uint32_t period_frames,
    bobine_alsa_config_t *out_config,
    int32_t *out_status);

[[nodiscard]] bobine_alsa_status_t bobine_alsa_write_f32(
    bobine_alsa_t *handle,
    const float *samples,
    size_t sample_count,
    uint64_t frames,
    uint64_t *out_written);

[[nodiscard]] bobine_alsa_status_t bobine_alsa_write_s16(
    bobine_alsa_t *handle,
    const int16_t *samples,
    size_t sample_count,
    uint64_t frames,
    uint64_t *out_written);

[[nodiscard]] bobine_alsa_status_t bobine_alsa_wait_ready(
    bobine_alsa_t *handle,
    uint32_t timeout_ms);

[[nodiscard]] bobine_alsa_status_t bobine_alsa_query_delay(
    bobine_alsa_t *handle,
    uint64_t *out_avail,
    uint64_t *out_delay);

[[nodiscard]] bobine_alsa_status_t bobine_alsa_pause(
    bobine_alsa_t *handle,
    bool enable);

[[nodiscard]] bobine_alsa_status_t bobine_alsa_discard(bobine_alsa_t *handle);

[[nodiscard]] bobine_alsa_status_t bobine_alsa_drain(
    bobine_alsa_t *handle,
    uint32_t timeout_ms,
    uint64_t *out_remaining_delay);

void bobine_alsa_interrupt(bobine_alsa_t *handle);

void bobine_alsa_close(bobine_alsa_t *handle);

#ifdef __cplusplus
}
#endif
