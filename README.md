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

See the [USB input mappings](docs/usb-input.md) for the button masks identified
in a later capture and the remaining reference-only mappings.
