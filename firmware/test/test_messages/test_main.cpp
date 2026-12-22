#include <unity.h>
#include "messages_logic.h"

#include <string>
#include <vector>

void setUp(void) {}
void tearDown(void) {}

static int utf8Chars(const std::string& s) {
  int n = 0;
  for (unsigned char c : s) {
    if ((c & 0xC0) != 0x80) ++n;
  }
  return n;
}

static bool validUtf8(const std::string& s) {
  for (size_t i = 0; i < s.size();) {
    const unsigned char b = static_cast<unsigned char>(s[i]);
    size_t len = 1;
    if (b < 0x80) len = 1;
    else if ((b & 0xE0) == 0xC0) len = 2;
    else if ((b & 0xF0) == 0xE0) len = 3;
    else if ((b & 0xF8) == 0xF0) len = 4;
    else return false;
    if (i + len > s.size()) return false;
    for (size_t k = 1; k < len; ++k) {
      if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) return false;
    }
    i += len;
  }
  return true;
}

static void assertLines(const std::vector<std::string>& got,
                        const std::vector<std::string>& want) {
  TEST_ASSERT_EQUAL_UINT32(want.size(), got.size());
  for (size_t i = 0; i < want.size(); ++i) {
    TEST_ASSERT_EQUAL_STRING_MESSAGE(want[i].c_str(), got[i].c_str(),
                                     ("line " + std::to_string(i)).c_str());
  }
}

void test_phases(void) {
  TEST_ASSERT_TRUE(phaseAt(6) == Phase::Night);
  TEST_ASSERT_TRUE(phaseAt(7) == Phase::Morning);
  TEST_ASSERT_TRUE(phaseAt(9) == Phase::Morning);
  TEST_ASSERT_TRUE(phaseAt(10) == Phase::Day);
  TEST_ASSERT_TRUE(phaseAt(16) == Phase::Day);
  TEST_ASSERT_TRUE(phaseAt(17) == Phase::Evening);
  TEST_ASSERT_TRUE(phaseAt(21) == Phase::Evening);
  TEST_ASSERT_TRUE(phaseAt(22) == Phase::Night);
  TEST_ASSERT_TRUE(phaseAt(0) == Phase::Night);
}

void test_view(void) {
  const uint32_t shown = 10000;
  const uint32_t midnight = 86400;
  MsgState s{5, false, shown, false, 0, 0, 60};

  TEST_ASSERT_TRUE(viewAt(s, shown + 3599, midnight) == View::Message);
  TEST_ASSERT_TRUE(viewAt(s, shown + 3600, midnight) == View::WindowHeart);
  TEST_ASSERT_TRUE(viewAt(s, midnight - 1, midnight) == View::WindowHeart);
  TEST_ASSERT_TRUE(viewAt(s, midnight, midnight) == View::Window);
  TEST_ASSERT_TRUE(viewAt(s, midnight + 100, midnight) == View::Window);

  MsgState brief{5, false, shown, false, 0, 0, 10};
  TEST_ASSERT_TRUE(viewAt(brief, shown + 599, midnight) == View::Message);
  TEST_ASSERT_TRUE(viewAt(brief, shown + 600, midnight) == View::WindowHeart);
  MsgState day{5, false, shown, false, 0, 0, 1440};  // stays past midnight, then no heart
  TEST_ASSERT_TRUE(viewAt(day, midnight + 100, midnight) == View::Message);
  TEST_ASSERT_TRUE(viewAt(day, shown + 86400, midnight) == View::Window);

  MsgState none{0, false, 0, false};
  TEST_ASSERT_TRUE(viewAt(none, 0, 0) == View::Window);

  // Clock moved back: show only when the gap is under 3600 s.
  TEST_ASSERT_TRUE(viewAt(s, shown - 3599, midnight) == View::Message);
  TEST_ASSERT_TRUE(viewAt(s, shown - 3600, midnight) == View::Window);
  TEST_ASSERT_TRUE(viewAt(s, shown - 5000, midnight) == View::Window);
}

void test_fetch_timing(void) {
  MsgState none{0, false, 0, false};
  TEST_ASSERT_TRUE(nextRequest(none, 0, POLL_MS - 1) == Net::None);
  TEST_ASSERT_TRUE(nextRequest(none, 0, POLL_MS) == Net::Fetch);

  MsgState s{4, false, 1000, false};
  TEST_ASSERT_TRUE(nextRequest(s, 1014, POLL_MS) == Net::None);
  TEST_ASSERT_TRUE(nextRequest(s, 1015, POLL_MS) == Net::Fetch);
}

void test_ack_retried_before_next_fetch(void) {
  MsgState s{4, false, 1000, true};
  TEST_ASSERT_TRUE(nextRequest(s, 1000, POLL_MS - 1) == Net::None);
  TEST_ASSERT_TRUE(nextRequest(s, 1000, POLL_MS) == Net::Ack);
  // Ack is retried even while the 15 s minimum is running.
  TEST_ASSERT_TRUE(nextRequest(s, 1001, POLL_MS) == Net::Ack);
  TEST_ASSERT_TRUE(nextRequest(s, 1000, 50000) == Net::Ack);
}

