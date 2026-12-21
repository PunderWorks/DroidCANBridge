// app_flash_sink.cpp -- see app_flash_sink.h.
#include "core/app_flash_sink.h"

#include <string.h>

#include <punder_can/image_check.h>

#include "core/memory_map.h"

namespace dcb {

uint32_t AppFlashSink::capacity() const { return kAppSize; }

bool AppFlashSink::begin(uint32_t size) {
  fActive = size > 0 && size <= kAppSize;
  fSize = size;
  fNext = 0;
  fWordOffset = 0;
  fWordLen = 0;
  fErasedEnd = 0;
  fPagesErased = 0;
  return fActive;
}

bool AppFlashSink::flushWord() {
  // Erase the page this double-word starts in, the first time it's reached.
  // Words never straddle pages (both are 8-aligned), and offsets only grow.
  while (fWordOffset >= fErasedEnd) {
    uint32_t page = kAppFirstPage + fErasedEnd / kFlashPageSize;
    if (page >= kSettingsPage || !fFlash.erasePage(page)) return false;
    fErasedEnd += kFlashPageSize;
    fPagesErased++;
  }
  if (!fFlash.program(kAppAddress + fWordOffset, fWord)) return false;
  fWordOffset += 8;
  fWordLen = 0;
  return true;
}

bool AppFlashSink::write(uint32_t offset, const uint8_t *data, uint16_t len) {
  if (!fActive || offset != fNext || len > fSize - offset) return false;
  for (uint16_t i = 0; i < len; i++) {
    fWord[fWordLen++] = data[i];
    if (fWordLen == 8 && !flushWord()) {
      fActive = false;
      return false;
    }
  }
  fNext += len;
  return true;
}

bool AppFlashSink::finish(uint8_t) {
  if (!fActive || fNext != fSize) return false;
  fActive = false;
  if (fWordLen) {
    memset(fWord + fWordLen, 0xFF, 8 - fWordLen);
    if (!flushWord()) return false;
  }
  return punder_can::checkImage(fFlash.appRegion(), kAppSize).status == punder_can::ImageCheck::Status::kOk;
}

}  // namespace dcb
