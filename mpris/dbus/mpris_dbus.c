#define _POSIX_C_SOURCE 200809L

#include "mpris_dbus.h"

#include <dlfcn.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// ABI-compatible declarations so builds never depend on libdbus-1-dev headers.
typedef struct DBusConnection DBusConnection;
typedef struct DBusMessage DBusMessage;

typedef struct bobine_dbus_error {
    const char *name;
    const char *message;
    unsigned int flags;
    unsigned char padding[12];
} bobine_dbus_error_t;

typedef struct bobine_dbus_iter {
    void *dummy1;
    void *dummy2;
    uint32_t dummy3;
    int32_t dummy4;
    int32_t dummy5;
    int32_t dummy6;
    int32_t dummy7;
    int32_t dummy8;
    int32_t dummy9;
    int32_t dummy10;
    int32_t dummy11;
    int32_t pad1;
    void *pad2;
    void *pad3;
} bobine_dbus_iter_t;

typedef struct bobine_dbus_vtable {
    void (*unregister_function)(DBusConnection *, void *);
    int (*message_function)(DBusConnection *, DBusMessage *, void *);
    void (*dbus_internal_pad1)(void *);
    void *dbus_internal_pad2;
    void *dbus_internal_pad3;
    void *dbus_internal_pad4;
} bobine_dbus_vtable_t;

static_assert(sizeof(bobine_dbus_error_t) == 32u, "DBusError size must match Linux x86_64 ABI");
static_assert(_Alignof(bobine_dbus_error_t) == 8u, "DBusError align must match Linux x86_64 ABI");
static_assert(offsetof(bobine_dbus_error_t, name) == 0u, "DBusError.name offset");
static_assert(offsetof(bobine_dbus_error_t, message) == 8u, "DBusError.message offset");
static_assert(sizeof(bobine_dbus_iter_t) == 72u, "DBusMessageIter size must match Linux x86_64 ABI");
static_assert(_Alignof(bobine_dbus_iter_t) == 8u, "DBusMessageIter align must match Linux x86_64 ABI");
static_assert(sizeof(bobine_dbus_vtable_t) == 48u, "DBusObjectPathVTable size must match Linux x86_64 ABI");
static_assert(_Alignof(bobine_dbus_vtable_t) == 8u, "DBusObjectPathVTable align must match Linux x86_64 ABI");
static_assert(offsetof(bobine_dbus_vtable_t, message_function) == 8u, "DBusObjectPathVTable.message_function offset");

static_assert(sizeof(bobine_mpris_scalars_t) == 40u, "scalars size must match Blood");
static_assert(_Alignof(bobine_mpris_scalars_t) == 8u, "scalars align must match Blood");
static_assert(offsetof(bobine_mpris_scalars_t, playback_status) == 32u, "scalars playback_status offset");
static_assert(offsetof(bobine_mpris_scalars_t, has_length) == 39u, "scalars has_length offset");
static_assert(sizeof(bobine_mpris_cmd_t) == 16u, "cmd size must match Blood");
static_assert(_Alignof(bobine_mpris_cmd_t) == 8u, "cmd align must match Blood");
static_assert(offsetof(bobine_mpris_cmd_t, arg_i64) == 8u, "cmd arg_i64 offset");
static_assert(sizeof(void *) == sizeof(void (*)(void)), "POSIX dlsym pointer size");

constexpr int BOBINE_DBUS_BUS_SESSION = 0;
constexpr unsigned int BOBINE_DBUS_NAME_FLAG_DO_NOT_QUEUE = 4u;
constexpr int BOBINE_DBUS_REQUEST_NAME_PRIMARY_OWNER = 1;
constexpr int BOBINE_DBUS_REQUEST_NAME_ALREADY_OWNER = 4;
constexpr int BOBINE_DBUS_HANDLER_HANDLED = 0;
constexpr int BOBINE_DBUS_HANDLER_NOT_YET_HANDLED = 1;
constexpr int BOBINE_DBUS_DISPATCH_DATA_REMAINS = 0;

constexpr int BOBINE_DBUS_TYPE_BOOLEAN = 'b';
constexpr int BOBINE_DBUS_TYPE_INT64 = 'x';
constexpr int BOBINE_DBUS_TYPE_DOUBLE = 'd';
constexpr int BOBINE_DBUS_TYPE_STRING = 's';
constexpr int BOBINE_DBUS_TYPE_OBJECT_PATH = 'o';
constexpr int BOBINE_DBUS_TYPE_ARRAY = 'a';
constexpr int BOBINE_DBUS_TYPE_VARIANT = 'v';
constexpr int BOBINE_DBUS_TYPE_DICT_ENTRY = 'e';

constexpr size_t BOBINE_MPRIS_MAX_POLL_MSGS = 16u;
constexpr size_t BOBINE_MPRIS_CMD_RING_CAP = 32u;
constexpr size_t BOBINE_MPRIS_TRACK_ID_CAP = 256u;
constexpr size_t BOBINE_MPRIS_TEXT_CAP = 512u;
constexpr size_t BOBINE_MPRIS_URL_CAP = 1024u;
constexpr size_t BOBINE_MPRIS_NAME_CAP = 128u;
constexpr size_t BOBINE_MPRIS_ADDR_CAP = 512u;

static const char *const MPRIS_OBJ_PATH = "/org/mpris/MediaPlayer2";
static const char *const MPRIS_ROOT_IFACE = "org.mpris.MediaPlayer2";
static const char *const MPRIS_PLAYER_IFACE = "org.mpris.MediaPlayer2.Player";
static const char *const DBUS_PROPS_IFACE = "org.freedesktop.DBus.Properties";
static const char *const DBUS_INTRO_IFACE = "org.freedesktop.DBus.Introspectable";
static const char *const MPRIS_BASE_NAME = "org.mpris.MediaPlayer2.bobine";
static const char *const MPRIS_PRIVATE_TRACK_ID = "/org/mpris/MediaPlayer2/TrackList/Private";
static const char *const MPRIS_PRIVATE_TITLE = "Private playback";
static const char *const MPRIS_DEFAULT_TRACK_ID = "/org/mpris/MediaPlayer2/TrackList/NoTrack";

static const char *const DBUS_ERR_UNKNOWN_METHOD = "org.freedesktop.DBus.Error.UnknownMethod";
static const char *const DBUS_ERR_UNKNOWN_PROPERTY = "org.freedesktop.DBus.Error.UnknownProperty";
static const char *const DBUS_ERR_INVALID_ARGS = "org.freedesktop.DBus.Error.InvalidArgs";
static const char *const DBUS_ERR_READ_ONLY = "org.freedesktop.DBus.Error.PropertyReadOnly";

