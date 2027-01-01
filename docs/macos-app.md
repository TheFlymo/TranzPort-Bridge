# TranzPort Bridge for Apple Silicon

**TranzPort Bridge.app** is an Apple Silicon menu-bar app. It runs the same
TranzPort USB/CoreMIDI bridge as a bundled helper. `TP` appears in the menu
bar; there is no Dock icon or Terminal window. The app starts the helper
when opened and stops it on Quit. Start, Stop, Restart, and the two link
statuses are available from the menu.

Copy the complete `.app` bundle into **Applications**. The Mac running the
app does not need Homebrew, administrator access, a kernel extension, or
changes to macOS security settings. Stop a previously running CLI bridge
or MIDI probe before opening the app.

The app code requires macOS 13 or later. The packaged minimum also depends
on the libusb build; the packaging script records the higher requirement in
the bundle. The current Homebrew-based bundle requires macOS 15 or later.

Configure REAPER's **Frontier Tranzport** surface with MIDI input
**TranzPort to REAPER** and MIDI output **REAPER to TranzPort**. The CoreMIDI
IDs are unchanged (`0x54505A01` and `0x54505A02`, respectively). For the first
test, use a scratch project, keep REAPER focused, and wake the handheld.

**Open Diagnostic Log** opens the app's `bridge.log`, normally in
`~/Library/Logs/TranzPort Bridge/`. A previous log is retained when the
log exceeds 2 MiB at startup. **Launch at Login** is optional and off for
new installations. If macOS requires approval, use **Open Login Items
Settings…** to review the item. You can also disable it there.

## Build the app

On the build Mac, install the Apple developer command-line tools, CMake,
pkg-config, and an arm64 libusb development package with its `COPYING`
file (the Homebrew package works). From the project root:

```sh
bash tools/package-macos.sh
```

The script builds for Apple Silicon, runs CTest, bundles libusb and its
license, verifies dependencies and signatures, and creates
`build/package/TranzPort Bridge.app`. Use `--output-dir DIR` for another
destination; the script refuses to overwrite a previous bundle.

The default bundle is **ad hoc signed for local testing**. It is not a
notarized download. For distribution under normal Gatekeeper settings,
build with a Developer ID Application signing identity and an existing
notarytool keychain profile:

```sh
bash tools/package-macos.sh --output-dir build/distribution \
  --identity 'Developer ID Application: Your Name (TEAMID)' \
  --notary-profile 'tranzport-notary'
```

This signs the nested binaries and app, submits to Apple, and staples the
result. A distribution build also needs to satisfy the bundled libusb
license terms, including providing the corresponding libusb source as
required. Do not bypass Gatekeeper for the local build.

Use the [privacy checklist](privacy-release.md) to prepare a downloadable
ZIP without workstation ownership or Finder metadata.

## Manual acceptance checklist

Record the app build, Mac model, macOS and REAPER versions, and whether
the build was local or notarized. Use a scratch REAPER project.

| Check | Pass criteria |
|---|---|
| Install and launch | Copy the bundle into **Applications** and open it from Finder. `TP` appears without a Dock icon or Terminal window. No administrator or security changes are requested. |
| Standalone dependencies | On an Apple Silicon Mac without Homebrew, launch the signed/notarized build and confirm the bridge starts. Verify normal Gatekeeper behavior for a downloaded copy. |
| Connection display | Open the menu with the receiver unplugged, plug it in, then wake the handheld. Observe **Waiting for receiver → Connected** and **Waiting for handheld/Offline → Online**. Recheck after a disconnect or sleep. |
| REAPER transport and feedback | Select the existing ports. Try Play/Stop, jog and Shift on the handheld. Move the edit cursor and toggle Repeat in REAPER; check the LCD and Loop LED. |
| Start, Stop, and Restart | Stop removes both MIDI ports and releases USB. Start restores the same ports. Restart stops the first helper before starting another. The [reliability checks](reliability-acceptance.md) still pass. |
| No duplicate instance | Open a second app copy or try the CLI bridge while the menu app is running. The second helper must not claim the receiver or publish duplicate ports. |
| Diagnostics | Choose **Open Diagnostic Log**. The file shows startup and connection changes, with no continuous raw packet dump during idle. |
| Quit | Quit from the menu. No helper or MIDI endpoints remain. Open the app again and reconnect without rebooting. |
| Login setting | Copy the app into **Applications**, enable Launch at Login, approve in System Settings if prompted, then log out and in. The menu item appears and one helper runs. Disable it and repeat to confirm the app does not launch. |

The validated bridge's [known LCD wake limitation](reliability-acceptance.md#release-candidate-acceptance)
also applies to the app: after handheld sleep, a local display-related
control may be needed to complete the LCD refresh.

### Checks completed

- All six existing bridge tests and the new app supervisor test passed.
- The signed arm64 bundle passed the architecture, dependency, and code
  signature audit. The helper resolves libusb from the bundle.
- A live launch from the bundle registered a menu-bar-only app, claimed the
  connected receiver, and published the existing CoreMIDI ports and IDs.
  Duplicate app and helper launches were rejected. Quitting removed the
  MIDI ports and let the USB diagnostic reclaim the interface.

Visual menu behavior, the full packaged REAPER workflow, launch at login
through a real logout/login cycle, and a notarized copy on a Mac without
Homebrew remain manual acceptance checks.

To check selected-track metering with an audio item playing in REAPER, use
the [live meter diagnostic](reaper-midi.md#live-selected-track-meter-diagnostic).
