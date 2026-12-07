#include <stdlib.h>
#include <string.h>
#include "unity.h"
#include "nvs.h"
#include "albums.h"
#include "settings.h"

static char *norm_of(const char *json, esp_err_t *err)
{
    cJSON *o = cJSON_Parse(json);
    char *out = NULL;
    *err = album_normalize(o, &out);
    cJSON_Delete(o);
    return out;
}

TEST_CASE("album_normalize_accepts_and_compacts", "[albums]")
{
    esp_err_t e;
    char *n = norm_of("{ \"mbid\":\"4c8d2d4e-7a6b-4f0e-9a0d-1c2b3a4d5e6f\", \"tracks\":[{\"t\":\"Intro\",\"s\":61}] }", &e);
    TEST_ASSERT_EQUAL(ESP_OK, e);
    TEST_ASSERT_EQUAL_STRING("{\"mbid\":\"4c8d2d4e-7a6b-4f0e-9a0d-1c2b3a4d5e6f\",\"rg\":\"\",\"tracks\":[{\"t\":\"Intro\",\"s\":61}]}", n);
    free(n);
}

TEST_CASE("album_normalize_truncates_title_on_utf8_boundary", "[albums]")
{
    char json[400] = "{\"tracks\":[{\"t\":\"";
    for (int i = 0; i < 50; i++) strcat(json, "\xC3\xA9"); /* 100 bytes */
    strcat(json, "\",\"s\":0}]}");
    esp_err_t e;
    char *n = norm_of(json, &e);
    TEST_ASSERT_EQUAL(ESP_OK, e);
    cJSON *o = cJSON_Parse(n);
    const char *t = cJSON_GetObjectItem(cJSON_GetArrayItem(cJSON_GetObjectItem(o, "tracks"), 0), "t")->valuestring;
    TEST_ASSERT_EQUAL(80, strlen(t));
    cJSON_Delete(o);
    free(n);
}

TEST_CASE("album_normalize_rejects_bad_input", "[albums]")
{
    const char *bad[] = {
        "[]",
        "{\"tracks\":\"x\"}",
        "{\"mbid\":\"xyz\",\"tracks\":[]}",
        "{\"rg\":5,\"tracks\":[]}",
        "{\"tracks\":[{\"t\":\"a\",\"s\":-1}]}",
        "{\"tracks\":[{\"t\":\"a\",\"s\":7201}]}",
        "{\"tracks\":[{\"t\":5,\"s\":1}]}",
        "{\"tracks\":[{\"t\":\"a\"}]}",
        "{\"tracks\":[{\"t\":\"a\",\"s\":1.5}]}",
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        esp_err_t e;
        char *n = norm_of(bad[i], &e);
        TEST_ASSERT_EQUAL_MESSAGE(ESP_ERR_INVALID_ARG, e, bad[i]);
        TEST_ASSERT_NULL(n);
    }
}

TEST_CASE("album_normalize_rejects_61_tracks", "[albums]")
{
    cJSON *o = cJSON_CreateObject();
    cJSON *t = cJSON_AddArrayToObject(o, "tracks");
    for (int i = 0; i < 61; i++) {
        cJSON *e = cJSON_CreateObject();
        cJSON_AddStringToObject(e, "t", "x");
        cJSON_AddNumberToObject(e, "s", 1);
        cJSON_AddItemToArray(t, e);
    }
    char *n = NULL;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, album_normalize(o, &n));
    cJSON_Delete(o);
}

static void clear_albums(void)
{
    TEST_ASSERT_EQUAL(ESP_OK, settings_init());
    TEST_ASSERT_EQUAL(ESP_OK, albums_replace_all(NULL));
}

TEST_CASE("albums_set_get_clear_roundtrip", "[albums]")
{
    clear_albums();
    TEST_ASSERT_EQUAL(ESP_OK, albums_set(5, "{\"tracks\":[{\"t\":\"A\",\"s\":1}]}"));
    char *j = albums_get(5);
    TEST_ASSERT_EQUAL_STRING("{\"mbid\":\"\",\"rg\":\"\",\"tracks\":[{\"t\":\"A\",\"s\":1}]}", j);
    free(j);
    TEST_ASSERT_NULL(albums_get(6));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, albums_set(0, "{\"tracks\":[]}"));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, albums_set(SLOTS_MAX + 1, "{\"tracks\":[]}"));
    TEST_ASSERT_EQUAL(ESP_OK, albums_clear(5));
    TEST_ASSERT_NULL(albums_get(5));
}

TEST_CASE("albums_summary_lists_only_stored_slots", "[albums]")
{
    clear_albums();
    albums_set(3, "{\"mbid\":\"4c8d2d4e-7a6b-4f0e-9a0d-1c2b3a4d5e6f\",\"tracks\":[{\"t\":\"A\",\"s\":1},{\"t\":\"B\",\"s\":2}]}");
    char *s = albums_summary();
    TEST_ASSERT_EQUAL_STRING("{\"3\":{\"mbid\":\"4c8d2d4e-7a6b-4f0e-9a0d-1c2b3a4d5e6f\",\"rg\":\"\",\"n\":2}}", s);
    free(s);
    clear_albums();
}

TEST_CASE("albums_replace_all_is_all_or_nothing", "[albums]")
{
    clear_albums();
    albums_set(2, "{\"tracks\":[{\"t\":\"keep\",\"s\":1}]}");
    cJSON *bad = cJSON_Parse("{\"4\":{\"tracks\":[]},\"9\":{\"mbid\":\"nope\",\"tracks\":[]}}");
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, albums_replace_all(bad));
    cJSON_Delete(bad);
    char *j = albums_get(2);
    TEST_ASSERT_NOT_NULL(j); /* untouched */
    free(j);
    TEST_ASSERT_NULL(albums_get(4));

    cJSON *good = cJSON_Parse("{\"4\":{\"tracks\":[]}}");
    TEST_ASSERT_EQUAL(ESP_OK, albums_replace_all(good));
    cJSON_Delete(good);
    TEST_ASSERT_NULL(albums_get(2)); /* replaced: slots not in the file are cleared */
    j = albums_get(4);
    TEST_ASSERT_NOT_NULL(j);
    free(j);
    clear_albums();
}
