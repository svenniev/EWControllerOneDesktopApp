# Controller configuration

Application 1.2.1 supports firmware 1.5 and 1.6, protocol v1 and settings schema 2.
Older firmware still supports the Test tab and its existing diagnostic commands;
configuration transfers require schema 2 and five slots in INFO plus 992 words in STATUS.

## Connect and read

Hold **Function** (physical matrix bit 10, row 2 / column 2) during power-on or
reset, then release it. Function always opens diagnostic COM mode, even if the
Y profile has been changed. Default Y also selects diagnostics. Normal USB HID
and BLE modes have no COM interface. Select the controller's COM port and Connect.

The app automatically reads STATUS, all 992 SAVED words and all 992 LIVE words.
It pauses telemetry for the transfer, then restores the selected report interval.
SAVED is the controller's stored configuration expanded to the current schema
or factory defaults. LIVE is the boot snapshot. The desktop draft is separate.

The footer applies to every settings tab. **Read controller** replaces the
entire draft after confirmation if edited. **Upload Configuration** writes all
tabs together. **Cancel transfer** cancels a read or stops staging before SAVE.
**Stop All** stops active motors and IR transmission.

When **Migration pending** appears, the device still holds a schema-1 record.
Export verified SAVED settings from Profiles before uploading. The first
explicit upload commits schema 2 even if the values are unchanged. Older
firmware cannot read that record. Reading, connecting and editing leave flash
untouched. Private Bluetooth keys are never included in an export.

## Edit and upload

1. Select **No key**, **A button**, **B button**, **X button**, or **Y button**.
   This selects the slot being edited, not the controller's active slot.
2. Select transport, device classes and a 1–19 character printable ASCII name.
   Diagnostics requires all device classes off. BLE/USB require at least one.
3. Click a region in the controller artwork, or use the control list for all
   22 physical/derived inputs plus joystick, trackball, gyro and lighting.
   The front view is above the top view; three illustration styles are embedded.
4. Configure gamepad, keyboard and mouse targets. A single input can target
   multiple device classes. Gamepad supports generic HID buttons 1–17, Start,
   Select, hat and digital stick directions. This is not XInput.
5. Select a Keyboard/Keypad usage or capture a shortcut. Modified mappings emit
   a timed chord on press; unmodified keys follow the physical hold. Six-key
   rollover applies. Captured shortcuts store HID usages and left/right modifier
   bits, not Unicode. Windows may intercept system shortcuts; use the complete
   usage picker in that case. Consumer/media-page usages are not supported.
6. Motion settings expose all profile motion fields with bounded controls and units.
   Flick gestures remain experimental until checked on the mechanical prototype.
   LED colours are RGB, ordered D-pad, Back, Start, Function, Y, X, B, A.
7. Click **Upload Configuration**. The app validates locally, checks that flash
   still matches the loaded baseline, stages changed words, validates on the
   controller, reads all EDIT words back, independently calculates CRC32 and
   issues SAVE. It then verifies STATUS and every SAVED word.
8. **Reset to activate.** Saving does not reset or select a running slot.
   Hold the desired startup selector during the next reset. Priority is
   Function, Y, X, B, A, then No key.

Changing a BLE device name or enabled device classes changes its identity and
requires pairing the new identity. Mapping/calibration changes preserve identity.
The app does not remove Windows pairings. Physical trigger indices follow the
firmware: right trigger is bit 3, left trigger is bit 7.

## Joystick keyboard

Select **USB HID** or **Bluetooth LE HID**, enable **Keyboard Mode** and
choose **Joystick motion**. Firmware 1.6.0 and later supports **Threshold WASD**
and **Interpolated WASD** in all five slots. Threshold modes hold keys past
the selected threshold. Interpolated modes tap faster as deflection increases
and preserve the inactive threshold.

Before downgrading, export a backup and save all five slots with **None** or
an arrow mode, including slots with Keyboard Mode disabled. Older firmware
rejects stored WASD values. See the [firmware 1.6 handoff](16Protocol.md).

## IR Bursts

Both hotkeys apply to all five startup profiles. Hold Function and press bit 3
(row 0, column 3) or bit 7 (row 1, column 3). The controller consumes an
enabled chord while held. Release to rearm and allow a second between triggers.

* Choose **Samsung32** or **NEC32** and enter up to eight hexadecimal digits
  with an optional 0x prefix. The controller sends the most significant bit
  first. Hotkey 1 defaults to Samsung32 power toggle 0xE0E040BF.
* Choose **Raw envelope** and paste an odd number of microsecond durations
  separated by spaces or commas, starting and ending with a mark. Use 1 to 63
  durations of 100 to 20000 microseconds each, up to 200 ms per frame.
