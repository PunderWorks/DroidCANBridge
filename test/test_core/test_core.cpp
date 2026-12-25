// Unit tests for the bridge's hardware-agnostic core: profiles, UART
// settings, configuration, CAN timing, the RX frame ring and the status line.
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include <string>

#include "core/bridge_config.h"
#include "core/can_timing.h"
#include "core/frame_ring.h"
#include "core/health.h"
#include "core/profiles.h"
#include "core/settings.h"
#include "core/status_line.h"
#include "core/uart_config.h"

#include <punder_can/image_check.h>

using namespace dcb;
using namespace punder_can::serial;
using State = punder_can::ControllerStatus::State;

void setUp() {}
void tearDown() {}

// ---- Profiles -----------------------------------------------------------------

void test_profiles_have_their_documented_defaults() {
  const Profile *astro = findProfile((uint8_t)ProfileId::kAstroPixels);
  TEST_ASSERT_NOT_NULL(astro);
  TEST_ASSERT_EQUAL_UINT32(9600, astro->baud);
  TEST_ASSERT_EQUAL_UINT8(kFormat8N1, astro->format);

  const Profile *psi = findProfile((uint8_t)ProfileId::kPsiPro);
  TEST_ASSERT_NOT_NULL(psi);
  TEST_ASSERT_EQUAL_UINT32(2400, psi->baud);  // shares the Teeces' 2400 bps line by default
  TEST_ASSERT_EQUAL_UINT8(kFormat8N1, psi->format);

  const Profile *maestro = findProfile((uint8_t)ProfileId::kMaestro);
  TEST_ASSERT_NOT_NULL(maestro);
  TEST_ASSERT_EQUAL_UINT32(9600, maestro->baud);
  const Profile *hcr = findProfile((uint8_t)ProfileId::kHcr);
  TEST_ASSERT_NOT_NULL(hcr);
  TEST_ASSERT_EQUAL_UINT32(9600, hcr->baud);
  TEST_ASSERT_EQUAL_UINT8(punder_can::serial::kFormat8N1, hcr->format);
  TEST_ASSERT_EQUAL_STRING("hcr", hcr->key);

  TEST_ASSERT_NOT_NULL(findProfile((uint8_t)ProfileId::kCustom));
}

void test_profile_ids_are_stable() {
  // Stored in the settings page: these numbers must never change.
  TEST_ASSERT_EQUAL_UINT8(0, (uint8_t)ProfileId::kCustom);
  TEST_ASSERT_EQUAL_UINT8(1, (uint8_t)ProfileId::kAstroPixels);
  TEST_ASSERT_EQUAL_UINT8(2, (uint8_t)ProfileId::kPsiPro);
  TEST_ASSERT_EQUAL_UINT8(3, (uint8_t)ProfileId::kMaestro);
  TEST_ASSERT_EQUAL_UINT8(4, (uint8_t)ProfileId::kHcr);
}

void test_unknown_profile_is_not_found() { TEST_ASSERT_NULL(findProfile(200)); }

void test_every_profile_is_listed_once_with_valid_settings() {
  TEST_ASSERT_EQUAL_UINT8(5, profileCount());
  for (uint8_t i = 0; i < profileCount(); i++) {
    const Profile &p = profileAt(i);
    TEST_ASSERT_TRUE(baudOk(p.baud));
    TEST_ASSERT_TRUE(formatOk(p.format));
    TEST_ASSERT_EQUAL_PTR(&p, findProfile((uint8_t)p.id));
    TEST_ASSERT_TRUE(strlen(p.key) > 0);
    TEST_ASSERT_TRUE(strlen(p.name) > 0);
    for (uint8_t j = 0; j < i; j++) TEST_ASSERT_NOT_EQUAL((int)profileAt(j).id, (int)p.id);
  }
}

void test_profile_at_out_of_range_returns_the_first() {
  TEST_ASSERT_EQUAL_PTR(&profileAt(0), &profileAt(99));
}

// ---- UART settings ------------------------------------------------------------

struct FakeDriver : UartDriver {
  int opens = 0;
  uint32_t baud = 0;
  uint8_t format = 0xFF;
  void open(uint32_t b, uint8_t f) override {
    opens++;
    baud = b;
    format = f;
  }
};

void test_baud_range() {
  TEST_ASSERT_FALSE(baudOk(0));
  TEST_ASSERT_FALSE(baudOk(kMinBaud - 1));
  TEST_ASSERT_TRUE(baudOk(kMinBaud));
  TEST_ASSERT_TRUE(baudOk(2400));
  TEST_ASSERT_TRUE(baudOk(115200));
  TEST_ASSERT_TRUE(baudOk(kMaxBaud));
  TEST_ASSERT_FALSE(baudOk(kMaxBaud + 1));
}

