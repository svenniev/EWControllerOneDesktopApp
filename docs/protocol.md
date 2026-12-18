# Protocol implementation notes

The normative v1 field/command contract is `EWControllerOneTestApp.md` in this
directory, extended by `profiles.md` and [DesktopAppDisplayAndBattery.md](DesktopAppDisplayAndBattery.md) for firmware 1.5.0. Board `EWControllerOne`,
version integer 1. TARE/CAL operate in RAM; schema-2 settings persist calibration.
Unknown additive fields are accepted. Unknown versions disable actuation.
All required fields are validated: JSON integer ranges, exact array lengths,
numeric 0/1 report flags and true JSON booleans for replies/INFO.

The host emits INFO, PING, REPORT, HAPTIC L/R, STOP, STRAIN TARE/CAL and the
documented SETTINGS commands. IDs begin at 1, increment modulo uint32 skipping zero, and reply matching
requires both ID and type (an error `reply` may reject a settings request).
Each open establishes new framing, motion baseline
and handshake. The 4096-byte decoder discards an overlong line through LF and
resynchronizes. A malformed JSON object never poisons the next complete line.

Freshness uses monotonic host arrival time and max(500 ms, 3 * report interval).
Sensor flags do not imply link failure. Sequence gaps and device `dropped` are
separate counters. A backwards modular uptime or sequence indicates reboot;
natural uint32 wrap is forward progress. Reboot clears pending requests and
requires a fresh INFO/REPORT handshake. Extremely long outages or out-of-order
reports can be ambiguous; this conservative detector may re-handshake.

Trackball uses `int64((new - old) mod 2^32)` adjusted by -2^32 for the upper half
of the range. `paw_delta` is displayed only, never accumulated. ADC references,
strain values and force are gated by their flags in the display. GPIO lines are
independent. Display percentages are raw ADC / 4095; they are not calibration.

An ordinary STOP waits for the current request to finish (at most its remaining
one-second timeout; SAVE permits ten seconds). Close cancels the outstanding request and starts a safety
STOP with a fresh ID, then closes after the reply or 250 ms. DTR deassertion is
the firmware's final stop boundary. Do not treat a timeout as evidence a command
did not execute.

Settings transfer pauses REPORT, serializes GET chunks of at most 16 words,
validates schema-2 fields and CRC32 over all 992 little-endian uint32 words,
and checks EDIT before SAVE and SAVED afterwards. SAVE timeout does not cause a
replay: STATUS/SAVED reconcile it. Disconnect retains the desktop draft and
forces a fresh read. Calibration import is explicit; profile imports preserve
the first 32 calibration words and 160 board-wide words. The application
requires five slots, schema 2 and 992 words before transfer. Upload verification
requires persisted=true and migrated=false even for an identical image.
Only restart_required indicates that SAVED differs from LIVE.

Reports of 2047 bytes before LF fit with framing headroom. New power, battery,
wake, OLED, IR and haptic fields are range checked when present, with empty
CSV cells for missing optional data. Physical haptic duty reflects the LIVE
motor cap. The test buttons use the default 10% request.
