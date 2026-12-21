// app_flash_sink.h
// The bootloader's FirmwareSink: writes an image pulled over CAN into the
// application region (core/memory_map.h), erasing each 2 KB page just
// before the first write into it (PunderCAN docs/design.md, "STM32 bridge
// CAN bootloader"). It never touches the bootloader or the settings page:
// every page it erases is checked against the application region.
//
// The STM32C0 programs flash 8 bytes at a time, so bytes are gathered into
// double-words; finish() writes the last, partial one padded with 0xFF and
// then runs PunderCAN's checkImage() over the region (descriptor, stamp,
// CRC-32). An image that fails it, or an update cut short, leaves the
// application invalid: the bootloader then stays on the bus in maintenance
// mode until a good image arrives.
#pragma once

#include <stdint.h>

#include <punder_can/updatee.h>

namespace dcb {

// The flash, as the sink needs it. src/hw/stm32_flash.cpp on the bridge, a
// byte array in tests.
class FlashDriver {
public:
  virtual ~FlashDriver() {}
  virtual bool erasePage(uint32_t page) = 0;                       // page number from 0x08000000
  virtual bool program(uint32_t address, const uint8_t *dword) = 0;  // 8 bytes, 8-aligned, erased
  // The application region, memory-mapped (for the image check).
  virtual const uint8_t *appRegion() const = 0;
};

class AppFlashSink : public punder_can::FirmwareSink {
public:
  AppFlashSink(FlashDriver &flash, void (*reset)(void *ctx), void *ctx) : fFlash(flash), fReset(reset), fCtx(ctx) {}

  const char *unusableReason() const override { return nullptr; }
  uint32_t capacity() const override;
  bool begin(uint32_t size) override;
  bool write(uint32_t offset, const uint8_t *data, uint16_t len) override;
  bool finish(uint8_t sourceNode) override;
  void abort() override { fActive = false; }
  void restart() override { fReset(fCtx); }

  uint16_t pagesErased() const { return fPagesErased; }

private:
  bool flushWord();

  FlashDriver &fFlash;
  void (*fReset)(void *ctx);
  void *fCtx;
  bool fActive = false;
  uint32_t fSize = 0;
  uint32_t fNext = 0;          // next offset expected from write()
  uint32_t fWordOffset = 0;    // offset of the double-word being gathered
  uint8_t fWord[8] = {};
  uint8_t fWordLen = 0;
  uint32_t fErasedEnd = 0;     // offsets below this are erased (this update)
  uint16_t fPagesErased = 0;
};

}  // namespace dcb
