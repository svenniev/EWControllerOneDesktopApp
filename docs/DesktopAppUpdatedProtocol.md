# EW Controller One desktop app update for firmware 1.4.0

Implement profile editing and persistent hardware calibration in the existing
Windows test application. Firmware work is complete separately; this document
is the input contract for the desktop application's agent. Do not implement
another firmware format or change the device protocol. Preserve existing
raw-input diagnostics and bounded motor controls.

## Required companion contract

Read `B:/2026/EW Controller One/CubeMX/docs/profiles.md` in full. It is the
canonical schema-1 specification, including every field offset, validation
range, action target, command/reply, byte encoding, CRC and startup behaviour.
Read docs/protocol.md for existing diagnostic commands, docs/modes.md for HID
report layout, and this directory's EWControllerOneTestApp.md for the original
application architecture and UX requirements. This update supersedes its claims
that calibration cannot persist and that firmware has no profiles/HID support.
Do not assume the previous test app's display axis mapping is board wiring.

## User experience

Add a Profiles tab without removing Upload Firmware, Calibrations or Test.
Show five named slots: None, A, B, X, Y. Each edits transport (BLE/USB/diagnostic),
enabled Gamepad/Mouse/Keyboard classes, device name, mappings, motion settings
and eight RGB LED colours. Names are 1..19 printable ASCII characters. A profile
set to diagnostics must have device mask zero. Show the hardware physical
button names and matrix indices from the contract alongside the logical targets.

Provide a complete target picker: gamepad generic buttons 1..17, Start/Select,
hat directions and digital stick directions; standard Keyboard/Keypad usages
and left/right Ctrl/Alt/Shift/GUI; mouse left/right/middle. An input may map to
multiple enabled device classes. Explain that modified keyboard mappings are
one timed chord on press, while unmodified keys follow the physical hold.
Offer keyboard capture and a key picker, storing HID usages, not Unicode text.
Show the six-key rollover limit and avoid claiming media-key or XInput support.

Expose joystick threshold/interpolated arrow modes, ball relative/easing/legacy
stick modes and gain, optical mouse sensitivity, pressure functions/threshold/
hysteresis/full-pressure sensitivity, gyro off/always/held/gesture modes and
flick tuning. Use sensible bounded numeric controls; show units and enum labels.
Mark flick gestures as experimental until tested on the mechanical prototype.
LED controls use RGB, not GRB, and show the physical LED order.

Keep hardware calibration in the Calibrations tab, separate from profile edits.
Capture min/centre/max/deadzone for all four raw ADC channels and unloaded/full
pressure endpoints. Calibration applies to all slots and stays with this PCB.
Use STRAIN TARE/CAL for force calibration and SETTINGS CAPTURE_STRAIN to stage
those coefficients. TARE/CAL alone does not save. Explain unloaded/full pressure
calibration versus force in mN. Never silently import calibration from a profile
created for a different PCB.

## Connection and transaction flow

Show recovery instructions: hold actual Function (row 2, column 2, matrix bit10)
while powering/resetting, then release. It always opens diagnostics even if Y
was reconfigured. Default Y also opens diagnostics. Normal BLE mode no longer
has a COM port; USB HID modes do not either. USB diagnostics remain available
without BLE radio firmware or sensors.

1. Open a user-selected COM port with DTR, request INFO; detect firmware 1.4.0
   and settings_schema=1. Older firmware remains usable for diagnostics and
   gets a clear 'profile editing requires 1.4.0' state, not parser errors.
2. Use REPORT 0 while importing/exporting. Read SETTINGS STATUS and all SAVED
   words with GET chunks of at most 16. Distinguish persisted=false defaults,
   LIVE boot state, SAVED flash state and the unsaved desktop draft.
3. Edit locally without device writes. On Save-to-controller: BEGIN, SET changed
   words (or all words for full import), VALIDATE, GET EDIT for read-back, compute
   CRC independently over all 832 little-endian words, then SAVE crc.
4. Check every ID/ok response. Serialize commands; allow a 10-second SAVE timeout.
   After success read STATUS/SAVED and show 'Saved; reset to activate'. No
   automatic reset, DFU request or hardware flash. Never say settings are active
   merely because SAVE succeeded. User selects a slot during the next reset.
5. On cancellation send ABORT. Disconnect/DTR loss/suspend discards the device
   transaction; keep the local draft if desired. A reconnect must renegotiate
   state. If SAVE times out, reconcile STATUS/SAVED before retrying or claiming
   failure; the commit may have succeeded before the reply was lost.
6. Restore the user's telemetry interval after the transfer. Keep diagnostics
   available if a field fails validation; highlight bad_word through the schema
   rather than displaying only a raw offset. Do not repeatedly auto-save.

SETTINGS commands are diagnostic-only. See the contract for exact syntax and
error strings. PING/INFO/REPORT/STRAIN/HAPTIC and protocol-v1 report units remain
compatible. Settings JSON types are settings, settings_data and reply; tolerate
unknown additive fields. Device polling continues during ordinary edits; SAVE
stops motors and can briefly stall serial service while flash is erased.

## Import/export and recovery

Provide full-settings export/import using schema, firmware, 832 unsigned words
and CRC32. Verify schema, count, integer range, CRC and semantic ranges before
staging. Preserve reserved zeros. Encode negative strain scale as two's-complement
uint32. Provide separate per-profile exports by copying one 160-word slot;
never overwrite the 32 calibration words during a profile-only import.

A Restore defaults action changes the draft and still requires explicit Save.
Function recovery cannot be overridden by imported data. Retain the five current
factory modes including Y diagnostics, and expose Y as editable. Explain that
changing BLE name/device classes produces a new identity and requires pairing;
renaming alone on other firmware does not invalidate host HID caches. Mapping
or calibration changes do not change identity. Do not automatically delete
Windows pairings. Multi-profile bond behaviour still needs PCB acceptance.

Ordinary firmware upload must preserve 0x08078000..0x0807FFFF (32 KiB settings).
Use image-page erase; do not mass erase as a routine update. Export before
procedures that can factory-reset CPU2/flash. Build artifacts remain firmware
files, not configuration exports.

## Required desktop tests

Extend fake transport/simulator for schema 1 and both saved/unsaved states.
Test fragmented/coalesced JSON, all GET chunks, malformed/out-of-range fields,
wrong CRC/schema, timeout-after-commit reconciliation, save read-back mismatch,
disconnect during edit, imported profile/calibration separation, name packing,
signed strain scale, reserved zero fields and old-firmware compatibility.
Use Python zlib.crc32(struct.pack('<832I', *words)) as an independent CRC oracle.
Test each UI field's word offset, keyboard modifiers, physical trigger mapping,
RGB ordering and detection of a changed BLE identity. Do not infer illumination,
motor movement, BLE pairing or input receipt from simulator success.

Firmware artifacts and automated test evidence are in docs/validation.md.
Hardware is deliberately not connected for this implementation; flashing and
manual acceptance will be performed later.
