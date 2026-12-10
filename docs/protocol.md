# Protocol implementation notes

The normative v1 field/command contract is `EWControllerOneTestApp.md` in this
directory. Board `EWControllerOne`, version integer 1, RAM-only calibration.
Unknown additive fields are accepted. Unknown versions disable actuation.
All required fields are validated: JSON integer ranges, exact array lengths,
numeric 0/1 report flags and true JSON booleans for replies/INFO.

The host emits only INFO, PING, REPORT, HAPTIC L/R, STOP, STRAIN TARE and STRAIN
CAL. IDs begin at 1, increment modulo uint32 skipping zero, and reply matching
requires both ID and type. Each open establishes new framing, motion baseline
and handshake. The 2048-byte decoder discards an overlong line through LF and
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
one-second timeout). Close cancels the outstanding request and starts a safety
STOP with a fresh ID, then closes after the reply or 250 ms. DTR deassertion is
the firmware's final stop boundary. Do not treat a timeout as evidence a command
did not execute.
