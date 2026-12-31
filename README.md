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