void test_format_names() {
  TEST_ASSERT_EQUAL_STRING("8N1", formatName(kFormat8N1));
  TEST_ASSERT_EQUAL_STRING("8E1", formatName(kFormat8E1));
  TEST_ASSERT_EQUAL_STRING("8O1", formatName(kFormat8O1));
  TEST_ASSERT_EQUAL_STRING("8N2", formatName(kFormat8N2));
  TEST_ASSERT_EQUAL_STRING("?", formatName(4));
  TEST_ASSERT_TRUE(formatOk(kFormat8N2));
  TEST_ASSERT_FALSE(formatOk(4));
}

void test_begin_opens_the_uart() {
  FakeDriver d;
  UartConfig c(d);
  TEST_ASSERT_TRUE(c.begin(2400, kFormat8N1));
  TEST_ASSERT_EQUAL(1, d.opens);
  TEST_ASSERT_EQUAL_UINT32(2400, d.baud);
  TEST_ASSERT_EQUAL_UINT32(2400, c.baud());
  TEST_ASSERT_EQUAL_UINT8(kFormat8N1, c.format());
}

void test_begin_refuses_bad_settings_without_opening() {
  FakeDriver d;
  UartConfig c(d);
  TEST_ASSERT_FALSE(c.begin(300, kFormat8N1));
  TEST_ASSERT_FALSE(c.begin(9600, 7));
  TEST_ASSERT_EQUAL(0, d.opens);
}

void test_apply_changes_baud_and_format() {
  FakeDriver d;
  UartConfig c(d);
  c.begin(9600, kFormat8N1);
  uint32_t actual = 0;
  TEST_ASSERT_EQUAL_UINT8(kResultOk, c.apply(115200, kFormat8E1, &actual));
  TEST_ASSERT_EQUAL_UINT32(115200, actual);
  TEST_ASSERT_EQUAL(2, d.opens);
  TEST_ASSERT_EQUAL_UINT32(115200, d.baud);
  TEST_ASSERT_EQUAL_UINT8(kFormat8E1, d.format);
  TEST_ASSERT_EQUAL_UINT8(kFormat8E1, c.format());
}

void test_apply_zero_keeps_the_profile_baud() {
  // A host that only claims the port (baud 0) keeps the profile's rate.
  FakeDriver d;
  UartConfig c(d);
  c.begin(2400, kFormat8N1);
  uint32_t actual = 0;
  TEST_ASSERT_EQUAL_UINT8(kResultOk, c.apply(0, kFormat8N1, &actual));
  TEST_ASSERT_EQUAL_UINT32(2400, actual);
  TEST_ASSERT_EQUAL(1, d.opens);  // nothing changed: no reopen
}

void test_apply_zero_with_a_new_format_reopens_at_the_same_baud() {
  FakeDriver d;
  UartConfig c(d);
  c.begin(2400, kFormat8N1);
  uint32_t actual = 0;
  TEST_ASSERT_EQUAL_UINT8(kResultOk, c.apply(0, kFormat8N2, &actual));
  TEST_ASSERT_EQUAL(2, d.opens);
  TEST_ASSERT_EQUAL_UINT32(2400, d.baud);
  TEST_ASSERT_EQUAL_UINT8(kFormat8N2, d.format);
}

void test_apply_bad_baud_is_refused_and_keeps_the_uart() {
  FakeDriver d;
  UartConfig c(d);
  c.begin(9600, kFormat8N1);
  uint32_t actual = 0;
  TEST_ASSERT_EQUAL_UINT8(kResultBadBaud, c.apply(5000000, kFormat8E1, &actual));
  TEST_ASSERT_EQUAL_UINT32(9600, actual);
  TEST_ASSERT_EQUAL(1, d.opens);
  TEST_ASSERT_EQUAL_UINT32(9600, c.baud());
  TEST_ASSERT_EQUAL_UINT8(kFormat8N1, c.format());
}

// ---- Configuration ------------------------------------------------------------

void test_node_id_block() {
  TEST_ASSERT_FALSE(nodeIdOk(kBridgeNodeIdMin - 1));
  TEST_ASSERT_TRUE(nodeIdOk(kBridgeNodeIdMin));
  TEST_ASSERT_TRUE(nodeIdOk(kBridgeNodeIdMax));
  TEST_ASSERT_FALSE(nodeIdOk(kBridgeNodeIdMax + 1));
  TEST_ASSERT_FALSE(nodeIdOk(10));  // Amidala
  TEST_ASSERT_FALSE(nodeIdOk(61));  // DroidPowerSense
  TEST_ASSERT_TRUE(nodeIdOk(kDefaultNodeId));
}

