# Firmware 1.5.0: display, sleep, battery and IR

This document is the desktop configuration app handoff for spec 005. The
canonical profile mapping remains in `docs/profiles.md`; this document defines
schema 2 and supersedes its schema-1 storage size. Firmware changes require a
reset to activate, including global hardware settings. Waking from sleep keeps
the already selected startup slot; it does not select a new slot from wake keys.

## Transport and capability discovery

Hold the physical Function button (matrix bit 10) during reset to enter CDC
recovery. Y also remains diagnostic in the factory defaults. Open the controller
COM port with DTR asserted and send LF-terminated ASCII commands with a decimal
request ID. Existing JSON `v:1` framing and command names are unchanged.

`INFO` reports firmware `1.5.0`, `settings_schema:2`, five profile slots and
persistent calibration. `SETTINGS STATUS` reports `schema:2`, `words:992`,
`migrated`, `generation`, `persisted`, `editing`, `ble_keys_ready`,
`ble_keys_persisted`, `saved_crc`, `edit_crc`, `active_slot`, `restart_required`.
The app must discover the schema and word count, not assume 832 words.
`migrated:true` means an older flash record was expanded in RAM and has not yet
been explicitly saved in schema 2. `persisted:true` alone does not mean migration
has been saved. `restart_required` compares LIVE and SAVED values, not schema.

The settings image is **992 little-endian uint32 words / 3968 bytes**. CRC remains
CRC-32/ISO-HDLC (`zlib.crc32(struct.pack('<992I', *words))`). Words 0..831 retain
exactly the previous calibration/profile offsets and meanings. New board-wide
settings occupy 832..991; they are not duplicated per startup slot.

## Global settings

| Word | Meaning | Allowed values / default |
| --- | --- | --- |
| 832 | OLED type | 0 None (default), 1 SSD1306, 2 SSD1315, 3 GME64128 preset, 4 GME32128 preset |
| 833 | OLED width | 128 |
| 834 | OLED height | 32 or 64; default 64 |
| 835 | OLED 7-bit I2C address | 60 (0x3C, default) or 61 (0x3D) |
| 836 | Inactivity timeout, seconds | 0 disables sleep, otherwise 1..86400; default 90 |
| 837 | Low battery threshold, mV | Above critical and no higher than 4200; default 3500 |
| 838 | Critical battery threshold, mV | At least 2800 and strictly below low; default 3300 |
| 839 | Maximum physical motor duty, percent | 0..100; default 50; zero disables motor drive |
| 840..847 | Reserved | Must be zero |
| 848..919 | IR hotkey 1 | Function + matrix bit 3 (row 0 / column 3) |
| 920..991 | IR hotkey 2 | Function + matrix bit 7 (row 1 / column 3) |

GME names are module presets, confirmed by the user to use SSD1306-compatible
commands. GME64128 requires height 64; GME32128 requires height 32. Changing the
preset in the app should set the appropriate height too. SSD1306/SSD1315 accept
either supported height. None is default and issues no OLED I2C transactions.
The configured display is initialized once at boot/wake. Initialization or data
NACK disables its task and increments an error counter; no absent display can
block diagnostics or sensor operation. I2C acknowledgement verifies command
transport, not the physical controller identity or visible pixels.

The display shows an outlined battery icon with terminal and proportional fill,
then a padded numeric percentage. Updates are paged in short I2C transactions.
Display OFF and charge-pump OFF are sent at sleep; wake initializes it again.

## IR slot layout

Offsets below are relative to 848 or 920. All integers use the normal decimal
wire representation. Hex in the UI is a presentation choice.

| Relative word | Meaning | Validation / default |
| --- | --- | --- |
| 0 | Protocol | 0 disabled, 1 Samsung32, 2 NEC32, 3 raw envelope |
| 1 | 32-bit display code | Any uint32; transmitted MSB first for Samsung32/NEC32 |
| 2 | Full-frame repetitions | 1..4; default 1 |
| 3 | Gap between completed frames, ms | 20..500; default 45 |
| 4 | Raw pulse count | 0 for protocols 0..2; odd 1..63 for raw |
| 5 | Carrier frequency, Hz | 30000..56000; default 38000 |
| 6..7 | Reserved | Zero |
| 8..71 | Up to 64 raw duration words, microseconds | Used entries 100..20000; unused entries zero |

A raw envelope starts with a carrier mark, alternates space/mark, and ends with
a mark. Total active-frame envelope duration must be at most 200000 us. The
maximum supported raw length is 63 entries; the final allocated word is always
zero. Repeat gaps are separate from the raw envelope. The transmitter has a
5-second safety timeout, a one-second trigger rate limit and no queued jobs.

