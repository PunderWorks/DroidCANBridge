// bootloader/main.cpp
// DroidCANBridge's CAN bootloader: 32 KB at 0x08000000, run on every reset
// (PunderCAN docs/design.md, "STM32 bridge CAN bootloader"). It
//
//  - clears nBOOT_SEL the first time it runs (hw/boot_select.h);
//  - runs under the watchdog whenever it stays on the bus (core/health.h);
//  - with no handoff record and a good application, starts it at once;
//  - with a handoff record, joins the bus as the bridge's own node and pulls
//    the new image from the node that asked for it, into the application
//    region (core/app_flash_sink.h), then resets into it;
//  - with no good application, stays on the bus in maintenance mode and
//    accepts BeginFirmwareUpdate itself, so an update cut short can be run
//    again from Amidala. The FTDI header's ROM bootloader stays the last
//    resort.
//
// It reports the bridge's node name with software version 0.0, so Amidala
// never takes it for the application. Wiring only: the decisions are in
// core/boot_plan.h, core/app_flash_sink.h and PunderCAN's Updatee.
#include <Arduino.h>
#include <punder_can/static_node.h>
#include <punder_can/updatee.h>
#include <string.h>
#include <uavcan.protocol.NodeStatus.h>

#include "core/app_flash_sink.h"
#include "core/boot_plan.h"
#include "core/health.h"
#include "core/memory_map.h"
#include "hw/boot_select.h"
#include "hw/fdcan_bus.h"
#include "hw/watchdog.h"
#include "hw/start_app.h"
#include "hw/stm32_flash.h"
#include "version.h"

namespace {

void resetChip(void *) { NVIC_SystemReset(); }

dcb::FdcanBus gBus;
dcb::Stm32Flash gFlash;
dcb::AppFlashSink gSink(gFlash, resetChip, nullptr);
punder_can::SmallNode gNode;
punder_can::Updatee gUpdatee;
punder_can::ImageCheck::Status gAppAfterFailure = punder_can::ImageCheck::Status::kNoDescriptor;
punder_can::Updatee::Result gLastResult = punder_can::Updatee::Result::kNone;
uint32_t gFailedAtMs = 0;

}  // namespace

void setup() {
  dcb::ensureBootFromPin();  // resets once if nBOOT_SEL was still set

  dcb::BootPlan plan = dcb::planBoot((void *)dcb::kHandoffAddress, (const uint8_t *)dcb::kAppAddress, dcb::kAppSize,
                                     (const uint8_t *)dcb::kSettingsAddress);
  if (plan.action == punder_can::BootAction::kRunApp) dcb::startApp();

  // Staying on the bus: the watchdog covers the update too. (On the way to
  // the application it stays off; the application starts its own.) The reset
  // flags are left for the application to read.
  dcb::watchdogStart(dcb::kWatchdogSetting);
  // The CAN controller first: its clock says which board this is (only V1.1
  // has the crystal), and the update check compares that with the image.
  gBus.begin();

  punder_can::Identity id;
  id.name = DCB_BOARD_NAME;
  id.vcsCommit = DCB_VCS_COMMIT;
  id.hwMajor = HW_MAJOR;
  id.hwMinor = dcb::boardHwMinor(gBus.clock());
  memcpy(id.uniqueId, (const void *)UID_BASE, 12);
  gNode.setIdentity(id);
  gNode.setMode(UAVCAN_PROTOCOL_NODESTATUS_MODE_MAINTENANCE);
  if (plan.action == punder_can::BootAction::kMaintenance) {
    gNode.setHealth(UAVCAN_PROTOCOL_NODESTATUS_HEALTH_WARNING);
  }

  gUpdatee.attach(gNode, gSink);
  gNode.start(plan.nodeId, &gBus, millis());
  if (plan.action == punder_can::BootAction::kUpdate) {
    gUpdatee.startFrom(plan.handoff.source, plan.handoff.path, plan.handoff.pathLen);
  }
}

void loop() {
  uint32_t now = millis();
  dcb::watchdogFeed();
  gBus.service(now);
  CanardCANFrame f;
  while (gBus.receive(&f)) gNode.onFrame(f, now);
  gUpdatee.tick(now);
  gNode.tick(now);

  // A failed update: note when, and whether the old application survived.
  if (gUpdatee.lastResult() != gLastResult) {
    gLastResult = gUpdatee.lastResult();
    gFailedAtMs = now;
    gAppAfterFailure = punder_can::checkImage((const uint8_t *)dcb::kAppAddress, dcb::kAppSize).status;
  }
  if (dcb::restartIntoApp(gUpdatee, gAppAfterFailure, gFailedAtMs, now)) NVIC_SystemReset();
}