void test_label_keeps_printable_ascii() {
  char out[kLabelMax + 1];
  setLabel(out, "dome-front-psi");
  TEST_ASSERT_EQUAL_STRING("dome-front-psi", out);
}

void test_label_replaces_control_and_non_ascii_bytes() {
  char out[kLabelMax + 1];
  setLabel(out, "a\nb\x7f" "c\xc3\xa9");
  TEST_ASSERT_EQUAL_STRING("a_b_c__", out);
}

void test_label_is_truncated() {
  char out[kLabelMax + 1];
  std::string longLabel(kLabelMax + 10, 'x');
  setLabel(out, longLabel.c_str());
  TEST_ASSERT_EQUAL(kLabelMax, strlen(out));
}

void test_label_null_is_empty() {
  char out[kLabelMax + 1] = "junk";
  setLabel(out, nullptr);
  TEST_ASSERT_EQUAL_STRING("", out);
}

void test_starting_uart_comes_from_the_profile() {
  BridgeConfig c;
  c.profile = (uint8_t)ProfileId::kPsiPro;
  c.baud = 115200;  // ignored: not Custom
  c.format = kFormat8E1;
  uint32_t baud = 0;
  uint8_t format = 0xFF;
  startingUart(c, &baud, &format);
  TEST_ASSERT_EQUAL_UINT32(2400, baud);
  TEST_ASSERT_EQUAL_UINT8(kFormat8N1, format);
}

void test_starting_uart_for_custom_comes_from_the_config() {
  BridgeConfig c;
  c.profile = (uint8_t)ProfileId::kCustom;
  c.baud = 57600;
  c.format = kFormat8O1;
  uint32_t baud = 0;
  uint8_t format = 0xFF;
  startingUart(c, &baud, &format);
  TEST_ASSERT_EQUAL_UINT32(57600, baud);
  TEST_ASSERT_EQUAL_UINT8(kFormat8O1, format);
}

void test_starting_uart_for_an_unknown_profile_is_custom() {
  BridgeConfig c;
  c.profile = 99;
  c.baud = 19200;
  uint32_t baud = 0;
  uint8_t format = 0xFF;
  startingUart(c, &baud, &format);
  TEST_ASSERT_EQUAL_UINT32(19200, baud);
}

// ---- CAN timing ---------------------------------------------------------------

void test_hsi48_timing_is_1_mbit_at_79_2_percent() {
  const BitTiming &t = kHsi48Plan.timing;
  TEST_ASSERT_EQUAL_UINT32(48000000, kHsi48Plan.clockHz);
  TEST_ASSERT_EQUAL_UINT32(24, quantaPerBit(t));
  TEST_ASSERT_EQUAL_UINT32(1000000, bitRate(kHsi48Plan.clockHz, t));
  TEST_ASSERT_EQUAL_UINT32(792, samplePointPermille(t));
  // Within 1 % of the bus's 80 % (Amidala: 1 + 15 + 4 of 20 quanta).
  TEST_ASSERT_UINT32_WITHIN(10, 800, samplePointPermille(t));
  TEST_ASSERT_TRUE(t.sjw <= t.tseg2);
}

void test_hse_timing_matches_the_bus_exactly() {
  // The 20 MHz crystal gives Amidala's 1 + 15 + 4 quanta, SJW 3, at
  // prescaler 1: 1 Mbit/s at exactly 80 %.
  const BitTiming &t = kHsePlan.timing;
  TEST_ASSERT_EQUAL_UINT32(20000000, kHsePlan.clockHz);
  TEST_ASSERT_EQUAL_UINT16(1, t.prescaler);
  TEST_ASSERT_EQUAL_UINT32(20, quantaPerBit(t));
  TEST_ASSERT_EQUAL_UINT32(1000000, bitRate(kHsePlan.clockHz, t));
  TEST_ASSERT_EQUAL_UINT32(800, samplePointPermille(t));
  TEST_ASSERT_EQUAL_UINT8(3, t.sjw);
  TEST_ASSERT_TRUE(t.sjw <= t.tseg2);
}

void test_clock_plan_uses_the_crystal_only_when_it_runs() {
  TEST_ASSERT_EQUAL((int)CanClock::kHse, (int)canClockPlan(true).source);
  TEST_ASSERT_EQUAL_UINT32(kHseHz, canClockPlan(true).clockHz);
  TEST_ASSERT_EQUAL((int)CanClock::kHsi48, (int)canClockPlan(false).source);
  TEST_ASSERT_EQUAL_UINT32(kHsi48Hz, canClockPlan(false).clockHz);
  // Each plan's timing goes with its own clock: 1 Mbit/s either way.
  TEST_ASSERT_EQUAL_UINT32(1000000, bitRate(canClockPlan(true).clockHz, canClockPlan(true).timing));
  TEST_ASSERT_EQUAL_UINT32(1000000, bitRate(canClockPlan(false).clockHz, canClockPlan(false).timing));
}