void test_restore_after_reboot(void) {
  const MsgState cases[] = {
      {0, false, 0, false, 0, 0, 0},
      {1, true, 42, false, 0, 0, 0},
      {4294967295u, true, 4294967295u, true, 255, 255, 1440},
      {123456, false, 1700000000u, true, 5, 4, 60},
  };
  for (const MsgState& s : cases) {
    const std::string enc = encodeState(s);
    MsgState out{99, false, 0, false};
    TEST_ASSERT_TRUE_MESSAGE(decodeState(enc, out), enc.c_str());
    TEST_ASSERT_EQUAL_UINT32(s.id, out.id);
    TEST_ASSERT_EQUAL(s.draw, out.draw);
    TEST_ASSERT_EQUAL_UINT32(s.shownAt, out.shownAt);
    TEST_ASSERT_EQUAL(s.ackPending, out.ackPending);
    TEST_ASSERT_EQUAL_UINT8(s.art, out.art);
    TEST_ASSERT_EQUAL_UINT8(s.background, out.background);
    TEST_ASSERT_EQUAL_UINT16(s.minutes, out.minutes);
  }
  TEST_ASSERT_EQUAL_STRING("4 7 1 1700000000 0 5 4 180\n",
                           encodeState(MsgState{7, true, 1700000000u, false, 5, 4, 180}).c_str());

  const std::string bad[] = {
      "",
      "4",
      "4 1 0 0 0 0 0 60",              // missing newline
      "4 1 0 0 0 0\n",              // missing field
      "4 1 0 0 0 0 0 60\n\n",          // extra newline
      "4 1 0 0 0 0 0 60\n ",           // trailing space
      "4 1 0 0 0 0 0 60 extra\n",      // extra field
      "3 1 0 0 0 0 0\n",              // older version
      "hello\n",
      "4 4294967296 0 0 0 0 0 60\n",   // id overflow
      "4 1 0 4294967296 0 0 0 60\n",   // shownAt overflow
      "4 -1 0 0 0 0 0 60\n",
      "4 1 2 0 0 0 0 60\n",            // bad bit
      "4 1 0 0 2 0 0 60\n",
      "4 1 0 0 0 256 0 60\n",          // art overflow
      "4 1 0 0 0 0 256 60\n",          // background overflow
      " 4 1 0 0 0 0 0 60\n",
      "4  1 0 0 0 0 0 60\n",
      "4 1 0 0 0 0 0 1441\n",        // minutes overflow
  };
  for (const std::string& b : bad) {
    MsgState out{77, true, 1234, true};
    TEST_ASSERT_FALSE_MESSAGE(decodeState(b, out), b.c_str());
    TEST_ASSERT_EQUAL_UINT32(77, out.id);
    TEST_ASSERT_TRUE(out.draw);
    TEST_ASSERT_EQUAL_UINT32(1234, out.shownAt);
    TEST_ASSERT_TRUE(out.ackPending);
  }
}

void test_wrap_words(void) {
  const auto m = utf8Chars;
  assertLines(wrapText("blue cafés", 5, m), {"blue", "cafés"});
  assertLines(wrapText("blue cafés", 10, m), {"blue cafés"});
  assertLines(wrapText("blue cafés", 11, m), {"blue cafés"});
  assertLines(wrapText("a b c d", 3, m), {"a b", "c d"});
  assertLines(wrapText("  blue   cafés  ", 5, m), {"blue", "cafés"});
  assertLines(wrapText("three two ten", 9, m), {"three two", "ten"});
}

void test_wrap_breaks_long_word(void) {
  const auto m = utf8Chars;
  assertLines(wrapText("abcdefgh", 5, m), {"abcde", "fgh"});
  assertLines(wrapText("abc abcdefgh", 5, m), {"abc", "abcde", "fgh"});
  assertLines(wrapText("abcdefghij", 4, m), {"abcd", "efgh", "ij"});
  assertLines(wrapText("abcdefgh", 5, m), {"abcde", "fgh"});

  const std::string accents = "žluťoučký";
  const auto lines = wrapText(accents, 5, m);
  assertLines(lines, {"žluťo", "učký"});
  std::string joined;
  for (const std::string& l : lines) {
    TEST_ASSERT_TRUE(validUtf8(l));
    TEST_ASSERT_TRUE(utf8Chars(l) <= 5);
    joined += l;
  }
  TEST_ASSERT_EQUAL_STRING(accents.c_str(), joined.c_str());

  // A single character wider than maxWidth still gets its own line.
  auto wide = [](const std::string& s) {
    int w = 0;
    for (size_t i = 0; i < s.size();) {
      const unsigned char b = static_cast<unsigned char>(s[i]);
      size_t len = b < 0x80 ? 1 : ((b & 0xE0) == 0xC0 ? 2 : 3);
      const bool isWide = (s.compare(i, 3, "欧") == 0);
      w += isWide ? 10 : 1;
      i += len;
    }
    return w;
  };
  assertLines(wrapText("a欧b", 5, wide), {"a", "欧", "b"});
}

void test_wrap_newlines(void) {
  const auto m = utf8Chars;
  assertLines(wrapText("a\n\nb", 5, m), {"a", "", "b"});
  assertLines(wrapText("a\n", 5, m), {"a", ""});
  assertLines(wrapText("\na", 5, m), {"", "a"});
  assertLines(wrapText("", 5, m), {""});
  assertLines(wrapText("blue cafés\n\n123456", 5, m),
              {"blue", "cafés", "", "12345", "6"});
}

void test_cleared_message_leaves_no_trace(void) {
  // messages.cpp sets shownAt to 0; the midnight after it is in 1970.
  const MsgState s{5, false, 0, false, 0, 0, 1440};
  TEST_ASSERT_TRUE(viewAt(s, 1797811200u, 86400u) == View::Window);
  TEST_ASSERT_TRUE(nextRequest(s, 1797811200u, POLL_MS) == Net::Fetch);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_phases);
  RUN_TEST(test_view);
  RUN_TEST(test_fetch_timing);
  RUN_TEST(test_ack_retried_before_next_fetch);
  RUN_TEST(test_restore_after_reboot);
  RUN_TEST(test_wrap_words);
  RUN_TEST(test_wrap_breaks_long_word);
  RUN_TEST(test_wrap_newlines);
  RUN_TEST(test_cleared_message_leaves_no_trace);
  return UNITY_END();
}
