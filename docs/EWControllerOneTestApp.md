# EW Controller One Windows Test Application - implementation specification

Implement a complete Windows x64 wxWidgets application for the Controller One
bring-up firmware described here. This is an implementation-ready contract for
Codex, not a request to alter the firmware protocol. Build the app in its own
repository/directory, with C++20 and CMake. Provide source, repeatable build,
automated tests, a simulator mode, and a runnable Release package.

## Scope and platform

- Windows 10/11 x64, Visual Studio 2022 C++ toolchain, CMake 3.24+.
- Native wxWidgets desktop UI with exactly three wxNotebook tabs in this order:
  **Upload Firmware**, **Calibrations**, **Test**. Default to Test.
- Connect to the controller through a selectable CDC COM port. Read sensor
  telemetry, calibrate strain, and command left/right haptics.
- Upload the CPU1 firmware through an external STM32CubeProgrammer CLI and
  ST-LINK/SWD. The diagnostic COM protocol does not upload firmware, implement
  DFU, reset into a bootloader or restore stored calibration coefficients.
- No BLE/HID, OLED or IR controls: this firmware does not implement them.

## Dependencies and project structure

Use CMake FetchContent for source libraries. Baseline wxWidgets v3.2.8 and
nlohmann/json v3.12.0 from their official repositories; resolve/pin immutable
commits during implementation and record licenses. Do not track build trees or
fetched sources. Allow FETCHCONTENT_SOURCE_DIR_* overrides for offline builds.
Disable dependency examples/tests and use static wxWidgets libraries for a
simple package. Link required wx base/core controls and Win32 setupapi libraries.
Use Windows SDK APIs for serial transport and COM discovery; no serial library
is required. A fetched test framework is optional; if used, pin its revision.
Use Windows BCrypt for SHA-256 file identification rather than another library.

Keep UI, models and transport separate, for example:

- src/app: wxApp, main frame, lifecycle and preferences.
- src/ui: connection bar, three tab panels, reusable status/scales/plots.
- src/protocol: line decoder, strict typed JSON validation, commands and IDs.
- src/device: DeviceSession and immutable TelemetrySnapshot.
- src/serial: serial interface, Win32 implementation and fake implementation.
- src/flash: validated firmware selection and CLI process runner.
- src/simulator: deterministic telemetry/fault injection with the same session API.
- tests: parser, session, calibration conversions, flash arguments and simulator.

Provide CMakePresets for Debug/Release, BUILD_TESTING, and a package target.
Document clean commands (configure, build, ctest, package) in README. No installed
wxWidgets requirement and no absolute developer-specific paths. FetchContent
failures should identify the dependency and permit an offline source override.
The CubeProgrammer executable is a separately installed vendor tool, not a
FetchContent dependency. Let the user locate it; do not silently install it.

## Main window and visual design

Use native wx controls and sizers, Segoe UI/system font, a restrained light
background, white grouped panels, dark charcoal text and one blue accent.
8-DIP spacing unit, 16-DIP panel padding, 24-DIP outer margins, subtle separators,
consistent value alignment and units. Status uses both a text label and a colored
indicator, with accessible contrast. Avoid decorative gradients, oversized
headings and gratuitous animation. Honor Windows scaling at 100/150/200%, high
contrast, keyboard navigation and system focus cues. Use FromDIP everywhere.

Default client size 1280x900 logical pixels, minimum 1040x720. At the default size
all Test groups should be visible in one dashboard. At smaller sizes use a
wxScrolledWindow rather than clipping controls. UI resizing must preserve the
connection bar, fault status and Stop All button.

A persistent top connection bar sits above the notebook:

- Product name at left; COM dropdown showing friendly name, COM number and UID;
  Refresh, Connect/Disconnect; connection state and firmware/protocol version.
- Show all serial ports with likely Controller One devices highlighted. VID/PID
  alone must not authorize commands: validate INFO board/protocol first.
- Battery voltage at top right, formatted e.g. 4.10 V with Charging / Power good /
  No input / Unknown text. Never invent a state-of-charge percentage.
- Clearly marked Simulator state when active. Never auto-select a real port or
  real programmer while in simulator mode.

A bottom status bar shows report rate, last-frame age, dropped/error counters
and short action messages. Keep an expandable bounded diagnostic log; it may
be within Test and must not add a fourth notebook tab. A red Stop All control
is accessible from all tabs. Disable unavailable actions with a reason.