void test_hse_start_timeout_allows_for_a_slow_crystal() {
  // DS14720 Table 39: 2 ms typical. Well past that, and short enough that a
  // V1.0 board (no crystal) barely notices it at boot, far inside the 2 s
  // watchdog that is already running.
  TEST_ASSERT_TRUE(kHseStartTimeoutMs >= 10 * 2);
  TEST_ASSERT_TRUE(kHseStartTimeoutMs * 10 <= kWatchdogTimeoutMs);
}

void test_board_hw_minor_follows_the_clock() {
  TEST_ASSERT_EQUAL_UINT8(1, boardHwMinor(CanClock::kHse));    // V1.1
  TEST_ASSERT_EQUAL_UINT8(0, boardHwMinor(CanClock::kHsi48));  // V1.0, or a V1.1 whose crystal failed
}

void test_can_clock_names() {
  TEST_ASSERT_EQUAL_STRING("hse", canClockName(CanClock::kHse));
  TEST_ASSERT_EQUAL_STRING("hsi48", canClockName(CanClock::kHsi48));
}

void test_amidala_timing_reference() {
  // The ESP32 timing this bridge has to match, checked with the same maths.
  const BitTiming esp32 = {4, 15, 4, 3};
  TEST_ASSERT_EQUAL_UINT32(1000000, bitRate(80000000, esp32));
  TEST_ASSERT_EQUAL_UINT32(800, samplePointPermille(esp32));
}

void test_fdcan_state_mapping() {
  TEST_ASSERT_EQUAL((int)State::kRunning, (int)fdcanState(false, false));
  TEST_ASSERT_EQUAL((int)State::kStopped, (int)fdcanState(false, true));
  TEST_ASSERT_EQUAL((int)State::kBusOff, (int)fdcanState(true, true));
  TEST_ASSERT_EQUAL((int)State::kRecovering, (int)fdcanState(true, false));
}

void test_bus_off_recovery_sequence_through_bus_monitor() {
  // The FDCAN's bus-off as the adapter reports it: BusMonitor asks for
  // recovery once, waits while it runs, and counts it when the bus is back.
  punder_can::BusMonitor m;
  punder_can::ControllerStatus s;
  s.state = fdcanState(false, false);
  TEST_ASSERT_EQUAL((int)punder_can::BusMonitor::Action::kNone, (int)m.update(s, 10));
  s.state = fdcanState(true, true);  // the controller went bus-off, set INIT
  TEST_ASSERT_EQUAL((int)punder_can::BusMonitor::Action::kStartRecovery, (int)m.update(s, 20));
  TEST_ASSERT_TRUE(m.offBus());
  s.state = fdcanState(true, false);  // INIT cleared: recovery running
  TEST_ASSERT_EQUAL((int)punder_can::BusMonitor::Action::kNone, (int)m.update(s, 30));
  s.state = fdcanState(false, false);  // back on the bus
  TEST_ASSERT_EQUAL((int)punder_can::BusMonitor::Action::kNone, (int)m.update(s, 40));
  TEST_ASSERT_FALSE(m.offBus());
  TEST_ASSERT_EQUAL_UINT32(1, m.stats().busOff);
}

// ---- Frame ring ---------------------------------------------------------------

static CanardCANFrame frame(uint32_t id) {
  CanardCANFrame f;
  memset(&f, 0, sizeof(f));
  f.id = id | CANARD_CAN_FRAME_EFF;
  f.data_len = 1;
  f.data[0] = (uint8_t)id;
  return f;
}

void test_ring_is_fifo() {
  FrameRing<4> r;
  CanardCANFrame out;
  TEST_ASSERT_FALSE(r.pop(&out));
  TEST_ASSERT_TRUE(r.push(frame(1)));
  TEST_ASSERT_TRUE(r.push(frame(2)));
  TEST_ASSERT_EQUAL_UINT8(2, r.size());
  TEST_ASSERT_TRUE(r.pop(&out));
  TEST_ASSERT_EQUAL_UINT8(1, out.data[0]);
  TEST_ASSERT_TRUE(r.pop(&out));
  TEST_ASSERT_EQUAL_UINT8(2, out.data[0]);
  TEST_ASSERT_FALSE(r.pop(&out));
}

