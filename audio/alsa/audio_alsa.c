#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "audio_alsa.h"

#include <alsa/asoundlib.h>
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <unistd.h>

#define BOBINE_ALSA_MAX_SAMPLE_RATE 768000u
#define BOBINE_ALSA_MAX_CHANNELS 64u
#define BOBINE_ALSA_MAX_FRAMES 1000000u
#define BOBINE_ALSA_MAX_POLL_FDS 8
#define BOBINE_ALSA_DRAIN_SLICE_MS 10u
#define BOBINE_ALSA_OP_ATTEMPTS 4u

static_assert(sizeof(bobine_alsa_config_t) == 16u, "bobine_alsa_config_t size must match Blood");
static_assert(_Alignof(bobine_alsa_config_t) == 4u, "bobine_alsa_config_t alignment must match Blood");
static_assert(offsetof(bobine_alsa_config_t, sample_rate) == 0u, "sample_rate offset must match Blood");
static_assert(offsetof(bobine_alsa_config_t, channels) == 4u, "channels offset must match Blood");
static_assert(offsetof(bobine_alsa_config_t, format) == 6u, "format offset must match Blood");
static_assert(offsetof(bobine_alsa_config_t, can_pause) == 7u, "can_pause offset must match Blood");
static_assert(offsetof(bobine_alsa_config_t, buffer_frames) == 8u, "buffer_frames offset must match Blood");
static_assert(offsetof(bobine_alsa_config_t, period_frames) == 12u, "period_frames offset must match Blood");

struct bobine_alsa {
    snd_pcm_t *pcm;
    int wake_fd;
    uint32_t sample_rate;
    uint16_t channels;
    uint8_t format;
    bool can_pause;
    uint32_t buffer_frames;
    uint32_t period_frames;
    bool dead;
};

static bool consume_wake_fd(bobine_alsa_t *h) {
    if (h == nullptr || h->wake_fd < 0) {
        return false;
    }
    for (;;) {
        uint64_t value = 0u;
        ssize_t got = read(h->wake_fd, &value, sizeof value);
        if (got == (ssize_t) sizeof value) {
            return true;
        }
        if (got < 0 && errno == EINTR) {
            continue;
        }
        return false;
    }
}

static void signal_wake(bobine_alsa_t *h) {
    if (h == nullptr || h->wake_fd < 0) {
        return;
    }
    uint64_t one = 1u;
    for (;;) {
        ssize_t written = write(h->wake_fd, &one, sizeof one);
        if (written == (ssize_t) sizeof one) {
            return;
        }
        if (written < 0 && errno == EINTR) {
            continue;
        }
        // EAGAIN means the eventfd counter is already saturated, so the wake is pending.
        return;
    }
}

static bool drop_and_prepare(bobine_alsa_t *h) {
    if (h == nullptr || h->pcm == nullptr || h->dead) {
        return false;
    }
    if (snd_pcm_drop(h->pcm) < 0) {
        h->dead = true;
        return false;
    }
    if (snd_pcm_prepare(h->pcm) < 0) {
        h->dead = true;
        return false;
    }
    return true;
}

static uint64_t pending_delay_bound(bobine_alsa_t *h) {
    snd_pcm_sframes_t avail = 0;
    snd_pcm_sframes_t delay = 0;
    int rc = 0;
    do {
        rc = (int) snd_pcm_avail_delay(h->pcm, &avail, &delay);
    } while (rc < 0 && -rc == EINTR);
    if (rc < 0) {
        if (-rc == EPIPE) {
            return 0u;
        }
        // PipeWire-ALSA delay can exceed buffer_frames, so an unknown delay stays conservative.
        return UINT64_MAX;
    }
    if (delay <= 0) {
        return 0u;
    }
    return (uint64_t) delay;
}

