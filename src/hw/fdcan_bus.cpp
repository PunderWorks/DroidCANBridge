// fdcan_bus.cpp -- see fdcan_bus.h.
#include "hw/fdcan_bus.h"

#include <Arduino.h>
#include <PeripheralPins.h>
#include <pinmap.h>
#include <string.h>

#include "core/can_timing.h"
#include "hw/clock.h"

namespace dcb {

namespace {
FDCAN_HandleTypeDef gFdcan;
FdcanBus *gBus = nullptr;
using State = punder_can::ControllerStatus::State;
}  // namespace

bool FdcanBus::begin() {
  if (fStarted) return true;
  gBus = this;

  // Kernel clock: the 20 MHz HSE crystal if it starts (V1.1), else PCLK,
  // which is HSI48 at 48 MHz (hw/clock.cpp); core/can_timing.h has the
  // timing for each. Pins: PA11/PA12, AF4, from the variant's pin map.
  const CanClockPlan &plan = canClockPlan(hseStart(kHseStartTimeoutMs));
  fClock = plan.source;
  RCC_PeriphCLKInitTypeDef pclk = {};
  pclk.PeriphClockSelection = RCC_PERIPHCLK_FDCAN1;
  pclk.Fdcan1ClockSelection = plan.source == CanClock::kHse ? RCC_FDCAN1CLKSOURCE_HSE : RCC_FDCAN1CLKSOURCE_PCLK1;
  if (HAL_RCCEx_PeriphCLKConfig(&pclk) != HAL_OK) return false;
  __HAL_RCC_FDCAN1_CLK_ENABLE();
  pinmap_pinout(PA_11, PinMap_CAN_RD);
  pinmap_pinout(PA_12, PinMap_CAN_TD);

  gFdcan.Instance = FDCAN1;
  FDCAN_InitTypeDef &in = gFdcan.Init;
  in.ClockDivider = FDCAN_CLOCK_DIV1;
  in.FrameFormat = FDCAN_FRAME_CLASSIC;      // classic CAN 2.0B: no FD frames sent
  in.Mode = FDCAN_MODE_NORMAL;
  in.AutoRetransmission = ENABLE;
  in.TransmitPause = DISABLE;
  // Protocol exception handling: a stray FD frame makes the controller wait
  // for bus idle instead of answering it with error frames.
  in.ProtocolException = ENABLE;
  in.NominalPrescaler = plan.timing.prescaler;
  in.NominalSyncJumpWidth = plan.timing.sjw;
  in.NominalTimeSeg1 = plan.timing.tseg1;
  in.NominalTimeSeg2 = plan.timing.tseg2;
  // The data phase is unused in classic mode; any valid values.
  in.DataPrescaler = 1;
  in.DataSyncJumpWidth = 1;
  in.DataTimeSeg1 = 1;
  in.DataTimeSeg2 = 1;
  in.StdFiltersNbr = 0;
  in.ExtFiltersNbr = 0;
  // FIFO, not queue: libcanard hands frames over in order, and the frames of
  // one transfer share an ID, which a priority queue could reorder.
  in.TxFifoQueueMode = FDCAN_TX_FIFO_OPERATION;
  if (HAL_FDCAN_Init(&gFdcan) != HAL_OK) return false;

  // DroneCAN uses only 29-bit data frames: drop 11-bit and remote frames in
  // hardware, take every extended frame into RX FIFO 0.
  if (HAL_FDCAN_ConfigGlobalFilter(&gFdcan, FDCAN_REJECT, FDCAN_ACCEPT_IN_RX_FIFO0, FDCAN_REJECT_REMOTE,
                                   FDCAN_REJECT_REMOTE) != HAL_OK)
    return false;

  if (HAL_FDCAN_ConfigInterruptLines(&gFdcan, FDCAN_IT_GROUP_RX_FIFO0, FDCAN_INTERRUPT_LINE0) != HAL_OK) return false;
  if (HAL_FDCAN_ActivateNotification(&gFdcan, FDCAN_IT_RX_FIFO0_NEW_MESSAGE | FDCAN_IT_RX_FIFO0_MESSAGE_LOST, 0) !=
      HAL_OK)
    return false;
  HAL_NVIC_SetPriority(FDCAN1_IT0_IRQn, 1, 0);
  HAL_NVIC_EnableIRQ(FDCAN1_IT0_IRQn);

  if (HAL_FDCAN_Start(&gFdcan) != HAL_OK) return false;
  fMonitor.reset();
  fStarted = true;
  return true;
}

bool FdcanBus::send(const CanardCANFrame &frame) {
  if (!fStarted || fState != State::kRunning || HAL_FDCAN_GetTxFifoFreeLevel(&gFdcan) == 0) {
    fMonitor.countTx(false);
    return false;
  }
  FDCAN_TxHeaderTypeDef h = {};
  h.Identifier = frame.id & CANARD_CAN_EXT_ID_MASK;
  h.IdType = FDCAN_EXTENDED_ID;
  h.TxFrameType = FDCAN_DATA_FRAME;
  h.DataLength = frame.data_len;  // FDCAN_DLC_BYTES_n == n for 0-8
  h.ErrorStateIndicator = FDCAN_ESI_ACTIVE;
  h.BitRateSwitch = FDCAN_BRS_OFF;
  h.FDFormat = FDCAN_CLASSIC_CAN;
  h.TxEventFifoControl = FDCAN_NO_TX_EVENTS;
  h.MessageMarker = 0;
  bool ok = HAL_FDCAN_AddMessageToTxFifoQ(&gFdcan, &h, frame.data) == HAL_OK;
  fMonitor.countTx(ok);
  return ok;
}

bool FdcanBus::receive(CanardCANFrame *frame) {
  if (!fRx.pop(frame)) return false;
  fMonitor.countRx(true);
  return true;
}

void FdcanBus::onInterrupt() {
  FDCAN_GlobalTypeDef *r = gFdcan.Instance;
  uint32_t ir = r->IR;
  r->IR = ir & (FDCAN_IR_RF0N | FDCAN_IR_RF0L);  // write 1 to clear
  if (ir & FDCAN_IR_RF0L) fFifoLost = fFifoLost + 1;

  FDCAN_RxHeaderTypeDef h;
  uint8_t data[8];
  while (HAL_FDCAN_GetRxFifoFillLevel(&gFdcan, FDCAN_RX_FIFO0) > 0) {
    if (HAL_FDCAN_GetRxMessage(&gFdcan, FDCAN_RX_FIFO0, &h, data) != HAL_OK) break;
    CanardCANFrame f;
    // The filter already dropped 11-bit and remote frames; this also drops a
    // DLC over 8, which classic CAN reads as 8 bytes but DroneCAN never sends.
    if (punder_can::canardFrameFrom(h.Identifier, h.IdType == FDCAN_EXTENDED_ID, h.RxFrameType == FDCAN_REMOTE_FRAME,
                                    (uint8_t)h.DataLength, data, &f))
      fRx.push(f);
  }
}

void FdcanBus::service(uint32_t nowMs) {
  if (!fStarted) return;
  FDCAN_ProtocolStatusTypeDef ps;
  FDCAN_ErrorCountersTypeDef ec;
  if (HAL_FDCAN_GetProtocolStatus(&gFdcan, &ps) != HAL_OK) return;
  if (HAL_FDCAN_GetErrorCounters(&gFdcan, &ec) != HAL_OK) return;

  punder_can::ControllerStatus s;
  bool init = (gFdcan.Instance->CCCR & FDCAN_CCCR_INIT) != 0;
  s.state = fdcanState(ps.BusOff != 0, init);
  s.tec = ec.TxErrorCnt;
  s.rec = ec.RxErrorCnt;
  s.rxMissed = fRx.dropped();
  s.rxOverrun = fFifoLost;
  fState = s.state;

  switch (fMonitor.update(s, nowMs)) {
  case punder_can::BusMonitor::Action::kStartRecovery:
  case punder_can::BusMonitor::Action::kRestart:
    // Clearing INIT starts the bus-off recovery sequence; the controller
    // rejoins the bus by itself once it has seen 129 x 11 recessive bits.
    CLEAR_BIT(gFdcan.Instance->CCCR, FDCAN_CCCR_INIT);
    break;
  default:
    break;
  }
}

const char *FdcanBus::stateName() const {
  if (!fStarted) return "off";
  switch (fState) {
  case State::kRunning: return "running";
  case State::kBusOff: return "bus-off";
  case State::kRecovering: return "recovering";
  default: return "stopped";
  }
}

}  // namespace dcb

extern "C" void FDCAN1_IT0_IRQHandler(void) {
  if (dcb::gBus) dcb::gBus->onInterrupt();
}