void test_ring_full_drops_and_counts() {
  FrameRing<4> r;
  for (uint32_t i = 0; i < 4; i++) TEST_ASSERT_TRUE(r.push(frame(i)));
  TEST_ASSERT_FALSE(r.push(frame(9)));
  TEST_ASSERT_EQUAL_UINT32(1, r.dropped());
  CanardCANFrame out;
  TEST_ASSERT_TRUE(r.pop(&out));
  TEST_ASSERT_EQUAL_UINT8(0, out.data[0]);  // the oldest kept, the newest dropped
}

void test_ring_wraps_its_8_bit_indices() {
  FrameRing<128> r;
  CanardCANFrame out;
  for (uint32_t i = 0; i < 1000; i++) {
    TEST_ASSERT_TRUE(r.push(frame(i & 0xFF)));
    TEST_ASSERT_TRUE(r.pop(&out));
    TEST_ASSERT_EQUAL_UINT8(i & 0xFF, out.data[0]);
  }
  for (uint32_t i = 0; i < 128; i++) TEST_ASSERT_TRUE(r.push(frame(i)));
  TEST_ASSERT_EQUAL_UINT8(128, r.size());
  TEST_ASSERT_FALSE(r.push(frame(0)));
  TEST_ASSERT_EQUAL_UINT32(0 + 1, r.dropped());
}

// ---- Settings record ------------------------------------------------------------

// Golden records, computed independently (Python struct + zlib.crc32) and
// repeated in installer/test: the firmware and the installer must agree on
// every byte.
struct SettingsVector {
  uint8_t nodeId, profile, format;
  uint32_t baud;
  const char *label;
  const char *hex;
};
static const SettingsVector kSettingsVectors[] = {
    {71, 2, 0, 2400, "dome-psi",
     "444342530147020060090000646f6d652d7073690000000000000000000000000000000000000000000000000000000084bf7d66"},
    {99, 4, 0, 9600, "HCR body vocalizer",
     "44434253016304008025000048435220626f647920766f63616c697a65720000000000000000000000000000000000003d3fd63f"},
    {70, 0, 0, 9600, "",
     "44434253014600008025000000000000000000000000000000000000000000000000000000000000000000000000000037c619c5"},
    {85, 3, 1, 115200, "legs",
     "444342530155030100c201006c6567730000000000000000000000000000000000000000000000000000000000000000f0c993ab"},
};

static void fromHex(const char *hex, uint8_t *out) {
  for (size_t i = 0; hex[2 * i]; i++) {
    unsigned v = 0;
    sscanf(hex + 2 * i, "%2x", &v);
    out[i] = (uint8_t)v;
  }
}

static BridgeConfig vectorConfig(const SettingsVector &v) {
  BridgeConfig c;
  c.nodeId = v.nodeId;
  c.profile = v.profile;
  c.format = v.format;
  c.baud = v.baud;
  setLabel(c.label, v.label);
  return c;
}

static void goodRecord(uint8_t *rec) { fromHex(kSettingsVectors[0].hex, rec); }

// Rewrites the CRC after a test changes a field, so only that field is wrong.
static void reseal(uint8_t *rec) {
  uint32_t crc = punder_can::crc32(rec, 48);
  for (int i = 0; i < 4; i++) rec[48 + i] = (uint8_t)(crc >> (8 * i));
}

void test_settings_encode_matches_the_golden_bytes() {
  for (const SettingsVector &v : kSettingsVectors) {
    uint8_t want[kSettingsSize];
    fromHex(v.hex, want);
    uint8_t out[kSettingsWriteSize];
    TEST_ASSERT_TRUE(encodeSettings(vectorConfig(v), out, sizeof(out)));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(want, out, kSettingsSize);
    for (size_t i = kSettingsSize; i < kSettingsWriteSize; i++) TEST_ASSERT_EQUAL_HEX8(0xFF, out[i]);
  }
}

void test_settings_decode_the_golden_bytes() {
  for (const SettingsVector &v : kSettingsVectors) {
    uint8_t rec[kSettingsSize];
    fromHex(v.hex, rec);
    BridgeConfig c;
    TEST_ASSERT_EQUAL(SettingsStatus::kOk, decodeSettings(rec, sizeof(rec), &c));
    TEST_ASSERT_EQUAL_UINT8(v.nodeId, c.nodeId);
    TEST_ASSERT_EQUAL_UINT8(v.profile, c.profile);
    TEST_ASSERT_EQUAL_UINT8(v.format, c.format);
    TEST_ASSERT_EQUAL_UINT32(v.baud, c.baud);
    TEST_ASSERT_EQUAL_STRING(v.label, c.label);
  }
}