## Connection implementation

Enumerate COM ports with SetupAPI, obtain PortName rather than extracting it
from a localized friendly string, and include USB serial/VID/PID where available.
Open the Win32 device path with the extended COM prefix so COM10+ works. Configure
115200/8N1, disable flow control, assert DTR and use overlapped read/write on a
worker thread. Handle partial writes, cancellation via CancelIoEx and bounded
shutdown. COM errors must close the handle once and clear pending requests.
Post immutable events to wx main thread; never access wx widgets from workers.

Session states: Disconnected, Opening, Handshaking, Connected, Stale, Closing,
Error. Handshake INFO must identify board EWControllerOne and protocol 1 before
sending REPORT 50. Use the exact protocol below. One request in flight with a
one-second timeout; continue draining reports while waiting. Coalesce UI updates
on a 30 Hz wxTimer; do not queue every sample as an unbounded UI event.

Mark telemetry stale if no valid report arrives for max(500 ms, 3*interval).
Invalid sensor flags are per-sensor and independent of link freshness. Disable
haptics/calibration during stale/invalid sessions. Send STOP on normal disconnect
and app close, wait at most 250 ms, then drop DTR and close even if no reply.
On a command timeout, show unknown outcome; never replay HAPTIC or calibration.
Automatic reconnect is optional and must be an explicit user setting, using the
same USB serial where possible, fresh handshake, new parser and motion baseline.
Never replay a pending actuator request on reconnect. Closing the app cancels
workers and joins them without a UI hang.

## Complete firmware communication contract

### Transport and session

One TinyUSB CDC ACM interface on full-speed USB; Windows inbox `usbser` driver.
Development VID:PID `CAFE:4011`, product "Controller One Bring-up", manufacturer
"EIKONAL.WORKS", serial = three STM32 UID words as 24 uppercase hexadecimal
digits. These IDs are development placeholders; obtain assigned IDs before
distribution. VID/PID are overridable build definitions `EW_USB_VID/EW_USB_PID`.

Open COM using 115200 baud, 8 data bits, no parity, 1 stop bit, no hardware or
software flow control. Assert DTR. Firmware ignores baud for USB throughput.
Keep DTR asserted for the session; deassertion stops motors and clears queued
application frames/partial commands. A USB packet already in flight may still
arrive, so clear the host input/parser on reconnect. Suspend and unmount stop
motors too. A changed COM number is possible; prefer reconnect by USB serial.

Host writes ASCII command lines, device writes UTF-8/ASCII JSON objects, one
per LF. USB packet boundaries have no relation to line boundaries. Commands
accept LF or CRLF; CR anywhere else is invalid. Allow leading/trailing/repeated
spaces, but no tabs or control bytes. Maximum command text length is 95 bytes
excluding CRLF. Invalid/overlong lines are discarded through LF and generate
one `line_invalid` reply. Empty lines generate `syntax`. Device output fits in
1535 bytes including LF; the host should allow 2048 bytes per line and discard
through LF on overflow. Reject malformed JSON without losing later valid lines.

On connect: clear buffers, assert DTR, send `1 INFO`, verify board and `v=1`,
then `2 REPORT 50`. Do not enable actuators before a successful handshake.
Maintain one outstanding request. IDs are decimal uint32 (0..4294967295), echoed
without deduplication; host should use nonzero monotonically incrementing IDs.
Match both message type and id; reports are unsolicited. Use a 1 s reply timeout.
On timeout, report the outcome as unknown. Do not automatically retry HAPTIC,
TARE or CAL, since the action may already have executed. PING/INFO/REPORT/STOP
can be retried with a fresh id. Send STOP before a normal disconnect.

Default reporting interval is 50 ms, configurable to 20..1000 ms, or 0 to stop.
Settings persist across COM reopen but reset on MCU reboot; always set the
interval during handshake. Sampling continues when reports or COM are off.
Telemetry can be dropped under output backpressure; replies and reports never
interleave within a line. Faults/unavailable sensors do not suppress reports.

### Commands

