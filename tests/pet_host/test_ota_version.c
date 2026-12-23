#include "ota_version.h"
#include "unity.h"

#include <string.h>

void setUp(void) {}
void tearDown(void) {}

static ota_version_t v(const char *s)
{
    ota_version_t out = { 0 };
    TEST_ASSERT_TRUE_MESSAGE(ota_version_parse(s, &out), s);
    return out;
}

static ota_manifest_result_t parse(const char *json, ota_manifest_t *m)
{
    return ota_manifest_parse(json, strlen(json), m);
}

static void test_parse_good_versions(void)
{
    const ota_version_t a = v("0.9.0");
    TEST_ASSERT_EQUAL(0, a.major);
    TEST_ASSERT_EQUAL(9, a.minor);
    TEST_ASSERT_EQUAL(0, a.patch);
    const ota_version_t b = v("v12.0.345");   /* a tag name */
    TEST_ASSERT_EQUAL(12, b.major);
    TEST_ASSERT_EQUAL(0, b.minor);
    TEST_ASSERT_EQUAL(345, b.patch);
    const ota_version_t c = v("65535.65535.65535");
    TEST_ASSERT_EQUAL(65535, c.patch);
}

static void test_parse_rejects_anything_else(void)
{
    static const char *bad[] = {
        "", "0.9", "0.9.", "0.9.1.2", "0.9.1-rc1", "0.9.1 ", " 0.9.1", "0..1", "a.b.c", "V0.9.1",
        "vv0.9.1", "01.9.1", "0.09.1", "0.9.01", "65536.0.0", "100000.0.0", "-1.0.0", "6b5cc15-dirty",
    };
    ota_version_t out = { 1, 2, 3 };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        TEST_ASSERT_FALSE_MESSAGE(ota_version_parse(bad[i], &out), bad[i]);
    }
    TEST_ASSERT_FALSE(ota_version_parse(NULL, &out));
    TEST_ASSERT_EQUAL(1, out.major);   /* untouched on failure */
    TEST_ASSERT_EQUAL(3, out.patch);
}

static void test_compare_is_numeric_not_text(void)
{
    ota_version_t a = v("0.9.0"), b = v("0.10.0"), c = v("0.9.10"), d = v("1.0.0");
    TEST_ASSERT_TRUE(ota_version_cmp(&a, &b) < 0);   /* text order would say otherwise */
    TEST_ASSERT_TRUE(ota_version_cmp(&c, &b) < 0);
    TEST_ASSERT_TRUE(ota_version_cmp(&a, &c) < 0);
    TEST_ASSERT_TRUE(ota_version_cmp(&d, &b) > 0);
    TEST_ASSERT_EQUAL(0, ota_version_cmp(&a, &a));
}

static void test_manifest_full(void)
{
    ota_manifest_t m;
    TEST_ASSERT_EQUAL(OTA_MANIFEST_OK,
                      parse("{ \"version\": \"0.9.1\", \"usb_only\": false, \"notes\": \"Fixes the menu\" }", &m));
    TEST_ASSERT_EQUAL_STRING("0.9.1", m.version_str);
    TEST_ASSERT_EQUAL(1, m.version.patch);
    TEST_ASSERT_FALSE(m.usb_only);
    TEST_ASSERT_EQUAL_STRING("Fixes the menu", m.notes);
}

static void test_manifest_minimal_and_extra_keys(void)
{
    ota_manifest_t m;
    TEST_ASSERT_EQUAL(OTA_MANIFEST_OK, parse("{\"size\":1511424,\"version\":\"v0.10.0\",\"future\":{\"a\":[1,2]}}", &m));
    TEST_ASSERT_EQUAL_STRING("0.10.0", m.version_str);   /* without the 'v' */
    TEST_ASSERT_FALSE(m.usb_only);
    TEST_ASSERT_EQUAL_STRING("", m.notes);
    TEST_ASSERT_EQUAL(OTA_MANIFEST_OK, parse("{\"version\":\"1.0.0\",\"usb_only\":true}", &m));
    TEST_ASSERT_TRUE(m.usb_only);
    TEST_ASSERT_EQUAL(OTA_MANIFEST_OK, parse("{\"version\":\"1.0.0\",\"usb_only\":\"yes\"}", &m));
    TEST_ASSERT_FALSE(m.usb_only);   /* only a JSON true counts */
}

