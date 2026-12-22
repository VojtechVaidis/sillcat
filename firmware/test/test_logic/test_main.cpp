#include <unity.h>
#include "logic.h"

static const char* MD5 = "0123456789abcdef0123456789abcdef";

void setUp(void) {}
void tearDown(void) {}

void test_wifi_qr(void) {
  TEST_ASSERT_EQUAL_STRING(
      "WIFI:T:WPA;S:Display-A1B2;P:abc23456;;",
      wifiQr("Display-A1B2", "abc23456").c_str());
  TEST_ASSERT_EQUAL_STRING(
      "WIFI:T:WPA;S:a\\\\b\\;c\\,d\\:e\\\"f;P:x\\\\y\\;z\\,w\\:v\\\"u;;",
      wifiQr("a\\b;c,d:e\"f", "x\\y;z,w:v\"u").c_str());
}

void test_parse_offer(void) {
  Offer o{0, "old", 0};
  const std::string body = std::string("7 ") + MD5 + " 400000";
  TEST_ASSERT_TRUE(parseOffer(body, 6, o));
  TEST_ASSERT_EQUAL_UINT32(7, o.id);
  TEST_ASSERT_EQUAL_STRING(MD5, o.md5.c_str());
  TEST_ASSERT_EQUAL_UINT32(400000, o.size);

  Offer o2{0, "old", 0};
  TEST_ASSERT_TRUE(parseOffer(body + "\n", 6, o2));
  TEST_ASSERT_EQUAL_UINT32(7, o2.id);
  TEST_ASSERT_EQUAL_STRING(MD5, o2.md5.c_str());
  TEST_ASSERT_EQUAL_UINT32(400000, o2.size);
}

void test_same_deploy_id_means_no_update(void) {
  Offer o{0, "old", 0};
  const std::string body = std::string("7 ") + MD5 + " 400000";
  TEST_ASSERT_FALSE(parseOffer(body, 7, o));
  TEST_ASSERT_TRUE(parseOffer(std::string("8 ") + MD5 + " 400000", 7, o));
  TEST_ASSERT_EQUAL_UINT32(8, o.id);
  Offer low{0, "old", 0};
  TEST_ASSERT_TRUE(parseOffer(body, 8, low));
  TEST_ASSERT_EQUAL_UINT32(7, low.id);
}

void test_bad_offer_rejected(void) {
  const std::string bad[] = {
      "",
      "<html>",
      std::string("7 ") + MD5 + " 400000 extra",
      std::string("7 ") + std::string(MD5, 31) + " 400000",
      std::string("7 0123456789abcdef0123456789abcdeg 400000"),
      std::string("7 ") + MD5 + " 0",
      std::string("7 ") + MD5 + " 1044465",
      std::string("0 ") + MD5 + " 400000",
      std::string("4294967296 ") + MD5 + " 400000",
      std::string("7 ") + MD5 + " -5",
      std::string("-1 ") + MD5 + " 400000",
  };
  for (const std::string& b : bad) {
    Offer o{99, "keep", 123};
    TEST_ASSERT_FALSE_MESSAGE(parseOffer(b, 0, o), b.c_str());
    TEST_ASSERT_EQUAL_UINT32(99, o.id);
    TEST_ASSERT_EQUAL_STRING("keep", o.md5.c_str());
    TEST_ASSERT_EQUAL_UINT32(123, o.size);
  }
  Offer ok{0, "", 0};
  TEST_ASSERT_TRUE(parseOffer(std::string("7 ") + MD5 + " 1044464", 0, ok));
  TEST_ASSERT_EQUAL_UINT32(1044464, ok.size);
}

void test_boot_guard(void) {
  BootRecord r{0xdeadbeef, 99};
  TEST_ASSERT_FALSE(registerBoot(r));
  TEST_ASSERT_EQUAL_UINT32(1, r.count);
  TEST_ASSERT_TRUE(r.magic != 0xdeadbeef);
  TEST_ASSERT_FALSE(registerBoot(r));
  TEST_ASSERT_EQUAL_UINT32(2, r.count);
  TEST_ASSERT_FALSE(registerBoot(r));
  TEST_ASSERT_EQUAL_UINT32(3, r.count);
  TEST_ASSERT_TRUE(registerBoot(r));
  TEST_ASSERT_EQUAL_UINT32(4, r.count);
  TEST_ASSERT_TRUE(registerBoot(r));
  for (int i = 0; i < 100; ++i) {
    TEST_ASSERT_TRUE(registerBoot(r));
  }
  TEST_ASSERT_TRUE(r.count >= 4);
  TEST_ASSERT_TRUE(r.count < 1000000);
}

void test_portal_due(void) {
  TEST_ASSERT_TRUE(portalDue(false, false, 0));
  TEST_ASSERT_TRUE(portalDue(false, false, 100000));
  TEST_ASSERT_FALSE(portalDue(false, true, 100000));
  TEST_ASSERT_FALSE(portalDue(true, true, 100000));
  TEST_ASSERT_FALSE(portalDue(true, true, 0));
  TEST_ASSERT_FALSE(portalDue(true, false, 0));
  TEST_ASSERT_FALSE(portalDue(true, false, 19999));
  TEST_ASSERT_TRUE(portalDue(true, false, 20000));
}

void test_no_retry_while_client_connected(void) {
  TEST_ASSERT_FALSE(retryDue(0, 0));
  TEST_ASSERT_FALSE(retryDue(29999, 0));
  TEST_ASSERT_TRUE(retryDue(30000, 0));
  TEST_ASSERT_FALSE(retryDue(30000, 1));
  TEST_ASSERT_FALSE(retryDue(60000, 2));
  TEST_ASSERT_TRUE(retryDue(60000, 0));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_wifi_qr);
  RUN_TEST(test_parse_offer);
  RUN_TEST(test_same_deploy_id_means_no_update);
  RUN_TEST(test_bad_offer_rejected);
  RUN_TEST(test_boot_guard);
  RUN_TEST(test_portal_due);
  RUN_TEST(test_no_retry_while_client_connected);
  return UNITY_END();
}
