// Firmware update over CAN: the bootloader's flash sink and boot plan, and
// whole updates on a simulated bus. Amidala (PunderCAN's Updater and
// FileServer) updates the bridge; the application hands off; the bootloader
// (core/boot_plan.h, core/app_flash_sink.h over a simulated STM32 flash)
// pulls the image, and the new application comes back. Also: updates cut
// short, run again from maintenance mode, and refused before anything is
// erased.
#include <string.h>
#include <unity.h>

#include <vector>

#include <punder_can/file_server.h>
#include <punder_can/handoff.h>
#include <punder_can/image_check.h>
#include <punder_can/static_node.h>
#include <punder_can/updatee.h>
#include <punder_can/updater.h>
#include <sim_bus.h>
#include <uavcan.protocol.NodeStatus.h>

#include "core/app_flash_sink.h"
#include "core/boot_plan.h"
#include "core/memory_map.h"
#include "core/settings.h"

using namespace punder_can;
using namespace dcb;
using Status = ImageCheck::Status;

void setUp() {}
void tearDown() {}

namespace {

constexpr uint32_t kT0 = 1000;
constexpr uint8_t kAmidala = 10;
constexpr uint8_t kBridge = 73;
constexpr uint32_t kFlashSize = 256 * 1024;

PUNDERCAN_APP_DESCRIPTOR(kOld, "com.punderworks.droidcanbridge", 1, 0, 0, 0, 1, 0, 0x1111);
PUNDERCAN_APP_DESCRIPTOR(kNew, "com.punderworks.droidcanbridge", 1, 0, 0, 0, 2, 0, 0x2222);
PUNDERCAN_APP_DESCRIPTOR(kOther, "com.punderworks.body", 1, 0, 0, 0, 2, 0, 0x3333);

// A stamped image, as scripts/firmware/stamp_app.py leaves firmware.bin.
std::vector<uint8_t> image(const AppDescriptor &d, uint32_t size, uint8_t seed = 11, uint32_t at = 0x200) {
  std::vector<uint8_t> img(size);
  for (uint32_t i = 0; i < size; i++) img[i] = (uint8_t)(i * 37 + seed);
  AppDescriptor s = d;
  s.reserved[0] = 0;
  s.reserved[1] = 0;
  s.reserved[2] = kImageStamp;
  memcpy(&img[at], &s, sizeof(s));
  s.reserved[0] = size;
  s.reserved[1] = imageCrc(img.data(), size, at);
  memcpy(&img[at], &s, sizeof(s));
  return img;
}

// The STM32C092's flash: 2 KB pages that must be erased before they're
// programmed, 8 bytes at a time.
struct FakeFlash : FlashDriver {
  std::vector<uint8_t> mem = std::vector<uint8_t>(kFlashSize, 0xFF);
  std::vector<uint32_t> erased;
  int programs = 0;
  bool failErase = false;
  bool failProgram = false;

  uint8_t *at(uint32_t address) { return &mem[address - kFlashBase]; }
  bool erasePage(uint32_t page) override {
    TEST_ASSERT_TRUE_MESSAGE(page < kFlashSize / kFlashPageSize, "no such page");
    if (failErase) return false;
    memset(&mem[page * kFlashPageSize], 0xFF, kFlashPageSize);
    erased.push_back(page);
    return true;
  }
  bool program(uint32_t address, const uint8_t *dword) override {
    TEST_ASSERT_EQUAL_MESSAGE(0, address % 8, "unaligned program");
    for (int i = 0; i < 8; i++) TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, *at(address + i), "programmed unerased flash");
    if (failProgram) return false;
    memcpy(at(address), dword, 8);
    programs++;
    return true;
  }
  const uint8_t *appRegion() const override { return &mem[kAppAddress - kFlashBase]; }

  void install(const std::vector<uint8_t> &app) { memcpy(at(kAppAddress), app.data(), app.size()); }
  bool holds(const std::vector<uint8_t> &app) { return memcmp(at(kAppAddress), app.data(), app.size()) == 0; }
  Status appCheck() const { return checkImage(appRegion(), kAppSize).status; }
};