static const char *const MPRIS_INTROSPECT_XML =
    "<!DOCTYPE node PUBLIC \"-//freedesktop//DTD D-BUS Object Introspection 1.0//EN\"\n"
    " \"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd\">\n"
    "<node>\n"
    "  <interface name=\"org.freedesktop.DBus.Introspectable\">\n"
    "    <method name=\"Introspect\"><arg type=\"s\" direction=\"out\"/></method>\n"
    "  </interface>\n"
    "  <interface name=\"org.freedesktop.DBus.Properties\">\n"
    "    <method name=\"Get\"><arg type=\"s\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/><arg type=\"v\" direction=\"out\"/></method>\n"
    "    <method name=\"GetAll\"><arg type=\"s\" direction=\"in\"/><arg type=\"a{sv}\" direction=\"out\"/></method>\n"
    "    <method name=\"Set\"><arg type=\"s\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/><arg type=\"v\" direction=\"in\"/></method>\n"
    "    <signal name=\"PropertiesChanged\"><arg type=\"s\"/><arg type=\"a{sv}\"/><arg type=\"as\"/></signal>\n"
    "  </interface>\n"
    "  <interface name=\"org.mpris.MediaPlayer2\">\n"
    "    <method name=\"Raise\"/>\n"
    "    <method name=\"Quit\"/>\n"
    "    <property name=\"CanQuit\" type=\"b\" access=\"read\"/>\n"
    "    <property name=\"CanRaise\" type=\"b\" access=\"read\"/>\n"
    "    <property name=\"HasTrackList\" type=\"b\" access=\"read\"/>\n"
    "    <property name=\"Identity\" type=\"s\" access=\"read\"/>\n"
    "    <property name=\"DesktopEntry\" type=\"s\" access=\"read\"/>\n"
    "    <property name=\"SupportedUriSchemes\" type=\"as\" access=\"read\"/>\n"
    "    <property name=\"SupportedMimeTypes\" type=\"as\" access=\"read\"/>\n"
    "  </interface>\n"
    "  <interface name=\"org.mpris.MediaPlayer2.Player\">\n"
    "    <method name=\"Next\"/>\n"
    "    <method name=\"Previous\"/>\n"
    "    <method name=\"Pause\"/>\n"
    "    <method name=\"PlayPause\"/>\n"
    "    <method name=\"Stop\"/>\n"
    "    <method name=\"Play\"/>\n"
    "    <method name=\"Seek\"><arg type=\"x\" direction=\"in\"/></method>\n"
    "    <method name=\"SetPosition\"><arg type=\"o\" direction=\"in\"/><arg type=\"x\" direction=\"in\"/></method>\n"
    "    <signal name=\"Seeked\"><arg type=\"x\"/></signal>\n"
    "    <property name=\"PlaybackStatus\" type=\"s\" access=\"read\"/>\n"
    "    <property name=\"Rate\" type=\"d\" access=\"readwrite\"/>\n"
    "    <property name=\"Metadata\" type=\"a{sv}\" access=\"read\"/>\n"
    "    <property name=\"Volume\" type=\"d\" access=\"readwrite\"/>\n"
    "    <property name=\"Position\" type=\"x\" access=\"read\"/>\n"
    "    <property name=\"MinimumRate\" type=\"d\" access=\"read\"/>\n"
    "    <property name=\"MaximumRate\" type=\"d\" access=\"read\"/>\n"
    "    <property name=\"CanGoNext\" type=\"b\" access=\"read\"/>\n"
    "    <property name=\"CanGoPrevious\" type=\"b\" access=\"read\"/>\n"
    "    <property name=\"CanPlay\" type=\"b\" access=\"read\"/>\n"
    "    <property name=\"CanPause\" type=\"b\" access=\"read\"/>\n"
    "    <property name=\"CanSeek\" type=\"b\" access=\"read\"/>\n"
    "    <property name=\"CanControl\" type=\"b\" access=\"read\"/>\n"
    "  </interface>\n"
    "</node>\n";

typedef struct bobine_dbus_api {
    void *so;
    void (*error_init)(bobine_dbus_error_t *);
    void (*error_free)(bobine_dbus_error_t *);
    int (*error_is_set)(const bobine_dbus_error_t *);
    DBusConnection *(*bus_get_private)(int, bobine_dbus_error_t *);
    int (*bus_register)(DBusConnection *, bobine_dbus_error_t *);
    int (*bus_request_name)(DBusConnection *, const char *, unsigned int, bobine_dbus_error_t *);
    int (*bus_release_name)(DBusConnection *, const char *, bobine_dbus_error_t *);
    DBusConnection *(*conn_open_private)(const char *, bobine_dbus_error_t *);
    void (*conn_close)(DBusConnection *);
    void (*conn_unref)(DBusConnection *);
    void (*conn_set_exit_on_disconnect)(DBusConnection *, int);
    int (*conn_read_write)(DBusConnection *, int);
    int (*conn_dispatch)(DBusConnection *);
    int (*conn_register_object_path)(DBusConnection *, const char *, const bobine_dbus_vtable_t *, void *);
    int (*conn_unregister_object_path)(DBusConnection *, const char *);
    int (*conn_send)(DBusConnection *, DBusMessage *, uint32_t *);
    void (*conn_flush)(DBusConnection *);
    int (*msg_is_method_call)(DBusMessage *, const char *, const char *);
    DBusMessage *(*msg_new_method_return)(DBusMessage *);
    DBusMessage *(*msg_new_error)(DBusMessage *, const char *, const char *);
    DBusMessage *(*msg_new_signal)(const char *, const char *, const char *);
    void (*msg_unref)(DBusMessage *);
    int (*iter_init)(DBusMessage *, bobine_dbus_iter_t *);
    int (*iter_get_arg_type)(bobine_dbus_iter_t *);
    void (*iter_get_basic)(bobine_dbus_iter_t *, void *);
    int (*iter_next)(bobine_dbus_iter_t *);
    void (*iter_recurse)(bobine_dbus_iter_t *, bobine_dbus_iter_t *);
    void (*iter_init_append)(DBusMessage *, bobine_dbus_iter_t *);
    int (*iter_append_basic)(bobine_dbus_iter_t *, int, const void *);
    int (*iter_open_container)(bobine_dbus_iter_t *, int, const char *, bobine_dbus_iter_t *);
    int (*iter_close_container)(bobine_dbus_iter_t *, bobine_dbus_iter_t *);
} bobine_dbus_api_t;

struct bobine_mpris {
    bobine_dbus_api_t api;
    DBusConnection *conn;
    bool registered;
    bool closed;
    char bus_name[BOBINE_MPRIS_NAME_CAP];
    bobine_mpris_scalars_t state;
    char track_id[BOBINE_MPRIS_TRACK_ID_CAP];
    char title[BOBINE_MPRIS_TEXT_CAP];
    char artist[BOBINE_MPRIS_TEXT_CAP];
    char album[BOBINE_MPRIS_TEXT_CAP];
    char url[BOBINE_MPRIS_URL_CAP];
    char art_url[BOBINE_MPRIS_URL_CAP];
    bobine_mpris_cmd_t ring[BOBINE_MPRIS_CMD_RING_CAP];
    size_t ring_head;
    size_t ring_count;
};

static bool load_sym(void *so, const char *name, void *out_fn) {
    void *sym = dlsym(so, name);
    if (sym == nullptr) {
        return false;
    }
    memcpy(out_fn, &sym, sizeof(sym));
    return true;
}

static bool dbus_api_load(bobine_dbus_api_t *api) {
    memset(api, 0, sizeof(*api));
    void *so = dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL);
    if (so == nullptr) {
        return false;
    }
    api->so = so;
    bool ok = true;
    ok = ok && load_sym(so, "dbus_error_init", &api->error_init);
    ok = ok && load_sym(so, "dbus_error_free", &api->error_free);
    ok = ok && load_sym(so, "dbus_error_is_set", &api->error_is_set);
    ok = ok && load_sym(so, "dbus_bus_get_private", &api->bus_get_private);
    ok = ok && load_sym(so, "dbus_bus_register", &api->bus_register);
    ok = ok && load_sym(so, "dbus_bus_request_name", &api->bus_request_name);
    ok = ok && load_sym(so, "dbus_bus_release_name", &api->bus_release_name);
    ok = ok && load_sym(so, "dbus_connection_open_private", &api->conn_open_private);
    ok = ok && load_sym(so, "dbus_connection_close", &api->conn_close);
    ok = ok && load_sym(so, "dbus_connection_unref", &api->conn_unref);
    ok = ok && load_sym(so, "dbus_connection_set_exit_on_disconnect", &api->conn_set_exit_on_disconnect);
    ok = ok && load_sym(so, "dbus_connection_read_write", &api->conn_read_write);
    ok = ok && load_sym(so, "dbus_connection_dispatch", &api->conn_dispatch);
    ok = ok && load_sym(so, "dbus_connection_register_object_path", &api->conn_register_object_path);
    ok = ok && load_sym(so, "dbus_connection_unregister_object_path", &api->conn_unregister_object_path);
    ok = ok && load_sym(so, "dbus_connection_send", &api->conn_send);
    ok = ok && load_sym(so, "dbus_connection_flush", &api->conn_flush);
    ok = ok && load_sym(so, "dbus_message_is_method_call", &api->msg_is_method_call);
    ok = ok && load_sym(so, "dbus_message_new_method_return", &api->msg_new_method_return);
    ok = ok && load_sym(so, "dbus_message_new_error", &api->msg_new_error);
    ok = ok && load_sym(so, "dbus_message_new_signal", &api->msg_new_signal);
    ok = ok && load_sym(so, "dbus_message_unref", &api->msg_unref);
    ok = ok && load_sym(so, "dbus_message_iter_init", &api->iter_init);
    ok = ok && load_sym(so, "dbus_message_iter_get_arg_type", &api->iter_get_arg_type);
    ok = ok && load_sym(so, "dbus_message_iter_get_basic", &api->iter_get_basic);
    ok = ok && load_sym(so, "dbus_message_iter_next", &api->iter_next);
    ok = ok && load_sym(so, "dbus_message_iter_recurse", &api->iter_recurse);
    ok = ok && load_sym(so, "dbus_message_iter_init_append", &api->iter_init_append);
    ok = ok && load_sym(so, "dbus_message_iter_append_basic", &api->iter_append_basic);
    ok = ok && load_sym(so, "dbus_message_iter_open_container", &api->iter_open_container);
    ok = ok && load_sym(so, "dbus_message_iter_close_container", &api->iter_close_container);
    if (!ok) {
        dlclose(so);
        memset(api, 0, sizeof(*api));
        return false;
    }
    return true;
}