static bobine_alsa_status_t map_pcm_error(bobine_alsa_t *h, int rc) {
    int err = -rc;

    if (err == EAGAIN) {
        return BOBINE_ALSA_ERR_AGAIN;
    }
    if (err == EINTR) {
        return BOBINE_ALSA_ERR_INTERRUPTED;
    }
    if (err == EPIPE) {
        if (snd_pcm_prepare(h->pcm) < 0) {
            h->dead = true;
            return BOBINE_ALSA_ERR_DEVICE_LOST;
        }
        return BOBINE_ALSA_ERR_UNDERRUN;
    }
    if (err == ESTRPIPE) {
        int resumed = snd_pcm_resume(h->pcm);
        if (resumed >= 0) {
            return BOBINE_ALSA_ERR_AGAIN;
        }
        if (-resumed == EAGAIN) {
            // Leave retry pacing to callers so PoolTasks workers never run native poll().
            return BOBINE_ALSA_ERR_TIMEOUT;
        }
        // Drivers without hardware resume return -ENOSYS; re-prepare drops the stale ring.
        if (-resumed == ENOSYS) {
            if (snd_pcm_prepare(h->pcm) < 0) {
                h->dead = true;
                return BOBINE_ALSA_ERR_DEVICE_LOST;
            }
            return BOBINE_ALSA_ERR_REPREPARED;
        }
        h->dead = true;
        return BOBINE_ALSA_ERR_DEVICE_LOST;
    }
    if (err == ENODEV || err == EIO || err == EBADFD || err == ENXIO) {
        h->dead = true;
        return BOBINE_ALSA_ERR_DEVICE_LOST;
    }
    if (err == EINVAL) {
        return BOBINE_ALSA_ERR_INVALID;
    }

    h->dead = true;
    return BOBINE_ALSA_ERR_DEVICE_LOST;
}

static bool configure_hw_params(
    bobine_alsa_t *h,
    uint32_t requested_rate,
    uint16_t requested_channels,
    uint32_t requested_buffer,
    uint32_t requested_period,
    bobine_alsa_config_t *out_config) {
    snd_pcm_hw_params_t *params = nullptr;
    if (snd_pcm_hw_params_malloc(&params) < 0) {
        return false;
    }

    bool ok = false;
    do {
        if (snd_pcm_hw_params_any(h->pcm, params) < 0) {
            break;
        }
        if (snd_pcm_hw_params_set_access(h->pcm, params, SND_PCM_ACCESS_RW_INTERLEAVED) < 0) {
            break;
        }
        if (snd_pcm_hw_params_set_format(h->pcm, params, SND_PCM_FORMAT_FLOAT_LE) < 0) {
            if (snd_pcm_hw_params_set_format(h->pcm, params, SND_PCM_FORMAT_S16_LE) < 0) {
                break;
            }
        }

        unsigned int rate = (unsigned int) requested_rate;
        int dir = 0;
        if (snd_pcm_hw_params_set_rate_near(h->pcm, params, &rate, &dir) < 0) {
            break;
        }

        unsigned int channels = (unsigned int) requested_channels;
        if (snd_pcm_hw_params_set_channels_near(h->pcm, params, &channels) < 0) {
            break;
        }

        uint64_t default_buffer = ((uint64_t) rate * 80u) / 1000u;
        uint64_t default_period = ((uint64_t) rate * 20u) / 1000u;
        snd_pcm_uframes_t buffer_frames =
            (snd_pcm_uframes_t) (requested_buffer == 0u ? default_buffer : (uint64_t) requested_buffer);
        snd_pcm_uframes_t period_frames =
            (snd_pcm_uframes_t) (requested_period == 0u ? default_period : (uint64_t) requested_period);
        if (buffer_frames == 0u || period_frames == 0u) {
            break;
        }

        int period_dir = 0;
        if (snd_pcm_hw_params_set_period_size_near(h->pcm, params, &period_frames, &period_dir) < 0) {
            break;
        }
        if (snd_pcm_hw_params_set_buffer_size_near(h->pcm, params, &buffer_frames) < 0) {
            break;
        }
        if (snd_pcm_hw_params(h->pcm, params) < 0) {
            break;
        }

        snd_pcm_format_t format = SND_PCM_FORMAT_UNKNOWN;
        if (snd_pcm_hw_params_get_format(params, &format) < 0) {
            break;
        }
        unsigned int actual_rate = 0u;
        int rate_dir = 0;
        if (snd_pcm_hw_params_get_rate(params, &actual_rate, &rate_dir) < 0) {
            break;
        }
        unsigned int actual_channels = 0u;
        if (snd_pcm_hw_params_get_channels(params, &actual_channels) < 0) {
            break;
        }
        snd_pcm_uframes_t actual_buffer = 0u;
        if (snd_pcm_hw_params_get_buffer_size(params, &actual_buffer) < 0) {
            break;
        }
        snd_pcm_uframes_t actual_period = 0u;
        int actual_period_dir = 0;
        if (snd_pcm_hw_params_get_period_size(params, &actual_period, &actual_period_dir) < 0) {
            break;
        }
        if (actual_rate == 0u || actual_channels == 0u || actual_channels > BOBINE_ALSA_MAX_CHANNELS) {
            break;
        }
        if (actual_buffer > (snd_pcm_uframes_t) UINT32_MAX || actual_period > (snd_pcm_uframes_t) UINT32_MAX) {
            break;
        }

        uint8_t format_code = 0u;
        if (format == SND_PCM_FORMAT_FLOAT_LE) {
            format_code = BOBINE_ALSA_FORMAT_F32;
        } else if (format == SND_PCM_FORMAT_S16_LE) {
            format_code = BOBINE_ALSA_FORMAT_S16;
        } else {
            break;
        }

        int can_pause = snd_pcm_hw_params_can_pause(params);
        h->sample_rate = (uint32_t) actual_rate;
        h->channels = (uint16_t) actual_channels;
        h->format = format_code;
        h->can_pause = can_pause > 0;
        h->buffer_frames = (uint32_t) actual_buffer;
        h->period_frames = (uint32_t) actual_period;

        out_config->sample_rate = h->sample_rate;
        out_config->channels = h->channels;
        out_config->format = h->format;
        out_config->can_pause = h->can_pause ? 1u : 0u;
        out_config->buffer_frames = h->buffer_frames;
        out_config->period_frames = h->period_frames;
        ok = true;
    } while (false);

    snd_pcm_hw_params_free(params);
    return ok;
}

