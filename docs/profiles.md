# Firmware 1.4.0 profiles and settings protocol

This is the canonical schema-1 contract for firmware and desktop applications.
The desktop editor is implemented in its separate repository. Protocol envelopes
remain v1; INFO adds settings_schema=1, profile_slots=5 and
calibration_persistent=true (a capability, not proof that settings were saved).

## Startup and compatibility

Five editable slots: 0=None, 1=A, 2=B, 3=X, 4=Y. Defaults preserve the previous
transport and input mappings: BLE gamepad/mouse, BLE gamepad, USB gamepad/mouse,
USB gamepad, diagnostics. A/X use the legacy velocity/60 ms centring ball mode.
Y can be edited into a playable profile. **Function (matrix bit 10, row 2,
column 2) always forces diagnostics**, regardless of stored settings; a ghosted
matrix also forces diagnostics. Priority: Function, Y, X, B, A, None. Hold
before reset/power-on and release after startup. Selectors are suppressed until
released. Invalid/missing settings load defaults without writing flash.

CDC is now exposed only in diagnostic mode (Function recovery or a diagnostic
slot, Y by default). BLE mode uses USB for charging, with a zero-interface USB
configuration and no COM port. USB HID profiles have no COM interface. Enter
Function recovery to configure the controller, then reset into the desired slot.
Missing sensors or CPU2 firmware cannot prevent diagnostic operation.

HID device bits are 1=gamepad, 2=mouse, 4=keyboard; any nonempty combination is
supported on USB or BLE. USB VID remains development-only CAFE; HID PID is
4020 + device mask, revision 0400. USB serial includes MCU UID, slot and mask.
BLE uses a deterministic static-random identity derived from MCU UID, slot,
name, device mask and descriptor revision. Mapping/calibration changes preserve
identity. Changing name or device mask changes identity and requires pairing
that new identity. A name alone would not fix host HID caching. Old pairings
may be removed by the user; firmware never automatically clears the bond DB.
Concurrent profile bonds and Windows cache behaviour require hardware acceptance;
the previous 1.3.x workaround is not claimed to be resolved by host tests.

Profiles contain configuration, not downloadable code or arbitrary HID report
layouts. Keyboard actions are HID Keyboard/Keypad page 0x07, not text strings;
letters depend on the host keyboard layout. No XInput emulation, console
protocols, consumer-page media controls or generic gamepad gyro channel is added.

## Transaction protocol

115200/8N1, DTR asserted; baud is informational for USB. ASCII LF or CRLF lines,
maximum 95 characters before LF, decimal unsigned integers only. Existing
PING/INFO/REPORT/HAPTIC/STOP/STRAIN commands and raw telemetry units remain.
Use REPORT 0 during editing, serialize requests, and match JSON replies by id.
Commands and replies can be fragmented; do not assume one serial read per line.
No command reboots or enters DFU. Saved settings become live on the next reset.

| Command after `<id>` | Behaviour |
| --- | --- |
| SETTINGS STATUS | Schema, word count, generation, persisted, editing, saved_crc, edit_crc, active_slot, restart_required |
| SETTINGS GET LIVE offset count | Read boot snapshot; count 1..16 |
| SETTINGS GET SAVED offset count | Read last committed snapshot, or defaults if no valid save |
| SETTINGS GET EDIT offset count | Read staging transaction; requires BEGIN |
| SETTINGS BEGIN | Copy SAVED into staging; rejects an existing transaction |
| SETTINGS SET offset value | Replace one staging uint32; no flash write or live input changes |
| SETTINGS VALIDATE | Validate entire staging record and return first bad_word on error |
| SETTINGS DEFAULTS | Replace staging with factory defaults; requires BEGIN; does not save |
| SETTINGS CAPTURE_STRAIN | Copy current TARE/CAL result into staging words 18..20 |
| SETTINGS SAVE crc | Validate, compare expected CRC, write inactive bank and commit; closes transaction on success |
| SETTINGS ABORT | Discard staging; idempotent |

