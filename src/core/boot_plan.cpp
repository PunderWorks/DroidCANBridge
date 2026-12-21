// boot_plan.cpp -- see boot_plan.h.
#include "core/boot_plan.h"

#include "core/settings.h"

namespace dcb {

using punder_can::ImageCheck;
using punder_can::Updatee;

BootPlan planBoot(void *handoffArea, const uint8_t *appRegion, uint32_t appSize, const uint8_t *settings) {
  BootPlan plan;
  bool handoff = punder_can::HandoffRecord::take(handoffArea, &plan.handoff);
  plan.app = punder_can::checkImage(appRegion, appSize).status;
  plan.action = punder_can::bootDecision(handoff, plan.app);
  BridgeConfig config;
  decodeSettings(settings, kSettingsSize, &config);  // leaves the defaults unless the record is good
  plan.nodeId = config.nodeId;
  return plan;
}

bool restartIntoApp(const Updatee &updatee, ImageCheck::Status app, uint32_t failedAtMs, uint32_t nowMs) {
  if (updatee.state() != Updatee::State::kIdle) return false;
  Updatee::Result r = updatee.lastResult();
  if (r == Updatee::Result::kNone || r == Updatee::Result::kOk || r == Updatee::Result::kHandedOff) return false;
  return app == ImageCheck::Status::kOk && nowMs - failedAtMs >= Updatee::kWarningMs;
}

}  // namespace dcb
