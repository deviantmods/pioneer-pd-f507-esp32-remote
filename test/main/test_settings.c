#include <stdlib.h>
#include <string.h>
#include "unity.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "settings.h"

static bool utf8_valid(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        int n = (*p < 0x80) ? 0 : ((*p & 0xE0) == 0xC0) ? 1 : ((*p & 0xF0) == 0xE0) ? 2 : ((*p & 0xF8) == 0xF0) ? 3 : -1;
        if (n < 0) return false;
        p++;
        for (int i = 0; i < n; i++, p++) {
            if ((*p & 0xC0) != 0x80) return false;
        }
    }
    return true;
}

TEST_CASE("settings_defaults_values", "[settings]")
{
    settings_t s;
    settings_defaults(&s);
    TEST_ASSERT_EQUAL(25, s.slot_count);
    TEST_ASSERT_EQUAL(2, s.repeat);
    TEST_ASSERT_EQUAL(150, s.key_gap_ms);
    TEST_ASSERT_EQUAL_STRING("{digits} DISC_SET", s.disc_template);
    for (int k = 0; k < CK_COUNT; k++) TEST_ASSERT_EQUAL_HEX16(OVERRIDE_NONE, s.override[k]);
    TEST_ASSERT_EQUAL_MEMORY(&NEC_TIMING_DEFAULT, &s.timing, sizeof(nec_timing_t));
    TEST_ASSERT_EQUAL_STRING("", s.names[0]);
}

TEST_CASE("settings_key_code_default_and_override", "[settings]")
{
    settings_t s;
    uint8_t a, c;
    settings_defaults(&s);
    settings_key_code(&s, CK_PLAY, &a, &c);
    TEST_ASSERT_EQUAL_HEX8(0xA2, a);
    TEST_ASSERT_EQUAL_HEX8(0x17, c);
    s.override[CK_PLAY] = (0xA3 << 8) | 0x99;
    settings_key_code(&s, CK_PLAY, &a, &c);
    TEST_ASSERT_EQUAL_HEX8(0xA3, a);
    TEST_ASSERT_EQUAL_HEX8(0x99, c);
}

TEST_CASE("settings_name_truncates_utf8", "[settings]")
{
    settings_t s;
    settings_defaults(&s);
    char e[200] = "";
    for (int i = 0; i < 60; i++) strcat(e, "\xC3\xA9"); /* é */
    settings_set_name(&s, 1, e);
    TEST_ASSERT_EQUAL(48, strlen(s.names[0]));
    TEST_ASSERT_TRUE(utf8_valid(s.names[0]));

    char a[64];
    memset(a, 'a', 47);
    a[47] = 0;
    strcat(a, "\xE2\x82\xAC"); /* € */
    settings_set_name(&s, 2, a);
    TEST_ASSERT_EQUAL(47, strlen(s.names[1]));
    TEST_ASSERT_TRUE(utf8_valid(s.names[1]));
}

TEST_CASE("settings_name_keeps_markup_verbatim", "[settings]")
{
    settings_t s;
    settings_defaults(&s);
    settings_set_name(&s, 3, "<script>\"x\"</script>");
    TEST_ASSERT_EQUAL_STRING("<script>\"x\"</script>", s.names[2]);
}

TEST_CASE("settings_json_roundtrip", "[settings]")
{
    settings_t *s = malloc(sizeof *s), *t = malloc(sizeof *t);
    settings_defaults(s);
    settings_set_name(s, 1, "Abbey Road \"\xE2\x9C\x93\"");
    s->slot_count = 10;
    s->override[CK_PLAY] = (0xA2 << 8) | 0x55;
    s->repeat = 3;
    char *j = settings_to_json(s);
    TEST_ASSERT_NOT_NULL(j);
    settings_defaults(t);
    TEST_ASSERT_EQUAL(ESP_OK, settings_from_json(j, t));
    TEST_ASSERT_EQUAL_MEMORY(s, t, sizeof *s);
    free(j);
    free(s);
    free(t);
}

TEST_CASE("settings_names_survive_slot_count_shrink", "[settings]")
{
    settings_t *s = malloc(sizeof *s);
    settings_defaults(s);
    settings_set_name(s, 20, "Kind of Blue");
    TEST_ASSERT_EQUAL(ESP_OK, settings_from_json("{\"slot_count\":10}", s));
    TEST_ASSERT_EQUAL(ESP_OK, settings_from_json("{\"slot_count\":25}", s));
    TEST_ASSERT_EQUAL_STRING("Kind of Blue", s->names[19]);
    free(s);
}

TEST_CASE("settings_from_json_rejects_and_leaves_untouched", "[settings]")
{
    const char *bad[] = {
        "{",
        "{\"slot_count\":0}",
        "{\"slot_count\":\"x\"}",
        "{\"repeat\":9}",
        "{\"disc_template\":\"{digits} NOPE\"}",
        "{\"overrides\":{\"BOGUS\":{\"addr\":1,\"cmd\":2}}}",
        "{\"key_gap_ms\":5}",
        "{\"names\":\"x\"}",
        "{\"slot_count\":10,\"repeat\":9}", /* valid field before invalid one must not stick */
    };
    settings_t *s = malloc(sizeof *s), *before = malloc(sizeof *before);
    settings_defaults(s);
    settings_set_name(s, 1, "keep");
    memcpy(before, s, sizeof *s);
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        TEST_ASSERT_EQUAL_MESSAGE(ESP_ERR_INVALID_ARG, settings_from_json(bad[i], s), bad[i]);
        TEST_ASSERT_EQUAL_MEMORY_MESSAGE(before, s, sizeof *s, bad[i]);
    }
    free(s);
    free(before);
}

