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

The user deliberately unplugged the controller before leaving. Connection testing is deferred at the user's request until they return. The completed serial transaction tests above remain valid; all implementation, local tests and release packaging are complete.

### Resume connection testing

When the user returns and reconnects the controller in Function diagnostic mode:

1. Enumerate the current COM port; do not assume Windows has retained COM5. Verify the updated discovery extracts the stable 24-hex MCU UID from the profile-suffixed USB serial.
2. Run the release GUI's read-only hardware smoke with `--hardware-smoke=COM5` (substitute the enumerated port). Confirm INFO, telemetry, automatic SAVED/LIVE reads, embedded artwork, profile status and orderly disconnect. Evidence is written under `hardware-ui` in the process working directory.
3. Compare the reported generation and CRC with the preserved baseline (generation 4, CRC 4163089869), allowing for any intentional firmware/settings changes the user has made in the meantime. Preserve the existing backups.
4. Record the outcome here. Further physical acceptance requires the user and assembled hardware; do not infer it from the GUI or simulator.

No background polling, automatic reconnection or hardware writes are scheduled while the controller is absent.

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
