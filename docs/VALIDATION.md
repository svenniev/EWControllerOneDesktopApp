# Joystick WASD validation, 2026-12-14

The 1.2.1 Release GUI connected to firmware 1.6.0 on COM5, read schema 2
and received 29 reports with zero protocol errors. The standalone executable
matched the Release build and the executable in the ZIP.

The hardware test staged Threshold WASD (3) and Interpolated WASD (4) in
separate transactions across all five slots. It enabled Keyboard on the four
HID profiles that lacked it, preserving the existing device classes and all
five thresholds of 512. The controller accepted both VALIDATE commands. All
992 EDIT words matched each time. Independent CRC32 checks yielded 2701993247
and 2218307529 respectively.

Both transactions ended with ABORT. After reconnect, SAVED and LIVE matched
their backups. Generation remained 5 and the saved CRC remained 1567862383.
The test issued no SAVE or reset. Local logs and backups are in
`artifacts/hardware-2026-12-14-wasd/`. Repeat with a new output directory
using `build\Release\ew_hardware_test.exe COM5 output-directory --wasd`.

All six Release tests passed, including 3,214 core checks, 2,472 profile
checks, an independent CRC oracle and three GUI layout scales. The simulator
covered all five mode values across save, reboot and readback, file round trips,
invalid values and incompatible target versions. COM mode cannot establish
USB or BLE HID key transitions, diagonal behavior or physical tap rates.

---

# Firmware 1.5.0 and schema 2 validation, 2026-12-12

EW Controller One 1.2.0 for Windows x64 supports protocol v1 and 992 settings
words. See the [configuration guide](PROFILE_EDITOR.md) for the controls.

## Controller on COM5

The release application identified firmware 1.5.0, five profile slots and a
stable 24-digit MCU UID. Generation 4, slot 0, persisted=true, migrated=true
and restart_required=false were unchanged after testing. The original 832
words matched the earlier schema-1 backup. Independent Python zlib CRC32
matched the controller's expanded image at 1485372246.

1. Backed up SAVED and LIVE before staging edits.
2. Staged GME32128, 128 x 32 at 0x3D, timeout, battery thresholds, motor cap,
   NEC32 and raw IR. The controller accepted VALIDATE. All 992 EDIT words
   matched the intended values.
3. Issued ABORT, confirmed editing=false, restored telemetry, sent STOP,
   disconnected and reconnected. Both saved and running images matched the
   backups. No SAVE, reset, firmware programming or actuator test was issued.
4. Ran the standalone release GUI on COM5. All six tabs loaded. The final run
   received 29 reports with zero protocol errors. The IR transmitter reported
   ready and idle, the configured OLED was None, and both error counters were
   zero. The firmware reported about 0.44 V and 0% with external power good.

Local backups, serial logs, telemetry and screenshots are in
`artifacts/hardware-2026-12-12-schema2/`. Backups and identifying information
stay out of the release archive.

## Automated checks

All six CTest tests passed in both Debug and Release, including 3,214 core and
2,290 profile checks per build. The suite covers schema-1 file
migration, future schema rejection, validation of global and reserved words,
MSB-first IR waveforms, raw limits, 2047-byte reports, CSV compatibility,
CRC verification, cancellation, lost replies and reconnect reconciliation.
The independent Python encoder matches all 992 default words. The simulated
controller commits a pending migration on the first identical SAVE and leaves
the generation unchanged on the next identical SAVE.

The native GUI tests run at three synthetic layout scales on a 144 DPI desktop.
They check the six tabs and use the shared button on IR Bursts to upload a
calibration, profile, two IR slots, OLED and timeout in one operation. Readback
verifies the saved values and that the live image still requires a reset.
Build logs and JUnit results are under `build/schema2-*`. The executable imports
only Windows system libraries.

## Remaining bench checks

A real SAVE would persist a schema migration even without changed values, so
flash commits were tested in simulation. Physical IR output, reception by a TV,
OLED pixels, sleep current, wake sources, battery accuracy, LEDs and motor
movement require separate bench checks.

---

## Historical records

The following sections document previous releases and their original limitations.

# Profile update validation - 2026-12-10

Release: EW Controller One Test Application 1.1.0, Windows x64, firmware contract 1.4.0 / schema 1.

## Automated checks

