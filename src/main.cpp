// main.cpp
// DroidCANBridge: a serial device's own endpoint on the PunderWorks CAN bus.
// Bytes from the device's TX go to the bridge's host over CAN
// (punderworks.serial.Data), and the host's bytes go to the device's RX. The
// protocol is PunderCAN's serial bridging; this file only wires the parts
// together. The logic lives in src/core (tested natively) and PunderCAN, the
// hardware access in src/hw.
#include <Arduino.h>
#include <punder_can/app_descriptor.h>
#include <punder_can/serial_bridge.h>
#include <punder_can/static_node.h>
#include <string.h>

#include "core/bridge_config.h"
#include "core/profiles.h"
#include "core/status_line.h"
#include "core/uart_config.h"
#include "core/uart_pump.h"
#include "hw/boot_select.h"
#include "hw/device_uart.h"
#include "hw/fdcan_bus.h"
#include "version.h"

// Build-time settings for bench use until the installer writes the settings
// page: e.g. build_flags = -DDCB_NODE_ID=71 -DDCB_PROFILE=2 -DDCB_LABEL='"dome-psi"'
#ifndef DCB_NODE_ID
#define DCB_NODE_ID 70
#endif
#ifndef DCB_PROFILE
#define DCB_PROFILE 0
#endif
#ifndef DCB_LABEL
#define DCB_LABEL ""
#endif
#ifndef DCB_BAUD
#define DCB_BAUD 9600
#endif

PUNDERCAN_APP_DESCRIPTOR(kAppDesc, "com.punderworks.droidcanbridge", HW_MAJOR, HW_MINOR_MIN, HW_MINOR_MAX,
                         FIRMWARE_MAJOR, FIRMWARE_MINOR, FIRMWARE_PATCH, DCB_VCS_COMMIT);

namespace {

constexpr uint32_t kConsoleBaud = 115200;      // FTDI header, USART2
constexpr uint32_t kStatusPeriodMs = 10000;

// Device to host: holds device bytes between CAN batches. Host to device:
// its size is the credit window the host may have in flight.
uint8_t gToHost[256];
uint8_t gToDevice[512];

dcb::BridgeConfig gConfig;
dcb::FdcanBus gBus;
dcb::DeviceUart gUart;
dcb::UartConfig gUartConfig(gUart);
punder_can::BridgeNode gNode;
punder_can::SerialBridge gBridge;
punder_can::SerialBridgePort gPort(0, gToHost, sizeof(gToHost), gToDevice, sizeof(gToDevice), gUartConfig);
dcb::UartPump gPump(gUart, gPort);
uint32_t gLastStatusMs = 0;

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
  s.bus = gBus.stats();
  s.port = gPort.stats();
  s.rxDropped = gBus.rxDropped();
  punder_can::Node::PoolStats pool = gNode.poolStats();
  s.poolUsed = pool.used;
  s.poolPeak = pool.peak;
  s.poolCapacity = pool.capacity;
  char line[256];
  dcb::formatStatus(line, sizeof(line), s);
  Serial.println(line);
}

void loadConfig() {
  gConfig.nodeId = DCB_NODE_ID;
  gConfig.profile = DCB_PROFILE;
  gConfig.baud = DCB_BAUD;
  gConfig.format = punder_can::serial::kFormat8N1;
  dcb::setLabel(gConfig.label, DCB_LABEL);
  if (!dcb::nodeIdOk(gConfig.nodeId)) {
    Serial.print(F("Node ID out of the bridge block, using "));
    Serial.println(dcb::kDefaultNodeId);
    gConfig.nodeId = dcb::kDefaultNodeId;
  }
}

}  // namespace

void setup() {
  Serial.begin(kConsoleBaud);
  dcb::ensureBootFromPin();  // resets once if nBOOT_SEL was still set

  Serial.print(F("\r\nDroidCANBridge "));
  Serial.print(FIRMWARE_MAJOR);
  Serial.print('.');
  Serial.print(FIRMWARE_MINOR);
  Serial.print('.');
  Serial.println(FIRMWARE_PATCH);
  if (!dcb::bootFromPin()) Serial.println(F("Warning: nBOOT_SEL is set; SW_BOOT can't reach the bootloader"));

  loadConfig();

  uint32_t baud;
  uint8_t format;
  dcb::startingUart(gConfig, &baud, &format);
  if (!gUartConfig.begin(baud, format)) {
    Serial.println(F("UART settings out of range, using 9600 8N1"));
    gUartConfig.begin(9600, punder_can::serial::kFormat8N1);
  }

  punder_can::Identity id = punder_can::identityFrom(kAppDesc, HW_MINOR);
  memcpy(id.uniqueId, (const void *)UID_BASE, 12);  // the STM32's 96-bit unique ID
  gNode.setIdentity(id);

  if (!gBridge.attach(gNode) || !gBridge.add(gPort)) Serial.println(F("Serial bridge setup failed"));
  if (!gBus.begin()) Serial.println(F("CAN controller failed to start"));
  gNode.start(gConfig.nodeId, &gBus, millis());
  printStatus();
}

void loop() {
  uint32_t now = millis();

  gBus.service(now);
  CanardCANFrame f;
  while (gBus.receive(&f)) gNode.onFrame(f, now);

  gPump.service(now);
  gBridge.tick(now);
  gNode.setHealth(gBus.offBus() ? 2 : 0);  // uavcan.protocol.NodeStatus HEALTH_ERROR / HEALTH_OK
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