void test_settings_erased_page_is_blank() {
  uint8_t rec[kSettingsWriteSize];
  memset(rec, 0xFF, sizeof(rec));
  BridgeConfig c;
  c.nodeId = 77;
  TEST_ASSERT_EQUAL(SettingsStatus::kBlank, decodeSettings(rec, sizeof(rec), &c));
  TEST_ASSERT_EQUAL_UINT8(77, c.nodeId);  // untouched
  TEST_ASSERT_EQUAL_STRING("not configured", settingsStatusName(SettingsStatus::kBlank));
}

void test_settings_reject_foreign_and_newer_records() {
  uint8_t rec[kSettingsSize];
  BridgeConfig c;
  goodRecord(rec);
  rec[0] ^= 1;
  TEST_ASSERT_EQUAL(SettingsStatus::kBadMagic, decodeSettings(rec, sizeof(rec), &c));
  goodRecord(rec);
  rec[4] = 2;
  reseal(rec);
  TEST_ASSERT_EQUAL(SettingsStatus::kBadLayout, decodeSettings(rec, sizeof(rec), &c));
  goodRecord(rec);
  TEST_ASSERT_EQUAL(SettingsStatus::kBadMagic, decodeSettings(rec, kSettingsSize - 1, &c));
}

void test_settings_reject_a_damaged_record() {
  uint8_t rec[kSettingsSize];
  BridgeConfig c;
  for (size_t i = 5; i < kSettingsSize; i++) {
    goodRecord(rec);
    rec[i] ^= 0x10;
    TEST_ASSERT_EQUAL(SettingsStatus::kBadCrc, decodeSettings(rec, sizeof(rec), &c));
  }
}

void test_settings_reject_out_of_range_values() {
  uint8_t rec[kSettingsSize];
  BridgeConfig c;
  struct { size_t at; uint8_t value; } cases[] = {
      {5, 69},     // node ID below the bridge block
      {5, 100},    // and above it
      {7, 4},      // no such format
      {8, 0},      // baud 0 (all four bytes cleared below)
      {12, 0x07},  // control character in the label
      {12, 0x80},  // non-ASCII
      {30, 'x'},   // text after the label's NUL
      {44, 'x'},   // label fills all 33 bytes: no NUL
      {45, 1},     // reserved
      {47, 1},
  };
  for (const auto &k : cases) {
    goodRecord(rec);
    rec[k.at] = k.value;
    if (k.at == 8) memset(rec + 8, 0, 4);
    reseal(rec);
    TEST_ASSERT_EQUAL_MESSAGE(SettingsStatus::kBadValue, decodeSettings(rec, sizeof(rec), &c), "case");
  }
}

void test_settings_keep_an_unknown_profile() {
  // A profile newer than this firmware still decodes: the bridge runs it as
  // Custom (startingUart) and reports the number as stored.
  uint8_t rec[kSettingsSize];
  goodRecord(rec);
  rec[6] = 42;
  reseal(rec);
  BridgeConfig c;
  TEST_ASSERT_EQUAL(SettingsStatus::kOk, decodeSettings(rec, sizeof(rec), &c));
  TEST_ASSERT_EQUAL_UINT8(42, c.profile);
}

void test_settings_encode_refuses_what_would_not_decode() {
  uint8_t out[kSettingsWriteSize];
  memset(out, 0xAA, sizeof(out));
  BridgeConfig c;
  c.nodeId = 10;
  TEST_ASSERT_FALSE(encodeSettings(c, out, sizeof(out)));
  c = BridgeConfig();
  c.baud = 300;
  TEST_ASSERT_FALSE(encodeSettings(c, out, sizeof(out)));
  c = BridgeConfig();
  c.format = 9;
  TEST_ASSERT_FALSE(encodeSettings(c, out, sizeof(out)));
  c = BridgeConfig();
  c.label[0] = '\t';
  TEST_ASSERT_FALSE(encodeSettings(c, out, sizeof(out)));
  c = BridgeConfig();
  memset(c.label, 'a', sizeof(c.label));  // no terminator
  TEST_ASSERT_FALSE(encodeSettings(c, out, sizeof(out)));
  TEST_ASSERT_FALSE(encodeSettings(BridgeConfig(), out, kSettingsWriteSize - 1));
  TEST_ASSERT_EQUAL_HEX8(0xAA, out[0]);  // nothing written
}

void test_settings_status_names() {
  TEST_ASSERT_EQUAL_STRING("ok", settingsStatusName(SettingsStatus::kOk));
  TEST_ASSERT_EQUAL_STRING("unrecognized", settingsStatusName(SettingsStatus::kBadMagic));
  TEST_ASSERT_EQUAL_STRING("newer layout", settingsStatusName(SettingsStatus::kBadLayout));
  TEST_ASSERT_EQUAL_STRING("damaged", settingsStatusName(SettingsStatus::kBadCrc));
  TEST_ASSERT_EQUAL_STRING("out of range", settingsStatusName(SettingsStatus::kBadValue));
  TEST_ASSERT_EQUAL_STRING("?", settingsStatusName((SettingsStatus)99));
}

