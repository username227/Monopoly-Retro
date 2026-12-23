"""Tests for the read-only indexer using invented export fragments."""
import pathlib
import subprocess
import sys
import tempfile
import unittest

SCRIPT = pathlib.Path(__file__).with_name("audit_ghidra_exports.py")

class AuditTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        root = pathlib.Path(self.temp.name)
        self.inv = root / "functions.txt"
        self.c = root / "decompiled.c"
        self.asm = root / "disassembly.txt"
        self.inv.write_text("FUNCTIONS\nAddress\tName\tSize\tConvention\tReferences\n1234:0000\tdemo\t2\tunknown\t1\n")
        self.c.write_text("/* ===== 1234:0000 demo ===== */\n/* WARNING: example */\nx * 0x20d; y * 0x20d;\n")
        self.asm.write_text("===== 1234:0000 demo =====\n1234:0000\tRET\n")

    def run_audit(self, *args):
        return subprocess.run([sys.executable, str(SCRIPT), str(self.inv), str(self.c), str(self.asm), *args], text=True, capture_output=True)

    def test_index_and_line_count(self):
        r = self.run_audit("--stride", "0x20d")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(r.stdout.splitlines()[1], "1234:0000\tdemo\t1\t1\t1\t1")

    def test_address_mismatch(self):
        self.asm.write_text("===== 1234:0001 demo =====\n")
        r = self.run_audit()
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("address sets differ", r.stderr)

    def test_name_mismatch(self):
        self.asm.write_text("===== 1234:0000 other =====\n")
        r = self.run_audit()
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("name mismatch", r.stderr)

    def test_duplicate(self):
        with self.asm.open("a") as f:
            f.write("===== 1234:0000 demo =====\n")
        r = self.run_audit()
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("duplicate entry", r.stderr)

    def test_invalid_stride(self):
        r = self.run_audit("--stride", "0")
        self.assertNotEqual(r.returncode, 0)

if __name__ == "__main__":
    unittest.main()