- Debug and Release builds use pinned wxWidgets 3.2.8 and nlohmann/json 3.12.0 source dependencies with static runtimes. Global vcpkg injection is disabled for these projects.
- 2,471 diagnostic/core assertions and 2,004 profile assertions pass. The independent Python encoder matches all factory words; zlib CRC32 is **4163089869**.
- CTest includes core acceptance, profile acceptance, independent CRC oracle and three native GUI smoke workflows (100/150/200 layout scales). Native monitor DPI was 144; the layout scales are synthetic stress tests, not three physical DPI monitors.
- Profile tests cover all GET chunks, fragmented replies, strict JSON types, unsigned ranges, reserved zeros, complete usage coverage, signed strain scale, name packing, profile/calibration separation, physical trigger mapping, RGB ordering and BLE identity change detection.
- Transfer tests cover default/unpersisted and persisted states, changed-word saves, EDIT mismatch withholding SAVE, flash failure, cancellation, lost SAVE reply after commit, corrupt SAVED readback, disconnect after commit and reconnect reconciliation without replaying SAVE.
- Native GUI tests dispatch editing events through each numeric/enum field, device classes, name, all 22 bindings, modifier/mouse masks, all eight RGB pickers and every raw calibration field. They check four tabs, default Test selection, embedded artwork/icon, keyboard navigation, safe stop visibility, calibration, stale handling and mock firmware upload.
- Firmware validation accepts 480 KiB and rejects 480 KiB + 1 byte, preserving the settings region. No mass erase command is generated.
- Portable delivery was smoke-tested from a directory containing only EWControllerOne.exe: exit 0. No external artwork or runtime DLLs were present. The release ZIP and standalone EXE are under dist/.
- Release PE imports contain Windows system DLLs only; no external wxWidgets or MSVC runtime DLL is required. Six PNG illustrations are embedded through wxrc-generated memory resources; the supplied app icon is embedded as a native multi-size ICO.

Build logs, JUnit XML and screenshots are under `build/profile-*-build.log`, `build/profile-*-tests.xml`, and `build/ui-smoke-*`. The guide is [PROFILE_EDITOR.md](PROFILE_EDITOR.md).

## COM5 hardware checks

The connected device reported EWControllerOne firmware **1.4.0**, settings schema 1, five profile slots and persistent-calibration capability. STATUS reported persisted=true, generation **4**, active slot **0**, and saved CRC **4163089869**.

The `ew_hardware_test` executable uses the application's actual Runtime, Session, serial transport and SettingsTransfer implementation. It completed:

1. INFO/REPORT handshake, telemetry and full STATUS/SAVED/LIVE reads.
2. Backup of all 832 SAVED and LIVE words before staging any modification.
3. BEGIN, a one-word change to the Y-slot LED draft, VALIDATE, complete EDIT readback, and ABORT. Saved settings and generation remained unchanged.
4. SAVE of byte-identical settings, followed by STATUS and complete SAVED readback. Generation remained 4: this exercises the firmware's already-persisted no-erase path.
5. Telemetry interval restoration, STOP, disconnect/DTR close, reconnect and complete readback. SAVED and LIVE were identical to the backups.
6. Independent Python zlib CRC verification of the before/after hardware backups.

Evidence is preserved under `artifacts/hardware-2026-12-10/` (also originally under `build/hardware-2026-12-10/`). The initial discovery code recorded the Windows interface identifier in the backup UID field; the updated discovery code extracts the stable 24-hex MCU UID from the newer profile-suffixed USB serial.

Connection testing resumed with firmware 1.5.0 on December 12. See the latest results above.

No reset, firmware flash, changed flash commit, TARE/CAL, pairing deletion, or haptic actuation was performed on the hardware. This does not verify physical LED illumination, mechanical input correspondence, force accuracy, motor movement, BLE pairing/bonds, HID receipt or experimental flick gestures. These need explicit physical acceptance with the assembled controller.

---
# Validation report — 2026-10-04

Release: EW Controller One Test Application 1.0.0, Windows x64.

## Local results

| Check | Result / evidence |
| --- | --- |
| Visual Studio 2022 x64 Debug build | Built with fetched, pinned source dependencies; clean rebuild performed |
| Visual Studio 2022 x64 Release build | Built with fetched, pinned source dependencies; clean rebuild performed |
| Core acceptance executable | 2,467 assertions, passing in Debug and Release |
| Native UI smoke suite | Three passing workflows per configuration, exercising all three tabs |
| Simulator | INFO/REPORT handshake, 20 Hz reports, signed strain calibration, haptic deadlines, stale fault, reconnect and close exercised |
| Real CLI installation | Installed STM32CubeProgrammer 2.23.0 help inspected; required argv flags confirmed; read-only `-l st-link-only` returned No ST-Link detected |
| Runtime dependencies | PE imports inspected with dumpbin: Windows system libraries only; wxWidgets and MSVC runtime linked statically |
| Packaging | Portable Release ZIP with executable, simulator launcher, README, protocol/specification, validation report and dependency licenses |
| Packaged executable | Extracted ZIP and ran the complete simulator UI smoke workflow from the extracted executable; exit 0 |