// ---- Status line --------------------------------------------------------------

static StatusSnapshot snapshot() {
  StatusSnapshot s;
  s.uptimeS = 42;
  s.nodeId = 71;
  s.label = "dome-psi";
  s.profile = "PSI Pro";
  s.baud = 2400;
  s.format = kFormat8N1;
  s.host = 10;
  s.busState = "running";
  s.canClock = "hse";
  s.port.fromDevice = 5;
  s.port.toDevice = 7;
  s.poolUsed = 3;
  s.poolPeak = 9;
  s.poolCapacity = 64;
  s.settings = "ok";
  return s;
}

void test_status_line_names_the_bridge_and_its_host() {
  char buf[256];
  size_t n = formatStatus(buf, sizeof(buf), snapshot());
  TEST_ASSERT_EQUAL(strlen(buf), n);
  std::string line(buf);
  TEST_ASSERT_TRUE(line.find("[42s] node 71 \"dome-psi\" PSI Pro 2400 8N1") == 0);
  TEST_ASSERT_TRUE(line.find("host 10") != std::string::npos);
  TEST_ASSERT_TRUE(line.find("bus running clk hse tec") != std::string::npos);
  TEST_ASSERT_TRUE(line.find("to host 5 to dev 7") != std::string::npos);
  TEST_ASSERT_TRUE(line.find("pool 3/64 peak 9") != std::string::npos);
  TEST_ASSERT_TRUE(line.find("settings ok") != std::string::npos);
}

void test_status_line_reports_a_watchdog_reset() {
  StatusSnapshot s = snapshot();
  char buf[320];
  formatStatus(buf, sizeof(buf), s);
  TEST_ASSERT_TRUE(std::string(buf).find("watchdog") == std::string::npos);
  s.watchdogReset = true;
  formatStatus(buf, sizeof(buf), s);
  TEST_ASSERT_TRUE(std::string(buf).find("| reset by watchdog") != std::string::npos);
}

// ---- Health -------------------------------------------------------------------

void test_health_is_error_off_the_bus() {
  TEST_ASSERT_EQUAL_UINT8(2, bridgeHealth(true, true, false, 0));
  TEST_ASSERT_EQUAL_UINT8(2, bridgeHealth(true, false, true, 0));
}

void test_health_warns_on_default_settings() {
  TEST_ASSERT_EQUAL_UINT8(1, bridgeHealth(false, false, false, 999999));
  TEST_ASSERT_EQUAL_UINT8(0, bridgeHealth(false, true, false, 0));
}

void test_health_warns_for_a_minute_after_a_watchdog_reset() {
  TEST_ASSERT_EQUAL_UINT8(1, bridgeHealth(false, true, true, 0));
  TEST_ASSERT_EQUAL_UINT8(1, bridgeHealth(false, true, true, kWatchdogWarningMs - 1));
  TEST_ASSERT_EQUAL_UINT8(0, bridgeHealth(false, true, true, kWatchdogWarningMs));
}

void test_watchdog_setting_fits_the_counter() {
  WatchdogSetting w = watchdogSetting(2000, 32000);
  TEST_ASSERT_EQUAL_UINT8(2, w.prescaler);  // divide by 16: 2000 Hz
  TEST_ASSERT_EQUAL_UINT16(3999, w.reload);
  TEST_ASSERT_EQUAL_UINT32(2000, watchdogTimeoutMs(w, 32000));
  w = watchdogSetting(1, 32000);
  TEST_ASSERT_EQUAL_UINT8(0, w.prescaler);
  TEST_ASSERT_EQUAL_UINT16(7, w.reload);
  w = watchdogSetting(32768, 32000);  // the longest it counts
  TEST_ASSERT_EQUAL_UINT8(6, w.prescaler);
  TEST_ASSERT_EQUAL_UINT16(4095, w.reload);
  w = watchdogSetting(100000, 32000);  // longer: clamped
  TEST_ASSERT_EQUAL_UINT8(6, w.prescaler);
  TEST_ASSERT_EQUAL_UINT16(4095, w.reload);
  w = watchdogSetting(0, 32000);
  TEST_ASSERT_EQUAL_UINT16(0, w.reload);
  for (uint32_t ms = 1; ms <= 32768; ms = ms * 3 + 1) {
    w = watchdogSetting(ms, 32000);
    TEST_ASSERT_TRUE(w.prescaler <= 6 && w.reload <= 4095);
    TEST_ASSERT_TRUE(watchdogTimeoutMs(w, 32000) <= ms);  // never longer than asked
  }
}

