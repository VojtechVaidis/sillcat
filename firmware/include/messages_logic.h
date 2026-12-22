#pragma once
// Pure logic for messages, no Arduino dependencies, so it runs in native tests.
#include <cstdint>
#include <string>
#include <vector>

enum class Phase : uint8_t { Morning, Day, Evening, Night };
struct MsgState {
  uint32_t id;       // 0 = no message yet
  bool draw;         // drawing, otherwise text
  uint32_t shownAt;  // epoch seconds
  bool ackPending;   // the server does not know yet that it was shown
  uint8_t art;       // index to SCENE_ART, text only
  uint8_t background;  // text only: 0 = hearts, otherwise Phase + 1
  uint16_t minutes;  // how long it stays on the screen
};
enum class View : uint8_t { Window, WindowHeart, Message };
enum class Net : uint8_t { None, Ack, Fetch };

inline Phase phaseAt(int hour) {
  if (hour >= 7 && hour <= 9) return Phase::Morning;
  if (hour >= 10 && hour <= 16) return Phase::Day;
  if (hour >= 17 && hour <= 21) return Phase::Evening;
  return Phase::Night;
}

inline View viewAt(const MsgState& s, uint32_t now, uint32_t midnightAfterShown) {
  if (s.id == 0) return View::Window;
  const uint32_t duration = s.minutes * 60u;
  if (now < s.shownAt) {
    // Clock moved back: keep showing only if the gap is shorter than the message.
    return static_cast<uint64_t>(s.shownAt) - now < duration ? View::Message
                                                         : View::Window;
  }
  if (static_cast<uint64_t>(now) < static_cast<uint64_t>(s.shownAt) + duration) {
    return View::Message;
  }
  if (now < midnightAfterShown) return View::WindowHeart;
  return View::Window;
}

constexpr uint32_t POLL_MS = 20000;

inline Net nextRequest(const MsgState& s, uint32_t now,
                       uint32_t sinceLastMs) {
  // Runs at night too: the server then offers only messages marked to show at once.
  if (sinceLastMs < POLL_MS) return Net::None;
  if (s.ackPending) return Net::Ack;
  if (s.id != 0 &&
      static_cast<uint64_t>(now) < static_cast<uint64_t>(s.shownAt) + 15) {
    return Net::None;
  }
  return Net::Fetch;
}

inline std::string encodeState(const MsgState& s) {
  return "4 " + std::to_string(s.id) + " " + (s.draw ? "1" : "0") + " " +
         std::to_string(s.shownAt) + " " + (s.ackPending ? "1" : "0") + " " +
         std::to_string(s.art) + " " + std::to_string(s.background) + " " +
         std::to_string(s.minutes) + "\n";
}

namespace messages_logic_detail {
inline bool parseUint(const std::string& s, size_t begin, size_t end,
                      uint32_t& out) {
  if (begin >= end) return false;
  uint64_t v = 0;
  for (size_t i = begin; i < end; ++i) {
    const char c = s[i];
    if (c < '0' || c > '9') return false;
    v = v * 10 + static_cast<uint64_t>(c - '0');
    if (v > UINT32_MAX) return false;
  }
  out = static_cast<uint32_t>(v);
  return true;
}

inline bool parseBit(const std::string& s, size_t begin, size_t end, bool& out) {
  if (end - begin != 1) return false;
  if (s[begin] != '0' && s[begin] != '1') return false;
  out = s[begin] == '1';
  return true;
}

inline size_t utf8CharLen(const std::string& s, size_t i) {
  const unsigned char b = static_cast<unsigned char>(s[i]);
  size_t len = 1;
  if ((b & 0xE0) == 0xC0) len = 2;
  else if ((b & 0xF0) == 0xE0) len = 3;
  else if ((b & 0xF8) == 0xF0) len = 4;
  return i + len <= s.size() ? len : s.size() - i;
}
}  // namespace messages_logic_detail

inline bool decodeState(const std::string& text, MsgState& out) {
  // Exactly "4 <id> <0|1> <shownAt> <0|1> <art> <background> <minutes>\n", nothing before or after.
  if (text.size() < 2 || text.back() != '\n') return false;
  const size_t end = text.size() - 1;
  size_t sp[7];
  size_t n = 0;
  for (size_t i = 0; i < end && n < 7; ++i) {
    if (text[i] == '\n') return false;
    if (text[i] == ' ') sp[n++] = i;
  }
  if (n != 7) return false;
  for (size_t i = sp[6] + 1; i < end; ++i) {
    if (text[i] == ' ' || text[i] == '\n') return false;
  }
  if (sp[0] != 1 || text[0] != '4') return false;

  uint32_t id = 0;
  uint32_t shownAt = 0;
  bool draw = false;
  bool ack = false;
  if (!messages_logic_detail::parseUint(text, sp[0] + 1, sp[1], id)) return false;
  if (!messages_logic_detail::parseBit(text, sp[1] + 1, sp[2], draw)) return false;
  if (!messages_logic_detail::parseUint(text, sp[2] + 1, sp[3], shownAt)) return false;
  if (!messages_logic_detail::parseBit(text, sp[3] + 1, sp[4], ack)) return false;
  uint32_t art = 0;
  if (!messages_logic_detail::parseUint(text, sp[4] + 1, sp[5], art) || art > 255) return false;
  uint32_t background = 0;
  if (!messages_logic_detail::parseUint(text, sp[5] + 1, sp[6], background) || background > 255) return false;
  uint32_t minutes = 0;
  if (!messages_logic_detail::parseUint(text, sp[6] + 1, end, minutes) || minutes > 1440) return false;

  out = MsgState{id, draw, shownAt, ack, static_cast<uint8_t>(art),
                 static_cast<uint8_t>(background),
                 static_cast<uint16_t>(minutes)};
  return true;
}

// measure: int(const std::string&) returns the width in pixels.
template <class Measure>
std::vector<std::string> wrapText(const std::string& utf8, int maxWidth,
                                  Measure measure) {
  std::vector<std::string> out;
  // Break a single word into chunks that fit, never inside a UTF-8 character.
  auto breakWord = [&](const std::string& word, std::string& cur) {
    for (size_t i = 0; i < word.size();) {
      const size_t len = messages_logic_detail::utf8CharLen(word, i);
      const std::string ch = word.substr(i, len);
      i += len;
      if (!cur.empty() && measure(cur + ch) > maxWidth) {
        out.push_back(cur);
        cur.clear();
      }
      cur += ch;
    }
  };

  size_t pos = 0;
  for (;;) {
    const size_t nl = utf8.find('\n', pos);
    const size_t end = nl == std::string::npos ? utf8.size() : nl;
    const std::string para = utf8.substr(pos, end - pos);
    std::string cur;
    size_t i = 0;
    while (i < para.size()) {
      while (i < para.size() && para[i] == ' ') ++i;
      if (i >= para.size()) break;
      size_t j = i;
      while (j < para.size() && para[j] != ' ') ++j;
      const std::string word = para.substr(i, j - i);
      i = j;
      if (!cur.empty()) {
        const std::string cand = cur + " " + word;
        if (measure(cand) <= maxWidth) {
          cur = cand;
          continue;
        }
        out.push_back(cur);
        cur.clear();
      }
      if (measure(word) <= maxWidth) {
        cur = word;
      } else {
        breakWord(word, cur);
      }
    }
    out.push_back(cur);
    if (nl == std::string::npos) break;
    pos = nl + 1;
  }
  return out;
}
