// main.cpp
// DroidCANBridge: a serial device's own endpoint on the PunderWorks CAN bus.
// Bytes from the device's TX go to the bridge's host over CAN
// (punderworks.serial.Data), and the host's bytes go to the device's RX. The
// protocol is PunderCAN's serial bridging; this file only wires the parts
// together. The logic lives in src/core (tested natively) and PunderCAN, the
// hardware access in src/hw.
#include <Arduino.h>
#include <punder_can/app_descriptor.h>
#include <punder_can/handoff.h>
#include <punder_can/serial_bridge.h>
#include <punder_can/static_node.h>
#include <punder_can/updatee.h>
#include <string.h>

#include "core/bridge_config.h"
#include "core/health.h"
#include "core/memory_map.h"
#include "core/profiles.h"
#include "core/settings.h"
#include "core/status_line.h"
#include "core/uart_config.h"
#include "core/uart_pump.h"
#include "hw/boot_select.h"
#include "hw/device_uart.h"
#include "hw/fdcan_bus.h"
#include "hw/watchdog.h"
#include "version.h"

// In its own section, placed right after the vector table (kAppDescriptorOffset
// in core/memory_map.h), so the web installer finds the installed version
// with one read.
__attribute__((section(".app_descriptor"))) PUNDERCAN_APP_DESCRIPTOR(kAppDesc, DCB_BOARD_NAME, HW_MAJOR, HW_MINOR_MIN, HW_MINOR_MAX,
                         FIRMWARE_MAJOR, FIRMWARE_MINOR, FIRMWARE_PATCH, DCB_VCS_COMMIT);

namespace {

constexpr uint32_t kConsoleBaud = 115200;      // FTDI header, USART2
constexpr uint32_t kStatusPeriodMs = 10000;

// Device to host: holds device bytes between CAN batches. Host to device:
// its size is the credit window the host may have in flight.
uint8_t gToHost[256];
uint8_t gToDevice[512];

dcb::BridgeConfig gConfig;
dcb::SettingsStatus gSettings = dcb::SettingsStatus::kBlank;
dcb::FdcanBus gBus;
dcb::DeviceUart gUart;
dcb::UartConfig gUartConfig(gUart);
punder_can::BridgeNode gNode;
punder_can::SerialBridge gBridge;
punder_can::SerialBridgePort gPort(0, gToHost, sizeof(gToHost), gToDevice, sizeof(gToDevice), gUartConfig);
dcb::UartPump gPump(gUart, gPort);

// Firmware updates: the application answers BeginFirmwareUpdate, leaves a
// handoff record for the CAN bootloader (core/memory_map.h) and resets; the
// bootloader pulls the image (src/bootloader).
void resetChip(void *) { NVIC_SystemReset(); }
punder_can::HandoffSink gHandoff((void *)dcb::kHandoffAddress, resetChip, nullptr);
punder_can::Updatee gUpdatee;
uint32_t gLastStatusMs = 0;
bool gWatchdogReset = false;  // the last reset was the watchdog

const char *profileName() {
  const dcb::Profile *p = dcb::findProfile(gConfig.profile);
  return p ? p->name : "unknown";
}

void printStatus() {
  dcb::StatusSnapshot s;
  s.uptimeS = gNode.uptimeS();
  s.nodeId = gConfig.nodeId;
  s.label = gConfig.label;
  s.profile = profileName();
  s.baud = gUartConfig.baud();
  s.format = gUartConfig.format();
  s.host = gPort.host();
  s.busState = gBus.stateName();
  s.canClock = dcb::canClockName(gBus.clock());
  s.bus = gBus.stats();
  s.port = gPort.stats();
  s.rxDropped = gBus.rxDropped();
  punder_can::Node::PoolStats pool = gNode.poolStats();
  s.poolUsed = pool.used;
  s.poolPeak = pool.peak;
  s.poolCapacity = pool.capacity;
  s.settings = dcb::settingsStatusName(gSettings);
  s.watchdogReset = gWatchdogReset;
  char line[256];
  dcb::formatStatus(line, sizeof(line), s);
  Serial.println(line);
}

// The settings page the installer writes (core/settings.h). Without a good
// one the bridge still joins the bus, on the defaults (node 70, Custom 9600
// 8N1, no label), reporting HEALTH_WARNING so the problem shows in Amidala.
void loadConfig() {
  gSettings = dcb::decodeSettings((const uint8_t *)dcb::kSettingsAddress, dcb::kSettingsSize, &gConfig);
  if (gSettings != dcb::SettingsStatus::kOk) {
    Serial.print(F("Settings "));
    Serial.print(dcb::settingsStatusName(gSettings));
    Serial.println(F(": using defaults. Set this bridge up with the web installer."));
  }
}

}  // namespace

