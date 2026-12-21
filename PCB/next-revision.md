# DroidCANBridge — recommendations for the next board revision

Changes found while bringing up the firmware. None of them blocks V1.0. Each one says what was
found, why it matters, and what to do about it. When one is taken up, decide it in
[README.md](README.md) (Decisions) and remove it from here.

## 1. Add a crystal for the CAN bit clock

**Found (2026-12-21, firmware bring-up).** The only clock on V1.0 is the STM32C092's internal HSI48
RC oscillator, which clocks both the CPU and FDCAN. Its accuracy (DS14720 Rev 2, Table 41):

| Condition | Range |
|---|---|
| Factory trim, VDD = 3.0 V, 30 °C | 47.92–48.40 MHz (−0.17 % to +0.83 %) |
| Drift, 0–85 °C | ±1 % on top of that |
| Drift, −40–125 °C | −2.5 % to +2 % |

**Why it matters.** The PunderWorks bus runs at 1 Mbit/s with an 80 % sample point (PunderCAN
`docs/design.md`, "Bit timing"). The bridge's closest setting from 48 MHz is prescaler 2,
1 + 18 + 5 = 24 time quanta, SJW 4 (79.2 %). A CAN node with that timing tolerates about 0.81 %
clock error, assuming every node is off by the same amount:

- SJW / (20 × bit) = 4 / 480 = 0.83 %
- min(PS1, PS2) / (2 × (13 × bit − PS2)) = 5 / (2 × 307) = 0.81 %

Amidala and the other ESP32 boards run from crystals (≈ 0 % error), so the bridge alone can be
off by about twice that, ≈ 1.6 %, before frames start failing. The factory trim alone is within
that, so a bench board at room temperature will work. The worst-case part in a warm droid dome
(+0.83 % trim, +1 % drift = +1.83 %) is not. Every 1 Mbit/s timing near 80 % from 48 MHz gives
the same ≈ 0.8 %, so firmware can't buy more margin without leaving the bus's sample point.

**Recommendation.** Add an HSE crystal on PC14-OSCX_IN (pad 2) and PC15-OSCX_OUT (pad 3), both
spare on V1.0. On packages under 48 pins the HSE oscillator uses these pins (RM0490 §8.3.14;
HSE range 4–48 MHz, DS14720 Table 39). They are shared with the LSE, which this board doesn't use.

- **Frequency: 20 MHz or 40 MHz**, so the bit takes 20 time quanta: 1 + 15 + 4 (exactly 80 %,
  SJW 3), the same as Amidala's `punderworksTiming()`. 20 MHz uses prescaler 1, 40 MHz
  prescaler 2. A 48 MHz crystal keeps today's 79.2 % timing and only removes the drift.
- Tolerance plus stability of ±30 ppm or better; any common 3225 fundamental-mode crystal is
  far inside the CAN budget.
- Load capacitors sized from the crystal's CL and the board's stray capacitance; place crystal
  and capacitors as close to pads 2–3 as possible (DS14720, text above Table 39).
- Firmware: select HSE for SYSCLK and the FDCAN kernel clock, and change the timing in
  `src/core/can_timing.h`. Fall back to HSI48 if the HSE fails to start, so a board with a
  missing or bad crystal still runs.

**Until then (V1.0):** check CAN on the bench at the temperatures the droid sees (bench checklist
step 6). If a board misbehaves only when warm, suspect the clock first.
