#pragma once
/* Pioneer CD remote keys, their default NEC commands, and disc-select
 * template expansion. */
#include <stdbool.h>
#include <stdint.h>

#define PIONEER_CD_ADDR 0xA2

typedef enum {
    CK_0, CK_1, CK_2, CK_3, CK_4, CK_5, CK_6, CK_7, CK_8, CK_9,
    CK_DISC_SET, CK_TRACK_SET, CK_PLAY, CK_PAUSE, CK_STOP, CK_NEXT, CK_PREV,
    CK_POWER, CK_DISC_PLUS,
    CK_COUNT
} key_id_t;

/* "0".."9","DISC_SET","TRACK_SET","PLAY","PAUSE","STOP","NEXT","PREV","POWER","DISC_PLUS" */
const char *key_name(key_id_t k);
bool key_from_name(const char *name, key_id_t *out);
uint8_t key_default_cmd(key_id_t k);

/* Tokens separated by spaces; "{digits}" expands to the decimal digits of
 * slot; other tokens are key names. Returns the key count, or -1 for an
 * unknown token, slot outside 1..99, or more than cap keys. */
int template_expand(const char *tmpl, int slot, key_id_t *out, int cap);
