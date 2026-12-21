// End-to-end: a bridge wired as main.cpp wires it (BridgeNode, SerialBridge,
// one port, UartConfig and UartPump over a fake UART) on a simulated bus with
// a host using PunderCAN's SerialHost and SerialLink, as Amidala will. Bytes
// must cross both ways, the profile's baud rate must survive a host that only
// claims the port, and a slow device must never be written past what its
// UART can take.
#include <string.h>
#include <unity.h>

#include <deque>
#include <string>

#include <punder_can/file_server.h>
#include <punder_can/handoff.h>
#include <punder_can/serial_bridge.h>
#include <punder_can/serial_link.h>
#include <punder_can/static_node.h>
#include <punder_can/updatee.h>
#include <punder_can/updater.h>
#include <sim_bus.h>

#include "core/bridge_config.h"
#include "core/profiles.h"
#include "core/uart_config.h"
#include "core/uart_pump.h"

using namespace punder_can;
using namespace dcb;

void setUp() {}
void tearDown() {}

namespace {

constexpr uint8_t kHost = 10;
constexpr uint8_t kBridge = 71;
constexpr uint32_t kT0 = 1000;

// The device side of USART1: what the device sends, what it received, and
// how much the TX buffer takes per call.
struct FakeUart : UartIo, UartDriver {
  std::deque<uint8_t> fromDevice;
  std::string toDevice;
  uint16_t room = 256;
  uint16_t maxWrite = 0;
  int opens = 0;
  uint32_t baud = 0;
  uint8_t format = 0xFF;

  void open(uint32_t b, uint8_t f) override {
    opens++;
    baud = b;
    format = f;
  }
  uint16_t read(uint8_t *out, uint16_t max) override {
    uint16_t n = 0;
    while (n < max && !fromDevice.empty()) {
      out[n++] = fromDevice.front();
      fromDevice.pop_front();
    }
    return n;
  }
  uint16_t writable() override { return room; }
  void write(const uint8_t *data, uint16_t len) override {
    TEST_ASSERT_TRUE_MESSAGE(len <= room, "wrote past the UART's free space");
    if (len > maxWrite) maxWrite = len;
    toDevice.append((const char *)data, len);
  }
  void deviceSends(const std::string &s) {
    for (char c : s) fromDevice.push_back((uint8_t)c);
  }
};

struct Received {
  std::string bytes;
  static void on(void *ctx, const uint8_t *data, uint8_t len) {
    static_cast<Received *>(ctx)->bytes.append((const char *)data, len);
  }
};

struct Configured {
  int calls = 0;
  CallStatus status = CallStatus::kTimeout;
  uint8_t result = 0xFF;
  uint32_t baud = 0;
  static void on(void *ctx, CallStatus status, uint8_t result, uint32_t baud) {
    Configured *c = static_cast<Configured *>(ctx);
    c->calls++;
    c->status = status;
    c->result = result;
    c->baud = baud;
  }
};

struct Resets {
  int count = 0;
  static void reset(void *ctx) { static_cast<Resets *>(ctx)->count++; }
};

struct Rig {
  sim::SimBus bus;

  // The bridge, as main.cpp builds it.
  FakeUart uart;
  UartConfig uartConfig{uart};
  uint8_t toHost[256];
  uint8_t toDevice[512];
  BridgeNode bridgeNode;
  SerialBridge bridge;
  SerialBridgePort port{0, toHost, sizeof(toHost), toDevice, sizeof(toDevice), uartConfig};
  UartPump pump{uart, port};
  uint8_t handoffRam[sizeof(HandoffRecord)] = {};
  Resets resets;
  HandoffSink handoff{handoffRam, Resets::reset, &resets};
  Updatee updatee;

  // The host (Amidala's role).
  AmidalaNode hostNode;
  SerialHost host;
  FileServer server;
  Updater updater;
  uint8_t linkBuf[1024];
  SerialLink link{kBridge, 0, linkBuf, sizeof(linkBuf)};
  Received got;
  Configured conf;

  uint32_t now = kT0;

