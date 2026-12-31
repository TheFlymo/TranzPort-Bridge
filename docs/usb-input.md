# TranzPort USB input: button mappings

The initial physical capture had 11 distinct button masks, each followed by
a zero button mask on release. The expanded capture in `capture.txt` was
replayed through the decoded monitor (see [validation](#decoder-validation)).
Names come from the existing implementations; the raw capture does not
label the physical actions.

## Input report layout

The receiver returns 8-byte reports on interrupt IN endpoint `0x81`. Byte
offsets are zero-based.

| Offset | Field |
|---:|---|
| 0 | Unidentified |
| 1 | Status: `00` normal input, `01` online notification, `FF` offline notification |
| 2–5 | Current button state as a **big-endian 32-bit mask** |
| 6 | Jog delta, interpreted as a signed byte |
| 7 | Unidentified |

For normal input reports, a bit going from clear to set is a press; a bit going
from set to clear is a release. Compare the whole mask with the previous
normal input report so a held button is not counted twice and multiple
changed bits can be handled. A zero mask means no buttons are down, not
necessarily that the report is empty. Do not treat an online/offline notification
as an ordinary zero-mask release.

## Observed in the initial capture

| Button | Mask | Press (ms) | Release (ms) |
|---|---:|---:|---:|
| Stop | `0x00010000` | 4200.966 | 4320.951 |
| Play | `0x00100000` | 5008.895 | 5160.955 |
| Record (transport) | `0x00000100` | 5952.927 | 6032.944 |
| Rewind | `0x01000000` | 7120.898 | 7224.938 |
| Punch | `0x00800000` | 8104.943 | 8248.917 |
| Out | `0x20000000` | 8640.915 | 8768.924 |
| In | `0x02000000` | 9000.864 | 9120.923 |
| Loop | `0x00080000` | 9208.904 | 9312.904 |
| Track Solo | `0x00000400` | 10584.844 | 10728.896 |
| Track Record Arm | `0x00040000` | 10960.842 | 11088.863 |
| Track Mute | `0x00400000` | 11168.923 | 11272.903 |

The capture also contains online notifications (`01` at offset 1) and three
jog reports (`FF`, `FF`, `01` at offset 6, or `-1`, `-1`, `+1`). No rotation
direction was labeled, so clockwise versus counterclockwise remains unverified.

## Additional mappings

These masks were not seen in the initial capture. All except Footswitch were
later seen in the expanded capture. Footswitch appears in Ardour's native
implementation only.

| Control | Mask |
|---|---:|
| Battery | `0x00004000` |
| Backlight | `0x00008000` |
| Track Left | `0x04000000` |
| Track Right | `0x40000000` |
| Undo | `0x80000000` |
| Previous Marker | `0x00020000` |
| Add Marker | `0x00200000` |
| Next Marker | `0x00000200` |
| Fast Forward | `0x10000000` |
| Shift | `0x08000000` |
| Footswitch | `0x00001000` |

## Decoder validation

- Replaying the expanded hardware capture produced at least one press and
  release for all 21 documented non-footswitch masks. No footswitch report
  was present. It also contained 13 jog deltas of `+1` and 12 of `-1`.
- The live monitor on the connected receiver decoded a Stop press and release
  and separate offline and online notifications. It sent no output commands.
- Automated tests passed for simultaneous buttons, a button released while
  another is pressed, jog while buttons are held, and status changes. No
  simultaneous button reports were present in the hardware capture.

The operator subsequently confirmed all physical buttons. The saved capture
still does not establish the clockwise/counterclockwise jog signs or show a
held-button combination. Test the footswitch separately if one is attached.

## References

- Ardour 3.5 native TranzPort support: [button IDs and status values](https://github.com/Ardour/ardour/blob/3.5/libs/surfaces/tranzport/tranzport_control_protocol.h#L59-L101)
  and [input decoding](https://github.com/Ardour/ardour/blob/3.5/libs/surfaces/tranzport/buttons.cc#L27-L80).
- [2024 TranzPort OSC-to-Ardour implementation](https://codeberg.org/slash909uk/tranzport_osc_ardour/src/commit/67dd00deb2a41564f9211120bc315686a1d95412/tranzport_osc_ardour.c):
  button masks and status values at lines 65–88, input decoding at lines 474–498.

The implementations were consulted as protocol references; no source code
was imported.
