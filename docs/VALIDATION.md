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