static size_t utf8_valid_seq_len(const uint8_t *src, size_t avail) {
    if (avail == 0u) {
        return 0u;
    }
    uint8_t b0 = src[0];
    if (b0 <= 0x7Fu) {
        return 1u;
    }
    if (b0 >= 0xC2u && b0 <= 0xDFu) {
        if (avail >= 2u && (src[1] & 0xC0u) == 0x80u) {
            return 2u;
        }
        return 0u;
    }
    if (b0 >= 0xE0u && b0 <= 0xEFu) {
        if (avail < 3u) {
            return 0u;
        }
        uint8_t b1 = src[1];
        uint8_t b2 = src[2];
        if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u) {
            return 0u;
        }
        if (b0 == 0xE0u && b1 < 0xA0u) {
            return 0u;
        }
        if (b0 == 0xEDu && b1 > 0x9Fu) {
            return 0u;
        }
        return 3u;
    }
    if (b0 >= 0xF0u && b0 <= 0xF4u) {
        if (avail < 4u) {
            return 0u;
        }
        uint8_t b1 = src[1];
        uint8_t b2 = src[2];
        uint8_t b3 = src[3];
        if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u || (b3 & 0xC0u) != 0x80u) {
            return 0u;
        }
        if (b0 == 0xF0u && b1 < 0x90u) {
            return 0u;
        }
        if (b0 == 0xF4u && b1 > 0x8Fu) {
            return 0u;
        }
        return 4u;
    }
    return 0u;
}

static void copy_bounded_str(char *dst, size_t cap, const uint8_t *src, size_t len) {
    if (cap == 0u) {
        return;
    }
    if (src == nullptr || len == 0u) {
        dst[0] = '\0';
        return;
    }
    size_t max_out = cap - 1u;
    size_t i = 0u;
    size_t out = 0u;
    // Validate UTF-8 and stop before splitting a multi-byte scalar at cap - 1.
    while (i < len && out < max_out) {
        size_t seq_len = utf8_valid_seq_len(src + i, len - i);
        if (seq_len == 0u) {
            dst[out++] = '?';
            i += 1u;
            continue;
        }
        if (out + seq_len > max_out) {
            break;
        }
        if (seq_len == 1u) {
            dst[out++] = src[i] == 0u ? ' ' : (char)src[i];
        } else {
            memcpy(dst + out, src + i, seq_len);
            out += seq_len;
        }
        i += seq_len;
    }
    dst[out] = '\0';
}

static bool is_dbus_path_char(char c) {
    return (c >= 'A' && c <= 'Z')
        || (c >= 'a' && c <= 'z')
        || (c >= '0' && c <= '9')
        || c == '_';
}

static bool is_valid_dbus_object_path(const char *s) {
    if (s == nullptr || s[0] != '/') {
        return false;
    }
    if (s[1] == '\0') {
        return true;
    }
    size_t i = 1u;
    bool seg_has_char = false;
    while (s[i] != '\0') {
        if (s[i] == '/') {
            if (!seg_has_char) {
                return false;
            }
            seg_has_char = false;
        } else if (is_dbus_path_char(s[i])) {
            seg_has_char = true;
        } else {
            return false;
        }
        i += 1u;
    }
    return seg_has_char;
}

static void push_cmd(bobine_mpris_t *m, bobine_mpris_cmd_kind_t kind, int64_t arg) {
    if (m->ring_count >= BOBINE_MPRIS_CMD_RING_CAP) {
        return;
    }
    size_t idx = (m->ring_head + m->ring_count) % BOBINE_MPRIS_CMD_RING_CAP;
    m->ring[idx].kind = (int32_t)kind;
    m->ring[idx].reserved = 0;
    m->ring[idx].arg_i64 = arg;
    m->ring_count += 1u;
}

static const char *playback_status_str(uint8_t status) {
    if (status == (uint8_t)BOBINE_MPRIS_PLAYING) {
        return "Playing";
    }
    if (status == (uint8_t)BOBINE_MPRIS_PAUSED) {
        return "Paused";
    }
    return "Stopped";
}

static bool append_variant_bool(bobine_dbus_api_t *api, bobine_dbus_iter_t *iter, bool v) {
    bobine_dbus_iter_t sub = {0};
    int val = v ? 1 : 0;
    if (!api->iter_open_container(iter, BOBINE_DBUS_TYPE_VARIANT, "b", &sub)) {
        return false;
    }
    bool ok = api->iter_append_basic(&sub, BOBINE_DBUS_TYPE_BOOLEAN, &val) != 0;
    ok = api->iter_close_container(iter, &sub) != 0 && ok;
    return ok;
}

static bool append_variant_i64(bobine_dbus_api_t *api, bobine_dbus_iter_t *iter, int64_t v) {
    bobine_dbus_iter_t sub = {0};
    if (!api->iter_open_container(iter, BOBINE_DBUS_TYPE_VARIANT, "x", &sub)) {
        return false;
    }
    bool ok = api->iter_append_basic(&sub, BOBINE_DBUS_TYPE_INT64, &v) != 0;
    ok = api->iter_close_container(iter, &sub) != 0 && ok;
    return ok;
}

static bool append_variant_double(bobine_dbus_api_t *api, bobine_dbus_iter_t *iter, double v) {
    bobine_dbus_iter_t sub = {0};
    if (!api->iter_open_container(iter, BOBINE_DBUS_TYPE_VARIANT, "d", &sub)) {
        return false;
    }
    bool ok = api->iter_append_basic(&sub, BOBINE_DBUS_TYPE_DOUBLE, &v) != 0;
    ok = api->iter_close_container(iter, &sub) != 0 && ok;
    return ok;
}

static bool append_variant_str(bobine_dbus_api_t *api, bobine_dbus_iter_t *iter, const char *s) {
    bobine_dbus_iter_t sub = {0};
    if (!api->iter_open_container(iter, BOBINE_DBUS_TYPE_VARIANT, "s", &sub)) {
        return false;
    }
    bool ok = api->iter_append_basic(&sub, BOBINE_DBUS_TYPE_STRING, &s) != 0;
    ok = api->iter_close_container(iter, &sub) != 0 && ok;
    return ok;
}

static bool append_variant_path(bobine_dbus_api_t *api, bobine_dbus_iter_t *iter, const char *p) {
    bobine_dbus_iter_t sub = {0};
    if (!api->iter_open_container(iter, BOBINE_DBUS_TYPE_VARIANT, "o", &sub)) {
        return false;
    }
    bool ok = api->iter_append_basic(&sub, BOBINE_DBUS_TYPE_OBJECT_PATH, &p) != 0;
    ok = api->iter_close_container(iter, &sub) != 0 && ok;
    return ok;
}

static bool append_variant_str_array(
    bobine_dbus_api_t *api,
    bobine_dbus_iter_t *iter,
    const char *const *items,
    size_t count) {
    bobine_dbus_iter_t sub = {0};
    bobine_dbus_iter_t arr = {0};
    if (!api->iter_open_container(iter, BOBINE_DBUS_TYPE_VARIANT, "as", &sub)) {
        return false;
    }
    if (!api->iter_open_container(&sub, BOBINE_DBUS_TYPE_ARRAY, "s", &arr)) {
        api->iter_close_container(iter, &sub);
        return false;
    }
    bool ok = true;
    for (size_t i = 0u; i < count; ++i) {
        const char *s = items[i];
        ok = ok && api->iter_append_basic(&arr, BOBINE_DBUS_TYPE_STRING, &s) != 0;
    }
    ok = api->iter_close_container(&sub, &arr) != 0 && ok;
    ok = api->iter_close_container(iter, &sub) != 0 && ok;
    return ok;
}