| Command after `<id> ` | Response / effect |
| --- | --- |
| `PING` | Generic success reply |
| `INFO` | `info` object described below |
| `REPORT <ms>` | Set 0 or 20..1000 ms, generic reply |
| `HAPTIC L <ms>` | Left PB14, fixed 10%, duration 1..2000 ms |
| `HAPTIC R <ms>` | Right PB13, fixed 10%, duration 1..2000 ms |
| `STOP` | Stop both motors immediately when command is processed |
| `STRAIN TARE` | Use current 32-sample mean as zero, clear previous scale |
| `STRAIN CAL <known_mN>` | Known force 1..100000 mN; derive signed scale from tare |

Tokens are case-sensitive. Numeric arguments are unsigned decimal digits only:
no signs, decimal points, exponent syntax or hexadecimal. Extra tokens fail.
Repeated HAPTIC on one side restarts its deadline; other side remains independent.
HAPTIC may fail when disconnected, suspended, faulted, timer unavailable or
duration invalid. No command exposes arbitrary PWM, charger current, memory,
raw register writes, bootloader entry or persistent flash writes.

Examples (every displayed line ends in LF):

```text
10 PING
11 HAPTIC L 250
12 STRAIN TARE
13 STRAIN CAL 1000
```

```json
{"type":"reply","v":1,"id":10,"ok":true,"result":"ok"}
{"type":"reply","v":1,"id":11,"ok":true,"result":"ok"}
```

Generic failure has `ok:false` and one of these `result` strings:

| Result | Meaning |
| --- | --- |
| `line_invalid` | Non-ASCII/control byte, misplaced CR or overlength; id=0 |
| `syntax` | Missing id/verb, invalid/overflowing id, or excessive tokens; id=0 |
| `command_or_range` | Unknown verb/shape, malformed argument or REPORT range; valid id echoed |
| `motor_unavailable_or_range` | HAPTIC parsed but unavailable or duration outside 1..2000 |
| `calibration_unavailable` | Invalid ADC/window/tare/span/rails or force outside 1..100000 |

INFO example:

```json
{"type":"info","v":1,"id":1,"ok":true,"firmware":"1.0.0","board":"EWControllerOne","report_ms":50,"sysclk_hz":64000000,"calibration_persistent":false}
```

### Report schema

Reports contain all fields below. JSON booleans are used for `ok` and
`calibration_persistent`; diagnostic flags in reports are numeric **0 or 1**.
All other report numbers are integers. Unknown additional fields must be ignored
within v1; unknown protocol versions must disable actuation.

| Field | Type / meaning |
| --- | --- |
| `type`, `v` | `"report"`, `1` |
| `seq` | uint32, increments for each generated report, wraps; reset on MCU boot |
| `ms` | uint32 uptime milliseconds at start of loop, wraps after ~49.7 days |
| `dropped` | uint32 reports skipped because an application frame was pending; not a USB packet-loss counter |
| `buttons` | uint16 pressed mask, bit=row*4+column |
| `matrix_ghost` | 0/1, ambiguous rectangle in raw scan |
| `adc_valid` | 0/1, latest entire ADC acquisition succeeded |
| `battery_raw` | uint12 raw battery-divider conversion |
| `battery_mv` | uint16 estimated battery millivolts |
| `vdda_mv` | uint16 VREFINT-derived ADC reference millivolts |
| `bq` | Five 0/1 values: `[EN1, EN2, nCE, PGOOD_n, CHG_n]` |
| `imu_valid` | 0/1, initialized IMU and latest sample healthy |
| `imu_id` | uint8 WHO_AM_I; expected decimal 103 (0x67) |
| `imu_address` | uint8 7-bit detected address: decimal 104 or 105 (0x68/0x69) |
| `imu_errors` | uint32 failed IMU transactions/identification/staleness events |
| `imu_int` | `[INT1, INT2]` raw pin levels sampled before data-ready clear |
| `accel` | Three int16 raw `[x,y,z]`; divide by 16384 for g |
| `gyro` | Three int16 raw `[x,y,z]`; divide by 131.072 for degrees/s |
| `temp_raw` | int16; degrees C = 25 + raw/128 |
| `led_ok` | 0/1, last LED DMA start status, not physical light detection |
| `analog` | Four uint12 raw `[joystick_x, joystick_y, left_analog, right_analog]` |
| `haptic` | Two uint8 current commanded duties percent `[left,right]` (0 or 10) |
| `fault_n` | DRV8833 raw active-low fault level |
| `scroll_valid` | 0/1, latest MT6701 read succeeded |
| `scroll_angle` | uint14; degrees = raw*360/16384, wraps |
| `scroll_push_n` | Raw PC13 level, active low |
| `scroll_pressed` | Debounced 0/1, pressed=1 |
| `scroll_errors` | uint32 failed scroll transactions |
| `strain_raw` | uint12, 32-sample rolling mean (partial mean before ready) |
| `strain_ready` | 0/1, 32 consecutive successful ADC acquisitions collected |
| `strain_tared` | 0/1, a successful RAM tare exists |
| `strain_calibrated` | 0/1, a successful RAM force calibration exists |
| `strain_zero` | int32 tare ADC count |
| `strain_scale_un` | int32 signed micro-newtons per ADC count |
| `strain_mn` | int32 force mN, integer truncation toward zero; 0 before calibration |
| `paw_valid` | 0/1, PAW ID verified for the latest read sequence |
| `paw_id` | Two uint8 IDs, expected `[48, 208..223]` |
| `paw_motion_n` | Raw PB0 active-low motion signal |
| `paw_status` | uint8 raw status; family-derived bit7 motion, bits4/3 Y/X overflow |
| `paw_quality` | uint8 image quality; no universal pass/fail threshold |
| `paw_delta` | Two int8 values from the most recent ~5 ms sample; not accumulated per report |
| `paw_total` | Two uint32 modulo counters accumulating signed X/Y motion since boot |
| `paw_errors` | uint32 ID verification failures |
| `paw_overflows` | uint32 samples with either overflow flag; underlying motion may have been lost |

