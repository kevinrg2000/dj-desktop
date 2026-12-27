"""Offline integrity and portability tests. Never launch an application or toolchain."""

import hashlib
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
from zipfile import ZipFile


ROOT = Path(__file__).resolve().parents[2]
KIT = ROOT / "build/package/Windows/DJ-Desktop-Windows-x64-sources.zip"
QA11 = ROOT / "build/package/Numark/DJ-Desktop-source.zip"


sys.path.insert(0, str(ROOT / "scripts"))
import verify_windows
import windows_kit


class WindowsLayout(unittest.TestCase):
    def test_nonportable_paths_rejected_before_writing(self):
        for name in ["COM1.cpp", "src/LPT².txt", "a/*", "a/b?", "name.", "src/end /x", "a//b"]:
            with self.subTest(path=name), self.assertRaises(ValueError):
                windows_kit.check_name(name, set())

    @staticmethod
    def headers():
        # Structural fixture only. No executable instructions, imports or loader invocation.
        data = bytearray(1024)
        data[:2] = b"MZ"
        struct.pack_into("<I", data, 60, 64)
        struct.pack_into("<4sHHIIIHH", data, 64, b"PE\0\0", 0x8664, 1, 0, 0, 0, 240, 2)
        struct.pack_into("<H", data, 88, 0x20B)
        for offset, value in [(16, 4096), (32, 4096), (36, 512), (56, 8192), (60, 512), (108, 16)]:
            struct.pack_into("<I", data, 88 + offset, value)
        struct.pack_into("<8sIIII12xI", data, 328, b".text", 256, 4096, 512, 512, 0x60000020)
        return data

    def inspect(self, data):
        with tempfile.TemporaryDirectory(dir=ROOT / "build") as folder:
            path = Path(folder) / "header.fixture"
            path.write_bytes(data)
            verify_windows.inspect_pe(path)

    def test_nominal_header_layout(self):
        self.inspect(self.headers())

    def test_qa12_truncated_image_without_sections(self):
        data = self.headers()[:90]
        struct.pack_into("<H", data, 70, 0)
        with self.assertRaises(ValueError):
            self.inspect(data)

    def test_truncated_headers_table_or_data(self):
        for length in (0, 63, 87, 90, 327, 367, 511, 1023):
            with self.subTest(size=length), self.assertRaises(ValueError):
                self.inspect(self.headers()[:length])

    def test_invalid_fields(self):
        for label, offset, fmt, value in [
            ("x86", 68, "H", 0x14c), ("no sections", 70, "H", 0),
            ("DLL", 86, "H", 0x2002), ("PE32", 88, "H", 0x10B),
            ("no entry", 104, "I", 0), ("external entry", 104, "I", 0x4000),
            ("directory overflow", 196, "I", 17), ("undersized headers", 148, "I", 200),
            ("past EOF", 348, "I", 1024), ("data only", 364, "I", 0x40000040),
        ]:
            data = self.headers()
            struct.pack_into("<" + fmt, data, offset, value)
            with self.subTest(case=label), self.assertRaises(ValueError):
                self.inspect(data)

    def test_overlapping_sections(self):
        data = self.headers()
        struct.pack_into("<H", data, 70, 2)
        data[368:408] = data[328:368]
        with self.assertRaises(ValueError):
            self.inspect(data)


class WindowsKit(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.folder = tempfile.TemporaryDirectory(dir=ROOT / "build")
        cls.addClassCleanup(cls.folder.cleanup)
        cls.work = Path(cls.folder.name)
        with ZipFile(KIT) as bundle:
            bundle.extractall(cls.work)
        cls.manifest = cls.work / "SHA256SUMS"

    def invoke(self, *flags):
        return subprocess.run(
            [sys.executable, "-B", "scripts/verify_windows.py", *flags],
            cwd=self.work, text=True, capture_output=True, timeout=45, check=False,
        )

    def invalid(self):
        result = self.invoke("--check-only")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("BLOCKED", result.stderr)

    def replace(self, path, content):
        old = path.read_bytes()
        self.addCleanup(path.write_bytes, old)
        if content is None:
            path.unlink()
        else:
            path.write_bytes(content)

    def append(self, name):
        self.replace(self.manifest, self.manifest.read_bytes() + b"0" * 64 + b"  " + name + b"\n")

    def test_clean_repeated_validation(self):
        for _ in range(2):
            result = self.invoke("--check-only")
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("No Windows build", result.stdout)
        self.assertFalse((self.work / "build").exists())

    @unittest.skipIf(sys.platform == "win32", "Never execute build gates from this test")
    def test_non_windows_does_not_attempt_a_build(self):
        result = self.invoke()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("require Windows", result.stderr)
        self.assertFalse((self.work / "build").exists())

    def test_exact_source_and_no_private_payloads(self):
        with ZipFile(QA11) as source, ZipFile(KIT) as kit:
            for name in source.namelist():
                if name != "SHA256SUMS":
                    self.assertEqual(source.read(name), kit.read(name), name)
            self.assertEqual(len(kit.namelist()), len(set(n.casefold() for n in kit.namelist())))
            for name in kit.namelist():
                self.assertNotIn(Path(name).suffix.lower(),
                                 {".mp3", ".aac", ".aiff", ".m4a", ".ogg", ".wav", ".mid",
                                  ".djmap", ".sqlite", ".db", ".dmg", ".exe", ".gz", ".zip"})
                if not name.startswith(".tools/") and name not in {"WINDOWS.md", "SHA256SUMS",
                                                                    "scripts/verify_windows.py"}:
                    self.assertIn(name, source.namelist())

    def test_source_modified(self):
        self.replace(self.work / "src/infrastructure/NativeReader_win.cpp", b"modified")
        self.invalid()

    def test_dependency_missing(self):
        self.replace(self.work / ".tools/JUCE/LICENSE.md", None)
        self.invalid()

    def test_unlisted_file(self):
        extra = self.work / ".tools/Catch2/unlisted.txt"
        self.addCleanup(extra.unlink)
        extra.write_text("unexpected")
        self.invalid()

    def test_manifest_traversal(self):
        self.append(b"../unexpected")
        self.invalid()

    def test_reserved_windows_name(self):
        self.append(b"src/CON.txt")
        self.invalid()

    def test_case_insensitive_duplicate(self):
        self.append(b"cmakelists.txt")
        self.invalid()

    def test_unrecognized_binary_with_valid_digest(self):
        path = self.work / "unexpected.txt"
        self.addCleanup(path.unlink)
        path.write_bytes(bytes(20))
        line = hashlib.sha256(path.read_bytes()).hexdigest() + "  unexpected.txt\n"
        self.replace(self.manifest, self.manifest.read_bytes() + line.encode("ascii"))
        self.invalid()


if __name__ == "__main__":
    unittest.main(verbosity=2)