static bool append_dict_str(bobine_dbus_api_t *api, bobine_dbus_iter_t *dict, const char *k, const char *v) {
    bobine_dbus_iter_t entry = {0};
    if (!api->iter_open_container(dict, BOBINE_DBUS_TYPE_DICT_ENTRY, nullptr, &entry)) {
        return false;
    }
    bool ok = api->iter_append_basic(&entry, BOBINE_DBUS_TYPE_STRING, &k) != 0;
    ok = ok && append_variant_str(api, &entry, v);
    ok = api->iter_close_container(dict, &entry) != 0 && ok;
    return ok;
}

static bool append_dict_path(bobine_dbus_api_t *api, bobine_dbus_iter_t *dict, const char *k, const char *v) {
    bobine_dbus_iter_t entry = {0};
    if (!api->iter_open_container(dict, BOBINE_DBUS_TYPE_DICT_ENTRY, nullptr, &entry)) {
        return false;
    }
    bool ok = api->iter_append_basic(&entry, BOBINE_DBUS_TYPE_STRING, &k) != 0;
    ok = ok && append_variant_path(api, &entry, v);
    ok = api->iter_close_container(dict, &entry) != 0 && ok;
    return ok;
}

static bool append_dict_i64(bobine_dbus_api_t *api, bobine_dbus_iter_t *dict, const char *k, int64_t v) {
    bobine_dbus_iter_t entry = {0};
    if (!api->iter_open_container(dict, BOBINE_DBUS_TYPE_DICT_ENTRY, nullptr, &entry)) {
        return false;
    }
    bool ok = api->iter_append_basic(&entry, BOBINE_DBUS_TYPE_STRING, &k) != 0;
    ok = ok && append_variant_i64(api, &entry, v);
    ok = api->iter_close_container(dict, &entry) != 0 && ok;
    return ok;
}

static bool append_dict_bool(bobine_dbus_api_t *api, bobine_dbus_iter_t *dict, const char *k, bool v) {
    bobine_dbus_iter_t entry = {0};
    if (!api->iter_open_container(dict, BOBINE_DBUS_TYPE_DICT_ENTRY, nullptr, &entry)) {
        return false;
    }
    bool ok = api->iter_append_basic(&entry, BOBINE_DBUS_TYPE_STRING, &k) != 0;
    ok = ok && append_variant_bool(api, &entry, v);
    ok = api->iter_close_container(dict, &entry) != 0 && ok;
    return ok;
}

static bool append_dict_double(bobine_dbus_api_t *api, bobine_dbus_iter_t *dict, const char *k, double v) {
    bobine_dbus_iter_t entry = {0};
    if (!api->iter_open_container(dict, BOBINE_DBUS_TYPE_DICT_ENTRY, nullptr, &entry)) {
        return false;
    }
    bool ok = api->iter_append_basic(&entry, BOBINE_DBUS_TYPE_STRING, &k) != 0;
    ok = ok && append_variant_double(api, &entry, v);
    ok = api->iter_close_container(dict, &entry) != 0 && ok;
    return ok;
}

static bool append_dict_str_array(
    bobine_dbus_api_t *api,
    bobine_dbus_iter_t *dict,
    const char *k,
    const char *const *items,
    size_t count) {
    bobine_dbus_iter_t entry = {0};
    if (!api->iter_open_container(dict, BOBINE_DBUS_TYPE_DICT_ENTRY, nullptr, &entry)) {
        return false;
    }
    bool ok = api->iter_append_basic(&entry, BOBINE_DBUS_TYPE_STRING, &k) != 0;
    ok = ok && append_variant_str_array(api, &entry, items, count);
    ok = api->iter_close_container(dict, &entry) != 0 && ok;
    return ok;
}

static bool append_metadata_dict(bobine_mpris_t *m, bobine_dbus_iter_t *parent_variant) {
    bobine_dbus_api_t *api = &m->api;
    bobine_dbus_iter_t dict = {0};
    if (!api->iter_open_container(parent_variant, BOBINE_DBUS_TYPE_ARRAY, "{sv}", &dict)) {
        return false;
    }
    bool ok = true;
    // Enforce private-mode redaction at serialization time as defense-in-depth.
    if (m->state.is_private != 0u) {
        ok = ok && append_dict_path(api, &dict, "mpris:trackid", MPRIS_PRIVATE_TRACK_ID);
        ok = ok && append_dict_str(api, &dict, "xesam:title", MPRIS_PRIVATE_TITLE);
    } else {
        const char *tid = m->track_id[0] != '\0' ? m->track_id : MPRIS_DEFAULT_TRACK_ID;
        ok = ok && append_dict_path(api, &dict, "mpris:trackid", tid);
        if (m->state.has_length != 0u && m->state.length_us >= 0) {
            ok = ok && append_dict_i64(api, &dict, "mpris:length", m->state.length_us);
        }
        if (m->title[0] != '\0') {
            ok = ok && append_dict_str(api, &dict, "xesam:title", m->title);
        }
        if (m->artist[0] != '\0') {
            const char *artists[1] = { m->artist };
            ok = ok && append_dict_str_array(api, &dict, "xesam:artist", artists, 1u);
        }
        if (m->album[0] != '\0') {
            ok = ok && append_dict_str(api, &dict, "xesam:album", m->album);
        }
        if (m->url[0] != '\0') {
            ok = ok && append_dict_str(api, &dict, "xesam:url", m->url);
        }
        if (m->art_url[0] != '\0') {
            ok = ok && append_dict_str(api, &dict, "mpris:artUrl", m->art_url);
        }
    }
    ok = api->iter_close_container(parent_variant, &dict) != 0 && ok;
    return ok;
}

static bool append_variant_metadata(bobine_mpris_t *m, bobine_dbus_iter_t *iter) {
    bobine_dbus_iter_t sub = {0};
    if (!m->api.iter_open_container(iter, BOBINE_DBUS_TYPE_VARIANT, "a{sv}", &sub)) {
        return false;
    }
    bool ok = append_metadata_dict(m, &sub);
    ok = m->api.iter_close_container(iter, &sub) != 0 && ok;
    return ok;
}

static bool append_dict_metadata(bobine_mpris_t *m, bobine_dbus_iter_t *dict) {
    bobine_dbus_iter_t entry = {0};
    const char *k = "Metadata";
    if (!m->api.iter_open_container(dict, BOBINE_DBUS_TYPE_DICT_ENTRY, nullptr, &entry)) {
        return false;
    }
    bool ok = m->api.iter_append_basic(&entry, BOBINE_DBUS_TYPE_STRING, &k) != 0;
    ok = ok && append_variant_metadata(m, &entry);
    ok = m->api.iter_close_container(dict, &entry) != 0 && ok;
    return ok;
}

static const char *const MPRIS_MIME_TYPES[] = {
    "video/x-matroska", "video/webm", "video/mp4", "video/x-msvideo",
    "audio/wav", "audio/flac", "audio/mpeg", "audio/ogg",
};

static bool append_root_props(bobine_dbus_api_t *api, bobine_dbus_iter_t *dict) {
    bool ok = true;
    ok = ok && append_dict_bool(api, dict, "CanQuit", true);
    ok = ok && append_dict_bool(api, dict, "CanRaise", false);
    ok = ok && append_dict_bool(api, dict, "HasTrackList", false);
    ok = ok && append_dict_str(api, dict, "Identity", "Bobine");
    ok = ok && append_dict_str(api, dict, "DesktopEntry", "bobine");
    ok = ok && append_dict_str_array(api, dict, "SupportedUriSchemes", nullptr, 0u);
    ok = ok && append_dict_str_array(
        api, dict, "SupportedMimeTypes", MPRIS_MIME_TYPES,
        sizeof(MPRIS_MIME_TYPES) / sizeof(MPRIS_MIME_TYPES[0]));
    return ok;
}

