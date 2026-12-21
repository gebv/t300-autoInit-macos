# T300 AutoInit for macOS

T300 AutoInit switches a Thrustmaster T300 from its startup USB mode to its native USB mode.

Tested on macOS 26.5 (Apple Silicon) with a T300RS (model `0x0204`). The wheel switched from `044f:b65d` to `044f:b66e` during setup and automatically after reconnecting. Steering centered correctly and moved smoothly in [Gamepad Tester](https://hardwaretester.com/gamepad) after setup.

## Install

Requires Homebrew and Python 3.9 or later. Close any running game, connect a single T300 in PC/PS3 mode, and let it calibrate. Keep your hands clear of the rim.

Open `Install.command` and follow the prompts. Check the steering axis before enabling the background agent.

## Verify

Open `Status.command` to check that the agent is running. Unplug the wheel for at least 10 seconds, then reconnect it. Check that the native USB ID reappears and test the steering axis.

## Uninstall

Open `Uninstall.command` and confirm. Open `Status.command` to confirm the agent is no longer loaded. Homebrew and libusb stay installed.