  explicit Rig(ProfileId profile) {
    BridgeConfig c;
    c.nodeId = kBridge;
    c.profile = (uint8_t)profile;
    uint32_t baud;
    uint8_t format;
    startingUart(c, &baud, &format);
    TEST_ASSERT_TRUE(uartConfig.begin(baud, format));

    Identity id;
    id.name = "com.punderworks.droidcanbridge";
    id.hwMajor = 1;
    bridgeNode.setIdentity(id);
    TEST_ASSERT_TRUE(bridge.attach(bridgeNode));
    TEST_ASSERT_TRUE(bridge.add(port));
    TEST_ASSERT_TRUE(updatee.attach(bridgeNode, handoff));
    TEST_ASSERT_TRUE(server.attach(hostNode));
    TEST_ASSERT_TRUE(updater.attach(hostNode, server));
    TEST_ASSERT_TRUE(host.attach(hostNode));
    TEST_ASSERT_TRUE(host.add(link));
    link.setReceiver(Received::on, &got);
    hostNode.start(kHost, bus.attach(hostNode), kT0);
    bridgeNode.start(kBridge, bus.attach(bridgeNode), kT0);
    // Both online and known to each other: each waits its askDelayMs()
    // before asking the other's GetNodeInfo.
    run(Node::kListenMs + hostNode.askDelayMs() + bridgeNode.askDelayMs() + 200);
  }

  // One main loop of each node per millisecond: the bridge's loop is
  // main.cpp's (pump, bridge tick, node tick).
  void run(uint32_t ms) {
    for (uint32_t i = 0; i < ms; i++) {
      now++;
      pump.service(now);
      bridge.tick(now);
      updatee.tick(now);
      host.tick(now);
      updater.tick(now);
      bus.step(now);
    }
  }

  void configure(uint32_t baud, uint8_t format = serial::kFormat8N1) {
    TEST_ASSERT_TRUE(link.configure(baud, format, Configured::on, &conf) != 0);
    run(20);
    TEST_ASSERT_EQUAL(1, conf.calls);
    TEST_ASSERT_EQUAL((int)CallStatus::kOk, (int)conf.status);
  }
};

}  // namespace

void test_profile_sets_the_uart_at_boot() {
  Rig r(ProfileId::kPsiPro);
  TEST_ASSERT_EQUAL(1, r.uart.opens);
  TEST_ASSERT_EQUAL_UINT32(2400, r.uart.baud);
  TEST_ASSERT_EQUAL_UINT8(serial::kFormat8N1, r.uart.format);
}

void test_device_bytes_are_dropped_until_a_host_configures() {
  Rig r(ProfileId::kAstroPixels);
  r.uart.deviceSends("hello\r");
  r.run(20);
  TEST_ASSERT_TRUE(r.uart.fromDevice.empty());  // read out of the UART anyway
  TEST_ASSERT_EQUAL_UINT32(6, r.port.stats().noHost);
  TEST_ASSERT_EQUAL_STRING("", r.got.bytes.c_str());
}

void test_host_claiming_the_port_keeps_the_profile_baud() {
  Rig r(ProfileId::kPsiPro);
  r.configure(0);  // baud 0: unchanged
  TEST_ASSERT_EQUAL_UINT8(serial::kResultOk, r.conf.result);
  TEST_ASSERT_EQUAL_UINT32(2400, r.conf.baud);
  TEST_ASSERT_EQUAL(1, r.uart.opens);  // not reopened
  TEST_ASSERT_EQUAL_UINT8(kHost, r.port.host());
}

void test_host_bytes_reach_the_device() {
  Rig r(ProfileId::kPsiPro);
  r.configure(0);
  const std::string cmd = "4T6|20\r";  // front PSI: Leia message for 20 s
  TEST_ASSERT_EQUAL(cmd.size(), r.link.write((const uint8_t *)cmd.data(), cmd.size()));
  r.run(20);
  TEST_ASSERT_EQUAL_STRING(cmd.c_str(), r.uart.toDevice.c_str());
}

void test_device_bytes_reach_the_host() {
  Rig r(ProfileId::kMaestro);
  r.configure(0);
  r.uart.deviceSends("reply\r\n");
  r.run(20);
  TEST_ASSERT_EQUAL_STRING("reply\r\n", r.got.bytes.c_str());
  TEST_ASSERT_EQUAL_UINT32(7, r.port.stats().fromDevice);
}

