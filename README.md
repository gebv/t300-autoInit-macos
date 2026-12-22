# T300 AutoInit for macOS

T300 AutoInit switches a Thrustmaster T300 from its startup USB mode to its native USB mode. The included ReRBR adapter adds force feedback for the T300RS when you launch the game with the FFB script.

Tested on macOS 26.5 (Apple Silicon) with a T300RS (model `0x0204`). The wheel switched from `044f:b65d` to `044f:b66e` during setup and automatically after reconnecting. Steering centered correctly and moved smoothly in [Gamepad Tester](https://hardwaretester.com/gamepad) after setup.

## Quick start

Requires Homebrew and Python 3.9 or later. Close any running game, connect a single T300 in PC/PS3 mode, and let it calibrate. Keep your hands clear of the rim.

From the project folder, open `Install.command` in Finder or run `./Install.command` in Terminal. Confirm the installation, check that the steering is centered and moves smoothly in [Gamepad Tester](https://hardwaretester.com/gamepad), then confirm that you want to enable the background agent.

### Example installer output

This run started with the wheel already in native PC mode. Homebrew and pip output can vary. Values in angle brackets replace local paths and timestamps.

```text
$ ./Install.command
This installs libusb, PyUSB and a per-user login agent. No sudo or SIP changes.
Connect only your T300 in PC mode. Close ReRBR and keep hands clear of the rim.
Continue? [y/N] y
==> Downloading Homebrew API data
Warning: libusb 1.0.30 is already installed and up-to-date.
To reinstall 1.0.30, run:
  brew reinstall libusb
Collecting pyusb==1.3.1 (from -r <home>/Library/Application Support/T300AutoInit/requirements.txt (line 1))
  Using cached pyusb-1.3.1-py3-none-any.whl.metadata (2.5 kB)
Using cached pyusb-1.3.1-py3-none-any.whl (58 kB)
Installing collected packages: pyusb
Successfully installed pyusb-1.3.1
Trying one hardware initialization before enabling the background agent...
<timestamp> INFO T300 already in native PC mode
Native USB mode was detected. Please verify the steering center in Gamepad Tester.
This utility initializes USB mode only; it does not implement Force Feedback.
Enable automatic initialization at login? [y/N] y
<home>/Library/LaunchAgents/org.t300-autoinit.agent.plist: OK
Installed. Agent runs at login and watches for T300 connections.
Use Status.command to check it and Uninstall.command to remove it.

Press Return to close this window.
```

If the wheel starts in USB mode `044f:b65d`, a successful switch on the tested T300RS is logged as `Native T300 detected: 044f:b66e`.

### Verify the installation

Open `Status.command` and look for `state = running` and USB ID `044f:b66e` on the tested T300RS. To verify automatic switching, unplug the wheel for at least 10 seconds and reconnect it. Check that the native USB ID reappears and test the steering axis again.

```text
$ ./Status.command
=== Background service ===
    state = running
    pid = <pid>
    last exit code = (never exited)
        state = active
        state = active

=== Thrustmaster devices ===
0x44f    0xb66e    <usb-location>  1  4  <registry-id>  USB  AppleUserHIDEventService  Thrustmaster T300RS Racing wheel  AppleUserHIDEventDriver  0
0x44f    0xb66e    <usb-location>  1  4  <registry-id>  USB  AppleUserHIDDevice        Thrustmaster T300RS Racing wheel  AppleUserUSBHostHIDDevice  0

=== Recent initialization log ===
<timestamp> INFO T300 already in native PC mode
<timestamp> INFO Watching for T300 USB connections (no root, no firmware writes)

Press Return to close.
```

## Force feedback in native ReRBR

Force feedback was verified in a live stage with the Apple Silicon build of ReRBR `0.1.0-alpha.11` on macOS 26.5 and one T300RS in native USB mode (`044f:b66e`). The startup script uses Apple's Command Line Tools to build a temporary library. It uses your installed ReRBR app with SIP enabled and requires neither a ReRBR rebuild nor CrossOver.

1. Quit ReRBR and any other app controlling the wheel. Connect your T300 in PC/PS3 mode and let AutoInit switch it to its native USB mode.
2. Open [`Start ReRBR (85% FFB).command`](ReRBR-FFB/Start%20ReRBR%20%2885%25%20FFB%29.command). It opens the regular ReRBR launcher, where you choose your car and stage.
3. In **Controls → Force feedback**, enable force feedback and set **Device** to **first found**. The launcher may not list the T300 as an FFB device because the adapter loads in the driving window.
4. Adjust **Strength** in the launcher or on the in-game **Force feedback** pause page. Start low and increase it to taste. At 100% in ReRBR, the adapter still limits the output to 85% of the wheel's command range.

The adapter relays the signed steering force calculated by ReRBR. It stops renewing an unchanged nonzero command after 250 ms, so steady forces can fade. Use **Wheel stops itself** instead of **Soft lock** if you want zero force on pause, since ReRBR can apply soft lock while paused.

The adapter is only loaded for drives started from the script. Close ReRBR and use your usual launcher to return to stock behavior.

## Uninstall

Open `Uninstall.command` and confirm. Open `Status.command` to confirm the agent is no longer loaded. Homebrew and libusb stay installed.
