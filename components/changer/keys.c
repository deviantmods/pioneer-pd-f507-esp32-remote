#include <string.h>
#include "keys.h"

static const struct {
    const char *name;
    uint8_t cmd;
} KEYS[CK_COUNT] = {
    [CK_0] = {"0", 0x00},          [CK_1] = {"1", 0x01},
    [CK_2] = {"2", 0x02},          [CK_3] = {"3", 0x03},
    [CK_4] = {"4", 0x04},          [CK_5] = {"5", 0x05},
    [CK_6] = {"6", 0x06},          [CK_7] = {"7", 0x07},
    [CK_8] = {"8", 0x08},          [CK_9] = {"9", 0x09},
    [CK_DISC_SET] = {"DISC_SET", 0x41},
    [CK_TRACK_SET] = {"TRACK_SET", 0x40},
    [CK_PLAY] = {"PLAY", 0x17},    [CK_PAUSE] = {"PAUSE", 0x18},
    [CK_STOP] = {"STOP", 0x16},    [CK_NEXT] = {"NEXT", 0x10},
    [CK_PREV] = {"PREV", 0x11},    [CK_POWER] = {"POWER", 0x1C},
    [CK_DISC_PLUS] = {"DISC_PLUS", 0x1D},
};

const char *key_name(key_id_t k)
{
    return (k >= 0 && k < CK_COUNT) ? KEYS[k].name : "?";
}

bool key_from_name(const char *name, key_id_t *out)
{
    for (int k = 0; k < CK_COUNT; k++) {
        if (strcmp(name, KEYS[k].name) == 0) {
            *out = (key_id_t)k;
            return true;
        }
    }
    return false;
}

uint8_t key_default_cmd(key_id_t k)
{
    return (k >= 0 && k < CK_COUNT) ? KEYS[k].cmd : 0;
}

int template_expand(const char *tmpl, int slot, key_id_t *out, int cap)
{
    if (slot < 1 || slot > 99) return -1;
    int n = 0;
    const char *p = tmpl;
    while (*p) {
        while (*p == ' ') p++;
        if (!*p) break;
        const char *start = p;
        while (*p && *p != ' ') p++;
        size_t len = (size_t)(p - start);
        char tok[16];
        if (len >= sizeof tok) return -1;
        memcpy(tok, start, len);
        tok[len] = 0;
        if (strcmp(tok, "{digits}") == 0) {
            if (slot >= 10) {
                if (n >= cap) return -1;
                out[n++] = (key_id_t)(CK_0 + slot / 10);
            }
            if (n >= cap) return -1;
            out[n++] = (key_id_t)(CK_0 + slot % 10);
        } else {
            key_id_t k;
            if (!key_from_name(tok, &k)) return -1;
            if (n >= cap) return -1;
            out[n++] = k;
        }
    }
    return n;
}