Samsung32 uses a 4500/4500 us header, 560 us bit marks, 560/1690 us zero/one
spaces, and a final 560 us mark. NEC32 uses a 9000/4500 us header with the same
bit envelope. These are legacy MSB-first display codes, not automatically
assembled LSB-first address/command pairs; convert imported remote databases
accordingly. Repetitions send complete frames, not protocol-specific repeat
shortcuts. Carrier duty is about one-third, generated with TIM16 and DMA on PD0;
TIM17 times the envelope. Neither timer is shared with the haptic/LED waveform.

Slot 1 defaults to Samsung32 power toggle `0xE0E040BF`; slot 2 defaults disabled.
Physical wiring labels have changed historically: the authoritative hotkeys are
**bits 3 and 7**, as explicitly specified in spec 005. A configured chord is
consumed from normal HID button/gyro processing while held, and fires once per
press; release the chord to rearm. Earlier presses before completing a chord
cannot be undone. Diagnostic reports retain raw buttons. STOP, disconnect motor
shutdown, and settings SAVE also stop an in-progress IR transmission. There is
no IR receiver/learning feature and no remote-transmit CDC command in this MVP.

## Sleep and wake behavior

Sleep is enabled on battery only, as confirmed by the user. BQ24075 PGOOD detects external USB power and inhibits sleep, including diagnostic mode and USB HID. Enumeration alone is not used because
this board has no dedicated USB VBUS pin and mounted state can be stale after
unplugging. The
inactivity detector considers debounced/held buttons, scroll press, optical
movement, wheel movement, analog changes or a deflected joystick, pressure
changes and IMU motion. Small ADC/IMU noise is ignored. The timer measures input
inactivity, so an already idle unit can sleep shortly after USB is unplugged.

Before sleep, firmware disconnects BLE and stops advertising, cancels motor/IR
activity, writes all LEDs black, pulls PB15 low to disconnect the potentiometer
ground, disables ADC, and puts an initialized OLED into display-off mode. The
IMU gyro is powered down; its accelerometer runs low-power 50 Hz wake-on-motion
with about 62.5 mg thresholds on all axes and latched active-high INT1 on PC1.
Any axis can wake. If IMU setup fails or the sensor is absent, button/USB wake
remains enabled. `motion_wake_ready` records whether the last setup succeeded.

All matrix rows are held low with open-drain outputs; pulled-up columns PC4,
PC5, PB2 and PB10 use falling-edge EXTI. Thus any matrix button wakes without
floating inputs. PGOOD falling on PB7 wakes on USB power insertion. CPU1 enters
STOP2 using STM32WB's semaphore-coordinated power hooks. Internal CPU2/RTC
interrupts may wake the core briefly without ending logical sleep. Clock restore
reestablishes HSE/64 MHz PLL and the 48 MHz USB/ADC PLL before interrupts resume.

Wake restores analog supply and ADC calibration, restarts sensor initialization,
OLED and matrix scanning, and resumes BLE advertising/reconnection using the
same profile identity and keys. Startup motor pulses do not repeat on wake.
A button used to wake may subsequently act as a normal mapped button. Function
is diagnostic recovery only at reset/power-on, not as a mode switch at wake.
The firmware does not cut battery power, shut down the motor driver's supply,
or claim a particular sleep current. Optical/magnetic sensor and regulator
quiescent consumption remain board-level constraints.

## Battery LED priority and motor behavior

When external USB power is absent and valid battery voltage is below low or
critical, all LEDs turn off except D-pad: orange for low, red for critical,
blinking at 2 Hz (250 ms on / 250 ms off), peak channel 128/255. Critical takes
priority. Threshold comparisons are strictly below. This is indication only,
not an electrical battery cutoff.

While charging (`PGOOD=0`, `CHG=0`, `nCE=0`) outside USB HID mode, the LEDs form
a 12-step gauge. Level is `floor(percent*12/100)`. Y, X, B, A are filled bottom
to top, three units each: red empty, orange one unit, yellow two units, green
three units. Other LEDs are off. RGB values are red 0x800000, orange 0x804000,
yellow 0x808000, green 0x008000. Full charge reported by CHG inactive returns to
profile colours. USB HID retains its profile colours while charging. Battery
percentage uses the existing hard-coded voltage curve, shared with BLE/OLED.

