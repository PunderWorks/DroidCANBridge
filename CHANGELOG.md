# Changelog

What's changed in each DroidCANBridge firmware release, newest first. Each
entry is also that release's notes: the GitHub release page shows it. Lead
with what a builder must do before updating, then new features, then fixes.

A version bump has to bring its entry: CI fails a PR when `src/version.h`
names a version with no dated entry here. Every entry is a release: there's
no "Unreleased" section, and the PR that bumps the version writes its entry.
See "Releases" in `AGENTS.md`.

## [0.4.0](https://github.com/PunderWorks/DroidCANBridge/releases/tag/v0.4.0) - 2026-12-30

Support for the V1.1 board, which clocks CAN from a 20 MHz crystal.

### Before you update
- **V1.1 boards refuse CAN updates to 0.3.1 or older.** A V1.1 board reports hardware 1.1, and every earlier image covers only 1.0, so the bootloader rejects it as the wrong board. Don't plan to roll a V1.1 board back over CAN. The web installer doesn't check the hardware version, so it can still install any release. V1.0 boards are unaffected.
- **Set up V1.1 boards with the web installer**, so they get the 0.4.0 bootloader as well. A CAN update replaces only the application, and an older bootloader runs the bus from HSI48 and reports hardware 1.0.

### Added
- **V1.1 board support.** At boot the firmware starts the 20 MHz crystal and clocks CAN from it: 1 Mbit/s with the sample point at exactly 80 %, the same as Amidala's. Boards without a crystal (V1.0) fall back to the internal HSI48 clock as before, after waiting up to 50 ms for the crystal. The application and the bootloader both do this, and the board reports hardware 1.1 when the crystal runs, 1.0 when it doesn't. (#24, #25)
- **Crystal failure recovery.** If the crystal stops while running, the clock security system resets the bridge, and it comes back up on HSI48 instead of dropping silently off the bus. (#25)
- **The clock shows on the serial console.** The boot banner prints `CAN clock: 20 MHz crystal (V1.1)` or `HSI48 (no crystal: V1.0)`, and the status line adds `clk hse` or `clk hsi48` after the bus state. (#25)

### Updating
- From 0.2.0 or later over CAN: upload `droidcanbridge-0.4.0-app.bin` to Amidala and pick the bridge.
- New boards (including every V1.1 board), or from 0.1.0: use the web installer, https://punderworks.github.io/DroidCANBridge/. It writes `droidcanbridge-0.4.0-full.bin` (bootloader + application) and keeps the saved settings. To flash by hand, write the same file at 0x08000000.

Not yet tested on hardware.

## [0.3.1](https://github.com/PunderWorks/DroidCANBridge/releases/tag/v0.3.1) - 2026-12-22

Built on PunderCAN v0.11.0 (0.3.0 used v0.8.2), so first installs start on the current library.

### Changed
- **PunderCAN v0.11.0.** The parts of PunderCAN the bridge uses are unchanged, so it behaves the same, the firmware is the same size, and nothing changes on the wire. (#21, #22)

### Updating
- From 0.2.0 or 0.3.0 over CAN: upload `droidcanbridge-0.3.1-app.bin` to Amidala and pick the bridge.
- New boards, or from 0.1.0: use the web installer, https://punderworks.github.io/DroidCANBridge/. It writes `droidcanbridge-0.3.1-full.bin` (bootloader + application) and keeps the saved settings. To flash by hand, write the same file at 0x08000000.

Not yet tested on hardware.

## [0.3.0](https://github.com/PunderWorks/DroidCANBridge/releases/tag/v0.3.0) - 2026-12-21

A hardware watchdog, a sturdier bus at power-on, and an installer that shows what a bridge runs.

### Before you update
- **A CAN update replaces the application only.** From 0.2.0, uploading `droidcanbridge-0.3.0-app.bin` to Amidala leaves the bootloader at 0.2.0. That bootloader still accepts 0.3.0, but its own watchdog arrives only with a web-installer install.

### Added
- **Watchdog.** The application and the bootloader run the STM32's independent watchdog (2 s). A bridge that hangs resets itself and reports a warning on the bus for a minute afterwards ("reset by watchdog" in its status line). (#17)
- **The installer shows the installed firmware.** The web installer now says which firmware a bridge runs and labels the button to match ("Update to 0.3.0", "Reinstall 0.3.0"). (#19)

### Changed
- **Full buses power on together.** Built on PunderCAN v0.8.2. Nodes answer GetNodeInfo without tying up memory, and spread out their own GetNodeInfo requests by node ID, so 30 bridges starting at once no longer overload a node. NodeStatus no longer draws on libcanard's memory pool, so a bridge keeps transmitting on a large bus. There's no wire change. (#18, #20)
- **The application's descriptor sits at a fixed address**, 0x080080C0, right after its vector table, where the installer reads it. (#19)

### Updating
- From 0.2.0 over CAN: upload `droidcanbridge-0.3.0-app.bin` to Amidala and pick the bridge.
- From 0.1.0, or to get the new bootloader: install with the web installer. It writes `droidcanbridge-0.3.0-full.bin` and keeps the saved settings. To flash by hand, write the same file at 0x08000000.

Not yet tested on hardware.

## [0.2.0](https://github.com/PunderWorks/DroidCANBridge/releases/tag/v0.2.0) - 2026-12-21

Adds firmware updates over CAN.

### Before you update
- **Bridges on 0.1.0 have no bootloader:** install 0.2.0 once with the web installer, https://punderworks.github.io/DroidCANBridge/. The page writes `droidcanbridge-0.2.0-full.bin` (bootloader + application). To flash by hand, write the same file at 0x08000000. Saved settings are kept.

### Added
- **A 32 KB CAN bootloader** now sits at the start of flash, and the application moves to 0x08008000. From this release on, Amidala can update a bridge over the bus: upload `droidcanbridge-0.2.0-app.bin` and pick the bridge. (#16)
- **The bootloader starts only an intact application**, one checked against a stamped CRC-32. If an update is cut short, it stays on the bus in maintenance mode, reporting software 0.0, and accepts the update again. (#16)

Not yet tested on hardware.

## [0.1.0](https://github.com/PunderWorks/DroidCANBridge/releases/tag/v0.1.0) - 2026-12-21

First firmware release for DroidCANBridge (hardware 1.0).

### Added
- **Bridges a UART device onto the CAN bus** with PunderCAN serial bridging: classic CAN 2.0B at 1 Mbit/s, compatible with Amidala. (#14)
- **Node ID from the 70–99 bridge block, a free-text label, and a device profile**: AstroPixels, PSI Pro, Pololu Maestro, HCR Vocalizer or Custom. (#14, #15)
- **Reports its profile and label through GetPortInfo**, so Amidala can find a bridge by name. (#15)
- **The web installer**, https://punderworks.github.io/DroidCANBridge/, installs the firmware and sets the node ID, profile and label (Chrome or Edge, an FTDI adapter, hold BOOT while connecting). (#15)

Not yet tested on hardware.
