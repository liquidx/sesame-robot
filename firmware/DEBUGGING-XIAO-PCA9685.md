# Debugging Log: XIAO ESP32-C6 + PCA9685 + SSD1306

Log of the bring-up problems on the `xiao-esp32c6-pca9685` build, the hypotheses
tested, and what each test showed. Started 2026-12-20.

**Status: open.** The I2C bus works and the OLED answers reliably. The PCA9685
(0x40) does not answer yet. Servo power also can't handle all 8 servos at once.

## Hardware setup

| Part | Connection |
|---|---|
| MCU | Seeed XIAO ESP32-C6 |
| I2C SDA | D1 (GPIO1) |
| I2C SCL | D2 (GPIO2) |
| OLED | SSD1306 128x64, address 0x3C |
| Servo driver | PCA9685 breakout, address 0x40 (no address jumpers) |
| Servos | 8 servos on PCA9685 channels 0-7 |
| Power | External supply for the servos (PCA9685 `V+`); XIAO on USB while debugging |

The core's pin map (`variants/XIAO_ESP32C6/pins_arduino.h`, esp32 core 4.0.0)
confirms D1 = GPIO1 and D2 = GPIO2. The XIAO's default I2C pins are D4/D5
(GPIO22/23); this build doesn't use them.

## Symptoms

1. At boot, neither the OLED nor the PCA9685 is detected:
   ```
   OLED not found on I2C bus - running without a display.
   PCA9685 not found on I2C bus - check SDA/SCL wiring and address.
   ```
2. About 1 boot in 10 detected something on the bus. The OLED sometimes showed garbage.
3. Once detection worked, only one servo moved from the main firmware.
4. With the motor tester, each servo moved on its own, but `all,<angle>` (all 8 at once) failed.

## Hypotheses and results

| # | Hypothesis | Test | Result | Status |
|---|---|---|---|---|
| H1 | Firmware I2C code is wrong (pins, addresses) | Code review of `Wire.begin(1, 2)`, 0x3C, 0x40 against the pin map | Code correct | Ruled out |
| H2 | Power-up order: the boards are on the external supply, the XIAO boots on USB first and probes an unpowered bus | Turn external power on, then press reset | Detection worked | **Confirmed (partly).** Firmware now retries detection at boot (see Changes). |
| H3 | Servos plugged into the wrong channels (firmware drives 0-7 only) | Motor tester, one servo at a time | Every servo moves on its own channel | Ruled out |
| H4 | Servo supply can't deliver the combined current of 8 servos | `all,90` in motor tester | All-at-once fails, one at a time works | **Likely.** Supply not yet replaced or measured under load. |
| H5 | Slave holding SDA low after an ESP32 reset mid-transfer (stuck bus) | Bus-clear plus line-level logging in main firmware | `idle SDA=1 SCL=1`: no line held low | Ruled out for these boots (bus-clear kept as a safeguard) |
| H6 | SDA disconnected or missing its pull-up | Main firmware pull-down test: `ext pull-up SDA=0 SCL=1` | Continuity D1 to OLED SDA and PCA SDA: **OK**. D1 and D2 both 3.2V to GND on a multimeter | Not the cause, see H7/H8 |
| H7 | SDA pull-up too weak | Added 4.7k (measures 2.3k in circuit) from 3V3 to D1; main firmware still reported `ext pull-up SDA=0` | The pull-up was present, so the firmware reading was misleading | Ruled out |
| H8 | GPIO1 damaged (e.g. from 5V on the bus) | `pin-probe` sketch; then `i2c-bus-doctor` | pin-probe: D1 read 1.8V / `d=0` with pull-down. **i2c-bus-doctor on the same pins: SDA and SCL properly pulled up, OLED answered 50/50** | **Ruled out:** the bus works on GPIO1 |
| H9 | The main firmware's bring-up code (stopping and restarting the I2C driver on every retry, 50 µs settle) misreports lines or breaks detection | Compare main firmware against i2c-bus-doctor on the same hardware | Doctor finds the OLED; main firmware didn't in earlier runs | **Open.** Main firmware changed to match the doctor; not yet re-tested. |
| H10 | PCA9685 not powered or not on the bus (VCC at 0V, GND not shared, its SDA/SCL miswired) | i2c-bus-doctor | 0x40 never answers while 0x3C answers 100% | **Open: current main problem** |

### Notes on misleading readings

- **Multimeter vs. load:** a multimeter draws almost no current, so a weak or
  marginal line can still read 3.2V. The internal pull-down test applies a load,
  but its readings disagreed between sketches (see the next point), so don't
  rely on any single pull-up reading.
- **Inconsistent pull-down readings on GPIO1:** the main firmware (50 µs
  settle) and `pin-probe` read SDA low with the pull-down on. The
  `i2c-bus-doctor` (2 ms settle) read it high, and I2C worked. Unexplained. The
  timing, or something to do with GPIO1 being a low-power / 32 kHz crystal pin
  on the C6, are possible causes. Treat a working I2C scan as the ground truth.
