# EW Controller One Test Application

Native Windows x64 bring-up dashboard for the EWControllerOne protocol v1. C++20,
wxWidgets 3.2.8, Visual Studio 2022 and CMake 3.24+. The six tabs are Upload
Firmware, Calibrations, Profiles, IR Bursts, Modules and Test (the default). No controller is required for the
simulator. See [validation](docs/VALIDATION.md) for the actual checks performed.

## Run the release

Extract `dist/EWControllerOne-1.2.1-win64.zip` and run `EWControllerOne.exe`.
Double-click `Run-Simulator.cmd` to connect the deterministic simulator, or run:

```powershell
.\EWControllerOne.exe --simulate
```

The package uses static wxWidgets and MSVC runtimes; no wxWidgets installation,
Python, developer tools or extra runtime DLL download is needed. Windows 10/11
x64 is required. The executable is unsigned. The vendor programmer is separate.

Simulator mode never enumerates real COM ports or launches a programmer, even
when a real CLI is installed. The fault dropdown supports missing sensors, ADC
failure, stale telemetry, malformed JSON, incompatible protocol, motor faults,
MCU reboot, unplug, fragmented input and lost replies. Use the bridge load offset
to simulate increasing or decreasing strain. Reconnect after incompatible
protocol/unplug. All haptic runs require an explicit click. On Upload Firmware, click Use simulator
demo BIN and select SIMULATED-STLINK to exercise a mock upload without a firmware
build. The generated demo image is synthetic and must never be used on hardware.

## Build from source

Install Visual Studio 2022 with Desktop development with C++, Windows SDK, CMake
3.24 or later, Git, and Python 3 for the independent CRC test. From this directory in PowerShell:

```powershell
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
cmake --preset release
cmake --build --preset release
ctest --preset release
cmake --build --preset package
```

`build/Release/EWControllerOne.exe` is also directly runnable. Packaging creates
the ZIP in `dist`. Tests never flash real hardware. The GUI smoke tests require
an interactive Windows desktop and run serially. Their screenshots, CSV, raw
NDJSON, mock upload logs and results are under `build/ui-smoke-*`.

FetchContent retrieves official source repositories at immutable commits:

| Dependency | Version | Commit |
| --- | --- | --- |
| wxWidgets | 3.2.8 | `8aef5f40b93958719771331ca03866b7b6fff6bf` |
| nlohmann/json | 3.12.0 | `55f93686c01528224f448c19128836e7df245f72` |

The Debug and Release presets share a Visual Studio multi-configuration build
tree. Delete that generated tree to configure fully clean. Build output and fetched dependencies are ignored by Git.

For an offline build, supply already populated source trees (wxWidgets must
include its pinned submodules) and disable updates:

```powershell
cmake --preset release `
  -DFETCHCONTENT_SOURCE_DIR_WXWIDGETS="D:/sources/wxWidgets" `
  -DFETCHCONTENT_SOURCE_DIR_JSON="D:/sources/json" `
  -DFETCHCONTENT_UPDATES_DISCONNECTED=ON
