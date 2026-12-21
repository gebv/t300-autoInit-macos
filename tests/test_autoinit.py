import unittest
from types import SimpleNamespace
from unittest.mock import Mock
import t300_autoinit as a


def reply(model=0x0206, tag=0x0049):
    return tag.to_bytes(2, "little") + b"\0" * 4 + model.to_bytes(2, "little") + b"\0" * 8


class Tests(unittest.TestCase):
    def test_recognized_models(self):
        for model in a.T300_MODELS:
            self.assertEqual(a.model_from_reply(reply(model)), model)

    def test_reject_other_wheel(self):
        with self.assertRaises(ValueError):
            a.model_from_reply(reply(0x0306))

    def test_reject_bad_reply(self):
        for raw in (b"", b"\x49\x00", reply(tag=0x1234)):
            with self.assertRaises(ValueError):
                a.model_from_reply(raw)

    def test_stable_port(self):
        d = SimpleNamespace(bus=1, address=2, port_numbers=[4, 2])
        key = a.device_key(d)
        d.address = 3
        self.assertEqual(a.device_key(d), key)

    def test_bus_fallback(self):
        d = SimpleNamespace(bus=1, address=2, port_numbers=None)
        key = a.device_key(d)
        d.address = 3
        self.assertEqual(a.device_key(d), key)

    def test_once_per_attachment(self):
        t = a.AttemptTracker()
        key = ("port", 1, (2,))
        self.assertTrue(t.take(key))
        self.assertFalse(t.take(key))
        for _ in range(a.ABSENT_POLLS - 1):
            t.observe([])
        t.observe([key])
        self.assertFalse(t.take(key))
        for _ in range(a.ABSENT_POLLS):
            t.observe([])
        self.assertTrue(t.take(key))

    def make_usb(self):
        u = a.Usb.__new__(a.Usb)
        u.core = SimpleNamespace(USBError=OSError)
        u.util = Mock()
        return u

    def test_switch_exact_vendor_request(self):
        u = self.make_usb()
        d = Mock(idVendor=a.VENDOR, idProduct=a.BOOT)
        d.ctrl_transfer.side_effect = [reply(), 0]
        u.switch(d)
        self.assertEqual(d.ctrl_transfer.call_count, 2)
        d.ctrl_transfer.assert_called_with(0x41, 83, 5, 0, b"", timeout=2000)

    def test_no_write_on_wrong_model(self):
        u = self.make_usb()
        d = Mock(idVendor=a.VENDOR, idProduct=a.BOOT)
        d.ctrl_transfer.return_value = reply(0x0306)
        with self.assertRaises(ValueError):
            u.switch(d)
        self.assertEqual(d.ctrl_transfer.call_count, 1)

    def test_no_write_to_native(self):
        u = self.make_usb()
        d = Mock(idVendor=a.VENDOR, idProduct=0xB66E)
        with self.assertRaises(ValueError):
            u.switch(d)
        d.ctrl_transfer.assert_not_called()


if __name__ == "__main__":
    unittest.main()