struct Resets {
  int count = 0;
  static void reset(void *ctx) { static_cast<Resets *>(ctx)->count++; }
};

// Writes `img` through the sink as the Updatee does: 256-byte chunks.
bool stream(AppFlashSink &sink, const std::vector<uint8_t> &img) {
  if (!sink.begin((uint32_t)img.size())) return false;
  for (uint32_t off = 0; off < img.size(); off += 256) {
    uint16_t n = (uint16_t)(img.size() - off < 256 ? img.size() - off : 256);
    if (!sink.write(off, &img[off], n)) return false;
  }
  return sink.finish(kAmidala);
}

}  // namespace

// ---- The flash sink ---------------------------------------------------------------

void test_sink_writes_a_stamped_image() {
  FakeFlash flash;
  Resets resets;
  AppFlashSink sink(flash, Resets::reset, &resets);
  TEST_ASSERT_NULL(sink.unusableReason());
  TEST_ASSERT_EQUAL_UINT32(kAppSize, sink.capacity());
  std::vector<uint8_t> img = image(kNew, 5 * 2048 + 333);  // ends mid-page, mid-double-word
  TEST_ASSERT_TRUE(stream(sink, img));
  TEST_ASSERT_TRUE(flash.holds(img));
  TEST_ASSERT_EQUAL(6, sink.pagesErased());
  TEST_ASSERT_EQUAL_UINT32(kAppFirstPage, flash.erased.front());
  TEST_ASSERT_EQUAL_UINT32(kAppFirstPage + 5, flash.erased.back());
  // The last double-word is padded with the erased value.
  TEST_ASSERT_EQUAL_HEX8(0xFF, *flash.at(kAppAddress + (uint32_t)img.size()));
  TEST_ASSERT_EQUAL(Status::kOk, flash.appCheck());
  sink.restart();
  TEST_ASSERT_EQUAL(1, resets.count);
}

void test_sink_never_touches_the_bootloader_or_settings() {
  FakeFlash flash;
  Resets resets;
  AppFlashSink sink(flash, Resets::reset, &resets);
  memset(flash.at(kFlashBase), 0xB0, kBootloaderSize);
  memset(flash.at(kSettingsAddress), 0x5E, kFlashPageSize);
  std::vector<uint8_t> img = image(kNew, kAppSize);  // the whole region
  TEST_ASSERT_TRUE(stream(sink, img));
  TEST_ASSERT_EQUAL(kSettingsPage - kAppFirstPage, sink.pagesErased());
  for (uint32_t p : flash.erased) TEST_ASSERT_TRUE(p >= kAppFirstPage && p < kSettingsPage);
  for (uint32_t i = 0; i < kBootloaderSize; i++) TEST_ASSERT_EQUAL_HEX8(0xB0, *flash.at(kFlashBase + i));
  for (uint32_t i = 0; i < kFlashPageSize; i++) TEST_ASSERT_EQUAL_HEX8(0x5E, *flash.at(kSettingsAddress + i));
}

void test_sink_refuses_sizes_that_dont_fit() {
  FakeFlash flash;
  Resets resets;
  AppFlashSink sink(flash, Resets::reset, &resets);
  TEST_ASSERT_FALSE(sink.begin(0));
  TEST_ASSERT_FALSE(sink.begin(kAppSize + 1));
  TEST_ASSERT_TRUE(sink.begin(kAppSize));
  TEST_ASSERT_TRUE(flash.erased.empty());  // begin() never erases
}

void test_sink_takes_bytes_only_in_order_and_within_size() {
  FakeFlash flash;
  Resets resets;
  AppFlashSink sink(flash, Resets::reset, &resets);
  uint8_t data[16] = {};
  TEST_ASSERT_FALSE(sink.write(0, data, 16));  // before begin
  TEST_ASSERT_TRUE(sink.begin(20));
  TEST_ASSERT_FALSE(sink.write(8, data, 8));   // a gap
  TEST_ASSERT_TRUE(sink.write(0, data, 16));
  TEST_ASSERT_FALSE(sink.write(16, data, 8));  // past the size
  TEST_ASSERT_FALSE(sink.finish(kAmidala));    // 4 bytes short
  sink.abort();
  TEST_ASSERT_FALSE(sink.write(16, data, 4));  // aborted
}