Only SAVE writes flash. A byte-identical save skips erase when a valid saved
record already exists. Disconnect, DTR loss or suspend discards staging. A failed
SAVE leaves staging open for inspection/retry. New sessions should read STATUS,
not assume the last request succeeded. The older committed bank remains usable
when power is lost before commit; a lost reply after commit is reconciled using
STATUS and SAVED, never blindly re-imported. Flash saves stop both motors and
cancel the pending startup test. Startup motor test and all existing duty/fault/
duration/disconnect limits otherwise remain unchanged.

Example (double the default profile's optical mouse gain):

```text
1 REPORT 0
2 SETTINGS BEGIN
3 SETTINGS SET 37 2000
4 SETTINGS VALIDATE
5 SETTINGS GET EDIT 32 8
6 SETTINGS STATUS
7 SETTINGS SAVE <CRC computed over all 832 EDIT words>
8 SETTINGS STATUS
```

Example data response:

```json
{"type":"settings_data","v":1,"id":5,"ok":true,"offset":32,"data":[1,3,0,512,0,2000,32,60]}
```

Ordinary settings replies use type=reply, v=1, id, ok, result and bad_word.
`bad_word` is meaningful only for result=settings_invalid. Successful STATUS
uses type=settings and successful GET uses type=settings_data. Error strings:
diagnostic_required, edit_in_progress, begin_required, settings_range_or_view,
settings_range, settings_invalid, crc_mismatch, flash_unavailable_or_failed,
calibration_unavailable, settings_command_or_range. Existing parser errors
syntax and line_invalid still apply. Firmware sends no success before read-back
verification and the final commit. Allow 10 seconds for SAVE; on timeout keep the
UI state uncertain until STATUS/GET resolves it. Do not retry commands concurrently.

## Exact export format and CRC

Schema 1 contains **832 uint32 words / 3328 bytes**. Words 0..31 are global
hardware calibration. Each of five profiles occupies 160 words, starting at
`32 + slot*160`. All offsets below are word offsets, not byte offsets. Encoding
is little-endian, explicitly serialized; no compiler struct padding is exposed.
Unsigned decimal values represent every word, including signed two's-complement
strain scale. Reserved words must be zero; unknown schemas must not be written.

CRC is CRC-32/ISO-HDLC: polynomial 0xEDB88320 (reflected), initial 0xFFFFFFFF,
final XOR 0xFFFFFFFF, over all 3328 serialized bytes. Python reference:

```python
import struct, zlib
crc = zlib.crc32(struct.pack('<832I', *words)) & 0xffffffff
```

Suggested PC export JSON: `{ "schema": 1, "firmware": "1.4.0", "words": [...],
"crc32": 123456789 }`. Read all SAVED chunks for a saved export or EDIT chunks
for a draft. Do not export LIVE after SAVE if the intention is the new settings.
The desktop may also export named human-readable profiles, but the schema and
calibration must remain separate, and binary values must round-trip exactly.
Importing a single profile must not overwrite calibration from another PCB.
BEGIN, upload intended fields, VALIDATE, read back EDIT, independently compute
CRC, and SAVE. Present an explicit Save-to-controller action, not autosave.

## Global calibration words

For each raw ADC channel c=0..3, words 4*c through 4*c+3 contain:

| Relative word | Value / validation |
| --- | --- |
| 0 | Minimum ADC, 0 <= min < centre |
| 1 | Centre ADC, min < centre < max |
| 2 | Maximum ADC, <=4095 |
| 3 | Deadzone in raw counts, < both centre-min and max-centre |

Piecewise linear calibration maps min/centre/max to 0/2048/4095 and maps the
centre deadzone to 2048. Defaults 0,2048,4095,0. Board orientation remains
HID X from inverted raw ADC[1], Y from inverted raw ADC[0]. A small +/-8 HID-unit
neutral band is applied to keyboard direction generation. Analog controls use
calibrated ADC[2] and ADC[3]. Raw telemetry is never remapped.

| Word | Meaning |
| --- | --- |
| 16 | Pressure unloaded ADC, default 4095 |
| 17 | Pressure full ADC, default 0; must be below unloaded |
| 18 | Strain tare ADC, 0..4095 |
| 19 | Signed strain scale, micro-newtons/count; +/-100000000 limit |
| 20 | Bit0 tared, bit1 calibrated; allowed 0,1,3; calibrated requires nonzero scale |
| 21..31 | Reserved zero |

Pressure is normalized to 0..4095 from unloaded to full, clamped outside the
range. Increasing force decreases raw ADC on this board. It requires valid ADC
and a full 32-sample strain window. Calibrate these two pressure endpoints on
the actual assembly. Force calibration is independent: existing STRAIN TARE/CAL
operate in RAM; BEGIN + CAPTURE_STRAIN + SAVE persists their coefficients.
Joystick/analog calibration is computed in the desktop and written via SET.
Do not automatically save taring or continuously estimated gyro bias.

## Profile words (relative to profile base)

| Word | Setting | Accepted range / semantics |
| --- | --- | --- |
| 0 | Transport | 0 diagnostic, 1 BLE, 2 USB |
| 1 | Devices | Bitmask 1 gamepad, 2 mouse, 4 keyboard; diagnostic requires 0, other transports 1..7 |
| 2 | Joystick keyboard | 0 off, 1 threshold arrows, 2 interpolate arrows |
| 3 | Joystick threshold | 1..2047 HID units from centre, default 512 |
| 4 | Ball gamepad mode | 0 off, 1 relative position, 2 easing position, 3 legacy velocity |
| 5 | Optical mouse gain | 1..16000, denominator 1000; default 1000 |
| 6 | Ball stick gain | 1..256 HID units per optical count; default 32 |
| 7 | Relaxation | 1..5000 ms; easing time constant or legacy idle timeout; default 60 |
| 8 | Pressure functions | Bits 0 Y-to-scroll, 1 sensitivity reduction, 2 mapped button; 0..7 |
| 9 | Pressure threshold | 1..4095 normalized pressure; default 2048 |
| 10 | Pressure hysteresis | 0..threshold-1; release at threshold-hysteresis; default 128 |
| 11 | Full-pressure mouse gain multiplier | 1..1000, denominator 1000; default 100 |
| 12 | Pressure scroll divisor | 1..1000 optical counts per wheel step; default 64 |
| 13 | Gyro mode | 0 off, 1 always aiming, 2 button-held aiming, 3 gestures |
| 14 | Gyro activation source | Physical input index 0..17 (see below); default Function=10 |
| 15 | Gyro gain | 1..100 mouse pixels/degree; default 12 |
| 16 | Gesture threshold | 1..240 degrees/second; default 100 |
| 17 | Gesture dwell | 1..1000 ms continuously beyond threshold; default 30 |
| 18 | Gesture cooldown | 1..5000 ms, must be >= pulse duration; default 500 |
| 19 | Emulated press duration | 20..2000 ms; default 100 |
| 20..31 | Reserved | Zero |
| 32..119 | 22 input actions | Four words each; see below |
| 120..127 | Eight LED colours | 0xRRGGBB, 0..0xFFFFFF; zero disables that LED |
| 128..135 | Device name | Eight packed words / 32 bytes; 1..19 printable ASCII characters followed by all zero bytes |
| 136..159 | Reserved | Zero |

Name packing: byte i goes in word 128+i//4, shifted by 8*(i%4). NUL terminator
and all subsequent bytes must be zero. Spaces are supported. The 19-character
limit keeps the full BLE name within legacy advertising capacity.
LED order: D-pad, Back, Start, Function, Y, X, B, A. Stored colours are RGB;
firmware converts to the WS2812 GRB wire order. Defaults are the previously
validated colours at 12/255 brightness. Settings do not command motors.

## Input actions and gamepad vocabulary

Each input i has words `32+4*i`: gamepad mask, keyboard usage, modifier mask,
mouse mask. Zero disables that component. A single physical input may drive
several enabled device classes. Disabled device classes ignore their mappings.

Physical input numbering is the real matrix, not a gamepad tester's labels:

| Index | Source | Index | Source |
| --- | --- | --- | --- |
| 0 | D-pad Up | 1 | A |
| 2 | Select/Back | 3 | Right trigger |
| 4 | D-pad Right | 5 | B |
| 6 | Start | 7 | Left trigger |
| 8 | D-pad Down | 9 | X |
| 10 | Function | 11 | Right side |
| 12 | D-pad Left | 13 | Y |
| 14 | Left side | 15 | Left stick click |
| 16 | Scroll press | 17 | Pressure threshold |
| 18 | Flick left | 19 | Flick right |
| 20 | Flick up | 21 | Flick down |

Gamepad masks expose the controls actually present in this HID descriptor:
bits 0..16 are generic buttons 1..17; bit17 is Generic Desktop Select, bit18
Start, bit19 reserved zero; bits20/21/22/23 are hat Up/Right/Down/Left;
bits24/25 are left-stick X negative/positive, 26/27 left-stick Y negative/positive,
28/29 right-stick X negative/positive, 30/31 right-stick Y negative/positive.
A digital axis action overrides its analog/ball value; opposing digital actions
centre it. Opposing hat directions cancel. Masks allow combined actions, e.g.
button9 + Select or button13 + hat Up. Analog triggers Z/Rz remain ADC controls.

Default logical button labels 1..17 are A, B, X, Y, left/right shoulder (side),
left/right trigger, Back, Start, left-stick click, scroll/right-stick click,
D-pad Up, Down, Left, Right, Function. The editor may label/remap a generic slot
as Guide/Home or another game action, but generic HID has no universal Xbox,
PlayStation or game-specific meaning. Do not promise native console Guide,
XInput rumble or automatic game mapping. This is the complete supported target
catalogue, not a list of every usage on every USB usage page.

Keyboard usages: 0 disabled; 0x04..0xA4, 0xB0..0xDD and 0xE0..0xE7 accepted.
The modifier byte is standard HID: left Ctrl/Shift/Alt/GUI bits 0/1/2/3 and
right Ctrl/Shift/Alt/GUI bits 4/5/6/7. Plain key mappings follow physical hold/
release. A mapping with nonzero modifiers emits one timed chord per rising edge,
with no retrigger until release. A plain mapped modifier usage follows physical
hold. All active inputs merge, so a held modifier can affect other keys just as
on a keyboard. At most six distinct non-modifier keys fit the standard report;
more emit ErrorRollOver until released, preserving modifiers. This keeps BLE
reports within the default ATT MTU. No boot keyboard protocol or LED output
report is advertised. Mouse mask bits 0/1/2 are left/right/middle click.

## Motion behaviour

- Joystick always drives the left stick if gamepad is enabled. Threshold arrow
  mode may hold two diagonal arrow keys. Interpolate mode has 24 sample
  opportunities/second; magnitude controls pulse density, with 20 ms arrow taps.
  Half deflection produces about 12 taps/second, full deflection about 24.
  This is firmware key state; host keyboard repeat/game polling can affect the
  perceived result. No joystick-to-mouse motion.
- Optical axes keep the corrected board transform X=raw Y, Y=-raw X. Mouse
  gain retains subpixel fractions. Relative stick mode integrates displacement
  into a circular radius of 2047 HID units and stays there. Easing mode applies
  decay `position *= tau/(tau+dt)` toward centre, then adds displacement.
  Legacy mode preserves 1.3.x movement-per-sample and idle timeout behaviour.
  No trackball-to-keyboard actions. Mouse and gamepad ball outputs may coexist.
- Pressure Y-to-scroll redirects only optical Y; optical X continues as mouse X.
  Positive downward mouse Y becomes negative wheel motion. Pressure sensitivity
  linearly reduces optical gain toward the configured multiplier; it does not
  rescale gyro motion. The pressure mapped button works on all three devices.
  Magnetic rotation remains mouse wheel (32 detents/revolution); its previous
  gamepad slider is now neutral, per spec 004. Magnetic press is still input16.
- Gyro aiming is mouse motion, always or while the chosen input is held. It
  uses stationary bias estimation (64 samples at 10 ms) before output, including
  always-on mode. Rest the board for about 0.65 s. Board yaw Z -> negative X,
  pitch X -> positive Y; 0.5 degrees/s deadzone. Invalid IMU resets calibration;
  gaps over 100 ms do not produce catch-up motion. Optical sensor absence does
  not disable gyro aiming. No nonstandard gamepad gyro channel is advertised.
- Test gestures are directional angular-velocity flicks, not integrated tilt:
  yaw left/right and pitch up/down. Threshold + dwell triggers one action pulse;
  cooldown and returning both axes below half-threshold are required to rearm.
  Simultaneous threshold crossings choose yaw first. Tune them on the actual
  mechanics; defaults are starting values, not verified recognition quality.
- Timed chords/gestures remain pending across report backpressure. Their timed
  hold begins no earlier than successful report submission for each mapped
  device. USB unmount/suspend and BLE disconnect/suspend reset transient input
  state and discard relative motion. Host receipt is still a hardware test.

Gamepad report ID1 remains 18 bytes; mouse ID2 remains 6 bytes; keyboard ID3 is
8 bytes (modifiers, reserved zero, six usage codes). USB prefixes report IDs;
BLE Report Reference descriptors identify unprefixed report values. Reports
are emitted only for enabled classes. HID gamepad/mouse layouts remain as in
modes.md, except the magnetic slider stays centred and mapping values are now
profile-driven. USB schedules one enabled report every 5 ms, BLE up to one of
each enabled report every 10 ms, subject to transport readiness.

## Flash layout and recovery

Application linker limit is 480 KiB, ending before 0x08078000. Settings use
0x08078000..0x0807FFFF: two independent 16 KiB banks. Each has a 24-byte header,
3328-byte payload and an 8-byte commit at the end. Header includes magic, schema,
size, generation, payload CRC and header CRC. Commit is written last. Boot
selects the newest valid generation with wrap-safe comparison; if neither bank
is valid, it uses defaults. Unsupported schemas are invalid, never interpreted
as current structs. Settings are serialized without pointers or native padding.

Writes are allowed only in diagnostic mode, with CPU2 not booted, PESD clear,
and the flash hardware semaphore acquired. A ROM DFU jump may leave CPU2 active:
if SAVE reports flash_unavailable_or_failed, use a genuine reset/cold boot with
Function held. No flash write can run during BLE command processing. Torn-read
ECC faults in the settings reader invalidate that bank; other NMI causes retain
normal fatal handling. Electrical brownout behaviour must still be tested.

Normal CPU1 downloads that erase only image pages preserve settings. Mass erase,
CPU2 recovery/factory-reset procedures, or old images extending beyond 480 KiB
may destroy them: export first. The desktop uploader must not erase the settings
region during ordinary updates. All flash changes require explicit SAVE; there
is no write-per-input or write-on-boot behaviour.

## Sources and interpretation

- [USB HID Usage Tables 1.5](https://usb.org/sites/default/files/hut1_5.pdf):
  Generic Desktop, Button and Keyboard/Keypad usages underpin the target catalog.
- [Microsoft DirectInput/XUSB mapping](https://learn.microsoft.com/en-us/windows/win32/xinput/directinput-and-xusb-devices):
  host APIs and game mappings differ; generic HID is not XInput emulation.
- [JoyShockMapper](https://github.com/JibbSmart/JoyShockMapper): gyro-to-mouse
  aiming provides context for the user-confirmed always/held aiming modes.
- [reWASD gyro zones](https://www.help.rewasd.com/how-to-remap/gyroscope.html):
  directional gyro zones inform the experimental flick actions. These gestures
  are this firmware's implementation choices, not an industry standard.
- [ST AN5289](https://www.st.com/resource/en/application_note/an5289-how-to-build-wireless-applications-with-stm32wb-mcus-stmicroelectronics.pdf):
  shared flash/radio constraints motivate restricting saves to CPU2-off recovery.
