// boot_select.h
// Keeps the BOOT0 pin in charge of entering the ROM bootloader.
//
// A factory-fresh STM32C092 has nBOOT_SEL = 1: it ignores the BOOT0 pin and
// reaches the bootloader only while its flash is empty. With no SWD pads on
// this board, a chip flashed in that state could never get back to the
// bootloader except through its own firmware. So the CAN bootloader, which
// runs first on every reset, clears nBOOT_SEL the first time it starts; the
// web installer relies on that and never writes option bytes itself
// (installer/js/installer.js, PCB/README.md "Firmware requirements").
#pragma once

namespace dcb {

// True when BOOT0 comes from the pin (nBOOT_SEL = 0), as it must.
bool bootFromPin();

// If nBOOT_SEL is set, clears it (only that bit; read protection and every
// other option keep their values) and reloads the option bytes, which resets
// the chip. Returns only if nothing needed doing or the write failed.
void ensureBootFromPin();

}  // namespace dcb