Invalid sensor values retain their last numeric data (or boot zero). Display
invalid/stale instead of treating retained values as current. Battery/analog
and strain require `adc_valid`; calibrated force additionally requires
`strain_ready && strain_calibrated`. GPIO status remains independently useful.
Report snapshots combine sensors sampled at different moments in the loop.

Compute trackball travel from differences of `paw_total`, not by adding
`paw_delta`. For each axis, `d=(new-old) mod 2^32`; if `d>=2^31`, subtract 2^32.
This supports negative travel and dropped reports. Reset the baseline on
reconnect, detected MCU reboot, or recovery from `paw_valid=0`. Uptime and seq
can wrap, so use modulo arithmetic and host arrival times for freshness.

### Calibration procedure

Allow the bridge to settle, wait for `adc_valid && strain_ready`, remove load,
send TARE, and wait for its successful reply. Tare invalidates the old scale.
Apply a known force, wait for at least one full window (~320 ms), then send CAL
with force in mN. For a known mass in grams the app may calculate
`round(grams * 9.80665)` mN, showing the assumed standard gravity to the user.
Require a new full window after ADC failure. The firmware rejects rail means
and spans smaller than eight counts. Calibration works with increasing or
decreasing raw counts. Display both raw and force so noise/rail problems remain
visible. All calibration is lost at reset; the host may save a record but v1
has no command to restore arbitrary coefficients.

## Test tab: one dashboard

Use a two-column dashboard with compact cards. At top place the matrix and
analog card; middle IMU and trackball; bottom scroll/strain and outputs. Battery
remains in the connection bar. Give each sensor card a Valid / Missing / Stale
badge and its relevant error count.

1. **Buttons**: sixteen labeled indicators arranged as the physical 4x4 mapping
   below, a 0x0000 hexadecimal mask, and an ambiguity badge for matrix_ghost.
   Pressed indicators change fill and text/icon, not color alone. Show row/column
   and bit index on hover. Do not suppress raw button activity because of ghosting.
2. **Analog**: joystick XY crosshair with a centered square plot; four horizontal
   0..4095 scales with numeric raw counts and normalized 0..100% display. Labels
   Joystick X, Joystick Y, Left Analog, Right Analog. Show ADC-valid and VDDA.
   Raw 2048 is merely the visual initial center, not a stored device calibration.
3. **IMU**: accel XYZ in g, gyro XYZ in degrees/s, temperature in degrees C; two
   INT status dots with raw levels, chip ID/address and small 5-second sparkline.
   Avoid integrating orientation as if the firmware provides a fused quaternion.
4. **Trackball**: bounded 2D movement trail and crosshair, latest signed dx/dy,
   session X/Y totals derived from modulo counter differences, raw motion level,
   quality, raw status, overflow count and error count. Clear Trail changes only
   the local view. Do not add last-sample deltas repeatedly across reports.
