# EW Controller One desktop app update for firmware 1.6.0

Add **Threshold WASD** and **Interpolated WASD** to the existing left joystick
keyboard selector in all five Profiles slots. Keep the existing arrow values
and defaults. This release extends one enum in the existing settings record.

## Required companion contract

Use [profiles.md](../profiles.md) for profile offsets, keyboard behaviour,
transactions and validation. Use [power.md](../power.md) for schema 2, the
992-word CRC and global settings. See [protocol.md](../protocol.md) for CDC
framing. The earlier [desktop handoff](DesktopAppUpdatedProtocol.md) describes
the original 832-word format for firmware 1.4.0.

## User experience

Use these exact values for the selector, the local draft and exports.

| Value | Label | Behaviour |
| --- | --- | --- |
| 0 | None | No joystick key output. Factory default in every slot. |
| 1 | Threshold arrows | Hold arrow keys beyond the threshold. |
| 2 | Interpolated Arrows | Tap arrow keys according to deflection. |
| 3 | Threshold WASD | Hold movement keys beyond the same threshold. |
| 4 | Interpolated WASD | Tap movement keys according to deflection. |

| Stick direction | Arrow usage | WASD usage |
| --- | --- | --- |
| Up | Up 0x52 | W 0x1A |
| Left | Left 0x50 | A 0x04 |
| Down | Down 0x51 | S 0x16 |
| Right | Right 0x4F | D 0x07 |

The firmware sends standard HID Keyboard/Keypad usages on page 0x07 via
report ID 3. It adds no Shift modifier. Host layout and held modifiers affect
the resulting text. The desktop app only stores the mode number. Leave the
individual button mappings and D-pad assignments intact.

- Enable the selector for USB or BLE HID with Keyboard enabled (device mask
  `& 0x04`). Preserve the stored choice when the device class is disabled.
  A diagnostic slot requires a zero device mask. Gamepad and mouse can coexist
  with Keyboard. Changing only this selector preserves BLE identity. Enabling
  Keyboard changes the device mask and can require pairing the new identity.
- Show the existing threshold control for **1 and 3**. Keep it in the valid
  range 1..2047, default 512, even when inactive. Each calibrated axis must
  exceed the threshold in magnitude to hold a key. At equality the key
  releases. Both layouts suppress offsets within 8 counts of centre.
- For **2 and 4**, preserve the threshold but disable its control. Firmware
  offers 24 tap opportunities per second per axis. Each tap lasts 20 ms.
  Half deflection gives about 12 taps per second, full deflection about 24.
  Profile word 19 controls timed actions separately. No new rate field is needed.
- Diagonals combine two keys. Up-right holds W+D in mode 3 when both axes
  exceed the threshold. In mode 4, each axis contributes its own tap rate.
  The six-key rollover limit and the analog gamepad axes remain unchanged.

## Connection and transaction flow

1. Hold Function during reset to open diagnostic CDC. Assert DTR, request
   `INFO` and `SETTINGS STATUS`. Firmware 1.6.0 reports JSON v1, five slots,
   `settings_schema=2`, `schema=2` and `words=992`. Compare firmware versions
   numerically. Schema 2 alone cannot distinguish 1.5.7 from 1.6.0.
2. Offer values 3 and 4 on supported schema-2 firmware from 1.6.0 onward.
   Keep the existing 0..2 editor for earlier profile firmware. If the version
   is unknown, keep the draft and require a compatible version before writing
   WASD values. The BLE-mode USB status report ID 4 starts with payload bytes
   `01 06 00`. It remains read-only. Use CDC for editing.
3. Read SAVED in chunks of up to 16 words. Keep the local draft separate
   from the LIVE boot snapshot. The zero-based profile base is
   `32 + 160 * slot`. Devices, joystick mode and threshold use offsets
   +1, +2 and +3 respectively. All indices below are uint32 word indices.

| Slot | Base | Devices | Joystick mode | Threshold |
| --- | ---: | ---: | ---: | ---: |
| 0 None | 32 | 33 | 34 | 35 |
| 1 A | 192 | 193 | 194 | 195 |
| 2 B | 352 | 353 | 354 | 355 |
| 3 X | 512 | 513 | 514 | 515 |
| 4 Y | 672 | 673 | 674 | 675 |

For example, the following transaction stages Interpolated WASD for the
factory USB B slot. Its initial mask is 3, so enabling Keyboard yields 7.
For other profiles preserve the existing classes with `mask | 4` when the
user enables Keyboard. Mode changes alone write only the joystick mode word.

```text
10 SETTINGS BEGIN
11 SETTINGS SET 353 7
12 SETTINGS SET 354 4
13 SETTINGS VALIDATE
14 SETTINGS GET EDIT 353 3
```

With the default threshold the read-back is

```json
{"type":"settings_data","v":1,"id":14,"ok":true,"offset":353,"data":[7,4,512]}
```

Serialize commands and check each ID and ok flag. A SET can succeed before
semantic validation. For example, value 5 at word 354 causes VALIDATE or
SAVE to return `settings_invalid` with `bad_word=354`. Highlight the B slot
selector. On cancellation send `SETTINGS ABORT`.

For an explicit Save, verify all 992 EDIT words and compute CRC-32/ISO-HDLC
over the full 3968-byte little-endian payload. The independent Python check
is `zlib.crc32(struct.pack('<992I', *words))`. Send `<id> SETTINGS SAVE <crc>`
using the unsigned decimal CRC. Verify STATUS and SAVED, restore telemetry,
and show "Saved. Reset to activate." On timeout reconcile SAVED before any
retry. The next reset selects the slot. There is no new command or automatic
flash, reset or pairing action.

## Import/export and recovery

Keep schema 2 exports and 160-word individual profile exports compatible.
Preserve the 32 calibration words, other slots and global words 832..991 on
a profile-only import. Keep the existing schema-1 import path for old files.
Validate mode values in every slot. If a target lacks WASD support, identify
each affected slot and block the incompatible save. Let the user explicitly
select a supported alternative or upgrade firmware. Never silently remap.

Before downgrading, export a backup, set all five slots to values 0..2 and
save on 1.6.0. Older firmware rejects a bank containing either new value,
even if Keyboard is disabled. It may load an older bank or factory defaults.
Function recovery remains available.

## Required desktop tests

- Simulate 1.5.7 and 1.6.0 with identical schema and count. Check version
  handling, including 1.10.0, missing versions and reconnects.
- Round-trip all five modes in each slot across edit, read-back, save, reset,
  full export and profile-only import. Check that unrelated words stay intact.
- Exercise invalid mode 5, threshold bounds, keyboard mask toggles, cancellation,
  CRC mismatch and older-target rejection without discarding the local draft.
- On USB and BLE hardware, check each direction, diagonals, release at centre,
  half and full tap rates, and concurrent gamepad output. Observe HID key
  transitions separately from OS auto-repeat.

Firmware test evidence is in [validation.md](../validation.md).
