# Native REAPER MIDI compatibility

## What the SDK establishes

Cockos publishes the built-in [TranzPort control-surface implementation][sdk].
It registers as `TRANZPORT` (`Frontier Tranzport` in the configuration dialog)
and opens standard MIDI input and output devices selected by the user. The
source uses no TranzPort USB calls or vendor-driver handshake. This makes
a virtual MIDI bridge viable for the supported features. It does not prove
that the installed REAPER binary sees the virtual endpoints or behaves
identically to the published source.

The SDK file declares the LGPL. The bytes below are protocol facts; no SDK
source code is imported.

### Controller to REAPER

Send MIDI channel 1 Note On (`90`) with velocity `7F` for press and `00`
for release. The native decoder treats only `7F` as pressed and does not
handle the separate `80` Note Off status.

| Control | Note (hex) |
|---|---:|
| Track Record Arm | `00` |
| Track Solo | `08` |
| Track Mute | `10` |
| Track Left / Right | `30` / `31` |
| Undo | `4C` |
| Add / Previous / Next Marker | `52` / `54` / `55` |
| Loop / In / Out | `56` / `57` / `58` |
| Rewind / Fast Forward | `5B` / `5C` |
| Stop / Play / Record (transport) | `5D` / `5E` / `5F` |
| Shift | `79` |

Jog uses `B0 3C vv`: bits 0–5 are magnitude, and bit 6 marks a negative
delta. For example, `01` means +1 and `41` means −1; `FF` is not a valid
MIDI data byte. For larger USB deltas, split into chunks of at most 63 in
seek/level/pan modes, but account for the fact that the native shifted jog
changes modes once per message. Test the physical wheel sign in REAPER
before choosing its direction. For one USB report containing several edges,
send any Shift edge before dependent presses and before the jog message,
so REAPER uses the modifier state from that report.

There are no dedicated cases for Punch, Battery, Backlight, or Footswitch
in the published native MIDI input handler. Do not guess note numbers for
them. If Punch or a footswitch action is required, consider a separate
REAPER action/OSC mapping only after testing the native path.

### REAPER to controller

The native surface delivers LED feedback as `90 note vv` (`7F` on, `00` off).

| Note (hex) | USB LED ID |
|---:|---:|
| `5F` | `00` Record |
| `00` | `01` Track Record |
| `10` | `02` Track Mute |
| `08` | `03` Track Solo |
| `73` | `04` Any Solo (can blink) |
| `56` | `05` Loop |

No Punch LED update appears in the published surface. LCD updates are
`F0 00 01 40 10 00 pp <text bytes> F7`, where `pp` is a linear character
offset `0`–`39`. REAPER can write partial spans crossing cell or row
boundaries. Maintain a 40-character shadow buffer, bounds-check the span,
and emit only the affected four-character [USB cells][usb]. Allowlist the
known feedback messages; never forward arbitrary SysEx to USB.

The LCD character data includes native meter glyphs `00`–`07`, not just
printable ASCII. These bytes, including a zero inside a span, are forwarded
unchanged as character data. Other nonprinting 7-bit bytes are still rendered
as spaces.

## Verified CoreMIDI behavior

A local loopback test on Apple Silicon macOS exercised virtual endpoints
created with the protocol-aware CoreMIDI API (available since macOS 11).
A legacy MIDI packet-list client received `90 5D 00` unchanged from the
virtual source. In the other direction, its `90 56 7F` arrived at the virtual
destination as a MIDI 1.0 UMP. A representative LCD SysEx sent by the legacy
client also arrived as SysEx7 start and end UMPs, with `F0` and `F7`
represented by framing rather than payload bytes.

The local probes used only their own virtual endpoints. A subsequent
operator test with the installed REAPER confirmed the native surface in both
directions: the probe's Play command started playback with REAPER focused,
and timeline changes produced MIDI feedback. The probe log contained both
SysEx7 LCD traffic and channel-1 feedback for the six documented LEDs.
Behavior with REAPER in the background was not established.

## Test the native surface in REAPER

Build with CMake and run `./build/tranzport_midi_probe` on macOS 11 or later.
The probe prints its PID and the exact commands to send Play, send Stop, or
quit. It uses CoreMIDI only, with no USB access. Keep it running while setting
up the surface:

1. In a scratch project, open **REAPER → Settings/Preferences →
   Control/OSC/web**. Click **Add** and select **Frontier Tranzport**.
2. Set **MIDI input** to **TranzPort to REAPER** and **MIDI output** to
   **REAPER to TranzPort**. Click **OK**, then **Apply**. Leave these two
   ports disabled as ordinary devices under **MIDI Devices** so only the
   control surface uses them. If the names are missing, reopen Preferences
   or relaunch REAPER while the probe is running.
