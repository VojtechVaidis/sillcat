#pragma once
// Pure logic, no Arduino dependencies, so it runs in native tests.
#include <cstdint>
#include <string>

struct Offer {
  uint32_t id;
  std::string md5;
  uint32_t size;
};
struct BootRecord {
  uint32_t magic;
  uint32_t count;
};

namespace logic_detail {
inline std::string escapeWifi(const std::string& v) {
  std::string out;
  out.reserve(v.size());
  for (char c : v) {
    if (c == '\\' || c == ';' || c == ',' || c == ':' || c == '"') out += '\\';
    out += c;
  }
  return out;
}

inline bool parseUint(const std::string& s, size_t begin, size_t end,
                      uint64_t max, uint32_t& out) {
  if (begin >= end) return false;
  uint64_t v = 0;
  for (size_t i = begin; i < end; ++i) {
    const char c = s[i];
    if (c < '0' || c > '9') return false;
    v = v * 10 + static_cast<uint64_t>(c - '0');
    if (v > max) return false;
  }
  out = static_cast<uint32_t>(v);
  return true;
}
}  // namespace logic_detail

inline std::string wifiQr(const std::string& ssid, const std::string& pass) {
  return "WIFI:T:WPA;S:" + logic_detail::escapeWifi(ssid) + ";P:" +
         logic_detail::escapeWifi(pass) + ";;";
}

inline bool parseOffer(const std::string& body, uint32_t lastId, Offer& out) {
  const size_t kMaxSize = 1044464;
  size_t end = body.size();
  if (end > 0 && body[end - 1] == '\n') --end;

  const size_t s1 = body.find(' ');
  if (s1 == std::string::npos || s1 >= end) return false;
  const size_t s2 = body.find(' ', s1 + 1);
  if (s2 == std::string::npos || s2 >= end) return false;
  if (body.find(' ', s2 + 1) < end) return false;

  const size_t md5Begin = s1 + 1;
  if (s2 - md5Begin != 32) return false;
  for (size_t i = md5Begin; i < s2; ++i) {
    const char c = body[i];
    const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                     (c >= 'A' && c <= 'F');
    if (!hex) return false;
  }

  uint32_t id = 0;
  uint32_t size = 0;
  if (!logic_detail::parseUint(body, 0, s1, UINT32_MAX, id)) return false;
  if (!logic_detail::parseUint(body, s2 + 1, end, kMaxSize, size)) return false;
  if (id == 0 || size == 0 || id == lastId) return false;

  out.id = id;
  out.md5 = body.substr(md5Begin, 32);
  out.size = size;
  return true;
}

inline bool registerBoot(BootRecord& r) {
  static const uint32_t kMagic = 0x424F4F54u;
  if (r.magic != kMagic) {
    r.magic = kMagic;
    r.count = 0;
  }
  if (r.count < 4) ++r.count;
  return r.count >= 4;
}

inline bool portalDue(bool hasCredentials, bool everConnected,
                      uint32_t msSinceStart) {
  if (everConnected) return false;
  if (!hasCredentials) return true;
  return msSinceStart >= 20000;
}

inline bool retryDue(uint32_t msSinceTry, int apClients) {
  return msSinceTry >= 30000 && apClients == 0;
}