void test_sink_rejects_an_image_that_doesnt_check_out() {
  FakeFlash flash;
  Resets resets;
  AppFlashSink sink(flash, Resets::reset, &resets);
  std::vector<uint8_t> img = image(kNew, 4000);
  img[3000] ^= 1;  // damaged in transit after stamping
  TEST_ASSERT_FALSE(stream(sink, img));
  TEST_ASSERT_EQUAL(Status::kBadCrc, flash.appCheck());
}

void test_sink_stops_when_the_flash_fails() {
  FakeFlash flash;
  Resets resets;
  AppFlashSink sink(flash, Resets::reset, &resets);
  std::vector<uint8_t> img = image(kNew, 4000);
  flash.failErase = true;
  TEST_ASSERT_FALSE(stream(sink, img));
  flash.failErase = false;
  flash.failProgram = true;
  TEST_ASSERT_FALSE(stream(sink, img));
  uint8_t data[8] = {};
  TEST_ASSERT_FALSE(sink.write(256, data, 8));  // stays failed
  flash.failProgram = false;
  TEST_ASSERT_TRUE(stream(sink, img));  // a new update starts afresh
}

void test_sink_replaces_a_bigger_image() {
  FakeFlash flash;
  Resets resets;
  AppFlashSink sink(flash, Resets::reset, &resets);
  flash.install(image(kOld, 20000, 3));
  std::vector<uint8_t> img = image(kNew, 6000);
  TEST_ASSERT_TRUE(stream(sink, img));
  TEST_ASSERT_TRUE(flash.holds(img));
  TEST_ASSERT_EQUAL(Status::kOk, flash.appCheck());  // the old tail is ignored
}

// ---- The boot plan ----------------------------------------------------------------

namespace {
struct Board {
  FakeFlash flash;
  uint8_t ram[kHandoffSize];
  Board() {
    for (size_t i = 0; i < sizeof(ram); i++) ram[i] = (uint8_t)(i * 131 + 7);  // RAM after power-up
  }
  void configure(uint8_t nodeId) {
    BridgeConfig c;
    c.nodeId = nodeId;
    uint8_t rec[kSettingsWriteSize];
    TEST_ASSERT_TRUE(encodeSettings(c, rec, sizeof(rec)));
    memcpy(flash.at(kSettingsAddress), rec, sizeof(rec));
  }
  BootPlan plan() { return planBoot(ram, flash.appRegion(), kAppSize, flash.at(kSettingsAddress)); }
};
}  // namespace

void test_boot_runs_a_good_application() {
  Board b;
  b.configure(kBridge);
  b.flash.install(image(kOld, 9000));
  BootPlan p = b.plan();
  TEST_ASSERT_EQUAL(BootAction::kRunApp, p.action);
  TEST_ASSERT_EQUAL_UINT8(kBridge, p.nodeId);
  TEST_ASSERT_EQUAL(Status::kOk, p.app);
}

void test_boot_updates_from_a_handoff_once() {
  Board b;
  b.configure(kBridge);
  b.flash.install(image(kOld, 9000));
  HandoffRecord::write(b.ram, kAmidala, (const uint8_t *)"f4", 2);
  BootPlan p = b.plan();
  TEST_ASSERT_EQUAL(BootAction::kUpdate, p.action);
  TEST_ASSERT_EQUAL_UINT8(kAmidala, p.handoff.source);
  TEST_ASSERT_EQUAL_UINT8(2, p.handoff.pathLen);
  TEST_ASSERT_EQUAL_MEMORY("f4", p.handoff.path, 2);
  TEST_ASSERT_EQUAL(BootAction::kRunApp, b.plan().action);  // the record is gone
}

void test_boot_without_a_good_application_stays_in_maintenance() {
  Board b;
  b.configure(kBridge);
  TEST_ASSERT_EQUAL(BootAction::kMaintenance, b.plan().action);  // blank
  std::vector<uint8_t> img = image(kOld, 9000);
  img[100] ^= 1;
  b.flash.install(img);
  BootPlan p = b.plan();
  TEST_ASSERT_EQUAL(BootAction::kMaintenance, p.action);
  TEST_ASSERT_EQUAL(Status::kBadCrc, p.app);
}

