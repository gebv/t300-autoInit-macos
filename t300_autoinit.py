#!/usr/bin/env python3
"""T300 USB operating-mode initializer (no virtual HID, no FFB driver)."""
import argparse
import logging
from logging.handlers import RotatingFileHandler
import os
from pathlib import Path
import signal
import sys
import time

VENDOR = 0x044F
BOOT = 0xB65D
NATIVE = frozenset((0xB66E, 0xB66F))
T300_MODELS = frozenset((0x0200, 0x0203, 0x0204, 0x0206, 0x0209, 0x020A))
POLL_SECONDS = 2
ABSENT_POLLS = 3
LOG = logging.getLogger("t300-autoinit")


def model_from_reply(reply):
    b = bytes(reply)
    if len(b) < 8 or int.from_bytes(b[:2], "little") not in (0x0047, 0x0049):
        raise ValueError("Unexpected or truncated model response")
    model = int.from_bytes(b[6:8], "little")
    if model not in T300_MODELS:
        raise ValueError(f"Not a recognized T300 model (0x{model:04x}); no write")
    return model


def device_key(device):
    """Prefer physical port identity, stable through USB re-enumeration."""
    try:
        ports = tuple(device.port_numbers or ())
    except (AttributeError, NotImplementedError, OSError, ValueError):
        ports = ()
    if ports:
        return ("port", device.bus, ports)
    return ("bus", device.bus)


class AttemptTracker:
    """One attempt per observed attachment; debounce brief disappearances."""
    def __init__(self):
        self.missing = {}

    def observe(self, present):
        present = set(present)
        for key in list(self.missing):
            if key in present:
                self.missing[key] = 0
            else:
                self.missing[key] += 1
                if self.missing[key] >= ABSENT_POLLS:
                    del self.missing[key]

    def take(self, key):
        if key in self.missing:
            return False
        self.missing[key] = 0
        return True


class Usb:
    def __init__(self):
        import usb.core
        import usb.util
        import usb.backend.libusb1
        self.core = usb.core
        self.util = usb.util
        library = os.environ.get("T300_LIBUSB")
        kwargs = {"find_library": lambda _: library} if library else {}
        self.backend = usb.backend.libusb1.get_backend(**kwargs)
        if self.backend is None:
            raise RuntimeError("libusb backend not found; run Install.command")

    def devices(self):
        return [d for d in self.core.find(
            find_all=True, idVendor=VENDOR, backend=self.backend)
            if d.idProduct in NATIVE or d.idProduct == BOOT]

    def switch(self, device):
        # Restrict to the shared startup ID and positively identify the model
        # with a read-only request BEFORE making any mode-change request.
        if device.idVendor != VENDOR or device.idProduct != BOOT:
            raise ValueError("Unexpected device ID; no write")
        try:
            model = model_from_reply(
                device.ctrl_transfer(0xC1, 73, 0, 0, 16, timeout=2000))
            LOG.info("Identified T300 model 0x%04x", model)
            try:
                device.ctrl_transfer(0x41, 83, 0x0005, 0, b"", timeout=2000)
            except self.core.USBError as exc:
                # A switch can disconnect the device before the transfer
                # completes. Always verify by reading the new product ID.
                LOG.warning("Mode request returned %s; will verify ID", exc)
        finally:
            try:
                self.util.dispose_resources(device)
            except self.core.USBError:
                pass


def verify(usb, key, seconds=8):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        for dev in usb.devices():
            if dev.idProduct in NATIVE and device_key(dev) == key:
                LOG.info("Native T300 detected: %04x:%04x", VENDOR, dev.idProduct)
                return True
        time.sleep(0.5)
    LOG.error("Native USB ID not observed. No further write on this attachment.")
    return False


def attempt(usb, device):
    key = device_key(device)
    try:
        usb.switch(device)
        return verify(usb, key)
    except (ValueError, OSError) as exc:
        LOG.error("Initialization failed: %s", exc)
        return False


def once(usb):
    devices = usb.devices()
    boot = [d for d in devices if d.idProduct == BOOT]
    if not boot:
        if any(d.idProduct in NATIVE for d in devices):
            LOG.info("T300 already in native PC mode")
            return 0
        LOG.error("No T300 detected. Connect it in PC/PS3 mode.")
        return 2
    results = [attempt(usb, device) for device in boot]
    return 0 if all(results) else 3


def watch(usb, running):
    tracker = AttemptTracker()
    LOG.info("Watching for T300 USB connections (no root, no firmware writes)")
    while running():
        try:
            devices = usb.devices()
            tracker.observe(device_key(d) for d in devices)
            for device in devices:
                if device.idProduct == BOOT and tracker.take(device_key(device)):
                    LOG.info("Startup device connected: %s", device_key(device))
                    attempt(usb, device)
        except OSError as exc:
            LOG.warning("USB scan failed: %s", exc)
        time.sleep(POLL_SECONDS)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--once", action="store_true", help="Initialize and verify once")
    mode.add_argument("--watch", action="store_true", help="Watch for connections")
    parser.add_argument("--log-file", type=Path)
    args = parser.parse_args()
    handlers = [logging.StreamHandler()]
    if args.log_file:
        args.log_file.parent.mkdir(parents=True, exist_ok=True)
        handlers.append(RotatingFileHandler(
            args.log_file, maxBytes=256_000, backupCount=2, encoding="utf-8"))
    logging.basicConfig(level=logging.INFO,
                        format="%(asctime)s %(levelname)s %(message)s",
                        handlers=handlers)
    if sys.platform != "darwin":
        LOG.error("This utility is intended for macOS; no USB requests sent.")
        return 1
    try:
        usb = Usb()
        if args.once:
            return once(usb)
        active = True

        def stop(signum, frame):
            nonlocal active
            active = False

        signal.signal(signal.SIGTERM, stop)
        signal.signal(signal.SIGINT, stop)
        watch(usb, lambda: active)
        return 0
    except (OSError, ImportError, RuntimeError) as exc:
        LOG.error("%s", exc)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