3. Run the probe's printed Play and Stop commands and watch REAPER's
   transport. To exercise feedback, toggle Repeat and move the edit cursor
   or select another track. The probe logs the received UMP words. A
   Repeat update on group 0 appears as `2090567F` (on) or `20905600` (off).
   LCD SysEx7 spans appear as UMPs of message type `3` (first hex digit).

## Use the physical USB bridge

Stop `tranzport_midi_probe`, `tranzbridge_usb_monitor`, and any USB diagnostic
before running the bridge. The bridge needs exclusive access to the receiver
and refuses to publish duplicate MIDI port names.

```sh
cmake -S . -B build
cmake --build build --target tranzport_bridge
./build/tranzport_bridge --run
```

The bridge publishes the same port names as the probe using the protocol-aware
CoreMIDI [source][source] and [destination][dest] APIs. REAPER may need its
input/output selections reapplied after replacing the probe or upgrading from
an older bridge. The bridge's fixed CoreMIDI IDs are `0x54505A01` for the
source and `0x54505A02` for the destination. It refuses to overwrite an
endpoint that already owns either ID. No IAC driver or custom REAPER plug-in
is needed. Wake the handheld and keep REAPER focused for the first test.

1. Press Play and then Stop on the handheld.
2. Test a shifted action and jog in both directions. If the jog direction
   is backwards, restart with `--run --reverse-jog`.
3. Move the edit cursor or playhead and check for LCD updates. Toggle Repeat
   and observe the Loop LED. Test track mute, solo and record-arm feedback
   in the scratch project.

Add `--trace` to see translated MIDI messages and successful USB output
reports in the terminal.

### Live selected-track meter diagnostic

1. Stop the bridge from the menu-bar app (or quit the app) and stop any
   diagnostic already using the receiver.
2. Run the updated helper in Terminal. For a bundle copied to Applications:

   ```sh
   "/Applications/TranzPort Bridge.app/Contents/MacOS/tranzport_bridge" --run --trace-meter
   ```

   From the project, use `./build/tranzport_bridge --run --trace-meter` after
   rebuilding, or run the helper at the corresponding path inside the test
   bundle. The diagnostic publishes the same MIDI port names and IDs.
3. In REAPER, select a track with a playing audio item. Verify that the
   track's meter in REAPER shows a signal and that the TranzPort LCD shows
   the expected track name. If necessary, use the TranzPort track buttons
   to select that track.
4. Look for `MIDI meter [20–25]` and `USB meter [20–25]` lines. Each shows the
   latest six character positions in hex: `00`–`07` are bar glyphs, `20` is a
   blank and `--` is a position not yet observed. The USB lines are printed
   only after a successful write and may trail or skip MIDI lines because
   display cells are sent separately and repeated updates are coalesced.
5. Watch the physical LCD for moving bars while the other display text
   remains readable. Press Ctrl-C, then start the menu-bar bridge again.

If only spaces arrive in `MIDI` lines, confirm REAPER's selected-track
signal and the surface's MIDI output assignment. If glyphs appear in `MIDI`
but not in `USB`, check the handheld's link and USB write errors. If both
sides show glyph bytes but no bars are visible, record the LCD behavior and
the diagnostic lines; the logged USB success alone does not confirm the
handheld rendered them.

The bridge queues incoming MIDI feedback and handles USB writes outside
the CoreMIDI callback. It accepts only the documented native LED and LCD
feedback, coalesces LCD cells, and tracks link status. The CoreMIDI ports
stay available while the receiver is absent; the bridge looks for exactly
one receiver about once per second. It releases held MIDI buttons on
receiver removal, radio offline, or shutdown and resends known feedback
after the handheld returns. When REAPER quits, the bridge keeps its CoreMIDI
ports, clears the six supported feedback LEDs and LCD, and accepts new
feedback from the next REAPER session. Native REAPER restart and macOS
sleep/wake passed manual hardware acceptance. After handheld sleep, the LCD
can remain partially refreshed until a display-related control is used on
the handheld. See the [release candidate acceptance notes](reliability-acceptance.md#release-candidate-acceptance).
Use Ctrl-C to stop.

The bridge startup test claimed the physical receiver, published both ports,
and received handheld online/offline reports. Recorded REAPER traffic also
replayed through the translator into valid LED and LCD reports without
opening USB. Live transport, LED, and LCD behavior with this combined bridge
still needs operator confirmation.

[sdk]: https://github.com/justinfrankel/reaper-sdk/blob/007f08b5e19c4434da243db85dfd4563b695b80c/reaper-plugins/reaper_csurf/csurf_tranzport.cpp
[usb]: usb-output.md
[source]: https://developer.apple.com/documentation/coremidi/midisourcecreatewithprotocol(_:_:_:_:)
[dest]: https://developer.apple.com/documentation/coremidi/mididestinationcreatewithprotocol(_:_:_:_:_:)