bobine_alsa_t *bobine_alsa_open(
    const uint8_t *device,
    size_t device_len,
    uint32_t sample_rate,
    uint16_t channels,
    uint32_t buffer_frames,
    uint32_t period_frames,
    bobine_alsa_config_t *out_config,
    int32_t *out_status) {
    if (out_status != nullptr) {
        *out_status = BOBINE_ALSA_ERR_INVALID;
    }
    if (out_config == nullptr || out_status == nullptr) {
        return nullptr;
    }
    *out_config = (bobine_alsa_config_t) {0};

    if (sample_rate == 0u || sample_rate > BOBINE_ALSA_MAX_SAMPLE_RATE || channels == 0u ||
        channels > BOBINE_ALSA_MAX_CHANNELS || buffer_frames > BOBINE_ALSA_MAX_FRAMES ||
        period_frames > BOBINE_ALSA_MAX_FRAMES) {
        return nullptr;
    }

    char name[256];
    static const char default_name[] = "default";
    if (device == nullptr || device_len == 0u) {
        memcpy(name, default_name, sizeof default_name);
    } else {
        if (device_len >= sizeof name) {
            return nullptr;
        }
        for (size_t i = 0u; i < device_len; i += 1u) {
            if (device[i] == 0u) {
                return nullptr;
            }
        }
        memcpy(name, device, device_len);
        name[device_len] = '\0';
    }

    bobine_alsa_status_t status = BOBINE_ALSA_ERR_INVALID;
    bobine_alsa_t *h = calloc(1u, sizeof *h);
    if (h == nullptr) {
        *out_status = (int32_t) BOBINE_ALSA_ERR_UNAVAILABLE;
        return nullptr;
    }
    h->wake_fd = -1;
    h->pcm = nullptr;

    if (snd_pcm_open(&h->pcm, name, SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK) < 0) {
        h->pcm = nullptr;
        status = BOBINE_ALSA_ERR_UNAVAILABLE;
        goto fail;
    }
    if (!configure_hw_params(h, sample_rate, channels, buffer_frames, period_frames, out_config)) {
        status = BOBINE_ALSA_ERR_INVALID;
        goto fail;
    }
    if (snd_pcm_prepare(h->pcm) < 0) {
        status = BOBINE_ALSA_ERR_INVALID;
        goto fail;
    }
    h->wake_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (h->wake_fd < 0) {
        status = BOBINE_ALSA_ERR_UNAVAILABLE;
        goto fail;
    }

    *out_status = (int32_t) BOBINE_ALSA_OK;
    return h;

fail:
    if (h->pcm != nullptr) {
        snd_pcm_close(h->pcm);
        h->pcm = nullptr;
    }
    if (h->wake_fd >= 0) {
        close(h->wake_fd);
    }
    free(h);
    *out_config = (bobine_alsa_config_t) {0};
    *out_status = (int32_t) status;
    return nullptr;
}