static bool append_player_props(bobine_mpris_t *m, bobine_dbus_iter_t *dict) {
    bobine_dbus_api_t *api = &m->api;
    bool ok = true;
    ok = ok && append_dict_str(api, dict, "PlaybackStatus", playback_status_str(m->state.playback_status));
    ok = ok && append_dict_double(api, dict, "Rate", m->state.rate);
    ok = ok && append_dict_metadata(m, dict);
    ok = ok && append_dict_double(api, dict, "Volume", m->state.volume);
    ok = ok && append_dict_i64(api, dict, "Position", m->state.position_us);
    ok = ok && append_dict_double(api, dict, "MinimumRate", 0.25);
    ok = ok && append_dict_double(api, dict, "MaximumRate", 4.0);
    ok = ok && append_dict_bool(api, dict, "CanGoNext", m->state.can_go_next != 0u);
    ok = ok && append_dict_bool(api, dict, "CanGoPrevious", m->state.can_go_previous != 0u);
    ok = ok && append_dict_bool(api, dict, "CanPlay", m->state.can_play != 0u);
    ok = ok && append_dict_bool(api, dict, "CanPause", m->state.can_pause != 0u);
    ok = ok && append_dict_bool(api, dict, "CanSeek", m->state.can_seek != 0u);
    ok = ok && append_dict_bool(api, dict, "CanControl", true);
    return ok;
}

static void send_and_unref(bobine_mpris_t *m, DBusMessage *reply) {
    if (reply == nullptr) {
        return;
    }
    (void)m->api.conn_send(m->conn, reply, nullptr);
    m->api.msg_unref(reply);
}

static void send_empty_reply(bobine_mpris_t *m, DBusMessage *msg) {
    send_and_unref(m, m->api.msg_new_method_return(msg));
}

static void send_error_reply(bobine_mpris_t *m, DBusMessage *msg, const char *err, const char *text) {
    send_and_unref(m, m->api.msg_new_error(msg, err, text));
}

static void handle_props_get(bobine_mpris_t *m, DBusMessage *msg) {
    bobine_dbus_api_t *api = &m->api;
    bobine_dbus_iter_t iter = {0};
    const char *iface = nullptr;
    const char *prop = nullptr;
    if (!api->iter_init(msg, &iter) || api->iter_get_arg_type(&iter) != BOBINE_DBUS_TYPE_STRING) {
        send_error_reply(m, msg, DBUS_ERR_INVALID_ARGS, "expected interface string");
        return;
    }
    api->iter_get_basic(&iter, &iface);
    if (!api->iter_next(&iter) || api->iter_get_arg_type(&iter) != BOBINE_DBUS_TYPE_STRING) {
        send_error_reply(m, msg, DBUS_ERR_INVALID_ARGS, "expected property string");
        return;
    }
    api->iter_get_basic(&iter, &prop);

    DBusMessage *reply = api->msg_new_method_return(msg);
    if (reply == nullptr) {
        return;
    }
    bobine_dbus_iter_t out = {0};
    api->iter_init_append(reply, &out);
    bool ok = false;

    if (strcmp(iface, MPRIS_ROOT_IFACE) == 0) {
        if (strcmp(prop, "CanQuit") == 0) ok = append_variant_bool(api, &out, true);
        else if (strcmp(prop, "CanRaise") == 0) ok = append_variant_bool(api, &out, false);
        else if (strcmp(prop, "HasTrackList") == 0) ok = append_variant_bool(api, &out, false);
        else if (strcmp(prop, "Identity") == 0) ok = append_variant_str(api, &out, "Bobine");
        else if (strcmp(prop, "DesktopEntry") == 0) ok = append_variant_str(api, &out, "bobine");
        else if (strcmp(prop, "SupportedUriSchemes") == 0) {
            ok = append_variant_str_array(api, &out, nullptr, 0u);
        } else if (strcmp(prop, "SupportedMimeTypes") == 0) {
            ok = append_variant_str_array(
                api, &out, MPRIS_MIME_TYPES,
                sizeof(MPRIS_MIME_TYPES) / sizeof(MPRIS_MIME_TYPES[0]));
        } else {
            api->msg_unref(reply);
            send_error_reply(m, msg, DBUS_ERR_UNKNOWN_PROPERTY, "unknown root property");
            return;
        }
    } else if (strcmp(iface, MPRIS_PLAYER_IFACE) == 0) {
        if (strcmp(prop, "PlaybackStatus") == 0) {
            ok = append_variant_str(api, &out, playback_status_str(m->state.playback_status));
        } else if (strcmp(prop, "Rate") == 0) {
            ok = append_variant_double(api, &out, m->state.rate);
        } else if (strcmp(prop, "Metadata") == 0) {
            ok = append_variant_metadata(m, &out);
        } else if (strcmp(prop, "Volume") == 0) {
            ok = append_variant_double(api, &out, m->state.volume);
        } else if (strcmp(prop, "Position") == 0) {
            ok = append_variant_i64(api, &out, m->state.position_us);
        } else if (strcmp(prop, "MinimumRate") == 0) {
            ok = append_variant_double(api, &out, 0.25);
        } else if (strcmp(prop, "MaximumRate") == 0) {
            ok = append_variant_double(api, &out, 4.0);
        } else if (strcmp(prop, "CanGoNext") == 0) {
            ok = append_variant_bool(api, &out, m->state.can_go_next != 0u);
        } else if (strcmp(prop, "CanGoPrevious") == 0) {
            ok = append_variant_bool(api, &out, m->state.can_go_previous != 0u);
        } else if (strcmp(prop, "CanPlay") == 0) {
            ok = append_variant_bool(api, &out, m->state.can_play != 0u);
        } else if (strcmp(prop, "CanPause") == 0) {
            ok = append_variant_bool(api, &out, m->state.can_pause != 0u);
        } else if (strcmp(prop, "CanSeek") == 0) {
            ok = append_variant_bool(api, &out, m->state.can_seek != 0u);
        } else if (strcmp(prop, "CanControl") == 0) {
            ok = append_variant_bool(api, &out, true);
        } else {
            api->msg_unref(reply);
            send_error_reply(m, msg, DBUS_ERR_UNKNOWN_PROPERTY, "unknown player property");
            return;
        }
    } else {
        api->msg_unref(reply);
        send_error_reply(m, msg, DBUS_ERR_UNKNOWN_PROPERTY, "unknown interface");
        return;
    }

    if (!ok) {
        api->msg_unref(reply);
        return;
    }
    send_and_unref(m, reply);
}

static void handle_props_get_all(bobine_mpris_t *m, DBusMessage *msg) {
    bobine_dbus_api_t *api = &m->api;
    bobine_dbus_iter_t iter = {0};
    const char *iface = nullptr;
    if (!api->iter_init(msg, &iter) || api->iter_get_arg_type(&iter) != BOBINE_DBUS_TYPE_STRING) {
        send_error_reply(m, msg, DBUS_ERR_INVALID_ARGS, "expected interface string");
        return;
    }
    api->iter_get_basic(&iter, &iface);

    DBusMessage *reply = api->msg_new_method_return(msg);
    if (reply == nullptr) {
        return;
    }
    bobine_dbus_iter_t out = {0};
    bobine_dbus_iter_t dict = {0};
    api->iter_init_append(reply, &out);
    if (!api->iter_open_container(&out, BOBINE_DBUS_TYPE_ARRAY, "{sv}", &dict)) {
        api->msg_unref(reply);
        return;
    }
    bool ok = true;
    if (strcmp(iface, MPRIS_ROOT_IFACE) == 0) {
        ok = append_root_props(api, &dict);
    } else if (strcmp(iface, MPRIS_PLAYER_IFACE) == 0) {
        ok = append_player_props(m, &dict);
    } else {
        api->iter_close_container(&out, &dict);
        api->msg_unref(reply);
        send_error_reply(m, msg, DBUS_ERR_UNKNOWN_PROPERTY, "unknown interface");
        return;
    }
    ok = api->iter_close_container(&out, &dict) != 0 && ok;
    if (!ok) {
        api->msg_unref(reply);
        return;
    }
    send_and_unref(m, reply);
}