5. **Scrollwheel**: circular dial plus raw 0..16383 and degrees; push indicator
   uses debounced scroll_pressed, raw scroll_push_n visible in details. Count
   local detents only as an optional display setting, not a hardware promise.
6. **Strain**: raw mean, readiness, zero, signed scale, force in N when calibrated,
   and a five-second graph. Before valid calibration show Uncalibrated, not 0 N.
   A button switches to Calibrations. Rails/noise remain visible.
7. **Outputs**: separate Run Left and Run Right buttons, duration selector
   50..2000 ms (default 250), fixed 10% label, live duties and DRV8833 fault badge.
   Runs are explicit clicks, never automatically triggered by opening the tab.
   Stop All sends STOP. LEDs show an eight-dot rainbow preview/order labels and
   DMA status; explain that firmware animates automatically and the preview does
   not prove real LEDs are lit. No LED-control command exists in v1.
8. **Battery details**: show five raw BQ lines, decoded power/charging state and
   battery raw count. CHG=1 with PGOOD=0 is Not charging, not necessarily Full.

Button table (each row contains columns 0,1,2,3; bit=row*4+col):

| Row | Col 0 | Col 1 | Col 2 | Col 3 |
| --- | --- | --- | --- | --- |
| 0 | D-pad Up | A | Select/Back | Left trigger button |
| 1 | D-pad Right | B | Start | Right trigger button |
| 2 | D-pad Down | X | Function | Right side |
| 3 | D-pad Left | Y | Left side | Left joystick press |

Row-2 and last row-3 coordinates are inferred corrections to duplicated/out-of-
range source notes. Keep the physical bit index visible and allow local label
changes; do not reinterpret the firmware mask. Haptic mapping is left PB14,
right PB13, following the explicit hardware specification.

Provide user-controlled Start/Stop Recording to CSV with one row per report,
including host ISO-8601 UTC time, device uptime/sequence, all raw values, validity
and calibration metadata. Flatten arrays into named columns. Keep an optional
raw NDJSON log for replay. Stream to disk; surface write errors. Neither logging
nor charts may grow RAM indefinitely (chart ring buffer <=10 seconds, log <=1000
visible messages). Preserve invalid rows with flags rather than substituting zero.

## Calibrations tab

The supported device calibration is strain tare + known load. Build a clear
three-step workflow with live raw/count/force preview:

1. Unloaded: explain removal of trackball load; wait for adc_valid and a full
   window, then enable Tare. Send STRAIN TARE and display success/error. Do not
   advance on timeout. Explain that a new tare invalidates the old scale.
2. Known load: numeric input with mN/N/grams units, show the converted integer
   command value and the standard-gravity assumption for grams. Range after
   conversion 1..100000 mN. Require >=320 ms of fresh reports after applying
   load (instruct user to hold steady), then offer Calibrate. Show rejected span
   or rail conditions without claiming a sensor failure can be fixed in software.
3. Verify: show zero and signed micro-newtons/count from telemetry, force plot,
   local pass/fail notes and instructions to test several loads. A successful
   command plus subsequent calibrated flag completes the workflow.

Show "Stored in device RAM only; lost on reset" prominently. Save a JSON
calibration record locally with USB UID, firmware/protocol versions, timestamp,
known load, raw zero/span/scale and notes. Loading a record is reference-only:
there is no v1 command for restoring coefficients. A reset clears the device
state and must return the UI to Uncalibrated. Do not automatically tare at connect.

Optional joystick center/range capture and scroll zero are local visualization
preferences only. If implemented, label them as App display adjustment, keep raw
values available and send no invented firmware command.

## Upload Firmware tab

Deliver real ST-LINK upload integration. Do not pretend CDC can flash firmware.
Require the user to install STM32CubeProgrammer, choose its CLI path (auto-detect
common installation paths read-only), select an ST-LINK serial from enumeration,
and select a firmware file. Explain SWDIO/SWCLK/GND/VTref and target power needs.
Never choose the first programmer automatically when multiple probes exist.