void test_status_line_without_a_host() {
  StatusSnapshot s = snapshot();
  s.host = 0;
  char buf[256];
  formatStatus(buf, sizeof(buf), s);
  TEST_ASSERT_TRUE(std::string(buf).find("host none") != std::string::npos);
}

void test_status_line_counts_dropped_bytes_and_frames() {
  StatusSnapshot s = snapshot();
  s.port.noHost = 3;
  s.port.rxFull = 4;
  s.rxDropped = 2;
  s.bus.rxOverrun = 5;
  char buf[256];
  formatStatus(buf, sizeof(buf), s);
  std::string line(buf);
  TEST_ASSERT_TRUE(line.find("dropped 7") != std::string::npos);
  TEST_ASSERT_TRUE(line.find("rx drop 7") != std::string::npos);
}

void test_status_line_truncates_to_the_buffer() {
  char buf[16];
  size_t n = formatStatus(buf, sizeof(buf), snapshot());
  TEST_ASSERT_EQUAL(15, n);
  TEST_ASSERT_EQUAL(15, strlen(buf));
  TEST_ASSERT_EQUAL(0, formatStatus(buf, 0, snapshot()));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_profiles_have_their_documented_defaults);
  RUN_TEST(test_profile_ids_are_stable);
  RUN_TEST(test_unknown_profile_is_not_found);
  RUN_TEST(test_every_profile_is_listed_once_with_valid_settings);
  RUN_TEST(test_profile_at_out_of_range_returns_the_first);
  RUN_TEST(test_baud_range);
  RUN_TEST(test_format_names);
  RUN_TEST(test_begin_opens_the_uart);
  RUN_TEST(test_begin_refuses_bad_settings_without_opening);
  RUN_TEST(test_apply_changes_baud_and_format);
  RUN_TEST(test_apply_zero_keeps_the_profile_baud);
  RUN_TEST(test_apply_zero_with_a_new_format_reopens_at_the_same_baud);
  RUN_TEST(test_apply_bad_baud_is_refused_and_keeps_the_uart);
  RUN_TEST(test_node_id_block);
  RUN_TEST(test_label_keeps_printable_ascii);
  RUN_TEST(test_label_replaces_control_and_non_ascii_bytes);
  RUN_TEST(test_label_is_truncated);
  RUN_TEST(test_label_null_is_empty);
  RUN_TEST(test_starting_uart_comes_from_the_profile);
  RUN_TEST(test_starting_uart_for_custom_comes_from_the_config);
  RUN_TEST(test_starting_uart_for_an_unknown_profile_is_custom);
  RUN_TEST(test_hsi48_timing_is_1_mbit_at_79_2_percent);
  RUN_TEST(test_hse_timing_matches_the_bus_exactly);
  RUN_TEST(test_clock_plan_uses_the_crystal_only_when_it_runs);
  RUN_TEST(test_hse_start_timeout_allows_for_a_slow_crystal);
  RUN_TEST(test_board_hw_minor_follows_the_clock);
  RUN_TEST(test_can_clock_names);
  RUN_TEST(test_amidala_timing_reference);
  RUN_TEST(test_fdcan_state_mapping);
  RUN_TEST(test_bus_off_recovery_sequence_through_bus_monitor);
  RUN_TEST(test_ring_is_fifo);
  RUN_TEST(test_ring_full_drops_and_counts);
  RUN_TEST(test_ring_wraps_its_8_bit_indices);
  RUN_TEST(test_status_line_names_the_bridge_and_its_host);
  RUN_TEST(test_status_line_without_a_host);
  RUN_TEST(test_status_line_counts_dropped_bytes_and_frames);
  RUN_TEST(test_status_line_truncates_to_the_buffer);
  RUN_TEST(test_settings_encode_matches_the_golden_bytes);
  RUN_TEST(test_settings_decode_the_golden_bytes);
  RUN_TEST(test_settings_erased_page_is_blank);
  RUN_TEST(test_settings_reject_foreign_and_newer_records);
  RUN_TEST(test_settings_reject_a_damaged_record);
  RUN_TEST(test_settings_reject_out_of_range_values);
  RUN_TEST(test_settings_keep_an_unknown_profile);
  RUN_TEST(test_settings_encode_refuses_what_would_not_decode);
  RUN_TEST(test_settings_status_names);
  RUN_TEST(test_status_line_reports_a_watchdog_reset);
  RUN_TEST(test_health_is_error_off_the_bus);
  RUN_TEST(test_health_warns_on_default_settings);
  RUN_TEST(test_health_warns_for_a_minute_after_a_watchdog_reset);
  RUN_TEST(test_watchdog_setting_fits_the_counter);
  return UNITY_END();
}