Every motor intensity is scaled as `floor(requested_percent * cap / 100)`.
Existing `HAPTIC L|R duration_ms [intensity_percent]` syntax is unchanged:
1..2000 ms, 1..100% requested intensity, default request 10%. With cap 50 this
means 5% physical duty. Diagnostic `haptic` values now report the scaled physical
duty, and `haptic_ccr` remains the actual timer compare. A successful command
with cap zero intentionally produces no motion.

Startup now requests full capped intensity left for 250 ms, both off for
250 ms, then right for 250 ms. Fault/STOP/disconnect cancels the sequence. No
host connection is required for startup; manual commands still require the
active diagnostic connection. Fault protection is unchanged.

## Save, export, import and migration workflow

1. Read INFO and STATUS; require schema 2 and words 992.
2. Read SAVED in chunks of 1..16 words with `SETTINGS GET SAVED offset count`.
3. Begin with `SETTINGS BEGIN`; write changes using `SETTINGS SET index value`.
4. Run `SETTINGS VALIDATE`; show `bad_word` and keep edits if rejected.
5. Read EDIT back and compute CRC across **all 992 words**.
6. Issue `SETTINGS SAVE decimal_crc`. This stops motors/IR, validates, writes
   the inactive flash bank, verifies it, and commits last. Confirm STATUS.
7. Reset with the desired startup selector; read LIVE in recovery to verify.

ABORT cancels staging; disconnect also discards staging. DEFAULTS changes the
staged full image only, including the new globals; it does not save or change
Bluetooth private keys. CAPTURE_STRAIN retains its previous offsets/behavior.
Unknown/reserved nonzero fields, unsupported geometry, inverted battery
thresholds and excessive IR durations are rejected before flash erase.

Schema-1 flash records migrate in RAM: preserve all original 832 words and
private Bluetooth keys, and append the new defaults. An explicit SAVE persists
schema 2 even if no value changed; there are no write-on-boot changes. Later
identical saves are still no-ops. The 32 KiB reservation and private key offset
remain unchanged: 24-byte header, 3968-byte payload, key record at bank offset
4096, final commit at bank end. Older firmware cannot read schema 2; retain an
export before downgrading. Private keys never appear in the settings export.

For importing an older desktop export: start from schema-2 defaults or the
current schema-2 image, copy only the known 832 legacy words, then validate the
whole result. Do not copy a legacy CRC or fill new fields with arbitrary zeros.
Export files should include schema, word count, words and CRC. Never silently
truncate an unknown future schema. Ordinary image-page updates preserve banks;
mass erase destroys settings and private keys.

## Additional diagnostic report fields

| Field | Meaning |
| --- | --- |
| power_state | 0 active, 1 preparing sleep, 2 logically asleep |
| idle_ms | Last sampled input inactivity duration; not elapsed wall time across STOP |
| sleep_count / wake_count | RAM counters since boot |
| wake_reason | Bitmask: 1 matrix button, 2 IMU motion, 4 USB power |
| motion_wake_ready | Last IMU wake-on-motion configuration succeeded |
| oled_active / oled_errors | Optional display task health / failures since boot |
| ir_ready / ir_busy | DMA/timer setup ready / packet or repeat sequence active |
| ir_frames / ir_errors | Completed frames / safety or DMA failures since boot |

CDC report JSON can now be up to 2047 bytes before LF; allow a receive buffer
of at least 2048 bytes plus framing headroom. Unknown new JSON keys should be
ignored. Report cadence and request/reply multiplexing are unchanged. USB BLE
status HID remains report ID4 with eight bytes; firmware version bytes now say
1,5,0. Its descriptor and HID revision 0400 remain unchanged to preserve host
caches. Gamepad/mouse/keyboard layouts and BLE identities are unchanged when
profile name/layout are unchanged.

## Acceptance and references

Host tests cover migration/torn saves, settings validation, activity noise and
wraparound, motor timing/cap, LED thresholds/gauge, OLED framebuffer and IR
packet encoding. Actual display illumination, carrier timing, TV response,
sleep current and motion/button wake require bench tests; follow the current
results in `docs/validation.md` and checklist in `docs/bringup.md`.

- TDK ICM-42670-P DS-000451: https://cdn-shop.adafruit.com/product-files/5787/DS-000451-ICM-42670-P-v1.0.pdf
- Solomon SSD1315 commands: https://dl.espressif.com/dl/schematics/SSD1315.pdf
- STM32WB power coordination: bundled Core/Src/stm32_lpm_if.c and ST AN5289.
- Samsung timing reference: https://github.com/Arduino-IRremote/Arduino-IRremote/blob/master/src/ir_Samsung.hpp