static void test_manifest_errors(void)
{
    ota_manifest_t m;
    TEST_ASSERT_EQUAL(OTA_MANIFEST_NOT_JSON, parse("", &m));
    TEST_ASSERT_EQUAL(OTA_MANIFEST_NOT_JSON, parse("<html>Not Found</html>", &m));
    TEST_ASSERT_EQUAL(OTA_MANIFEST_NOT_JSON, parse("[\"0.9.1\"]", &m));
    TEST_ASSERT_EQUAL(OTA_MANIFEST_NOT_JSON, parse("{\"version\":\"0.9.1\"", &m));   /* cut off */
    TEST_ASSERT_EQUAL(OTA_MANIFEST_NO_VERSION, parse("{}", &m));
    TEST_ASSERT_EQUAL(OTA_MANIFEST_NO_VERSION, parse("{\"version\":91}", &m));
    TEST_ASSERT_EQUAL(OTA_MANIFEST_NO_VERSION, parse("{\"Version\":\"0.9.1\"}", &m));
    TEST_ASSERT_EQUAL(OTA_MANIFEST_BAD_VERSION, parse("{\"version\":\"0.9.1-beta\"}", &m));
    TEST_ASSERT_EQUAL_STRING("", m.version_str);
}

static void test_manifest_uses_only_the_given_length(void)
{
    const char *buf = "{\"version\":\"0.9.1\"}garbage after the end";
    ota_manifest_t m;
    TEST_ASSERT_EQUAL(OTA_MANIFEST_OK, ota_manifest_parse(buf, 19, &m));
    TEST_ASSERT_EQUAL(OTA_MANIFEST_NOT_JSON, ota_manifest_parse(buf, 10, &m));
}

static void test_long_notes_are_cut_on_a_character_boundary(void)
{
    char json[256] = "{\"version\":\"0.9.1\",\"notes\":\"";
    /* 78 ASCII letters, then "é" (2 bytes at 78-79): a cut after 79 bytes would split it */
    for (int i = 0; i < 78; i++) {
        strcat(json, "a");
    }
    strcat(json, "\xC3\xA9 more\"}");
    ota_manifest_t m;
    TEST_ASSERT_EQUAL(OTA_MANIFEST_OK, parse(json, &m));
    TEST_ASSERT_EQUAL(78, (int)strlen(m.notes));   /* the half character is left out */
    TEST_ASSERT_EQUAL('a', m.notes[77]);
}

static void test_offer(void)
{
    ota_manifest_t m;
    TEST_ASSERT_EQUAL(OTA_MANIFEST_OK, parse("{\"version\":\"0.9.1\"}", &m));
    TEST_ASSERT_EQUAL(OTA_OFFER_INSTALL, ota_offer("0.9.0", &m));
    TEST_ASSERT_EQUAL(OTA_OFFER_NONE, ota_offer("0.9.1", &m));    /* same: nothing to do */
    TEST_ASSERT_EQUAL(OTA_OFFER_NONE, ota_offer("0.10.0", &m));   /* never back to an older one */
    TEST_ASSERT_EQUAL(OTA_OFFER_NONE, ota_offer("6b5cc15-dirty", &m));   /* unknown running version */
    m.usb_only = true;
    TEST_ASSERT_EQUAL(OTA_OFFER_USB_ONLY, ota_offer("0.9.0", &m));
    TEST_ASSERT_EQUAL(OTA_OFFER_NONE, ota_offer("0.9.1", &m));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_parse_good_versions);
    RUN_TEST(test_parse_rejects_anything_else);
    RUN_TEST(test_compare_is_numeric_not_text);
    RUN_TEST(test_manifest_full);
    RUN_TEST(test_manifest_minimal_and_extra_keys);
    RUN_TEST(test_manifest_errors);
    RUN_TEST(test_manifest_uses_only_the_given_length);
    RUN_TEST(test_long_notes_are_cut_on_a_character_boundary);
    RUN_TEST(test_offer);
    return UNITY_END();
}