static void handle_props_set(bobine_mpris_t *m, DBusMessage *msg) {
    bobine_dbus_api_t *api = &m->api;
    bobine_dbus_iter_t iter = {0};
    bobine_dbus_iter_t variant = {0};
    const char *iface = nullptr;
    const char *prop = nullptr;
    if (!api->iter_init(msg, &iter) || api->iter_get_arg_type(&iter) != BOBINE_DBUS_TYPE_STRING) {
        send_error_reply(m, msg, DBUS_ERR_INVALID_ARGS, "expected interface string");
        return;
    }
    api->iter_get_basic(&iter, &iface);
    if (!api->iter_next(&iter) || api->iter_get_arg_type(&iter) != BOBINE_DBUS_TYPE_STRING) {
        send_error_reply(m, msg, DBUS_ERR_INVALID_ARGS, "expected property string");
        return;
    }
    api->iter_get_basic(&iter, &prop);
    if (!api->iter_next(&iter) || api->iter_get_arg_type(&iter) != BOBINE_DBUS_TYPE_VARIANT) {
        send_error_reply(m, msg, DBUS_ERR_INVALID_ARGS, "expected variant value");
        return;
    }
    api->iter_recurse(&iter, &variant);

    if (strcmp(iface, MPRIS_PLAYER_IFACE) != 0) {
        send_error_reply(m, msg, DBUS_ERR_READ_ONLY, "property is read-only");
        return;
    }
    if (strcmp(prop, "Volume") == 0 && api->iter_get_arg_type(&variant) == BOBINE_DBUS_TYPE_DOUBLE) {
        double v = 0.0;
        api->iter_get_basic(&variant, &v);
        if (!isfinite(v)) {
            send_error_reply(m, msg, DBUS_ERR_INVALID_ARGS, "volume must be finite");
            return;
        }
        if (v < 0.0) v = 0.0;
        if (v > 1.0) v = 1.0;
        push_cmd(m, BOBINE_MPRIS_CMD_SET_VOLUME, (int64_t)llround(v * 1000.0));
        send_empty_reply(m, msg);
        return;
    }
    if (strcmp(prop, "Rate") == 0 && api->iter_get_arg_type(&variant) == BOBINE_DBUS_TYPE_DOUBLE) {
        double r = 1.0;
        api->iter_get_basic(&variant, &r);
        if (!isfinite(r) || r < 0.0) {
            send_error_reply(m, msg, DBUS_ERR_INVALID_ARGS, "rate must be finite and non-negative");
            return;
        }
        if (r == 0.0) {
            push_cmd(m, BOBINE_MPRIS_CMD_PAUSE, 0);
            send_empty_reply(m, msg);
            return;
        }
        if (r < 0.25) r = 0.25;
        if (r > 4.0) r = 4.0;
        push_cmd(m, BOBINE_MPRIS_CMD_SET_RATE, (int64_t)llround(r * 1000.0));
        send_empty_reply(m, msg);
        return;
    }
    send_error_reply(m, msg, DBUS_ERR_INVALID_ARGS, "unsupported property write");
}

static int mpris_message_handler(DBusConnection *conn, DBusMessage *msg, void *user_data) {
    (void)conn;
    bobine_mpris_t *m = (bobine_mpris_t *)user_data;
    if (m == nullptr || m->closed) {
        return BOBINE_DBUS_HANDLER_NOT_YET_HANDLED;
    }
    bobine_dbus_api_t *api = &m->api;

    if (api->msg_is_method_call(msg, DBUS_INTRO_IFACE, "Introspect")) {
        DBusMessage *reply = api->msg_new_method_return(msg);
        if (reply != nullptr) {
            bobine_dbus_iter_t out = {0};
            const char *xml = MPRIS_INTROSPECT_XML;
            api->iter_init_append(reply, &out);
            (void)api->iter_append_basic(&out, BOBINE_DBUS_TYPE_STRING, &xml);
            send_and_unref(m, reply);
        }
        return BOBINE_DBUS_HANDLER_HANDLED;
    }
    if (api->msg_is_method_call(msg, DBUS_PROPS_IFACE, "Get")) {
        handle_props_get(m, msg);
        return BOBINE_DBUS_HANDLER_HANDLED;
    }
    if (api->msg_is_method_call(msg, DBUS_PROPS_IFACE, "GetAll")) {
        handle_props_get_all(m, msg);
        return BOBINE_DBUS_HANDLER_HANDLED;
    }
    if (api->msg_is_method_call(msg, DBUS_PROPS_IFACE, "Set")) {
        handle_props_set(m, msg);
        return BOBINE_DBUS_HANDLER_HANDLED;
    }

    if (api->msg_is_method_call(msg, MPRIS_ROOT_IFACE, "Raise")) {
        push_cmd(m, BOBINE_MPRIS_CMD_RAISE, 0);
        send_empty_reply(m, msg);
        return BOBINE_DBUS_HANDLER_HANDLED;
    }
    if (api->msg_is_method_call(msg, MPRIS_ROOT_IFACE, "Quit")) {
        push_cmd(m, BOBINE_MPRIS_CMD_QUIT, 0);
        send_empty_reply(m, msg);
        return BOBINE_DBUS_HANDLER_HANDLED;
    }

    if (api->msg_is_method_call(msg, MPRIS_PLAYER_IFACE, "Play")) {
        push_cmd(m, BOBINE_MPRIS_CMD_PLAY, 0);
        send_empty_reply(m, msg);
        return BOBINE_DBUS_HANDLER_HANDLED;
    }
    if (api->msg_is_method_call(msg, MPRIS_PLAYER_IFACE, "Pause")) {
        push_cmd(m, BOBINE_MPRIS_CMD_PAUSE, 0);
        send_empty_reply(m, msg);
        return BOBINE_DBUS_HANDLER_HANDLED;
    }
    if (api->msg_is_method_call(msg, MPRIS_PLAYER_IFACE, "PlayPause")) {
        push_cmd(m, BOBINE_MPRIS_CMD_PLAY_PAUSE, 0);
        send_empty_reply(m, msg);
        return BOBINE_DBUS_HANDLER_HANDLED;
    }
    if (api->msg_is_method_call(msg, MPRIS_PLAYER_IFACE, "Stop")) {
        push_cmd(m, BOBINE_MPRIS_CMD_STOP, 0);
        send_empty_reply(m, msg);
        return BOBINE_DBUS_HANDLER_HANDLED;
    }
    if (api->msg_is_method_call(msg, MPRIS_PLAYER_IFACE, "Next")) {
        push_cmd(m, BOBINE_MPRIS_CMD_NEXT, 0);
        send_empty_reply(m, msg);
        return BOBINE_DBUS_HANDLER_HANDLED;
    }
    if (api->msg_is_method_call(msg, MPRIS_PLAYER_IFACE, "Previous")) {
        push_cmd(m, BOBINE_MPRIS_CMD_PREVIOUS, 0);
        send_empty_reply(m, msg);
        return BOBINE_DBUS_HANDLER_HANDLED;
    }
    if (api->msg_is_method_call(msg, MPRIS_PLAYER_IFACE, "Seek")) {
        bobine_dbus_iter_t iter = {0};
        if (!api->iter_init(msg, &iter) || api->iter_get_arg_type(&iter) != BOBINE_DBUS_TYPE_INT64) {
            send_error_reply(m, msg, DBUS_ERR_INVALID_ARGS, "expected int64 offset");
            return BOBINE_DBUS_HANDLER_HANDLED;
        }
        int64_t offset = 0;
        api->iter_get_basic(&iter, &offset);
        push_cmd(m, BOBINE_MPRIS_CMD_SEEK, offset);
        send_empty_reply(m, msg);
        return BOBINE_DBUS_HANDLER_HANDLED;
    }
    if (api->msg_is_method_call(msg, MPRIS_PLAYER_IFACE, "SetPosition")) {
        bobine_dbus_iter_t iter = {0};
        if (!api->iter_init(msg, &iter) || api->iter_get_arg_type(&iter) != BOBINE_DBUS_TYPE_OBJECT_PATH) {
            send_error_reply(m, msg, DBUS_ERR_INVALID_ARGS, "expected track object path");
            return BOBINE_DBUS_HANDLER_HANDLED;
        }
        const char *req_tid = NULL;
        api->iter_get_basic(&iter, &req_tid);
        if (!api->iter_next(&iter) || api->iter_get_arg_type(&iter) != BOBINE_DBUS_TYPE_INT64) {
            send_error_reply(m, msg, DBUS_ERR_INVALID_ARGS, "expected int64 position");
            return BOBINE_DBUS_HANDLER_HANDLED;
        }
        int64_t pos = 0;
        api->iter_get_basic(&iter, &pos);
        const char *cur_tid = m->state.is_private != 0u
            ? MPRIS_PRIVATE_TRACK_ID
            : (m->track_id[0] != '\0' ? m->track_id : MPRIS_DEFAULT_TRACK_ID);
        // MPRIS2 ignores SetPosition calls that target a stale track object path.
        if (req_tid != NULL && strcmp(req_tid, cur_tid) == 0) {
            push_cmd(m, BOBINE_MPRIS_CMD_SET_POSITION, pos);
        }
        send_empty_reply(m, msg);
        return BOBINE_DBUS_HANDLER_HANDLED;
    }

    send_error_reply(m, msg, DBUS_ERR_UNKNOWN_METHOD, "unknown MPRIS method");
    return BOBINE_DBUS_HANDLER_HANDLED;
}