static bobine_alsa_status_t write_common(
    bobine_alsa_t *h,
    const void *samples,
    size_t sample_count,
    uint64_t frames,
    uint64_t *out_written) {
    if (h == nullptr || h->pcm == nullptr || out_written == nullptr) {
        return BOBINE_ALSA_ERR_INVALID;
    }
    *out_written = 0u;
    if (h->dead) {
        return BOBINE_ALSA_ERR_DEVICE_LOST;
    }
    if (frames == 0u) {
        return BOBINE_ALSA_OK;
    }
    if (samples == nullptr) {
        return BOBINE_ALSA_ERR_INVALID;
    }
    if (h->channels == 0u || frames > (uint64_t) SIZE_MAX / (uint64_t) h->channels) {
        return BOBINE_ALSA_ERR_INVALID;
    }
    size_t needed = (size_t) frames * (size_t) h->channels;
    if (sample_count < needed) {
        return BOBINE_ALSA_ERR_INVALID;
    }

    snd_pcm_sframes_t rc = snd_pcm_writei(h->pcm, samples, (snd_pcm_uframes_t) frames);
    if (rc > 0) {
        uint64_t written = (uint64_t) rc;
        if (written > frames) {
            written = frames;
        }
        *out_written = written;
        return BOBINE_ALSA_OK;
    }
    if (rc == 0) {
        return BOBINE_ALSA_ERR_AGAIN;
    }
    return map_pcm_error(h, (int) rc);
}

bobine_alsa_status_t bobine_alsa_write_f32(
    bobine_alsa_t *handle,
    const float *samples,
    size_t sample_count,
    uint64_t frames,
    uint64_t *out_written) {
    if (handle != nullptr && handle->format != BOBINE_ALSA_FORMAT_F32) {
        return BOBINE_ALSA_ERR_INVALID;
    }
    return write_common(handle, samples, sample_count, frames, out_written);
}

bobine_alsa_status_t bobine_alsa_write_s16(
    bobine_alsa_t *handle,
    const int16_t *samples,
    size_t sample_count,
    uint64_t frames,
    uint64_t *out_written) {
    if (handle != nullptr && handle->format != BOBINE_ALSA_FORMAT_S16) {
        return BOBINE_ALSA_ERR_INVALID;
    }
    return write_common(handle, samples, sample_count, frames, out_written);
}

