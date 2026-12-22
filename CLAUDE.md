# DroidCANBridge — Claude Notes

## Design principles

This device makes CANBus much easier for droid builders: a very small, cheap CAN-to-UART bridge that gives a
device without CAN support its own CANBus endpoint, translating CAN to a plain UART and back.

Requirements and the decisions behind them are recorded in [PCB/README.md](PCB/README.md). Read it
before changing the hardware, and add to it rather than re-deciding something already settled there.

## Repository layout

- `PCB/` — hardware. `PCB/stackup/` holds the Stackup design, `PCB/datasheets/` the manufacturer
  datasheets (fetched with the `pcb-design` skill's `datasheet.py`), and the KiCad project
  (`DroidCANBridge.*`) lives beside them.
- `standoff/` — 3D-printable mounting standoff: STL, STEP and the Fusion source (`.f3d`). See its
  README; it follows the board outline and mounting holes.
- `ci/` — the Cargo-locked Stackup CLI (`ci/stackup/`) and the PCB sync check (`check_pcb_sync.py`).
- `src/`, `test/`, `boards/`, `platformio.ini` — firmware (PlatformIO + STM32duino, C++, STM32C092).
  `src/core/` is hardware-agnostic and covered by native tests; `src/hw/` holds the thin FDCAN, UART,
  clock, flash and option-byte adapters; `main.cpp` wires them to PunderCAN's `SerialBridge`.
  `src/bootloader/` is the 32 KB CAN bootloader (env `bootloader`); the application links at
  `0x08008000` and is stamped after the build. `src/core/memory_map.h` holds the layout, which
  `platformio.ini` repeats for the linker.
  `boards/` has the custom board definition and linker script.
- `installer/` — the Web Serial installer (firmware + settings over the FTDI header, via the ROM
  bootloader). Logic in `installer/js/` is tested with `node --test` against a simulated
  bootloader; `app.js` and `js/webserial.js` stay thin, and Playwright tests in `installer/e2e/` run the page in Chromium with Web Serial faked onto that simulator. The settings record is defined twice,
  in `src/core/settings.cpp` and `installer/js/settings.js`: change both, and keep their shared
  golden vectors in step. `installer.yml` deploys it to GitHub Pages with the latest release.

## Git workflow

**All changes go through pull requests — never push directly to `main`.** History is linear: rebase,
never merge. Land PRs with `gh pr merge --rebase`. The remote is `thePunderWoman`.

Because PRs land by rebase, `git branch -d` and `--merged` won't recognize a landed branch. Confirm
via `git log --oneline` or `gh pr view <branch> --json state`, then `git branch -D <branch>`.

## Releases

**Every release has an entry in `CHANGELOG.md`, and that entry is its release notes**: the GitHub
release page shows it. Lead with what matters most: anything a builder must do before updating,
then new features, then fixes. This is Amidala's changelog setup (`scripts/changelog.py` is the
same script, pointed at this repo).

CI's `changelog` job runs on every PR and fails if `src/version.h` names a version with no dated
entry (`python3 scripts/changelog.py check`). So a version bump brings its entry in the same PR.
Every entry is a release: there's no `## Unreleased` section (the check refuses one), so the
changelog only ever lists what shipped. Whoever bumps the version writes the entry from the PRs
since the last release (`git log --oneline vX.Y.Z..HEAD`).

To cut a release:
1. Open a PR that bumps `FIRMWARE_MAJOR`/`MINOR`/`PATCH` in `src/version.h` and adds the entry,
   newest first, in the form
   `## [X.Y.Z](https://github.com/PunderWorks/DroidCANBridge/releases/tag/vX.Y.Z) - YYYY-MM-DD`.
   Use `###` headings inside it (Before you update, Added, Changed, Fixed, Updating, ...), and give
   PR numbers.
2. Once it lands and CI on `main` passes, publish the release from that commit, with the notes
   taken from the changelog:
   ```
   gh release create vX.Y.Z --target main --title vX.Y.Z --notes-file <(python3 scripts/changelog.py notes X.Y.Z --release)
   ```
   `--release` adds the line saying CI attaches the binaries. Publishing starts `installer.yml`,
   which builds the release's `-full.bin` and `-app.bin` from the tag, attaches them, and moves the
   web installer to it.
3. Fix a typo in a published release's notes in `CHANGELOG.md` too, or the next look at the file
   disagrees with the release page.

## Hardware design (Stackup)

The electrical design is Stackup KDL — `PCB/stackup/board.kdl` and `PCB/stackup/parts.kdl` — not
KiCad schematics (there are none). Hardware work follows the `pcb-design` skill.

- Check the design with `stackup check PCB/stackup/board.kdl --locked` (CLI 0.3.0; the Cargo-locked
  copy in `ci/stackup/` is the reference version). The parts library is pinned by commit in
  `manifest.kdl`.
- After any change to the KDL, sync `PCB/DroidCANBridge.kicad_pcb` from it with the Stackup KiCad
  plugin (never edit footprint nets by hand) and commit the PCB with the KDL. Footprints record their
  `board.kdl` line, so even reordering lines needs a resync.
- Logos are KiCad `board_only` footprints; the sync leaves them alone. Mounting holes are KDL
  placements whose stock footprint already excludes itself from the BOM and position files.
- SMD parts (including the boot button) are assembled by JLCPCB; connectors, WAGO terminals and
  headers are through-hole and hand-soldered. Give every hand-soldered part `hand=#true` in
  `board.kdl`: the sync then sets its *Exclude from position files* and *Exclude from BOM*
  attributes, so the KiCad exports leave it out. Don't set those attributes by hand.
- CI (`.github/workflows/ci.yml`) runs the Stackup check and the PCB sync check on PCB changes. The
  only required check on `main` should be `CI Result`; add any new job to its `needs` list.

## Firmware

**Test coverage**
- All new logic gets unit tests in `test/`, running on the native PlatformIO environment
  (`pio test -e native`) with no hardware. Do not add test dependencies that need Arduino or
  physical hardware.
- Keep hardware-touching code (FDCAN/UART HAL wrappers) thin; put the bridging and framing logic in
  plain, hardware-agnostic code that is compiled and covered natively.
- Every bug fix gets a regression test that would have caught it.

**Build verification**
- Verify the real firmware build locally (`pio run`) before pushing. Fix a broken build before
  opening or merging a PR.