static bool request_mpris_name(bobine_mpris_t *m) {
    bobine_dbus_api_t *api = &m->api;
    bobine_dbus_error_t err = {0};
    api->error_init(&err);

    int rc = api->bus_request_name(m->conn, MPRIS_BASE_NAME, BOBINE_DBUS_NAME_FLAG_DO_NOT_QUEUE, &err);
    if (!api->error_is_set(&err)
        && (rc == BOBINE_DBUS_REQUEST_NAME_PRIMARY_OWNER || rc == BOBINE_DBUS_REQUEST_NAME_ALREADY_OWNER)) {
        (void)snprintf(m->bus_name, sizeof(m->bus_name), "%s", MPRIS_BASE_NAME);
        return true;
    }
    api->error_free(&err);

    api->error_init(&err);
    char fallback[BOBINE_MPRIS_NAME_CAP] = {0};
    int n = snprintf(fallback, sizeof(fallback), "%s.instance%ld", MPRIS_BASE_NAME, (long)getpid());
    if (n <= 0 || (size_t)n >= sizeof(fallback)) {
        return false;
    }
    rc = api->bus_request_name(m->conn, fallback, BOBINE_DBUS_NAME_FLAG_DO_NOT_QUEUE, &err);
    bool ok = !api->error_is_set(&err)
        && (rc == BOBINE_DBUS_REQUEST_NAME_PRIMARY_OWNER || rc == BOBINE_DBUS_REQUEST_NAME_ALREADY_OWNER);
    api->error_free(&err);
    if (ok) {
        (void)snprintf(m->bus_name, sizeof(m->bus_name), "%s", fallback);
    }
    return ok;
}

static bobine_mpris_t *finish_open(bobine_mpris_t *m, int32_t *out_status) {
    m->api.conn_set_exit_on_disconnect(m->conn, 0);
    m->state.rate = 1.0;
    m->state.volume = 1.0;

    bobine_dbus_vtable_t vtable = {0};
    vtable.message_function = mpris_message_handler;
    if (!m->api.conn_register_object_path(m->conn, MPRIS_OBJ_PATH, &vtable, m)) {
        bobine_mpris_close(m);
        if (out_status != nullptr) *out_status = (int32_t)BOBINE_MPRIS_ERR_INTERNAL;
        return nullptr;
    }
    m->registered = true;

    if (!request_mpris_name(m)) {
        bobine_mpris_close(m);
        if (out_status != nullptr) *out_status = (int32_t)BOBINE_MPRIS_UNAVAILABLE;
        return nullptr;
    }
    m->api.conn_flush(m->conn);
    if (out_status != nullptr) *out_status = (int32_t)BOBINE_MPRIS_OK;
    return m;
}

bobine_mpris_t *bobine_mpris_open(int32_t *out_status) {
    const char *env_addr = getenv("DBUS_SESSION_BUS_ADDRESS");
    if (env_addr == nullptr || env_addr[0] == '\0') {
        if (out_status != nullptr) *out_status = (int32_t)BOBINE_MPRIS_UNAVAILABLE;
        return nullptr;
    }
    bobine_mpris_t *m = calloc(1u, sizeof(*m));
    if (m == nullptr) {
        if (out_status != nullptr) *out_status = (int32_t)BOBINE_MPRIS_ERR_INTERNAL;
        return nullptr;
    }
    if (!dbus_api_load(&m->api)) {
        free(m);
        if (out_status != nullptr) *out_status = (int32_t)BOBINE_MPRIS_UNAVAILABLE;
        return nullptr;
    }
    bobine_dbus_error_t err = {0};
    m->api.error_init(&err);
    m->conn = m->api.bus_get_private(BOBINE_DBUS_BUS_SESSION, &err);
    if (m->conn == nullptr || m->api.error_is_set(&err)) {
        m->api.error_free(&err);
        bobine_mpris_close(m);
        if (out_status != nullptr) *out_status = (int32_t)BOBINE_MPRIS_UNAVAILABLE;
        return nullptr;
    }
    return finish_open(m, out_status);
}

bobine_mpris_t *bobine_mpris_open_at(const uint8_t *addr, size_t addr_len, int32_t *out_status) {
    if (addr == nullptr || addr_len == 0u || addr_len >= BOBINE_MPRIS_ADDR_CAP) {
        if (out_status != nullptr) *out_status = (int32_t)BOBINE_MPRIS_ERR_INVALID;
        return nullptr;
    }
    char addr_c[BOBINE_MPRIS_ADDR_CAP] = {0};
    for (size_t i = 0u; i < addr_len; ++i) {
        if (addr[i] == 0u) {
            if (out_status != nullptr) *out_status = (int32_t)BOBINE_MPRIS_ERR_INVALID;
            return nullptr;
        }
        addr_c[i] = (char)addr[i];
    }
    addr_c[addr_len] = '\0';

    bobine_mpris_t *m = calloc(1u, sizeof(*m));
    if (m == nullptr) {
        if (out_status != nullptr) *out_status = (int32_t)BOBINE_MPRIS_ERR_INTERNAL;
        return nullptr;
    }
    if (!dbus_api_load(&m->api)) {
        free(m);
        if (out_status != nullptr) *out_status = (int32_t)BOBINE_MPRIS_UNAVAILABLE;
        return nullptr;
    }
    bobine_dbus_error_t err = {0};
    m->api.error_init(&err);
    m->conn = m->api.conn_open_private(addr_c, &err);
    if (m->conn == nullptr || m->api.error_is_set(&err)) {
        m->api.error_free(&err);
        bobine_mpris_close(m);
        if (out_status != nullptr) *out_status = (int32_t)BOBINE_MPRIS_UNAVAILABLE;
        return nullptr;
    }
    if (!m->api.bus_register(m->conn, &err) || m->api.error_is_set(&err)) {
        m->api.error_free(&err);
        bobine_mpris_close(m);
        if (out_status != nullptr) *out_status = (int32_t)BOBINE_MPRIS_UNAVAILABLE;
        return nullptr;
    }
    return finish_open(m, out_status);
}

int32_t bobine_mpris_bus_name(
    bobine_mpris_t *handle,
    uint8_t *out_buf,
    size_t out_cap,
    uint32_t *out_len) {
    if (handle == nullptr || handle->closed || out_len == nullptr) {
        return (int32_t)BOBINE_MPRIS_ERR_INVALID;
    }
    size_t n = strlen(handle->bus_name);
    *out_len = (uint32_t)n;
    if (n > out_cap || (n > 0u && out_buf == nullptr)) {
        return (int32_t)BOBINE_MPRIS_ERR_BUF_SMALL;
    }
    if (n > 0u) {
        memcpy(out_buf, handle->bus_name, n);
    }
    return (int32_t)BOBINE_MPRIS_OK;
}

