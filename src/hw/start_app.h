// start_app.h
// The bootloader's jump into the application at kAppAddress.
#pragma once

namespace dcb {

// Stops the SysTick and every interrupt the bootloader enabled, then loads
// the application's stack pointer and reset handler from its vector table
// and runs it. Its startup code sets VTOR (VECT_TAB_OFFSET) and the clock
// again. Call before the bootloader starts FDCAN or anything else.
[[noreturn]] void startApp();

}  // namespace dcb