* Set the carrier in Hz and the number of complete frames. The gap applies
  between frames. The preview shows one frame and calculates total burst time.
  Copy the other hotkey or restore a single default without changing the other.
* **Disabled** leaves the chord available for ordinary input. This is the
  second hotkey's default. The firmware supports physical triggers only.
  Watch transmitter readiness, busy state, completed frames and errors here.

## Modules

Choose **None** for no OLED. SSD1306 and SSD1315 support 128 x 32 or 128 x 64.
GME32128 and GME64128 lock the corresponding height automatically. Select the
7-bit address 0x3C or 0x3D. Check the physical image after reset. An active
display task confirms I2C communication only.

Sleep applies on battery. Set the timeout to zero to disable it. Waking keeps
the selected slot. The critical threshold must be lower than the low threshold.
The D-pad blinks red below critical and orange below low on battery. The
charging gauge uses the firmware percentage. These indications provide no
electrical cutoff. A zero motor cap disables motor output, even on a successful
request. The diagnostics use LIVE limits until the next reset.

## Calibration

Hardware calibration is on **Calibrations** and belongs to the PCB, shared by
all profiles. The four raw ADC channels each have minimum, centre, maximum and
deadzone. Board HID Y is inverted raw ADC0; HID X is inverted raw ADC1; the
remaining analog controls use ADC2/3. Captures read the latest valid raw report;
they do not average or sweep. Repeat measurements and choose deadzones that
cover centre noise while remaining below both half-ranges.

Pressure unloaded/full endpoints normalize push depth, separately from force in
mN. Full pressure must have a lower ADC value than unloaded pressure. Capture
with the assembly held steady and a valid settled strain window.

The existing TARE/CAL workflow changes RAM only. After verifying several known
loads, click **Capture RAM strain calibration into draft**, then explicitly
**Upload Configuration**. Capture reads CAPTURE_STRAIN through
a temporary transaction and ABORTs it; only the subsequent upload writes flash.
Negative scale is preserved as a signed two's-complement uint32 word.
The upload includes the current IR and module settings too.

## Files, defaults and interrupted transfers

Export offers one profile draft, the full desktop draft, or verified controller
SAVED settings. Files contain schema, firmware, word count, unsigned words
and CRC32. Full settings also include the PCB UID. Import validates type, count, ranges, reserved
zeros, CRC and semantic constraints before changing the draft.

Schema-1 imports validate the old 832-word CRC before copying the original
fields into the current draft. The new global settings are preserved. Future
schemas are rejected. A single profile import copies only its 160 words.
Full import defaults to preserving the current PCB calibration. Including the
file's calibration is an explicit choice with a further review prompt. If it
belongs to another or unknown PCB, upload asks for confirmation. Offline edits
survive connection while untouched fields are filled from SAVED. Restoring
profile defaults affects the selected slot or all five profiles. Calibration,
module settings and IR bursts are retained.

Cancellation before SAVE ABORTs staging and restores telemetry. Once SAVE is
sent it cannot be undone. The app waits and reconciles flash. SAVE has a
ten-second timeout. A missing reply triggers STATUS/SAVED verification without
replaying SAVE.
A disconnect or corrupt readback leaves the outcome uncertain until a subsequent
successful read. The draft remains in memory across disconnects, but is not
automatically saved to disk on application exit; export it to keep unfinished work.

Firmware uploads accept CPU1 BIN images no larger than 480 KiB, ending before
the settings region at `0x08078000..0x0807FFFF`. The programmer uses image-page
erase, never a routine mass erase. Export settings before any separate factory
reset or CPU2 erase procedure.

## Test commands

`ctest --preset debug` and `ctest --preset release` exercise core, profile/CRC and
GUI simulator tests. Python is a build-test dependency only. The standalone app
does not require Python or external artwork files.

The explicit hardware test uses the same Runtime/Session/Transfer code as the GUI:

```powershell
.\build\Release\ew_hardware_test.exe COM5 build\hardware-check
.\build\Release\EWControllerOne.exe --hardware-smoke=COM5
```

The first backs up SAVED/LIVE, stages OLED, power and IR settings, verifies all
992 EDIT words, aborts without SAVE and verifies again after reconnect. The second runs a
read-only GUI smoke test and writes screenshots under `hardware-ui` in its working
directory. Neither flashes firmware, resets the board, tares/calibrates strain,
changes pairings or actuates haptics. Automatic CTest never opens hardware ports.

Keyboard usage names were checked against the USB-IF
[HID Usage Tables, Keyboard/Keypad page](https://www.usb.org/sites/default/files/hut1_3_0.pdf#page=89).
See [profiles.md](profiles.md) and the [schema-2 handoff](DesktopAppDisplayAndBattery.md).
