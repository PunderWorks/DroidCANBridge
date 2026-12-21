// settings.cpp -- see settings.h.
#include "core/settings.h"

#include <string.h>

#include <punder_can/image_check.h>

#include "core/uart_config.h"

namespace dcb {

namespace {

constexpr size_t kLabelOffset = 12;
constexpr size_t kLabelField = kLabelMax + 1;  // 33
constexpr size_t kCrcOffset = 48;
static_assert(kLabelOffset + kLabelField + 3 == kCrcOffset, "layout v1");
static_assert(kCrcOffset + 4 == kSettingsSize, "layout v1");

uint32_t get32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void put32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)v;
  p[1] = (uint8_t)(v >> 8);
  p[2] = (uint8_t)(v >> 16);
  p[3] = (uint8_t)(v >> 24);
}

// A label field: printable ASCII up to the first NUL, a NUL within the
// field, and nothing but NULs after it (so one record has one encoding).
bool labelOk(const uint8_t *f) {
  size_t i = 0;
  while (i < kLabelField && f[i]) {
    if (f[i] < 0x20 || f[i] > 0x7E) return false;
    i++;
  }
  if (i == kLabelField) return false;  // no NUL
  for (; i < kLabelField; i++) {
    if (f[i]) return false;
  }
  return true;
}

bool valuesOk(const BridgeConfig &c) {
  if (!nodeIdOk(c.nodeId) || !baudOk(c.baud) || !formatOk(c.format)) return false;
  const size_t n = strnlen(c.label, kLabelField);
  if (n > kLabelMax) return false;
  for (size_t i = 0; i < n; i++) {
    if (c.label[i] < 0x20 || c.label[i] > 0x7E) return false;
  }
  return true;
}

}  // namespace

const char *settingsStatusName(SettingsStatus s) {
  switch (s) {
  case SettingsStatus::kOk: return "ok";
  case SettingsStatus::kBlank: return "not configured";
  case SettingsStatus::kBadMagic: return "unrecognized";
  case SettingsStatus::kBadLayout: return "newer layout";
  case SettingsStatus::kBadCrc: return "damaged";
  case SettingsStatus::kBadValue: return "out of range";
  }
  return "?";
}

SettingsStatus decodeSettings(const uint8_t *in, size_t len, BridgeConfig *out) {
  if (len < kSettingsSize) return SettingsStatus::kBadMagic;
  uint32_t magic = get32(in);
  if (magic == 0xFFFFFFFFu) return SettingsStatus::kBlank;
  if (magic != kSettingsMagic) return SettingsStatus::kBadMagic;
  if (in[4] != kSettingsLayout) return SettingsStatus::kBadLayout;
  if (get32(in + kCrcOffset) != punder_can::crc32(in, kCrcOffset)) return SettingsStatus::kBadCrc;
  if (!labelOk(in + kLabelOffset) || in[45] || in[46] || in[47]) return SettingsStatus::kBadValue;

  BridgeConfig c;
  c.nodeId = in[5];
  c.profile = in[6];
  c.format = in[7];
  c.baud = get32(in + 8);
  memcpy(c.label, in + kLabelOffset, kLabelField);
  if (!valuesOk(c)) return SettingsStatus::kBadValue;
  *out = c;
  return SettingsStatus::kOk;
}

bool encodeSettings(const BridgeConfig &c, uint8_t *out, size_t len) {
  if (len < kSettingsWriteSize || !valuesOk(c)) return false;
  memset(out, 0xFF, kSettingsWriteSize);
  memset(out, 0, kSettingsSize);
  put32(out, kSettingsMagic);
  out[4] = kSettingsLayout;
  out[5] = c.nodeId;
  out[6] = c.profile;
  out[7] = c.format;
  put32(out + 8, c.baud);
  memcpy(out + kLabelOffset, c.label, strnlen(c.label, kLabelMax));
  put32(out + kCrcOffset, punder_can::crc32(out, kCrcOffset));
  return true;
}

}  // namespace dcb
