"""Run the actual C axis code on the host: python tests/test_axis.py [clang.exe]."""
import ctypes as c
import os
from pathlib import Path
import shutil
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
COMPILER = sys.argv.pop(1) if len(sys.argv) > 1 else shutil.which("clang")


class Calibration(c.Structure):
    _fields_ = [("minimum", c.c_int32), ("maximum", c.c_int32),
                ("has_minimum", c.c_bool), ("has_maximum", c.c_bool)]


class Auto(c.Structure):
    _fields_ = [("position", c.c_int32), ("low", c.c_int32),
                ("high", c.c_int32), ("last_raw", c.c_uint16)]


class ConsoleLine(c.Structure):
    _fields_ = [("text", c.c_char * 96), ("length", c.c_size_t),
                ("invalid", c.c_bool), ("overflow", c.c_bool),
                ("escape", c.c_uint8), ("escape_length", c.c_uint8)]


class AxisTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not COMPILER:
            raise RuntimeError("Pass the path to a native-capable clang compiler")
        output = ROOT / "build" / "host-tests"
        output.mkdir(parents=True, exist_ok=True)
        library = output / ("axis.dll" if os.name == "nt" else "axis.so")
        sources = [str(ROOT / "main" / name) for name in ["axis.c", "console_line.c"]]
        if os.name == "nt":
            objects = []
            for source in sources:
                obj = output / (Path(source).stem + ".obj")
                subprocess.run([COMPILER, "-Wall", "-Wextra", "-Werror",
                                "--target=x86_64-pc-windows-msvc", "-ffreestanding", "-c",
                                source, "-o", str(obj)], check=True)
                objects.append(str(obj))
            exports = ["axis_map", "axis_calibration_valid", "axis_set_endpoint",
                       "axis_auto_start", "axis_auto_update", "axis_auto_calibration",
                       "console_line_reset", "console_line_feed"]
            linker = str(Path(COMPILER).with_name("ld.lld.exe"))
            subprocess.run([linker, "-flavor", "link", "/dll", "/noentry",
                            "/out:" + str(library), *["/export:" + name for name in exports],
                            *objects], check=True)
        else:
            subprocess.run([COMPILER, "-Wall", "-Wextra", "-Werror", "-shared", "-fPIC",
                            *sources, "-o", str(library)], check=True)
        cls.lib = c.CDLL(str(library))
        cls.lib.axis_map.argtypes = [c.POINTER(Calibration), c.c_uint16]
        cls.lib.axis_map.restype = c.c_uint16
        cls.lib.axis_set_endpoint.argtypes = [c.POINTER(Calibration), c.c_bool, c.c_uint16]
        cls.lib.axis_set_endpoint.restype = c.c_bool
        cls.lib.axis_calibration_valid.argtypes = [c.POINTER(Calibration)]
        cls.lib.axis_calibration_valid.restype = c.c_bool
        cls.lib.axis_auto_start.argtypes = [c.POINTER(Auto), c.c_uint16]
        cls.lib.axis_auto_update.argtypes = [c.POINTER(Auto), c.c_uint16]
        cls.lib.axis_auto_calibration.argtypes = [c.POINTER(Auto)]
        cls.lib.axis_auto_calibration.restype = Calibration
        cls.lib.console_line_feed.argtypes = [c.POINTER(ConsoleLine), c.c_uint8]
        cls.lib.console_line_feed.restype = c.c_int
        cls.lib.console_line_reset.argtypes = [c.POINTER(ConsoleLine)]

    def feed_line(self, data, state=None):
        state = ConsoleLine() if state is None else state
        results = []
        for byte in data:
            result = self.lib.console_line_feed(c.byref(state), byte)
            if result:
                results.append((result, bytes(state.text)))
        return results

    def test_console_terminal_sequences(self):
        for sequence in [b"\x1b[A", b"\x1b[B", b"\x1bOP", b"\x1b]title\x07",
                         b"\x1b]title\x1b\\", b"\x00\x11\x13"]:
            self.assertEqual(self.feed_line(sequence + b"help\r\n"), [(1, b"help")])
        self.assertEqual(self.feed_line(b"\x1b[200~help\x1b[201~\n"), [(1, b"help")])

    def test_console_backspace_and_cancel(self):
        self.assertEqual(self.feed_line(b"helx\x08p\n"), [(1, b"help")])
        for cancel in [b"\x03", b"\x15"]:
            self.assertEqual(self.feed_line(b"x" * 100 + cancel + b"help\n"), [(1, b"help")])

    def test_console_rejects_overflow_and_recovers(self):
        results = self.feed_line(b"x" * 96 + b"\nhelp\n")
        self.assertEqual([result for result, text in results], [2, 1])
        self.assertEqual(results[1][1], b"help")
        self.assertEqual(self.feed_line(b"x" * 95 + b"\n"), [(1, b"x" * 95)])

    def test_console_rejects_non_ascii_arguments(self):
        results = self.feed_line(b"set min 17\xff0\nhelp\n")
        self.assertEqual([result for result, text in results], [2, 1])
        self.assertEqual(results[1][1], b"help")

    def test_console_resets_partial_session(self):
        state = ConsoleLine()
        self.feed_line(b"old\x1b[", state)
        self.lib.console_line_reset(c.byref(state))
        self.assertEqual(self.feed_line(b"help\n", state), [(1, b"help")])

    def mapping(self, low, high, raw):
        return self.lib.axis_map(c.byref(Calibration(low, high, True, True)), raw)

    def test_endpoints_midpoint_and_clamping(self):
        for low, high in [(1000, 2000), (2000, 1000), (4000, 4192), (96, -96)]:
            self.assertEqual(self.mapping(low, high, low % 4096), 0)
            self.assertEqual(self.mapping(low, high, high % 4096), 65535)
            self.assertEqual(self.mapping(low, high, ((low + high) // 2) % 4096), 32768)
            direction = 1 if high > low else -1
            self.assertEqual(self.mapping(low, high, (low - direction * 10) % 4096), 0)
            self.assertEqual(self.mapping(low, high, (high + direction * 10) % 4096), 65535)

    def test_incomplete_and_degenerate_are_zero(self):
        for cal in [Calibration(), Calibration(10, 10, True, True),
                    Calibration(0, 4096, True, True), Calibration(0, 100, True, False)]:
            self.assertFalse(self.lib.axis_calibration_valid(c.byref(cal)))
            self.assertEqual(self.lib.axis_map(c.byref(cal), 50), 0)

    def test_manual_wrap_and_equal_rejected_without_mutation(self):
        cal = Calibration()
        self.assertTrue(self.lib.axis_set_endpoint(c.byref(cal), True, 4000))
        self.assertTrue(self.lib.axis_set_endpoint(c.byref(cal), False, 96))
        self.assertEqual((cal.minimum, cal.maximum), (4000, 4192))
        before = bytes(cal)
        self.assertFalse(self.lib.axis_set_endpoint(c.byref(cal), False, 4000))
        self.assertEqual(bytes(cal), before)

    def test_manual_reverse_and_max_first(self):
        cal = Calibration()
        self.assertTrue(self.lib.axis_set_endpoint(c.byref(cal), False, 1000))
        self.assertTrue(self.lib.axis_set_endpoint(c.byref(cal), True, 2000))
        self.assertEqual(self.lib.axis_map(c.byref(cal), 1500), 32768)

    def test_auto_wrap_both_directions_and_return(self):
        for values in [[4000, 4050, 10, 96, 0, 4000], [96, 10, 4050, 4000, 0, 96]]:
            state = Auto()
            self.lib.axis_auto_start(c.byref(state), values[0])
            for raw in values[1:]:
                self.lib.axis_auto_update(c.byref(state), raw)
            cal = self.lib.axis_auto_calibration(c.byref(state))
            self.assertEqual((cal.minimum, cal.maximum), (4000, 4192))

    def test_auto_long_arc_and_full_turn_rejected(self):
        state = Auto()
        self.lib.axis_auto_start(c.byref(state), 0)
        for raw in [1000, 2000, 3000]:
            self.lib.axis_auto_update(c.byref(state), raw)
        cal = self.lib.axis_auto_calibration(c.byref(state))
        self.assertTrue(self.lib.axis_calibration_valid(c.byref(cal)))
        self.assertEqual(self.lib.axis_map(c.byref(cal), 1500), 32768)
        for raw in [4000, 100]:
            self.lib.axis_auto_update(c.byref(state), raw)
        cal = self.lib.axis_auto_calibration(c.byref(state))
        self.assertFalse(self.lib.axis_calibration_valid(c.byref(cal)))


if __name__ == "__main__":
    unittest.main(verbosity=2)
