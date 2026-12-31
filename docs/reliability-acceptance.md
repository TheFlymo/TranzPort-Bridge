# TranzPort reliability: manual hardware acceptance

Use the connected TranzBridge, the wireless TranzPort, and a scratch REAPER
project. Record the macOS and REAPER versions, commit, and pass/fail for each
case. Keep the previous `known-good-reaper-usb` tag available for comparison.
No GUI, installer, or automatic startup is required.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
./build/tranzport_bridge --run 2>&1 | tee build/reliability.log
```

Stop any earlier probe or bridge first. In REAPER add the **Frontier
Tranzport** control surface: MIDI input **TranzPort to REAPER**, MIDI output
**REAPER to TranzPort**. Leave those ports disabled as ordinary track MIDI
devices. Reapply the selections once if migrating from a bridge that used
automatically assigned IDs.

| Case | Action | Pass criteria |
|---|---|---|
| Baseline | With REAPER focused, press Play/Stop, use jog in both directions, try a Shift chord, toggle Repeat, and move the edit cursor. | Normal transport and jog; Loop LED and LCD follow REAPER. |
| Receiver absent at startup | Start the bridge with its receiver unplugged. Open REAPER, then plug it in. | The MIDI ports are available before insertion and the receiver opens automatically. No per-scan warning spam. |
| USB removal and reinsertion | Hold Shift or Rewind while unplugging the receiver. Release it, then reinsert and wake the handheld. Repeat while holding the key through reconnection. | Same bridge PID and MIDI endpoints. No stuck Shift/Rewind, spurious press, or repeated transport action. A fresh press works. LED/LCD reflect the latest REAPER state. |
| Wireless loss and handheld sleep | Move out of range (or wait for the handheld to sleep), change Repeat and the timeline in REAPER, then wake or return to range. | Bridge stays alive, no false presses, feedback pauses while offline and shows the current state after reconnect. |
| Transfer recovery | While the timeline is moving, briefly interrupt the wireless link or unplug/replug the receiver. Do not alter firmware or inject undocumented USB requests. | No bridge crash or busy loop. If a timeout occurs, look for bounded retry/reopen behavior and recovered output. If no timeout occurs, record this separately; the fake-USB test covers the timeout case. |
| REAPER restart | Quit REAPER while keeping the bridge running, then reopen the scratch project. Repeat once while the handheld is sleeping. | PID and endpoints stay unchanged. With the handheld awake, old LEDs and text clear when REAPER quits. After restarting, the handheld shows fresh feedback rather than stale feedback. Transport works again without restarting the bridge. |
| Stable CoreMIDI identity | Quit and restart the bridge, leaving REAPER open. Check port names and saved surface routing (REAPER may need Preferences refreshed). Then restart REAPER and verify saved routing. | Same names and CoreMIDI IDs between bridge runs; no duplicate endpoints. Any REAPER-specific reselection requirement is recorded. |
| Mac sleep/wake | With the bridge running, put the Mac to sleep, wake it, then wake the handheld. | Control and feedback recover without leaving buttons stuck. Record whether the receiver re-enumerated or stayed present. |
| Idle CPU and logs | Leave the handheld untouched for 60 seconds, first online and then offline or with the receiver unplugged. Check the bridge in Activity Monitor without `--trace`. | Low, steady idle CPU (target: around 1% or less on the test Mac), only state-change or rate-limited error logs, no repeated report dump. Record the measured CPU. |
| Clean exit | Hold Shift and terminate the bridge with Ctrl-C. Run `./build/tranzbridge_usb_diag` after exit. Repeat using `kill -TERM <PID>`. | The process exits promptly, virtual ports disappear, USB interface can be reclaimed immediately, and no held modifier remains after reconnect. |

If a test fails, record the log around the failure, what was held or displayed
before it, and whether the handheld or Mac was asleep. The automated suite
does not replace watching the physical LEDs/LCD or using the installed REAPER.

## Checks already run

- All six automated tests passed, including simulated USB absence, removal
  and reconnection, repeated transfer timeouts, radio-link rearming, held
  releases on shutdown, and a REAPER quit/restart with unchanged MIDI ports.
- Live CoreMIDI tests verified stable IDs, refusal to take a conflicting ID,
  and two consecutive connections from a separate MIDI client without
  recreating the bridge endpoints.
- The reliability build claimed the physical receiver. After a clean `SIGTERM`,
  the USB diagnostic immediately reclaimed and released interface 0. Both
  CoreMIDI IDs were verified again on the next bridge launch.
- A brief idle sample while waiting for the handheld measured 0.3% CPU on
  this Mac. This is a spot check, not the full online/offline idle test above.

## Release candidate acceptance

The operator confirmed that the manual reliability checklist passed on the
physical TranzPort with native REAPER integration, including USB receiver
reconnection, REAPER restart, Mac sleep/wake, and handheld sleep/wake. This
validated build is tagged `v0.1.0-rc.1`.

**Known limitation:** After the handheld wakes from sleep, the LCD may not
refresh completely until a display-related control is used on the handheld.
Using that control restores the display. This limitation is accepted for
the release candidate; no fix was made.