void setup() {
  // The bootloader leaves the reset flags alone, so they are still the
  // cause of the last reset; reading them clears them.
  gWatchdogReset = dcb::watchdogCausedReset(true);
  dcb::watchdogStart(dcb::kWatchdogSetting);  // fed every loop from here on
  Serial.begin(kConsoleBaud);

  Serial.print(F("\r\nDroidCANBridge "));
  Serial.print(FIRMWARE_MAJOR);
  Serial.print('.');
  Serial.print(FIRMWARE_MINOR);
  Serial.print('.');
  Serial.println(FIRMWARE_PATCH);
  if (gWatchdogReset) Serial.println(F("Restarted by the watchdog: the firmware stopped running"));
  // The CAN bootloader clears nBOOT_SEL before it starts this image.
  if (!dcb::bootFromPin()) Serial.println(F("Warning: nBOOT_SEL is set; SW_BOOT can't reach the bootloader"));

  loadConfig();

  uint32_t baud;
  uint8_t format;
  dcb::startingUart(gConfig, &baud, &format);
  if (!gUartConfig.begin(baud, format)) {
    Serial.println(F("UART settings out of range, using 9600 8N1"));
    gUartConfig.begin(9600, punder_can::serial::kFormat8N1);
  }

  // The CAN controller first: the clock it finds says which board this is
  // (only V1.1 has the crystal), and the identity reports that.
  if (!gBus.begin()) Serial.println(F("CAN controller failed to start"));
  Serial.print(F("CAN clock: "));
  Serial.println(gBus.clock() == dcb::CanClock::kHse ? F("20 MHz crystal (V1.1)") : F("HSI48 (no crystal: V1.0)"));

  punder_can::Identity id = punder_can::identityFrom(kAppDesc, dcb::boardHwMinor(gBus.clock()));
  memcpy(id.uniqueId, (const void *)UID_BASE, 12);  // the STM32's 96-bit unique ID
  gNode.setIdentity(id);

  if (!gBridge.attach(gNode) || !gBridge.add(gPort)) Serial.println(F("Serial bridge setup failed"));
  if (!gUpdatee.attach(gNode, gHandoff)) Serial.println(F("Firmware update setup failed"));
  gPort.setInfo(gConfig.profile, gConfig.label);  // what GetPortInfo reports
  gNode.start(gConfig.nodeId, &gBus, millis());
  printStatus();
}

void loop() {
  uint32_t now = millis();
  dcb::watchdogFeed();

  gBus.service(now);
  CanardCANFrame f;
  while (gBus.receive(&f)) gNode.onFrame(f, now);

  gPump.service(now);
  gBridge.tick(now);
  gUpdatee.tick(now);
  gNode.setHealth(dcb::bridgeHealth(gBus.offBus(), gSettings == dcb::SettingsStatus::kOk, gWatchdogReset, now));
  gNode.tick(now);

  // Status on the FTDI header: every 10 s, and at once for any key.
  bool asked = false;
  while (Serial.available() > 0) {
    Serial.read();
    asked = true;
  }
  if (asked || now - gLastStatusMs >= kStatusPeriodMs) {
    gLastStatusMs = now;
    printStatus();
  }
}