- **`idle SDA=1 SCL=1` in early logs** was read with the internal pull-ups on, so
  it only ruled out a line held low. It didn't show whether external pull-ups
  were present.

## Raw results

### Main firmware, after the boot-retry change (before the H9 fix)
```
I2C: OLED missing, PCA9685 missing | idle SDA=1 SCL=1 | ext pull-up SDA=0 SCL=1 | begin=ok (no external pull-up: ...) - retrying...
I2C: OLED NOT found, PCA9685 NOT found after 41 attempt(s), 8017 ms.
```
This stayed the same with the 4.7k pull-up added to D1.

### pin-probe (4.7k pull-up on D1 fitted)
```
pin               | no-pull        | pull-down      | pull-up
D0/GPIO0          | 1813 mV (d=0) |   20 mV (d=0) | 3108 mV (d=1) |
D1/GPIO1 (SDA)    | 3169 mV (d=1) | 1802 mV (d=0) | 3074 mV (d=1) |
D2/GPIO2 (SCL)    | 3266 mV (d=1) | 3268 mV (d=1) | 3278 mV (d=1) |
```

### i2c-bus-doctor (SDA still on D1)
```
=== SDA=GPIO1 SCL=GPIO2 @ 100000 Hz ===
  SDA (GPIO1): no-pull=1  with-pulldown=1  with-pullup=1  -> OK (pulled up)
  SCL (GPIO2): no-pull=1  with-pulldown=1  with-pullup=1  -> OK (pulled up)
  0x3C answered 50/50 (100%)  SSD1306 OLED

=== SDA=GPIO22 SCL=GPIO2 @ 100000 Hz ===        (nothing wired to GPIO22: expected failure)
  SDA (GPIO22): no-pull=0  with-pulldown=0  with-pullup=1  -> NO EXTERNAL PULL-UP
  No devices answered.
```

## Changes made

| File | Change |
|---|---|
| `sesame-firmware-main/sesame-firmware-main.ino` | `detectI2CDevices()` at boot: probes both devices every 200 ms for up to 8 s. Restarts the I2C driver and clears a stuck bus (9 SCL clocks plus STOP) about once a second if nothing answers. Logs line levels and the pull-up check. 2 ms settle time, matching the bus doctor. |
| `sesame-firmware-main/sketch.yaml` | Default FQBN with **Huge APP** partition (3MB app, no OTA). Flash use went from 97% to 40%. |
| `debugging-firmware/sesame-motor-tester` | Waits for the PCA9685 at boot. After each command (and 500 ms after `all`) it checks the PCA9685's MODE1 register. If the chip reset (SLEEP bit set) or stopped answering, which means a brownout, it says so and re-initialises the chip. |
| `debugging-firmware/i2c-bus-doctor` (new) | Line and pull-up check, 50x scan with per-address hit rate. Commands: `s` swaps SDA/SCL, `f` toggles 100k/10k, `p<sda>,<scl>` sets the GPIOs. |
| `debugging-firmware/pin-probe` (new) | Reads D0/D1/D2 (digital and mV) with no pull, pull-down and pull-up. No I2C. |
| `README.md` | arduino-cli setup, compile, upload and monitor instructions. |

## Next steps

1. **PCA9685 (H10):** with the external supply on, measure on the PCA9685 board:
   - VCC to GND should be **3.3V** (logic power; `V+` only powers the servos). **5V here also puts 5V on the I2C lines through the board's pull-ups.**
   - PCA9685 GND to XIAO GND continuity.
   - Its SDA/SCL pins go to the same nets as the OLED's SDA/SCL, not swapped.
   - Unplug the PCA9685 and confirm the OLED is still found. If the OLED only
     disappears when the PCA9685 is connected, the PCA9685 is loading the bus
     (most likely it's unpowered).
2. **Main firmware (H9):** flash the updated main firmware with the same hardware
   that the bus doctor passed on. It should report `OLED found`. If it doesn't,
   the remaining difference is in the firmware.
3. **Servo power (H4):** use a supply rated at 5A or more at 5-6V for `V+`, with
   thick, short wires to the screw terminal and a 470-1000µF capacitor in the
   board's capacitor footprint. Re-test `all,90` and watch for the motor tester's
   `!! PCA9685 was reset` brownout message.

## Useful commands

From `firmware/` (see README for setup):
```bash
arduino-cli board list
arduino-cli upload --fqbn esp32:esp32:XIAO_ESP32C6 -p <port> debugging-firmware/i2c-bus-doctor
arduino-cli upload --fqbn esp32:esp32:XIAO_ESP32C6 -p <port> debugging-firmware/pin-probe
arduino-cli upload --fqbn esp32:esp32:XIAO_ESP32C6 -p <port> debugging-firmware/sesame-motor-tester
(cd sesame-firmware-main && arduino-cli upload -p <port> .)
arduino-cli monitor -p <port>
```