void test_boot_without_settings_uses_the_default_node_id() {
  Board b;
  b.flash.install(image(kOld, 9000));
  TEST_ASSERT_EQUAL_UINT8(kDefaultNodeId, b.plan().nodeId);
}

// ---- Whole updates ----------------------------------------------------------------

namespace {

struct MemImage : ImageSource {
  std::vector<uint8_t> bytes;
  const char *path() const override { return "f4"; }
  uint32_t size() const override { return (uint32_t)bytes.size(); }
  int32_t read(uint32_t offset, uint8_t *buf, uint16_t len) override {
    if (offset >= bytes.size()) return 0;
    uint32_t n = (uint32_t)bytes.size() - offset;
    if (n > len) n = len;
    memcpy(buf, bytes.data() + offset, n);
    return (int32_t)n;
  }
};

// The bootloader as bootloader/main.cpp wires it. Each reset gets a fresh
// one, as the real chip does.
struct BootImage {
  SmallNode node;
  Resets resets;
  AppFlashSink sink;
  Updatee updatee;
  CanBus *port = nullptr;
  Updatee::Result lastResult = Updatee::Result::kNone;
  uint32_t failedAt = 0;
  Status appAfterFailure = Status::kNoDescriptor;
  explicit BootImage(FlashDriver &flash) : sink(flash, Resets::reset, &resets) {}
};

// One bridge, one CAN port, its images taking turns on it: the application
// (handing off, as main.cpp wires it), the bootloader, and the application
// the bootloader starts.
struct Rig {
  sim::SimBus bus;
  AmidalaNode amidala;
  FileServer server;
  Updater updater;
  MemImage staged;

  Board board;
  SmallNode app;
  SmallNode newApp;
  CanBus *pApp, *pNewApp;
  Resets appResets;
  HandoffSink handoff{board.ram, Resets::reset, &appResets};
  Updatee appUpdatee;
  BootImage boot0{board.flash}, boot1{board.flash}, boot2{board.flash};
  BootImage *boots[3] = {&boot0, &boot1, &boot2};
  int bootCount = 0;
  BootPlan plan;
  bool backInApp = false;

  uint32_t now = kT0;

  BootImage &boot() { return *boots[bootCount - 1]; }

  Rig() {
    board.configure(kBridge);
    board.flash.install(image(kOld, 12000, 5));
    staged.bytes = image(kNew, 40000);
    TEST_ASSERT_TRUE(server.attach(amidala));
    TEST_ASSERT_TRUE(updater.attach(amidala, server));
    TEST_ASSERT_TRUE(appUpdatee.attach(app, handoff));
    app.setIdentity(identityFrom(kOld, 0));
    newApp.setIdentity(identityFrom(kNew, 0));
    amidala.start(kAmidala, bus.attach(amidala), kT0);
    pApp = bus.attach(app);
    pNewApp = bus.attach(newApp);
    for (BootImage *pb : boots) {
      BootImage &b = *pb;
      Identity id;  // bootloader/main.cpp: the board's name, software 0.0
      id.name = "com.punderworks.droidcanbridge";
      id.hwMajor = 1;
      b.node.setIdentity(id);
      TEST_ASSERT_TRUE(b.updatee.attach(b.node, b.sink));
      b.port = bus.attach(b.node);
    }
    app.start(kBridge, pApp, kT0);
    run(5000);
  }

  // A reset into the bootloader: bootloader/main.cpp's setup().
  void bootloaderStarts() {
    if (bootCount) boot().node.stop();
    TEST_ASSERT_TRUE(bootCount < 3);
    bootCount++;
    plan = board.plan();
    TEST_ASSERT_NOT_EQUAL(BootAction::kRunApp, plan.action);
    BootImage &b = boot();
    b.node.setMode(UAVCAN_PROTOCOL_NODESTATUS_MODE_MAINTENANCE);
    if (plan.action == BootAction::kMaintenance) b.node.setHealth(UAVCAN_PROTOCOL_NODESTATUS_HEALTH_WARNING);
    b.node.start(plan.nodeId, b.port, now);
    if (plan.action == BootAction::kUpdate) {
      TEST_ASSERT_TRUE(b.updatee.startFrom(plan.handoff.source, plan.handoff.path, plan.handoff.pathLen));
    }
  }