static void emit_properties_changed(
    bobine_mpris_t *m,
    bool status_chg,
    bool rate_chg,
    bool vol_chg,
    bool meta_chg,
    bool caps_chg) {
    if (!status_chg && !rate_chg && !vol_chg && !meta_chg && !caps_chg) {
        return;
    }
    bobine_dbus_api_t *api = &m->api;
    DBusMessage *sig = api->msg_new_signal(MPRIS_OBJ_PATH, DBUS_PROPS_IFACE, "PropertiesChanged");
    if (sig == nullptr) {
        return;
    }
    bobine_dbus_iter_t out = {0};
    bobine_dbus_iter_t dict = {0};
    bobine_dbus_iter_t invalidated = {0};
    const char *iface = MPRIS_PLAYER_IFACE;
    api->iter_init_append(sig, &out);
    bool ok = api->iter_append_basic(&out, BOBINE_DBUS_TYPE_STRING, &iface) != 0;
    ok = ok && api->iter_open_container(&out, BOBINE_DBUS_TYPE_ARRAY, "{sv}", &dict) != 0;
    if (ok && status_chg) {
        ok = append_dict_str(api, &dict, "PlaybackStatus", playback_status_str(m->state.playback_status));
    }
    if (ok && rate_chg) ok = append_dict_double(api, &dict, "Rate", m->state.rate);
    if (ok && vol_chg) ok = append_dict_double(api, &dict, "Volume", m->state.volume);
    if (ok && meta_chg) ok = append_dict_metadata(m, &dict);
    if (ok && caps_chg) {
        ok = append_dict_bool(api, &dict, "CanGoNext", m->state.can_go_next != 0u);
        ok = ok && append_dict_bool(api, &dict, "CanGoPrevious", m->state.can_go_previous != 0u);
        ok = ok && append_dict_bool(api, &dict, "CanPlay", m->state.can_play != 0u);
        ok = ok && append_dict_bool(api, &dict, "CanPause", m->state.can_pause != 0u);
        ok = ok && append_dict_bool(api, &dict, "CanSeek", m->state.can_seek != 0u);
    }
    ok = api->iter_close_container(&out, &dict) != 0 && ok;
    ok = ok && api->iter_open_container(&out, BOBINE_DBUS_TYPE_ARRAY, "s", &invalidated) != 0;
    ok = ok && api->iter_close_container(&out, &invalidated) != 0;
    if (ok) {
        (void)api->conn_send(m->conn, sig, nullptr);
        api->conn_flush(m->conn);
    }
    api->msg_unref(sig);
}

int32_t bobine_mpris_update(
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
    size_t art_url_len) {
    if (handle == nullptr || handle->closed || scalars == nullptr) {
        return (int32_t)BOBINE_MPRIS_ERR_INVALID;
    }
    bobine_mpris_scalars_t prev = handle->state;
    char prev_tid[BOBINE_MPRIS_TRACK_ID_CAP];
    char prev_title[BOBINE_MPRIS_TEXT_CAP];
    char prev_artist[BOBINE_MPRIS_TEXT_CAP];
    char prev_album[BOBINE_MPRIS_TEXT_CAP];
    char prev_url[BOBINE_MPRIS_URL_CAP];
    char prev_art[BOBINE_MPRIS_URL_CAP];
    memcpy(prev_tid, handle->track_id, sizeof(prev_tid));
    memcpy(prev_title, handle->title, sizeof(prev_title));
    memcpy(prev_artist, handle->artist, sizeof(prev_artist));
    memcpy(prev_album, handle->album, sizeof(prev_album));
    memcpy(prev_url, handle->url, sizeof(prev_url));
    memcpy(prev_art, handle->art_url, sizeof(prev_art));

    handle->state = *scalars;
    if (handle->state.is_private != 0u) {
        handle->track_id[0] = '\0';
        handle->title[0] = '\0';
        handle->artist[0] = '\0';
        handle->album[0] = '\0';
        handle->url[0] = '\0';
        handle->art_url[0] = '\0';
        handle->state.has_length = 0u;
        handle->state.length_us = 0;
    } else {
        copy_bounded_str(handle->track_id, sizeof(handle->track_id), track_id, track_id_len);
        if (!is_valid_dbus_object_path(handle->track_id)) {
            (void)snprintf(handle->track_id, sizeof(handle->track_id), "%s", MPRIS_DEFAULT_TRACK_ID);
        }
        copy_bounded_str(handle->title, sizeof(handle->title), title, title_len);
        copy_bounded_str(handle->artist, sizeof(handle->artist), artist, artist_len);
        copy_bounded_str(handle->album, sizeof(handle->album), album, album_len);
        copy_bounded_str(handle->url, sizeof(handle->url), url, url_len);
        copy_bounded_str(handle->art_url, sizeof(handle->art_url), art_url, art_url_len);
    }

    bool status_chg = prev.playback_status != handle->state.playback_status;
    bool rate_chg = prev.rate != handle->state.rate;
    bool vol_chg = prev.volume != handle->state.volume;
    bool caps_chg = prev.can_go_next != handle->state.can_go_next
        || prev.can_go_previous != handle->state.can_go_previous
        || prev.can_play != handle->state.can_play
        || prev.can_pause != handle->state.can_pause
        || prev.can_seek != handle->state.can_seek;
    bool meta_chg = prev.is_private != handle->state.is_private
        || prev.has_length != handle->state.has_length
        || prev.length_us != handle->state.length_us
        || strcmp(prev_tid, handle->track_id) != 0
        || strcmp(prev_title, handle->title) != 0
        || strcmp(prev_artist, handle->artist) != 0
        || strcmp(prev_album, handle->album) != 0
        || strcmp(prev_url, handle->url) != 0
        || strcmp(prev_art, handle->art_url) != 0;

    emit_properties_changed(handle, status_chg, rate_chg, vol_chg, meta_chg, caps_chg);
    return (int32_t)BOBINE_MPRIS_OK;
}

int32_t bobine_mpris_emit_seeked(bobine_mpris_t *handle, int64_t position_us) {
    if (handle == nullptr || handle->closed) {
        return (int32_t)BOBINE_MPRIS_ERR_INVALID;
    }
    bobine_dbus_api_t *api = &handle->api;
    DBusMessage *sig = api->msg_new_signal(MPRIS_OBJ_PATH, MPRIS_PLAYER_IFACE, "Seeked");
    if (sig == nullptr) {
        return (int32_t)BOBINE_MPRIS_ERR_INTERNAL;
    }
    bobine_dbus_iter_t out = {0};
    api->iter_init_append(sig, &out);
    if (api->iter_append_basic(&out, BOBINE_DBUS_TYPE_INT64, &position_us)) {
        (void)api->conn_send(handle->conn, sig, nullptr);
        api->conn_flush(handle->conn);
    }
    api->msg_unref(sig);
    return (int32_t)BOBINE_MPRIS_OK;
}

int32_t bobine_mpris_poll(bobine_mpris_t *handle, bobine_mpris_cmd_t *out_cmd) {
    if (handle == nullptr || handle->closed || out_cmd == nullptr) {
        return (int32_t)BOBINE_MPRIS_ERR_INVALID;
    }
    out_cmd->kind = (int32_t)BOBINE_MPRIS_CMD_NONE;
    out_cmd->reserved = 0;
    out_cmd->arg_i64 = 0;

    (void)handle->api.conn_read_write(handle->conn, 0);
    for (size_t i = 0u; i < BOBINE_MPRIS_MAX_POLL_MSGS; ++i) {
        if (handle->api.conn_dispatch(handle->conn) != BOBINE_DBUS_DISPATCH_DATA_REMAINS) {
            break;
        }
    }

    if (handle->ring_count > 0u) {
        *out_cmd = handle->ring[handle->ring_head];
        handle->ring_head = (handle->ring_head + 1u) % BOBINE_MPRIS_CMD_RING_CAP;
        handle->ring_count -= 1u;
    }
    return (int32_t)BOBINE_MPRIS_OK;
}

void bobine_mpris_close(bobine_mpris_t *handle) {
    if (handle == nullptr || handle->closed) {
        return;
    }
    handle->closed = true;
    if (handle->conn != nullptr) {
        if (handle->bus_name[0] != '\0') {
            bobine_dbus_error_t err = {0};
            handle->api.error_init(&err);
            (void)handle->api.bus_release_name(handle->conn, handle->bus_name, &err);
            handle->api.error_free(&err);
            handle->bus_name[0] = '\0';
        }
        if (handle->registered) {
            (void)handle->api.conn_unregister_object_path(handle->conn, MPRIS_OBJ_PATH);
            handle->registered = false;
        }
        handle->api.conn_close(handle->conn);
        handle->api.conn_unref(handle->conn);
        handle->conn = nullptr;
    }
    if (handle->api.so != nullptr) {
        dlclose(handle->api.so);
        handle->api.so = nullptr;
    }
    free(handle);
}
