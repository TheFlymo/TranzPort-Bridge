# TranzPort USB diagnostic

With the TranzBridge receiver connected, build and run the diagnostic with CMake,
pkg-config, and libusb-1.0 installed:

```sh
cmake -S . -B build
cmake --build build
./build/tranzbridge_usb_diag
```

The diagnostic matches USB ID `165b:8101`, prints its descriptors, and attempts
to claim each interface in the active configuration. It immediately releases
each successful claim. No administrator privileges or driver detachment are
needed for the test below.

## Verified hardware result

On Apple Silicon macOS with libusb 1.0.30, the physical receiver opened
successfully. Configuration 1, interface 0 (alternate setting 0), reported two
interrupt endpoints: `0x81` IN and `0x02` OUT, both with an 8-byte maximum
packet size. `libusb_claim_interface(0)` and `libusb_release_interface(0)`
both returned `0`; the diagnostic exited with status `0`.

This verifies enumeration and interface access only. No endpoint data was
read or written.

## Capture interrupt input

After building, start the read-only monitor:

```sh
./build/tranzbridge_usb_monitor
```

Once it reports it is ready, press and release one button at a time, leaving
a pause between actions. For the jog wheel, try one detent clockwise, pause,
then one detent counterclockwise. Each line shows elapsed milliseconds since
capture started, the received byte count, and the raw bytes in hexadecimal.
Press Ctrl-C to stop. To save the packet lines while watching them, run
`./build/tranzbridge_usb_monitor | tee capture.txt`.

The monitor reads only interrupt IN endpoint `0x81` and sends no TranzPort
output commands. It does not decode or filter the reports.

On the physical receiver, a smoke test captured six 8-byte reports, including:

```text
+7.338 ms  len=8 00 FF 00 00 00 00 00 00
+1935.371 ms  len=8 00 01 00 00 00 00 00
```

These bytes have not been attributed to specific buttons or wheel movements.
A separate run received no reports and exited cleanly on Ctrl-C.

See the [USB input mappings](docs/usb-input.md) for the button masks and the
hardware validation results.

## Validate decoded input

Build as above, then run the live decoder with all buttons initially released:

```sh
./build/tranzbridge_usb_monitor --decoded | tee decoded.txt
```

1. Press and release each button individually. Compare the printed `PRESS`
   and `RELEASE` names with the physical labels and the
   [mapping table](docs/usb-input.md). Check transport Record and Track Record
   Arm separately. Record anything that emits no report; test the footswitch
   only if one is attached.
2. Hold Shift, press Play, and turn the jog wheel before releasing either
   button. Look for `HELD Shift + Play` while both are down and a `JOG` delta
   without an extra press. Release Play first, then Shift: `HELD` should go
   back to `Shift`, then `(none)`.
3. Turn the wheel one detent clockwise, pause, then one detent
   counterclockwise. Record the sign for each physical direction; the monitor
   prints the raw signed delta rather than assuming a direction.

Press Ctrl-C to stop. To decode an existing raw capture without opening USB:

```sh
./build/tranzbridge_usb_monitor --replay capture.txt
```

The decoder displays status notifications separately from button edges,
preserves timestamps, and shows unknown button bits in hex. Neither live mode
sends TranzPort output commands. Complete the labeled hardware checks before
moving on to USB output.

## Test LEDs and LCD

The [USB output diagnostic](docs/usb-output.md) previews its packets by
default. `--run` explicitly enables the documented LED sequence and writes
the LCD test message. Stop the input monitor first and watch the handheld to
verify the results.

## REAPER integration research

See the [native REAPER MIDI protocol notes](docs/reaper-midi.md) for the
verified message formats, control coverage, and instructions for running the
physical USB-to-CoreMIDI bridge.

Use the [manual reliability acceptance checklist](docs/reliability-acceptance.md)
for USB reconnection, sleep/wake, REAPER restart, idle CPU, and shutdown tests.

For the Apple Silicon menu-bar app, see the
[macOS packaging instructions and acceptance checklist](docs/macos-app.md).