bobine_alsa_status_t bobine_alsa_wait_ready(bobine_alsa_t *handle, uint32_t timeout_ms) {
    bobine_alsa_t *h = handle;
    if (h == nullptr || h->pcm == nullptr || h->wake_fd < 0) {
        return BOBINE_ALSA_ERR_INVALID;
    }
    if (h->dead) {
        return BOBINE_ALSA_ERR_DEVICE_LOST;
    }

    int nfds = snd_pcm_poll_descriptors_count(h->pcm);
    if (nfds < 0) {
        h->dead = true;
        return BOBINE_ALSA_ERR_DEVICE_LOST;
    }
    if (nfds == 0 || nfds > BOBINE_ALSA_MAX_POLL_FDS - 1) {
        return BOBINE_ALSA_ERR_INVALID;
    }

    struct pollfd pfds[BOBINE_ALSA_MAX_POLL_FDS];
    memset(pfds, 0, sizeof pfds);
    int filled = snd_pcm_poll_descriptors(h->pcm, pfds, (unsigned int) nfds);
    if (filled != nfds) {
        h->dead = true;
        return BOBINE_ALSA_ERR_DEVICE_LOST;
    }
    pfds[nfds].fd = h->wake_fd;
    pfds[nfds].events = POLLIN;
    pfds[nfds].revents = 0;

    if (consume_wake_fd(h)) {
        return BOBINE_ALSA_ERR_INTERRUPTED;
    }

    int timeout = timeout_ms > (uint32_t) INT_MAX ? INT_MAX : (int) timeout_ms;
    int rc = poll(pfds, (nfds_t) (nfds + 1), timeout);
    if (rc < 0) {
        if (errno == EINTR) {
            return BOBINE_ALSA_ERR_INTERRUPTED;
        }
        h->dead = true;
        return BOBINE_ALSA_ERR_DEVICE_LOST;
    }
    if (rc == 0) {
        return BOBINE_ALSA_ERR_AGAIN;
    }

    if (pfds[nfds].revents != 0) {
        (void) consume_wake_fd(h);
        return BOBINE_ALSA_ERR_INTERRUPTED;
    }

    unsigned short revents = 0u;
    if (snd_pcm_poll_descriptors_revents(h->pcm, pfds, (unsigned int) nfds, &revents) < 0) {
        h->dead = true;
        return BOBINE_ALSA_ERR_DEVICE_LOST;
    }
    if ((revents & POLLHUP) != 0) {
        h->dead = true;
        return BOBINE_ALSA_ERR_DEVICE_LOST;
    }
    if ((revents & POLLERR) != 0) {
        snd_pcm_state_t pcm_state = snd_pcm_state(h->pcm);
        if (pcm_state == SND_PCM_STATE_XRUN) {
            if (snd_pcm_prepare(h->pcm) < 0) {
                h->dead = true;
                return BOBINE_ALSA_ERR_DEVICE_LOST;
            }
            return BOBINE_ALSA_ERR_UNDERRUN;
        }
        if (pcm_state == SND_PCM_STATE_SUSPENDED) {
            return map_pcm_error(h, -ESTRPIPE);
        }
        h->dead = true;
        return BOBINE_ALSA_ERR_DEVICE_LOST;
    }
    if ((revents & POLLOUT) != 0) {
        return BOBINE_ALSA_OK;
    }
    return BOBINE_ALSA_ERR_AGAIN;
}

static bobine_alsa_status_t query_delay_bounded(
    bobine_alsa_t *h,
    uint64_t *out_avail,
    uint64_t *out_delay) {
    for (unsigned int attempt = 0u; attempt < BOBINE_ALSA_OP_ATTEMPTS; attempt += 1u) {
        snd_pcm_sframes_t avail = 0;
        snd_pcm_sframes_t delay = 0;
        int rc = (int) snd_pcm_avail_delay(h->pcm, &avail, &delay);
        if (rc >= 0) {
            *out_avail = avail > 0 ? (uint64_t) avail : 0u;
            *out_delay = delay > 0 ? (uint64_t) delay : 0u;
            return BOBINE_ALSA_OK;
        }
        bobine_alsa_status_t mapped = map_pcm_error(h, rc);
        if (mapped == BOBINE_ALSA_ERR_AGAIN) {
            continue;
        }
        return mapped;
    }
    return BOBINE_ALSA_ERR_TIMEOUT;
}