TEST_CASE("settings_partial_update", "[settings]")
{
    settings_t *s = malloc(sizeof *s), *before = malloc(sizeof *before);
    settings_defaults(s);
    memcpy(before, s, sizeof *s);
    TEST_ASSERT_EQUAL(ESP_OK, settings_from_json("{\"key_gap_ms\":300}", s));
    TEST_ASSERT_EQUAL(300, s->key_gap_ms);
    s->key_gap_ms = before->key_gap_ms;
    TEST_ASSERT_EQUAL_MEMORY(before, s, sizeof *s);
    free(s);
    free(before);
}

TEST_CASE("settings_nvs_persist", "[settings]")
{
    nvs_flash_init();
    nvs_handle_t h;
    if (nvs_open("cdc", NVS_READWRITE, &h) == ESP_OK) {
        nvs_erase_all(h);
        nvs_commit(h);
        nvs_close(h);
    }
    TEST_ASSERT_EQUAL(ESP_OK, settings_init());
    settings_t *s = settings_lock();
    settings_set_name(s, 3, "Blue Train");
    settings_unlock(true);
    s = settings_lock();
    settings_set_name(s, 3, "changed in RAM only");
    settings_unlock(false);
    TEST_ASSERT_EQUAL(ESP_OK, settings_reload());
    s = settings_lock();
    TEST_ASSERT_EQUAL_STRING("Blue Train", s->names[2]);
    settings_unlock(false);
}

TEST_CASE("settings_restore_rejects_non_backup", "[settings]")
{
    const char *bad[] = {"{}", "{\"foo\":1}", "{\"version\":2,\"names\":[]}", "{\"names\":[\"a\"]}",
                         "{\"version\":1}", "{\"version\":1,\"names\":[],\"repeat\":9}"};
    settings_t *s = malloc(sizeof *s), *before = malloc(sizeof *before);
    settings_defaults(s);
    settings_set_name(s, 1, "keep");
    memcpy(before, s, sizeof *s);
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        TEST_ASSERT_EQUAL_MESSAGE(ESP_ERR_INVALID_ARG, settings_restore_json(bad[i], s), bad[i]);
        TEST_ASSERT_EQUAL_MEMORY_MESSAGE(before, s, sizeof *s, bad[i]);
    }
    free(s);
    free(before);
}

TEST_CASE("settings_restore_replaces_fully", "[settings]")
{
    settings_t *s = malloc(sizeof *s);
    settings_defaults(s);
    settings_set_name(s, 1, "old one");
    settings_set_name(s, 9, "old nine");
    s->repeat = 3;
    s->override[CK_PLAY] = (0xA2 << 8) | 0x55;
    TEST_ASSERT_EQUAL(ESP_OK, settings_restore_json("{\"version\":1,\"names\":[\"new one\"]}", s));
    TEST_ASSERT_EQUAL_STRING("new one", s->names[0]);
    TEST_ASSERT_EQUAL_STRING("", s->names[8]);
    TEST_ASSERT_EQUAL(2, s->repeat);
    TEST_ASSERT_EQUAL_HEX16(OVERRIDE_NONE, s->override[CK_PLAY]);
    free(s);
}

TEST_CASE("settings_restore_accepts_own_backup", "[settings]")
{
    settings_t *s = malloc(sizeof *s), *t = malloc(sizeof *t);
    settings_defaults(s);
    settings_set_name(s, 4, "Abbey Road");
    s->key_gap_ms = 300;
    char *j = settings_to_json(s);
    settings_defaults(t);
    TEST_ASSERT_EQUAL(ESP_OK, settings_restore_json(j, t));
    TEST_ASSERT_EQUAL_MEMORY(s, t, sizeof *s);
    free(j);
    free(s);
    free(t);
}

TEST_CASE("settings_track_defaults_and_validation", "[settings]")
{
    settings_t *s = malloc(sizeof *s);
    settings_defaults(s);
    TEST_ASSERT_EQUAL_STRING("{digits} TRACK_SET", s->track_template);
    TEST_ASSERT_EQUAL(8000, s->disc_load_ms);
    TEST_ASSERT_EQUAL(ESP_OK, settings_from_json("{\"track_template\":\"{digits} TRACK_SET PLAY\",\"disc_load_ms\":0}", s));
    TEST_ASSERT_EQUAL_STRING("{digits} TRACK_SET PLAY", s->track_template);
    TEST_ASSERT_EQUAL(0, s->disc_load_ms);
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, settings_from_json("{\"track_template\":\"{digits} NOPE\"}", s));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, settings_from_json("{\"disc_load_ms\":30001}", s));
    free(s);
}