void test_long_device_stream_arrives_whole_and_in_order() {
  Rig r(ProfileId::kCustom);
  r.configure(115200);
  std::string sent;
  for (int i = 0; i < 300; i++) sent.push_back((char)('a' + i % 26));
  r.uart.deviceSends(sent);
  r.run(100);
  TEST_ASSERT_EQUAL(sent.size(), r.got.bytes.size());
  TEST_ASSERT_TRUE(sent == r.got.bytes);
  TEST_ASSERT_EQUAL_UINT32(0, r.link.stats().lost);
}

void test_slow_device_is_never_written_past_its_buffer() {
  // A device UART that drains 3 bytes per loop: the host's 600 bytes must
  // arrive whole, in order, within credit, never more than 3 per write.
  Rig r(ProfileId::kPsiPro);
  r.configure(0);
  r.uart.room = 3;
  std::string sent;
  for (int i = 0; i < 600; i++) sent.push_back((char)('0' + i % 10));
  uint16_t queued = r.link.write((const uint8_t *)sent.data(), sent.size());
  TEST_ASSERT_EQUAL(sent.size(), queued);
  r.run(1500);
  TEST_ASSERT_EQUAL(sent.size(), r.uart.toDevice.size());
  TEST_ASSERT_TRUE(sent == r.uart.toDevice);
  TEST_ASSERT_TRUE(r.uart.maxWrite <= 3);
  TEST_ASSERT_EQUAL_UINT32(0, r.port.stats().overrun);
}

void test_uart_with_no_room_holds_host_bytes() {
  Rig r(ProfileId::kAstroPixels);
  r.configure(0);
  r.uart.room = 0;
  r.link.write((const uint8_t *)"abc", 3);
  r.run(20);
  TEST_ASSERT_EQUAL_STRING("", r.uart.toDevice.c_str());
  TEST_ASSERT_EQUAL(3, r.port.pendingToDevice());
  r.uart.room = 64;
  r.run(5);
  TEST_ASSERT_EQUAL_STRING("abc", r.uart.toDevice.c_str());
}

void test_host_changes_baud_and_format() {
  Rig r(ProfileId::kCustom);
  r.configure(115200, serial::kFormat8E1);
  TEST_ASSERT_EQUAL_UINT8(serial::kResultOk, r.conf.result);
  TEST_ASSERT_EQUAL_UINT32(115200, r.conf.baud);
  TEST_ASSERT_EQUAL(2, r.uart.opens);
  TEST_ASSERT_EQUAL_UINT32(115200, r.uart.baud);
  TEST_ASSERT_EQUAL_UINT8(serial::kFormat8E1, r.uart.format);
}

void test_host_asking_for_an_unsupported_baud_is_refused() {
  Rig r(ProfileId::kMaestro);
  TEST_ASSERT_TRUE(r.link.configure(3000000, serial::kFormat8N1, Configured::on, &r.conf) != 0);
  r.run(20);
  TEST_ASSERT_EQUAL(1, r.conf.calls);
  TEST_ASSERT_EQUAL_UINT8(serial::kResultBadBaud, r.conf.result);
  TEST_ASSERT_EQUAL_UINT32(9600, r.conf.baud);
  TEST_ASSERT_EQUAL(1, r.uart.opens);
  TEST_ASSERT_EQUAL_UINT32(9600, r.uart.baud);
}

void test_host_learns_the_bridge_name() {
  Rig r(ProfileId::kPsiPro);
  r.run(3000);  // the host's GetNodeInfo
  const NodeInfo *info = r.hostNode.find(kBridge);
  TEST_ASSERT_NOT_NULL(info);
  TEST_ASSERT_EQUAL((int)NodeInfo::Info::kKnown, (int)info->info);
  TEST_ASSERT_EQUAL_STRING("com.punderworks.droidcanbridge", info->name);
}

struct InfoGot {
  int calls = 0;
  bool ok = false;
  SerialPortInfo info;
  static void on(void *ctx, CallStatus st, const SerialPortInfo *i) {
    InfoGot *g = static_cast<InfoGot *>(ctx);
    g->calls++;
    g->ok = st == CallStatus::kOk && i;
    if (i) g->info = *i;
  }
};