  void appStarts() {
    boot().node.stop();
    BootPlan p = board.plan();
    TEST_ASSERT_EQUAL(BootAction::kRunApp, p.action);
    backInApp = true;
    newApp.start(p.nodeId, pNewApp, now);
  }

  void run(uint32_t ms) {
    uint32_t to = now + ms;
    for (uint32_t t = now + 10; t <= to; t += 10) {
      now = t;
      bus.step(t);
      appUpdatee.tick(t);
      updater.tick(t);
      // The application reset: the bootloader starts.
      if (appResets.count && app.state() != Node::State::kOff) {
        app.stop();
        bootloaderStarts();
      }
      // bootloader/main.cpp's loop(): note failures, go back to an intact app.
      if (bootCount && boot().node.state() != Node::State::kOff) {
        BootImage &b = boot();
        b.updatee.tick(t);
        if (b.updatee.lastResult() != b.lastResult) {
          b.lastResult = b.updatee.lastResult();
          b.failedAt = t;
          b.appAfterFailure = board.flash.appCheck();
        }
        if (b.resets.count || restartIntoApp(b.updatee, b.appAfterFailure, b.failedAt, t)) appStarts();
      }
      bus.deliver(t);
    }
  }
};

}  // namespace

void test_amidala_updates_the_bridge() {
  Rig r;
  TEST_ASSERT_EQUAL(Updater::Result::kNone, r.updater.start(kBridge, r.staged, r.now));
  r.run(200);
  TEST_ASSERT_EQUAL(Updatee::Result::kHandedOff, r.appUpdatee.lastResult());
  TEST_ASSERT_EQUAL(1, r.bootCount);
  TEST_ASSERT_EQUAL(BootAction::kUpdate, r.plan.action);
  TEST_ASSERT_EQUAL_UINT8(kBridge, r.plan.nodeId);  // the same node throughout

  r.run(20000);
  TEST_ASSERT_TRUE(r.updater.handedOff());
  TEST_ASSERT_EQUAL(Updatee::Result::kOk, r.boot().updatee.lastResult());
  TEST_ASSERT_TRUE(r.backInApp);
  TEST_ASSERT_TRUE(r.board.flash.holds(r.staged.bytes));
  TEST_ASSERT_EQUAL(20, r.boot().sink.pagesErased());  // 40000 bytes: twenty 2 KB pages
  r.run(Updater::kSettleMs + 1000);
  TEST_ASSERT_EQUAL(Updater::Result::kOk, r.updater.result());
}

void test_an_update_cut_short_is_finished_from_maintenance() {
  Rig r;
  TEST_ASSERT_EQUAL(Updater::Result::kNone, r.updater.start(kBridge, r.staged, r.now));
  r.run(1800);  // handed off, the bootloader is reading
  TEST_ASSERT_EQUAL(Updatee::State::kReading, r.boot().updatee.state());
  TEST_ASSERT_TRUE(r.boot().updatee.received() > 0);
  // Power cut mid-update: the bootloader starts again with no record.
  r.bootloaderStarts();
  TEST_ASSERT_EQUAL(BootAction::kMaintenance, r.plan.action);
  TEST_ASSERT_EQUAL(Status::kBadCrc, r.plan.app);
  r.run(25000);
  TEST_ASSERT_FALSE(r.backInApp);  // nothing to go back to
  TEST_ASSERT_TRUE(r.updater.result() != Updater::Result::kOk && r.updater.result() != Updater::Result::kNone);

  // Amidala runs it again, straight to the bootloader.
  TEST_ASSERT_EQUAL(Updater::Result::kNone, r.updater.start(kBridge, r.staged, r.now));
  r.run(25000);
  TEST_ASSERT_TRUE(r.backInApp);
  TEST_ASSERT_TRUE(r.board.flash.holds(r.staged.bytes));
}