bobine_alsa_status_t bobine_alsa_query_delay(
    bobine_alsa_t *handle,
    uint64_t *out_avail,
    uint64_t *out_delay) {
    bobine_alsa_t *h = handle;
    if (h == nullptr || h->pcm == nullptr || out_avail == nullptr || out_delay == nullptr) {
        return BOBINE_ALSA_ERR_INVALID;
    }
    if (h->dead) {
        return BOBINE_ALSA_ERR_DEVICE_LOST;
    }
    return query_delay_bounded(h, out_avail, out_delay);
}

bobine_alsa_status_t bobine_alsa_pause(bobine_alsa_t *handle, bool enable) {
    bobine_alsa_t *h = handle;
    if (h == nullptr || h->pcm == nullptr) {
        return BOBINE_ALSA_ERR_INVALID;
    }
    if (h->dead) {
        return BOBINE_ALSA_ERR_DEVICE_LOST;
    }
    if (!h->can_pause) {
        return BOBINE_ALSA_ERR_INVALID;
    }

    for (unsigned int attempt = 0u; attempt < BOBINE_ALSA_OP_ATTEMPTS; attempt += 1u) {
        // ALSA rejects snd_pcm_pause with -EBADFD when no stream is running yet.
        snd_pcm_state_t state = snd_pcm_state(h->pcm);
        if (state == SND_PCM_STATE_SUSPENDED) {
            bobine_alsa_status_t recovered = map_pcm_error(h, -ESTRPIPE);
            if (recovered != BOBINE_ALSA_ERR_AGAIN) {
                return recovered;
            }
            state = snd_pcm_state(h->pcm);
            if (state == SND_PCM_STATE_SUSPENDED) {
                continue;
            }
        }
        if (state == SND_PCM_STATE_PREPARED || state == SND_PCM_STATE_SETUP) {
            return BOBINE_ALSA_OK;
        }
        if ((enable && state == SND_PCM_STATE_PAUSED)
            || (!enable && state == SND_PCM_STATE_RUNNING)) {
            return BOBINE_ALSA_OK;
        }
        if (state == SND_PCM_STATE_DISCONNECTED) {
            h->dead = true;
            return BOBINE_ALSA_ERR_DEVICE_LOST;
        }
        if (state == SND_PCM_STATE_XRUN) {
            if (snd_pcm_prepare(h->pcm) < 0) {
                h->dead = true;
                return BOBINE_ALSA_ERR_DEVICE_LOST;
            }
            return BOBINE_ALSA_ERR_UNDERRUN;
        }
        int rc = snd_pcm_pause(h->pcm, enable ? 1 : 0);
        if (rc >= 0) {
            return BOBINE_ALSA_OK;
        }
        bobine_alsa_status_t mapped = map_pcm_error(h, rc);
        if (mapped == BOBINE_ALSA_ERR_AGAIN) {
            continue;
        }
        return mapped;
    }
    return BOBINE_ALSA_ERR_TIMEOUT;
}

static bobine_alsa_status_t drop_bounded(bobine_alsa_t *h) {
    for (unsigned int attempt = 0u; attempt < BOBINE_ALSA_OP_ATTEMPTS; attempt += 1u) {
        int rc = snd_pcm_drop(h->pcm);
        if (rc >= 0) {
            return BOBINE_ALSA_OK;
        }
        bobine_alsa_status_t mapped = map_pcm_error(h, rc);
        if (mapped == BOBINE_ALSA_ERR_AGAIN) {
            continue;
        }
        return mapped;
    }
    return BOBINE_ALSA_ERR_TIMEOUT;
}

static bobine_alsa_status_t prepare_bounded(bobine_alsa_t *h) {
    for (unsigned int attempt = 0u; attempt < BOBINE_ALSA_OP_ATTEMPTS; attempt += 1u) {
        int rc = snd_pcm_prepare(h->pcm);
        if (rc >= 0) {
            return BOBINE_ALSA_OK;
        }
        bobine_alsa_status_t mapped = map_pcm_error(h, rc);
        if (mapped == BOBINE_ALSA_ERR_AGAIN) {
            continue;
        }
        return mapped;
    }
    return BOBINE_ALSA_ERR_TIMEOUT;
}