void test_host_reads_label_and_profile() {
  Rig r(ProfileId::kPsiPro);
  TEST_ASSERT_TRUE(r.port.setInfo((uint8_t)ProfileId::kPsiPro, "dome-front-psi"));
  InfoGot g;
  TEST_ASSERT_TRUE(r.host.requestPortInfo(kBridge, 0, InfoGot::on, &g) != 0);
  r.run(50);
  TEST_ASSERT_EQUAL(1, g.calls);
  TEST_ASSERT_TRUE(g.ok);
  TEST_ASSERT_EQUAL_UINT8(serial::kProfilePsiPro, g.info.profile);
  TEST_ASSERT_EQUAL_UINT32(2400, g.info.baud);
  TEST_ASSERT_EQUAL_STRING("dome-front-psi", g.info.label);
}

void test_hcr_bridge_reports_its_profile() {
  Rig r(ProfileId::kHcr);
  TEST_ASSERT_TRUE(r.port.setInfo((uint8_t)ProfileId::kHcr, "body-vocalizer"));
  InfoGot g;
  TEST_ASSERT_TRUE(r.host.requestPortInfo(kBridge, 0, InfoGot::on, &g) != 0);
  r.run(50);
  TEST_ASSERT_TRUE(g.ok);
  TEST_ASSERT_EQUAL_UINT8(4, g.info.profile);
  TEST_ASSERT_EQUAL_UINT32(9600, g.info.baud);
  TEST_ASSERT_EQUAL_STRING("body-vocalizer", g.info.label);
}

namespace {
PUNDERCAN_APP_DESCRIPTOR(kUpdate, "com.punderworks.droidcanbridge", 1, 0, 0, 0, 2, 0, 0x2222);

struct OneImage : ImageSource {
  uint8_t bytes[4096] = {};
  OneImage() { memcpy(bytes + 0x200, &kUpdate, sizeof(kUpdate)); }
  const char *path() const override { return "f5"; }
  uint32_t size() const override { return sizeof(bytes); }
  int32_t read(uint32_t offset, uint8_t *buf, uint16_t len) override {
    if (offset >= sizeof(bytes)) return 0;
    uint32_t n = sizeof(bytes) - offset < len ? sizeof(bytes) - offset : len;
    memcpy(buf, bytes + offset, n);
    return (int32_t)n;
  }
};
}  // namespace

// main.cpp's update path: the bridge answers BeginFirmwareUpdate, leaves the
// record for its CAN bootloader and resets, reading nothing itself.
void test_bridge_hands_a_firmware_update_to_its_bootloader() {
  Rig r(ProfileId::kHcr);
  OneImage img;
  TEST_ASSERT_EQUAL(Updater::Result::kNone, r.updater.start(kBridge, img, r.now));
  r.run(300);
  TEST_ASSERT_EQUAL(Updatee::Result::kHandedOff, r.updatee.lastResult());
  TEST_ASSERT_EQUAL(1, r.resets.count);
  TEST_ASSERT_EQUAL_UINT32(0, r.server.stats().reads);
  HandoffRecord rec;
  TEST_ASSERT_TRUE(HandoffRecord::take(r.handoffRam, &rec));
  TEST_ASSERT_EQUAL_UINT8(kHost, rec.source);
  TEST_ASSERT_EQUAL_UINT8(2, rec.pathLen);
  TEST_ASSERT_EQUAL_MEMORY("f5", rec.path, 2);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_profile_sets_the_uart_at_boot);
  RUN_TEST(test_bridge_hands_a_firmware_update_to_its_bootloader);
  RUN_TEST(test_device_bytes_are_dropped_until_a_host_configures);
  RUN_TEST(test_host_claiming_the_port_keeps_the_profile_baud);
  RUN_TEST(test_host_bytes_reach_the_device);
  RUN_TEST(test_device_bytes_reach_the_host);
  RUN_TEST(test_long_device_stream_arrives_whole_and_in_order);
  RUN_TEST(test_slow_device_is_never_written_past_its_buffer);
  RUN_TEST(test_uart_with_no_room_holds_host_bytes);
  RUN_TEST(test_host_changes_baud_and_format);
  RUN_TEST(test_host_asking_for_an_unsupported_baud_is_refused);
  RUN_TEST(test_host_learns_the_bridge_name);
  RUN_TEST(test_host_reads_label_and_profile);
  RUN_TEST(test_hcr_bridge_reports_its_profile);
  return UNITY_END();
}