void test_an_update_refused_before_erasing_goes_back_to_the_old_application() {
  Rig r;
  std::vector<uint8_t> old(r.board.flash.appRegion(), r.board.flash.appRegion() + 12000);
  r.staged.bytes = image(kNew, kAppSize + 104);  // too big: the bootloader refuses it after GetInfo
  TEST_ASSERT_EQUAL(Updater::Result::kNone, r.updater.start(kBridge, r.staged, r.now));
  r.run(4000);
  TEST_ASSERT_EQUAL(Updatee::Result::kTooBig, r.boot().updatee.lastResult());
  TEST_ASSERT_TRUE(r.board.flash.erased.empty());
  TEST_ASSERT_FALSE(r.backInApp);  // shows the warning first
  r.run(Updatee::kWarningMs);
  TEST_ASSERT_TRUE(r.backInApp);
  TEST_ASSERT_TRUE(r.board.flash.holds(old));
}

void test_an_image_for_another_board_is_refused_before_the_handoff() {
  // The bootloader's own refusal is PunderCAN's Updatee (its tests cover it).
  Rig r;
  r.staged.bytes = image(kOther, 30000);
  TEST_ASSERT_EQUAL(Updater::Result::kWrongBoard, r.updater.start(kBridge, r.staged, r.now));
  r.run(3000);
  TEST_ASSERT_EQUAL(0, r.appResets.count);
  TEST_ASSERT_EQUAL(0, r.bootCount);
  TEST_ASSERT_EQUAL(Status::kOk, r.board.flash.appCheck());
}

void test_a_failed_update_after_erasing_stays_in_maintenance() {
  Rig r;
  TEST_ASSERT_EQUAL(Updater::Result::kNone, r.updater.start(kBridge, r.staged, r.now));
  r.run(1800);
  TEST_ASSERT_TRUE(r.boot().updatee.received() > 0);
  r.amidala.stop();  // Amidala goes away mid-update: the reads time out
  r.run(5000);
  TEST_ASSERT_EQUAL(Updatee::Result::kNoResponse, r.boot().updatee.lastResult());
  TEST_ASSERT_TRUE(r.board.flash.appCheck() != Status::kOk);
  r.run(Updatee::kWarningMs + 5000);
  TEST_ASSERT_FALSE(r.backInApp);  // nothing intact to go back to
  TEST_ASSERT_EQUAL(1, r.bootCount);
}

void test_restart_into_app_needs_a_failure_and_an_intact_app() {
  Updatee idle;
  TEST_ASSERT_FALSE(restartIntoApp(idle, Status::kOk, 0, 100000));  // nothing happened
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_sink_writes_a_stamped_image);
  RUN_TEST(test_sink_never_touches_the_bootloader_or_settings);
  RUN_TEST(test_sink_refuses_sizes_that_dont_fit);
  RUN_TEST(test_sink_takes_bytes_only_in_order_and_within_size);
  RUN_TEST(test_sink_rejects_an_image_that_doesnt_check_out);
  RUN_TEST(test_sink_stops_when_the_flash_fails);
  RUN_TEST(test_sink_replaces_a_bigger_image);
  RUN_TEST(test_boot_runs_a_good_application);
  RUN_TEST(test_boot_updates_from_a_handoff_once);
  RUN_TEST(test_boot_without_a_good_application_stays_in_maintenance);
  RUN_TEST(test_boot_without_settings_uses_the_default_node_id);
  RUN_TEST(test_amidala_updates_the_bridge);
  RUN_TEST(test_an_update_cut_short_is_finished_from_maintenance);
  RUN_TEST(test_an_update_refused_before_erasing_goes_back_to_the_old_application);
  RUN_TEST(test_an_image_for_another_board_is_refused_before_the_handoff);
  RUN_TEST(test_a_failed_update_after_erasing_stays_in_maintenance);
  RUN_TEST(test_restart_into_app_needs_a_failure_and_an_intact_app);
  return UNITY_END();
}
