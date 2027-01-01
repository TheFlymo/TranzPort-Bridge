# TranzPort Bridge

**Give your Frontier Design TranzPort a second life on a modern Mac.**

The TranzPort made it possible to control a recording session from across the
room. TranzPort Bridge brings that workflow back: plug in the original
TranzBridge USB receiver, wake the wireless handheld, and control REAPER
without the original Frontier software.

**[Download TranzPort Bridge for Apple Silicon](https://github.com/TheFlymo/TranzPort-Bridge/releases/download/v0.1.0-rc.2/TranzPort-Bridge-arm64.zip)** · [Release notes](https://github.com/TheFlymo/TranzPort-Bridge/releases/tag/v0.1.0-rc.2)

The download is an **ad hoc-signed test build**, not a notarized release.
If macOS blocks the downloaded copy, [build it locally](#build-from-source)
instead of changing your security settings. This repository is private;
GitHub downloads require repository access.

## What works

- **Control REAPER from the handheld:** use transport buttons, the jog wheel,
  track selection, and supported Shift actions through REAPER’s native
  Frontier TranzPort control surface.
- **Get feedback on the TranzPort:** supported LEDs and the two-line LCD
  reflect REAPER’s state. The bridge can reconnect after USB removal and
  recover after REAPER restarts or the Mac or handheld sleeps.
- **Run from the menu bar:** `TP` shows receiver and handheld status and offers
  Start, Stop, Restart, and diagnostic logs. No Dock icon or Terminal window.

The bridge uses libusb and CoreMIDI in user space. **No legacy drivers, kernel
extensions, administrator privileges to run, or changes to macOS security are
required.** The app bundles libusb, so Homebrew is not needed on the target Mac.

## Requirements and compatibility

| Platform | Status |
| --- | --- |
| Apple Silicon, macOS Sequoia **15.7.1** | Tested with the original TranzPort and TranzBridge USB receiver, using REAPER’s native control surface. |
| Other Apple Silicon macOS versions | The downloadable bundle requires macOS **15.0 or later**, but other versions have not been verified. A source build for macOS 13–14 may be possible with a compatible libusb build. |
| Intel Macs | No Intel bundle is provided or tested. An x86-64 build may be feasible, but would require changes to the arm64-only packaging and separate validation. |

Other DAWs, Windows, and Linux are not supported by this app.

## Install and configure REAPER

1. Unzip the download and copy **TranzPort Bridge.app** into **Applications**.
   Quit any previous bridge or probe, then open the app. Look for **TP** in
   the menu bar.
2. Plug in the original **TranzBridge** receiver and wake the handheld. The
   menu should show **Receiver: Connected** and **Handheld: Online**.
3. In REAPER, open **Preferences → Control/OSC/web → Add**, then select
   **Frontier Tranzport**.
4. Set the surface’s ports as shown below, then click **OK** and **Apply**.
   Use these ports for the control surface only; leave them disabled as
   ordinary track MIDI devices in **MIDI Devices**.

| REAPER setting | Port |
| --- | --- |
| MIDI input | `TranzPort to REAPER` |
| MIDI output | `REAPER to TranzPort` |

With REAPER focused, try **Play** and **Stop**. Toggle **Repeat** to check the
Loop LED, or move the edit cursor to check the LCD. If the ports are missing,
reopen REAPER’s Preferences while the bridge is running.

## Build from source

On an Apple Silicon Mac, install Apple’s command-line tools, CMake,
pkg-config, and libusb development files. Homebrew is one option for build
dependencies: `brew install cmake pkgconf libusb`.

```sh
bash tools/package-macos.sh
```

This runs the automated tests and creates `build/package/TranzPort Bridge.app`.
See [macOS packaging](docs/macos-app.md) for signing and notarization options.

## Known limitations

- After handheld sleep, the LCD may refresh only partially until you use a
  display-related control on the handheld.
- REAPER’s native mapping does not provide a dedicated Punch button action or
  Punch LED feedback. Footswitch behavior has not been verified.
- The selected-track meter glyph fix passes automated tests. Physical meter
  rendering still needs confirmation using the [live meter diagnostic](docs/reaper-midi.md#live-selected-track-meter-diagnostic).
- **Launch at Login** is available as an opt-in setting; a full logout/login
  cycle has not yet been validated.

## Documentation

- [USB diagnostics and development tests](docs/usb-diagnostics.md)
- [USB input mappings](docs/usb-input.md) and [LED/LCD output protocol](docs/usb-output.md)
- [REAPER MIDI protocol and live meter diagnostic](docs/reaper-midi.md)
- [Hardware reliability checklist](docs/reliability-acceptance.md) and [menu-bar app acceptance checklist](docs/macos-app.md#manual-acceptance-checklist)

## Acknowledgements

Thanks to **Frontier Design Group** for the original hardware and **Cockos**
for publishing [REAPER’s native TranzPort implementation](https://github.com/justinfrankel/reaper-sdk/blob/007f08b5e19c4434da243db85dfd4563b695b80c/reaper-plugins/reaper_csurf/csurf_tranzport.cpp).
The [Ardour implementation](https://github.com/Ardour/ardour/tree/3.5/libs/surfaces/tranzport),
the [historical Linux driver](https://github.com/torvalds/linux/blob/ce49b6289fa3878b190f15192e54bb23dca552b6/drivers/staging/frontier/tranzport.c),
and the [TranzPort-to-Ardour OSC project](https://codeberg.org/slash909uk/tranzport_osc_ardour)
helped document the hardware protocol. USB communication is built on
[libusb](https://libusb.info/).
