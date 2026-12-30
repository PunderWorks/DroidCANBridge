# DroidCANBridge

<p align="center">
  <img src="PCB/assets/DroidCANBridge-v1-front.png" alt="DroidCANBridge v1.0, front: WAGO 5 V in and out terminals, the STM32 and CAN transceiver in the middle, JST-XH CAN and serial connectors along the edges, and the FTDI header along the bottom" width="49%">
  <img src="PCB/assets/DroidCANBridge-v1-rear.png" alt="DroidCANBridge v1.0, back: the PunderWorks logo, board name and version, and a QR code linking to this repository" width="49%">
</p>

<p align="center">
  <img src="PCB/assets/PCB-v1-front.JPG" alt="An assembled DroidCANBridge V1.0, front: orange-lever WAGO terminals for 5 V in and out, white JST-XH CAN and serial connectors, the TERM and 3V3/5V jumpers, the boot button and the six-pin FTDI header" width="49%">
  <img src="PCB/assets/PCB-v1-rear.JPG" alt="An assembled DroidCANBridge V1.0, back: hand-soldered through-hole joints for the connectors and headers around the PunderWorks logo, board name and QR code" width="49%">
  <br><em>Assembled V1.0 boards</em>
</p>

A very small, inexpensive CAN-to-UART bridge for droid builders: it translates CAN bus frames to a
standard UART and back, so droid components without CAN support can join a CAN network.

- **MCU:** STM32C092 (TSSOP-20), with a built-in CAN FD controller
- **CAN:** CAN FD-capable transceiver (classic CAN 2.0 in firmware for now); two 3-pin JST-XH connectors
  (1 GND, 2 CANL, 3 CANH, the PunderWorks CAN standard) for daisy-chaining, and a jumper for the 120 Ω
  termination resistor. The CAN ground wire is optional; on the board it reaches GND through a
  resettable fuse, so it can never carry a load's return current
- **UART:** 2-pin JST-XH connector (RX, TX) with a jumper that sets the logic level to 3.3 V or 5 V
- **Power:** 5 V in on a WAGO terminal (reverse-polarity protected), with a WAGO passthrough output
- **Programming:** standard 6-pin FTDI header using the STM32's built-in serial bootloader, with
  DTR auto-reset and a boot button

Status: V1.0 boards are built (above). V1.1, which adds a 20 MHz crystal for the CAN clock, is
routed and ready to order (50 x 40 mm, two layers; PunderWorks logo and a QR code to this repo on
the back). Gerbers, drills, BOM and placement
are in [`PCB/production/`](PCB/production/). Hardware is in [`PCB/`](PCB/) (see
[PCB/README.md](PCB/README.md) for requirements and design decisions), firmware in `src/`.

## Firmware