Initial supported format: the generated .bin. Display canonical path, byte
length, SHA-256, load address 0x08000000 and the target STM32WB55. Reject empty
files, files >512 KiB and malformed vector tables: initial SP aligned and within
CPU1 SRAM (including the top-of-RAM boundary 0x20030000), Thumb reset vector
inside the supplied flash image. This is plausibility validation, not proof the
binary was built for this board. Present the exact file/probe/address for review.
ELF/HEX may be added only with real address-range validation; otherwise filter
and reject them with guidance to select the generated BIN.

Before upload, send STOP if connected, close COM, and disable conflicting actions.
On an explicit Upload click, invoke the CLI directly with a correctly quoted
Windows argv, no shell interpolation. Equivalent arguments are:

`-c port=SWD sn=<selected-serial> mode=UR -w <absolute-bin-path> 0x08000000 -v -rst`

Confirm these flags against the installed CLI's help/version and document the
supported version. Use a hidden child process with stdout/stderr captured on a
worker. Show phases Connecting / Writing / Verifying / Resetting, a progress
indicator and bounded raw log; use indeterminate progress if output cannot be
reliably parsed. Require successful exit AND verification evidence before showing
success. Never mass erase, alter option bytes, remove readout protection, flash
CPU2, or delete existing data automatically. Explain any programmer error.

Cancel may terminate the child but cannot roll back a partly programmed MCU;
show Incomplete - reflash required instead of success. Missing CLI/probe, access
denied, wrong target, verification failure, unplug and timeouts all leave the
UI usable. After success offer reconnect to the same controller UID, with a new
INFO handshake, but do not claim hardware tests passed merely because upload did.
Keep a timestamped upload log with hash, probe serial and exit status.

## Simulator and automated acceptance tests

Implement --simulate so all three tabs can be exercised without a PCB. Display
a persistent Simulator badge. Simulate realistic 20 Hz reports, button patterns,
analog sweeps, IMU motion, scroll wrap, trackball signed/wrapping totals, battery
flags, calibration preconditions and bounded haptic commands. Simulator firmware
upload is a mock phase sequence and must never launch a real programmer.
Provide fault scenarios: missing sensor, invalid ADC, stale link, malformed line,
wrong protocol, motor fault, device reboot, disconnect and slow/fragmented input.

Required automated tests:

- Line parser: every split position, multiple frames per read, CRLF, noise,
  malformed/truncated/overlong input, resynchronization and bounded buffers.
- Typed schema: signed int16/int8 extremes, uint32 wraps, array lengths, wrong
  types, unknown additive fields, unsupported version and 0/1 flags.
- Session: handshake, one in-flight request, correct id matching, interleaved
  reports/replies, timeout, cancellation, unplug/reconnect and no command replay.
- Telemetry: conversion units, battery decoder, stale-vs-invalid separation,
  matrix mapping, scroll wrap, cumulative trackball delta wrap/reboot handling.
- Calibration: grams/N/mN conversions, boundaries, negative bridge scale, rail/
  small-span errors, full-window settling and RAM-only reset behavior.
- Haptics: explicit action only, left/right mapping, duration limits, fixed 10%,
  STOP on close, fault/stale disabled controls and unknown timeout outcomes.
- Flash: path with spaces/Unicode/quotes, exact argv without shell injection,
  vector/file-size bounds, no mass erase/option bytes, mocked progress/cancel/
  verification errors and no real flashing during tests.
- UI smoke: create all three tabs, simulator connect, keyboard traversal,
  resize, 100/150/200% DPI and orderly close while workers are active.

Definition of done: clean x64 Debug and Release builds using fetched dependencies,
all unit/integration tests pass, simulator demo works without hardware, no UI
thread blocking, no unbounded queues, README documents setup and protocol, and
Release packaging includes runtime needs and third-party licenses. Provide the
binary/package and a validation report that clearly separates simulated checks
from tests actually performed with a controller and ST-LINK.

## Reference locations

Firmware source of truth: App/Src/ew_app.c (commands and report), ew_core.c
(calculations), ew_sensors.c, ew_paw.c and ew_hw.c. Firmware build outputs are
build/Debug or build/Release/EWControllerOne.bin. Keep this standalone protocol
contract consistent with docs/protocol.md if the firmware changes.

Official dependency references: https://github.com/wxWidgets/wxWidgets and
https://github.com/nlohmann/json. STM32CubeProgrammer documentation:
https://dev.st.com/stm32cube-docs/prog/latest/en/index.html .