```

On a download failure CMake names the failing dependency; populate its source
override rather than installing a binary wxWidgets package. USB discovery hints
can be overridden with `-DEW_USB_VID=0xCAFE -DEW_USB_PID=0x4011`. These development
IDs never authorize actuation; INFO must confirm board and protocol.

## Hardware connection and dashboard

Select a COM port explicitly, then Connect. Discovery obtains PortName from the
device registry, includes the USB UID when available and highlights matching
development VID/PID. Serial uses 115200/8N1, no flow control, asserted DTR and
overlapped worker I/O. The session sends `1 INFO` then `2 REPORT 50`, with one
ordinary request outstanding and a one-second timeout. Reports remain active
while waiting for replies. Timeouts mean **outcome unknown**; actuator and
calibration requests are never replayed. Reconnect is an explicit action.

The dashboard separates link freshness from individual sensor validity. Numeric
data retained by the device remains visible with invalid/stale badges. Trackball
travel uses modulo differences of the cumulative counters, with baseline resets
on reconnect, reboot and sensor recovery. Clear Trail changes only the view.
Double-click a button indicator to edit its local label; its physical bit index
is unchanged. The inferred matrix mapping follows the supplied specification.

Stop All is present on every tab; shortcut **Ctrl+Shift+S**. Normal disconnect and
close cancel pending work, send STOP if the board has been identified, wait up
to 250 ms for its reply, then deassert DTR and close. During an ordinary pending
request, Stop All is prioritized immediately after that reply or timeout.
An incompatible frame locks the session and closes the port. No automatic
reconnect or automatic actuation is implemented.

The header shows voltage, firmware battery percentage when available and charger
status. Inactive CHG with power good means charging has stopped. Modules shows
the expected LED state, wake diagnostics and actual motor duty. The Test buttons
request 10% intensity, which gives 5% physical duty with the default 50% cap.

## Profiles and persistent settings

Firmware 1.5 and 1.6 use schema 2. Firmware 1.6.0 adds **Threshold WASD** and
**Interpolated WASD** under **Profiles → Joystick motion** with Keyboard Mode enabled.
**Read controller**, **Upload Configuration** and
**Cancel transfer** sit beside **Stop All** and operate on the complete draft.
Edit the five profiles, PCB calibration, two IR bursts, attached display and
power settings together. Reset to activate a changed configuration.

**Migration pending** means the controller expanded a schema-1 record in RAM.
Export the saved settings before the first upload. Even an unchanged upload
commits schema 2, which older firmware cannot read. See the
[configuration guide](docs/PROFILE_EDITOR.md) for details.

## Strain calibration

1. Remove load, let the bridge settle and wait for ADC validity plus a full
   window. Click Tare. A successful reply is required to proceed.
2. Apply a known load. Choose mN, N or grams, inspect the integer mN conversion,
   and click Load applied. Hold steady for at least 320 ms of fresh reports.
   Click Calibrate. Grams assume standard gravity 9.80665 m/s².
3. Verify several loads. Completion requires both command success and a later
   calibrated report. Record local pass/fail notes and optionally save JSON.

TARE/CAL update RAM. On firmware 1.5.0, capture the result into the desktop draft and explicitly upload it to persist it. Tare clears the previous scale.
Negative bridge scales are supported. Rail readings and spans below eight counts
are rejected. Loading JSON is reference-only and sends no device commands.
In the simulator: tare at offset 0, then set an offset such as -128 or +128
before marking the known load applied.

Start Recording streams one CSV row per valid-schema report, including UTC host
time, all specified raw fields, flags and calibration coefficients. Optional
NDJSON preserves report objects for analysis/replay. Invalid sensor rows remain
in the recording. Malformed frames are counted and logged, never fabricated as
zero samples. The visible log is bounded to 1,000 messages; chart histories are
bounded to five seconds and 500 points. Recording uses a separate disk worker
with a 4,096-item cap; a disk error or exhausted queue stops recording visibly
and marks it incomplete.
Data/preferences and timestamped upload logs are stored in the Windows local
application-data directory for EWControllerOne.

## ST-LINK firmware upload

Install STM32CubeProgrammer yourself. The app detects common install locations
read-only, or use Locate CLI. Check CLI / list probes validates the installed
help and enumerates with `-l st-link-only`. **Supported CLI: 2.23.x; local help
was verified against 2.23.0.** Other versions are rejected until validated.
Select an enumerated probe explicitly; the first probe is never auto-selected.

Connect SWDIO/SWCLK/GND/VTref and NRST (required for `mode=UR`). Supply correct
target power; VTref is a reference, not a power supply. Select the generated
CPU1 `.bin`. The app shows canonical path, size, BCrypt SHA-256, STM32WB55 target
and `0x08000000`. It checks 8..491520 bytes, 8-byte SP alignment within
`0x20000000..0x20030000` inclusive, and a Thumb reset entry inside the image.
These are plausibility checks, not proof of board compatibility. ELF/HEX are
deliberately rejected.

An explicit Upload click closes COM first, locks and rechecks the selected file,
checks target identity through a read-only connection, then directly launches:

```text
STM32_Programmer_CLI.exe -c port=SWD sn=<selected-serial> mode=UR -w <absolute-bin-path> 0x08000000 -v -rst
```

Arguments use Windows argv escaping and CreateProcessW, never a command shell.
Output is captured on a worker; progress is indeterminate with parsed phase
hints. Success requires exit code zero and explicit verification evidence.
The child has a two-minute limit and is placed in a kill-on-close job. Cancel
may leave a partly programmed MCU: **Incomplete — reflash required**. No mass
erase, protection removal, option-byte operation or CPU2 command is generated.
Only sectors required by the vendor write command may be erased. Select the
correct board and image. A timestamped audit includes hash, probe, arguments,
output and outcome. After success, reconnect to the same UID explicitly.

CLI flag reference: [ST's MCU command-line documentation](https://dev.st.com/stm32cube-docs/prog/2.23.0/en/docs/markup/CubeProg_Command_Lines.html).
The exact device contract is in [the specification](docs/EWControllerOneTestApp.md)
and [protocol notes](docs/protocol.md). License notices accompany the package.

## Source layout

`src/protocol` contains bounded framing, strict schema validation, conversions
and CSV columns; `src/device` owns session state and workers; `src/serial` owns
Win32 discovery/transport; `src/simulator` implements the same transport API;
`src/flash` owns file validation and CLI processes; `src/ui` owns native controls
and bounded plots. Workers expose immutable telemetry snapshots, coalesced by
a 30 Hz UI timer. Unit/integration tests use no third-party test framework.