bobine_alsa_status_t bobine_alsa_discard(bobine_alsa_t *handle) {
    bobine_alsa_t *h = handle;
    if (h == nullptr || h->pcm == nullptr) {
        return BOBINE_ALSA_ERR_INVALID;
    }
    if (h->dead) {
        return BOBINE_ALSA_ERR_DEVICE_LOST;
    }

    bobine_alsa_status_t dropped = drop_bounded(h);
    if (dropped != BOBINE_ALSA_OK) {
        return dropped;
    }
    if (h->dead) {
        return BOBINE_ALSA_ERR_DEVICE_LOST;
    }
    bobine_alsa_status_t prepared = prepare_bounded(h);
    if (prepared != BOBINE_ALSA_OK) {
        if (prepared == BOBINE_ALSA_ERR_TIMEOUT || prepared == BOBINE_ALSA_ERR_REPREPARED) {
            return prepared;
        }
        h->dead = true;
        return BOBINE_ALSA_ERR_DEVICE_LOST;
    }
    return BOBINE_ALSA_OK;
}

bobine_alsa_status_t bobine_alsa_drain(
    bobine_alsa_t *handle,
    uint32_t timeout_ms,
    uint64_t *out_remaining_delay) {
    if (out_remaining_delay == nullptr) {
        return BOBINE_ALSA_ERR_INVALID;
    }
    *out_remaining_delay = 0u;

    bobine_alsa_t *h = handle;
    if (h == nullptr || h->pcm == nullptr) {
        return BOBINE_ALSA_ERR_INVALID;
    }
    if (h->dead) {
        return BOBINE_ALSA_ERR_DEVICE_LOST;
    }

    snd_pcm_state_t pcm_state = snd_pcm_state(h->pcm);
    if (pcm_state == SND_PCM_STATE_PAUSED) {
        return BOBINE_ALSA_ERR_INVALID;
    }

    if (consume_wake_fd(h)) {
        *out_remaining_delay = pending_delay_bound(h);
        if (!drop_and_prepare(h)) {
            return BOBINE_ALSA_ERR_DEVICE_LOST;
        }
        return BOBINE_ALSA_ERR_INTERRUPTED;
    }

    bobine_alsa_status_t result = BOBINE_ALSA_OK;
    uint64_t waited_ms = 0u;

    for (;;) {
        pcm_state = snd_pcm_state(h->pcm);
        if (pcm_state == SND_PCM_STATE_PAUSED) {
            return BOBINE_ALSA_ERR_INVALID;
        }
        if (pcm_state == SND_PCM_STATE_DISCONNECTED) {
            h->dead = true;
            return BOBINE_ALSA_ERR_DEVICE_LOST;
        }

        uint64_t wait_bound = UINT64_MAX;
        bool retry_sleep = false;
        if (pcm_state == SND_PCM_STATE_SUSPENDED) {
            bobine_alsa_status_t rc = map_pcm_error(h, -ESTRPIPE);
            if (rc == BOBINE_ALSA_ERR_AGAIN) {
                continue;
            }
            if (rc == BOBINE_ALSA_ERR_TIMEOUT) {
                wait_bound = UINT64_MAX;
                retry_sleep = true;
            } else {
                result = rc;
                break;
            }
        }

        if (!retry_sleep) {
            if (pcm_state == SND_PCM_STATE_XRUN || pcm_state == SND_PCM_STATE_SETUP
                || pcm_state == SND_PCM_STATE_PREPARED || pcm_state == SND_PCM_STATE_OPEN) {
                *out_remaining_delay = 0u;
                result = BOBINE_ALSA_OK;
                break;
            }
            if (pcm_state != SND_PCM_STATE_RUNNING && pcm_state != SND_PCM_STATE_DRAINING) {
                *out_remaining_delay = 0u;
                result = BOBINE_ALSA_OK;
                break;
            }

            snd_pcm_sframes_t avail = 0;
            snd_pcm_sframes_t delay = 0;
            int rc = (int) snd_pcm_avail_delay(h->pcm, &avail, &delay);
            if (rc < 0) {
                int err = -rc;
                if (err == EPIPE) {
                    *out_remaining_delay = 0u;
                    result = BOBINE_ALSA_OK;
                    break;
                }
                if (err == EINTR) {
                    *out_remaining_delay = pending_delay_bound(h);
                    result = BOBINE_ALSA_ERR_INTERRUPTED;
                    break;
                }
                bobine_alsa_status_t mapped = map_pcm_error(h, rc);
                if (mapped == BOBINE_ALSA_ERR_AGAIN || mapped == BOBINE_ALSA_ERR_TIMEOUT) {
                    wait_bound = UINT64_MAX;
                } else if (mapped == BOBINE_ALSA_ERR_INTERRUPTED) {
                    *out_remaining_delay = pending_delay_bound(h);
                    result = BOBINE_ALSA_ERR_INTERRUPTED;
                    break;
                } else if (mapped == BOBINE_ALSA_ERR_DEVICE_LOST) {
                    h->dead = true;
                    return BOBINE_ALSA_ERR_DEVICE_LOST;
                } else {
                    result = mapped;
                    break;
                }
            } else if (delay <= 0) {
                *out_remaining_delay = 0u;
                result = BOBINE_ALSA_OK;
                break;
            } else {
                wait_bound = (uint64_t) delay;
            }
        }

        // Share the deadline and wake check between a known delay and an -EAGAIN retry.
        if (consume_wake_fd(h)) {
            *out_remaining_delay = wait_bound;
            result = BOBINE_ALSA_ERR_INTERRUPTED;
            break;
        }
        if (waited_ms >= (uint64_t) timeout_ms) {
            *out_remaining_delay = wait_bound;
            result = BOBINE_ALSA_ERR_TIMEOUT;
            break;
        }

        uint64_t remaining = (uint64_t) timeout_ms - waited_ms;
        uint32_t slice = remaining > (uint64_t) BOBINE_ALSA_DRAIN_SLICE_MS
            ? BOBINE_ALSA_DRAIN_SLICE_MS
            : (uint32_t) remaining;
        struct pollfd pfd = { .fd = h->wake_fd, .events = POLLIN, .revents = 0 };
        int polled = poll(&pfd, 1u, (int) slice);
        waited_ms += (uint64_t) slice;
        if (polled < 0) {
            if (errno == EINTR) {
                *out_remaining_delay = wait_bound;
                result = BOBINE_ALSA_ERR_INTERRUPTED;
                break;
            }
            h->dead = true;
            return BOBINE_ALSA_ERR_DEVICE_LOST;
        }
        if (polled > 0 && (pfd.revents & (POLLIN | POLLERR | POLLHUP)) != 0) {
            (void) consume_wake_fd(h);
            *out_remaining_delay = wait_bound;
            result = BOBINE_ALSA_ERR_INTERRUPTED;
            break;
        }
    }

    if (result == BOBINE_ALSA_OK || result == BOBINE_ALSA_ERR_TIMEOUT || result == BOBINE_ALSA_ERR_INTERRUPTED) {
        if (!drop_and_prepare(h)) {
            return BOBINE_ALSA_ERR_DEVICE_LOST;
        }
    }
    return result;
}

void bobine_alsa_interrupt(bobine_alsa_t *handle) {
    if (handle == nullptr) {
        return;
    }
    signal_wake(handle);
}

void bobine_alsa_close(bobine_alsa_t *handle) {
    if (handle == nullptr) {
        return;
    }
    if (handle->wake_fd >= 0) {
        signal_wake(handle);
    }
    if (handle->pcm != nullptr) {
        snd_pcm_drop(handle->pcm);
        snd_pcm_close(handle->pcm);
        handle->pcm = nullptr;
    }
    if (handle->wake_fd >= 0) {
        close(handle->wake_fd);
        handle->wake_fd = -1;
    }
    free(handle);
}