Build logs, JUnit XML (`debug-tests.xml`, `release-tests.xml`), imported DLL list,
CLI help and smoke-test evidence are in the generated `build` tree. The CTest
suite contains one core test and three GUI tests; it reports failures through
the executable exit code. Core tests are independent of real COM/ST-LINK devices.

The core suite covers every input split position, framing/resynchronization,
overlong/noisy/malformed/truncated input, bounded buffers/logs, required integer
types/ranges, signed extremes, array lengths, flags, additive fields and version
rejection. Session checks cover INFO gating, request serialization, ID/type
matching, interleaved reports, unknown timeout outcomes, stale recovery, report
stop/restart, unplug, reboot, reconnect and STOP on close.

Conversion checks cover acceleration, angular rate, temperature, scroll angle,
battery decoding, physical matrix mapping, signed/wrapped cumulative trackball
travel, invalid-sensor recovery, force units, boundaries, negative bridge scale,
rail/small-span rejection and settling. Simulator checks include retained
invalid readings, sensor faults, RAM calibration persistence across COM reopen,
loss on reset, fixed-duty motor bounds and motor expiry while reports are off.

Flash checks validate image size/vectors and SHA-256 generation, Windows argv
quoting including Unicode/spaces/quotes/shell metacharacters, exact write argv,
probe-output parsing, verification evidence, mock success/cancel and failure.
A dedicated child mode in the test executable exercises real CreateProcessW
pipe capture, Unicode argument round trips, nonzero exit, output bounds,
timeout and cancellation. It never invokes a real flash operation.

Recording tests compare CSV and NDJSON row counts, preserve invalid ADC rows,
verify flattened column names and surface file-creation errors. The disk worker
is separate from the UI/session mutex and has a bounded 4,096-item queue.

## UI and scaling evidence

UI automation runs the actual wxWidgets application and checks tab count/order,
default Test tab, simulator handshake, no automatic haptics, tare workflow
control availability, negative-scale calibration, command completion plus later
telemetry, haptic expiration, stale-disabled actions, mock upload, reconnect,
keyboard traversal, minimum-size Stop All visibility and orderly shutdown with
fragmented input active. Each run captures dashboard, calibration, upload and
minimum-size screenshots in `build/ui-smoke-100`, `150` and `200`.

The available monitor reports **144 DPI (native Windows 150% scaling)**. The
100/150/200 test variants apply additional synthetic layout/font scaling on that
monitor; they are layout stress tests, **not a claim that three physical Windows
display scale settings were tested**. Native 100%/200%, moving between mixed-DPI
monitors and interactive high-contrast mode remain manual environment checks.
The executable declares PerMonitorV2 awareness, uses FromDIP sizing and native
focus cues, and uses system colors when high contrast is enabled. Screenshots
were visually inspected; Unicode units and matrix text clipping were corrected.

## Hardware testing not performed

No Controller One PCB or ST-LINK target was available. No firmware was written
to hardware. USB/CDC driver timing and unplug behavior, DTR motor shutdown,
physical pin mapping, ADC/IMU/scroll/PAW readings, strain accuracy, real LED light,
power/charging interpretation and actual ST-LINK target programming/verification
remain unverified on a physical controller. Simulator success does not certify
those hardware properties.

On first hardware bring-up, explicitly select the COM port and check INFO/UID,
exercise Stop All/disconnect, validate raw sensor polarity/mapping, then use
small controlled haptic durations and known calibration loads. For uploading,
check the exact image hash, target power/wiring and selected ST-LINK serial.
No automatic mass erase, option-byte changes, protection removal or CPU2
programming is implemented.

## Intentional scope

Only protocol-v1 features and BIN uploads are implemented. No BLE/HID/OLED/IR,
arbitrary PWM, persistent calibration restore, automatic reconnect or automatic
actuator replay is provided. CLI compatibility is intentionally restricted to
validated 2.23.x help. NDJSON is an export suitable for replay/analysis; the GUI
does not include a recording replay player. Joystick/scroll display calibration
and local detent estimation are optional features and are not implemented.

The local Visual Studio installation's global integration prints a harmless
`pwsh.exe` fallback diagnostic during linking; MSBuild still exits successfully.
The dependency build also emits a wxWidgets NOMINMAX redefinition warning.
Neither affects the Release executable, whose imports were checked independently.
