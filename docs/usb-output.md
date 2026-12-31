# TranzPort USB output

The diagnostic targets receiver `165b:8101`, active configuration 1,
interface 0, and interrupt OUT endpoint `0x02`. Before writing, it waits for a
normal input or online report on interrupt IN `0x81`. These are 8-byte reports.
The utility does not change the USB configuration, detach drivers, update
firmware, or issue any other device commands.

## Documented reports

| Purpose | Bytes, in wire order |
|---|---|
| Indicator | `00 00 ID STATE 00 00 00 00` |
| LCD cell | `00 01 CELL C0 C1 C2 C3 00` |

An indicator state of `01` means on; `00` means off.

| ID | LED |
|---:|---|
| `00` | Record |
| `01` | Track Record |
| `02` | Track Mute |
| `03` | Track Solo |
| `04` | Any Solo |
| `05` | Loop |
| `06` | Punch |

The LCD has two rows of 20 characters. Each cell holds four ASCII
characters. Cells `00`–`04` cover the top row, `05`–`09` the bottom row,
left to right. The diagnostic pads both display lines with spaces.

## Run the test

Build as in the [README](../README.md). Running without `--run` prints the
planned packets without opening USB:

```sh
./build/tranzbridge_usb_output --dry-run
```

Stop the input monitor, keep the handheld controller awake and in range,
and watch its front panel while running. If prompted, press a button within
the 10-second wait for a ready report:

```sh
./build/tranzbridge_usb_output --run
```

All seven indicators are switched off to establish a baseline. Each
indicator then lights by itself for about 0.7 seconds and switches off
before the next one. After Punch turns off, the LCD should read:

```text
TranzPort USB test
LED/LCD diagnostic
```

On success, the test leaves the indicators off and the message on the display. It
replaces the previous display contents and does not attempt to restore them.
USB transfer success confirms receipt by the USB receiver, not that the
wireless handheld displayed the change. Confirm each lamp and both rows
visually.

## Hardware status

The dry run emitted the expected 31 frames in order, and the packet tests
passed. In the first live test the receiver accepted the first baseline
LED-off report, but the second timed out. With the input readiness check
and a one-second write timeout, the receiver provided a ready report but
the first LED-off transfer timed out (`LIBUSB_ERROR_TIMEOUT`, 0 of 8 bytes).
The diagnostic stopped before sending an LED-on or LCD write.

In a subsequent live test, the operator confirmed that all seven LEDs
cycled correctly and the LCD showed both lines of the diagnostic message.
This verifies visible USB output on the physical handheld. Inactivity or
sleep may have contributed to the earlier timeouts, but the cause was not
isolated. Wake the handheld before testing; sleep/wake recovery remains a
separate milestone.

## References

- [Ardour 3.5 endpoint, LED IDs and display dimensions](https://github.com/Ardour/ardour/blob/3.5/libs/surfaces/tranzport/tranzport_control_protocol.h#L55-L76);
  [LED reports](https://github.com/Ardour/ardour/blob/3.5/libs/surfaces/tranzport/lights.cc#L81-L94);
  [LCD cell reports](https://github.com/Ardour/ardour/blob/3.5/libs/surfaces/tranzport/screen.cc#L66-L89).
- [2024 TranzPort OSC-to-Ardour implementation](https://codeberg.org/slash909uk/tranzport_osc_ardour/src/commit/67dd00deb2a41564f9211120bc315686a1d95412/tranzport_osc_ardour.c):
  report formats at lines 45–63 and writes at lines 405–470.

These implementations were consulted for their wire formats. No source code
was imported.