The bridge is a node on the PunderWorks CAN bus (DroneCAN, classic CAN 2.0B, 1 Mbit/s) built on
[PunderCAN](https://github.com/PunderWorks/PunderCAN)'s serial bridging. It doesn't interpret the
device's bytes: what the device sends goes to the bridge's host (normally Amidala) in
`punderworks.serial.Data` messages, and what the host sends goes to the device's RX. The host claims
the port with `punderworks.serial.Configure`, which can also change the baud rate and format, and
credit flow control keeps a slow device from being flooded.

Each bridge has:

- **A node ID** in the bridge block, **70–99**. Every bridge on a bus needs its own.
- **A profile**: what's connected, which sets the UART's starting baud rate and format.

  | Profile | Device | UART |
  |---|---|---|
  | AstroPixels | AstroPixels / AstroPixelsPlus | 9600 8N1 |
  | PSI Pro | PSI Pro Connected | 2400 8N1 (its Teeces-compatible default) |
  | Pololu Maestro | Maestro servo controller | 9600 8N1 |
  | HCR Vocalizer | Human Cyborg Relations Vocalizer (embedded) | 9600 8N1 (its Config.txt default) |
  | Custom | anything else | your choice, 1200–1,000,000 baud, 8N1/8E1/8O1/8N2 |

- **A label**: your name for it, such as `dome-front-psi`, for logs and for picking it out in
  Amidala.

The web installer sets these over the FTDI header and stores them in the settings page (the last
2 KB flash page). A bridge with no settings yet runs on node 70, Custom 9600 8N1, no label, and
reports a health warning until it is set up.

The FTDI header doubles as a status console (115200 8N1): a line every 10 s and on any key, with the
node ID, label, profile, host, CAN bus state and byte counters.

A 2 s hardware watchdog restarts the bridge if its firmware ever stops running (the bootloader runs
under it too while it is updating). After a watchdog restart the console says so, the status line
ends `reset by watchdog`, and the bridge reports a health warning to Amidala for a minute.

### Firmware updates over CAN

Once a bridge has firmware 0.2.0 or later, Amidala updates it over the bus like any other PunderWorks
board: upload the release's `droidcanbridge-<version>-app.bin` and pick the bridge. The flash holds
two programs:

| Flash | Size | What |
|---|---|---|
| `0x0800_0000` | 32 KB | CAN bootloader (`src/bootloader/`), written only by the web installer |
| `0x0800_8000` | 222 KB | The application (`src/main.cpp`), replaced by CAN updates |
| `0x0803_F800` | 2 KB | Settings page, kept by both |

The application accepts the update, leaves a note in RAM for the bootloader and resets. The
bootloader joins the bus as the same node, pulls the image from Amidala, checks it (one app
descriptor for this board and hardware, plus a CRC-32 stamped into it after the build) and starts
it. It checks the application on every boot and runs only an intact one. If an update is cut
short, the bootloader stays on the bus in maintenance mode, reporting software version 0.0, and
accepts the update again from Amidala. The FTDI header and the web installer stay the last resort.
The design is PunderCAN's ("STM32 bridge CAN bootloader" in its `docs/design.md`).

```sh
pio run                            # build the application and the bootloader (requires PlatformIO)
scripts/firmware/merge_image.py .pio/build/bootloader/firmware.bin \
    .pio/build/droidcanbridge/firmware.bin -o full.bin   # the image the installer writes
pio test -e native                 # unit and end-to-end tests, no hardware
scripts/firmware/coverage.sh       # the same with a coverage report (needs gcovr)
```

## Web installer

[`installer/`](installer/) is a web page that installs the firmware and sets a bridge's node ID,
profile and label over the FTDI header, using Web Serial (Chrome or Edge on a desktop). It talks to
the STM32's ROM bootloader (ST AN3155) at 57600 8E1: hold BOOT, click Connect, release BOOT once it
says connected. A brand-new bridge connects without the button. The page reads the saved settings
into the form, so changing a label is a connect and a save. It also shows which firmware the bridge
runs, read from the application's descriptor at a fixed place, `0x0800_80C0`, right after its
vector table (from 0.3.0; the build checks it is there).

The page writes the firmware, then the settings page. It never writes option bytes. A new chip
reaches the bootloader only while its flash is empty, so the page erases the firmware's first page
first and writes it last, after the rest of the image is written and verified. An install
interrupted at any point still leaves the chip starting in the bootloader. Once the firmware has
run, its CAN bootloader clears `nBOOT_SEL`, and from then on BOOT always reaches the ROM bootloader.

`.github/workflows/installer.yml` deploys the page to GitHub Pages with the latest release's
firmware beside it: publish a release tagged `v<version>` (the version in `src/version.h`), with
its notes from [CHANGELOG.md](CHANGELOG.md) (see "Releases" in `AGENTS.md`). Until
the first release the page can only save settings. GitHub Pages must be enabled for the repository
with "GitHub Actions" as its source.

```sh
cd installer && node --test        # installer tests, against a simulated STM32 bootloader
cd installer && npm ci && npx playwright install chromium && npx playwright test
                                   # the page in Chromium, Web Serial faked onto the same simulator
python3 -m http.server -d installer   # try the page locally (Web Serial works on localhost)
```

To flash by hand instead, hold SW_BOOT, connect the FTDI cable (DTR resets the board into the ROM
bootloader) and write the merged image (`droidcanbridge-<version>-full.bin` from a release, or
`full.bin` above) to `0x08000000` with STM32CubeProgrammer or `stm32flash`.
