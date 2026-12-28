"""Verify a freshly extracted DJ Desktop Windows kit and run its local build gates."""

import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import stat
import struct
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
MANIFEST = "SHA256SUMS"
REQUIRED = frozenset({
    "CMakeLists.txt", "CMakePresets.json", "cmake/Desktop.cmake", "WINDOWS.md",
    ".clang-format", ".clang-tidy", "scripts/verify_windows.py",
    "src/infrastructure/NativeReader_win.cpp", "src/audio/devices/StereoOutput.cpp",
    ".tools/Catch2/CMakeLists.txt", ".tools/Catch2/LICENSE.txt",
    ".tools/JUCE/CMakeLists.txt", ".tools/JUCE/LICENSE.md",
    ".tools/SQLite/sqlite3.c", ".tools/SQLite/sqlite3.h", "cmake/SQLite.cmake",
    "src/app/MasterRun.cpp", "tests/integration/MasterRunTests.cpp",
    "src/ui/CabinLayout.cpp", "src/ui/Jog.cpp", "src/ui/JogControls.cpp",
    "src/ui/WaveOverview.cpp", "src/features/library/BrowserDock.cpp",
    "src/features/library/BrowserFolders.cpp", "src/features/library/BrowserRows.cpp", "tests/ui/FolderNavigationChecks.cpp",
    "tests/ui/SourceDialChecks.cpp", "src/app/Platter.cpp", "src/features/midi/MixtrackLights.cpp",
    "tests/ui/PlatterChecks.cpp", "tests/ui/LightChecks.cpp", "tests/ui/CabinGestures.cpp",
    "src/app/CatalogCopy.cpp", "src/app/BeatSync.cpp", "src/app/LoopActions.cpp",
    "src/audio/engine/BeatPhase.h", "src/audio/engine/Voice.cpp", "tests/audio/engine/BeatJumpTests.cpp",
    "src/app/GridStudio.cpp", "src/domain/BeatGrid.cpp", "tests/ui/GridChecks.cpp",
    "src/features/waveform/BarGrid.cpp", "src/features/waveform/HarmonicGrid.cpp",
    "src/features/library/FolderAnalysis.cpp", "tests/infrastructure/BarGridTests.cpp",
    "src/features/waveform/TempoConsensus.cpp", "tests/integration/RetryTests.cpp",
    "src/features/waveform/TrackPreparation.cpp", "src/app/CatalogPreparation.cpp",
    "src/infrastructure/FolderImport.cpp", "src/infrastructure/catalog/CatalogAnalysis.cpp",
    "src/domain/TrackAnalysis.h", "tests/infrastructure/PreparationTests.cpp",
    "tests/infrastructure/FolderImportTests.cpp", "src/features/waveform/PulseGrid.cpp", "tests/infrastructure/WaveformTests.cpp",
})
VENDOR_ROOT_FILES = {
    "SQLite": {"sqlite3.c", "sqlite3.h"},
    "Catch2": {"CMakeLists.txt", "LICENSE.txt", "LICENSE.md", "CMake", "src", "extras"},
    "JUCE": {"CMakeLists.txt", "LICENSE.md", "modules", "docs"},
}
SOURCE_SECTIONS = {
    ".github": {".yml", ".yaml"}, "cmake": {".cmake"}, "docs": {".md", ".html"},
    "scripts": {".py"}, "src": {".cpp", ".h"}, "tests": {".cpp", ".h"},
}
ROOT_CONFIG = {"CMakeLists.txt", "CMakePresets.json", ".clang-format", ".clang-tidy",
               ".editorconfig", ".gitignore"}
BINARY_RESOURCES = {".nib": b"bplist", ".ico": b"\0\0\x01\0", ".pdf": b"%PDF-"}
FORBIDDEN_SUFFIXES = {
    ".aac", ".aif", ".aiff", ".flac", ".mp3", ".m4a", ".ogg", ".opus", ".wav",
    ".mov", ".mp4", ".bmp", ".gif", ".jpeg", ".jpg", ".png", ".webp",
    ".a", ".app", ".dll", ".dmg", ".exe", ".lib", ".msi", ".obj", ".pdb", ".so",
    ".dylib", ".zip", ".gz", ".7z", ".tar", ".p12", ".pfx", ".pem", ".key",
    ".ttf", ".otf", ".woff", ".woff2",
}
RESERVED = {"CON", "PRN", "AUX", "NUL", *(f"COM{n}" for n in "123456789¹²³"),
            *(f"LPT{n}" for n in "123456789¹²³")}


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def valid_name(name: str) -> PurePosixPath:
    parts = name.split("/")
    for part in parts:
        if (not part or part in {".", ".."} or part.endswith((" ", "."))
                or re.search(r'[<>:"\\|?*\x00-\x1f\x7f]', part)
                or part.split(".", 1)[0].rstrip().upper() in RESERVED):
            raise ValueError(f"Unsafe or nonportable path: {name!r}")
    return PurePosixPath(*parts)


def vendor_of(name: PurePosixPath) -> str | None:
    parts = name.parts
    if parts[0] != ".tools":
        return None
    if len(parts) < 3 or parts[1] not in VENDOR_ROOT_FILES:
        raise ValueError(f"Unexpected dependency path: {name}")
    vendor, section = parts[1:3]
    juce_build = vendor == "JUCE" and parts[2:4] == ("extras", "Build")
    if section not in VENDOR_ROOT_FILES[vendor] and not juce_build:
        raise ValueError(f"Dependency path is outside the filtered source tree: {name}")
    return vendor


def check_payload(path: Path, relative: PurePosixPath) -> None:
    vendor = vendor_of(relative)
    suffix = relative.suffix.lower()
    if not vendor:
        parts = relative.parts
        allowed = (relative.name in ROOT_CONFIG or suffix == ".md") if len(parts) == 1 else (
            suffix in SOURCE_SECTIONS.get(parts[0], set()))
        if not allowed:
            raise ValueError(f"Unexpected project source path: {relative}")
    if suffix in FORBIDDEN_SUFFIXES:
        raise ValueError(f"Unexpected media, binary, credential or archive: {relative}")
    if suffix in BINARY_RESOURCES:
        with path.open("rb") as stream:
            magic = BINARY_RESOURCES[suffix]
            if vendor != "JUCE" or stream.read(len(magic)) != magic:
                raise ValueError(f"Unexpected JUCE resource format: {relative}")
        return
    # Vendor sources may use legacy encodings. Source text still contains no NUL bytes.
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            if b"\0" in chunk:
                raise ValueError(f"Unrecognized binary payload: {relative}")


def item_info(path: Path) -> os.stat_result:
    info = path.lstat()
    attributes = getattr(info, "st_file_attributes", 0)
    reparse = getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0)
    if stat.S_ISLNK(info.st_mode) or attributes & reparse:
        raise ValueError(f"Symbolic links and reparse points are forbidden: {path}")
    return info


def manifest_entries() -> dict[str, str]:
    manifest = ROOT / MANIFEST
    if not stat.S_ISREG(item_info(manifest).st_mode):
        raise ValueError(f"Expected a regular {MANIFEST} file")
    checksums: dict[str, str] = {}
    folded: set[str] = set()
    for line in manifest.read_text(encoding="utf-8").splitlines():
        match = re.fullmatch(r"([0-9a-fA-F]{64})  (.+)", line)
        if match is None:
            raise ValueError(f"Malformed {MANIFEST} entry: {line!r}")
        checksum, name = match.groups()
        valid_name(name)
        if name.casefold() in folded or name.casefold() == MANIFEST.casefold():
            raise ValueError(f"Duplicate or disallowed manifest path: {name}")
        folded.add(name.casefold())
        checksums[name] = checksum.lower()
    missing = REQUIRED - checksums.keys()
    if missing:
        raise ValueError("Missing required kit files: " + ", ".join(sorted(missing)))
    return checksums


def check_tree(checksums: dict[str, str]) -> None:
    expected_directories: dict[str, str] = {}
    for name in checksums:
        for parent in PurePosixPath(name).parents:
            relative = parent.as_posix()
            if relative == ".":
                continue
            known = expected_directories.setdefault(relative.casefold(), relative)
            if known != relative:
                raise ValueError(f"Case collision in source directory: {relative}")
    if checksums.keys() & set(expected_directories.values()):
        raise ValueError("A path is listed as both a file and a directory")
    seen: set[str] = set()
    directories = [ROOT]
    while directories:
        for path in directories.pop().iterdir():
            name = path.relative_to(ROOT).as_posix()
            valid_name(name)
            info = item_info(path)
            if stat.S_ISDIR(info.st_mode):
                if expected_directories.get(name.casefold()) != name:
                    raise ValueError(f"Unexpected directory: {name}. Use a fresh kit extraction.")
                directories.append(path)
                continue
            if not stat.S_ISREG(info.st_mode) or info.st_nlink != 1:
                raise ValueError(f"Expected an independent regular file: {name}")
            if name == MANIFEST:
                continue
            if name not in checksums:
                raise ValueError(f"Unlisted kit file: {name}")
            if sha256(path) != checksums[name]:
                raise ValueError(f"SHA-256 mismatch: {name}")
            check_payload(path, PurePosixPath(name))
            seen.add(name)
    missing = checksums.keys() - seen
    if missing:
        raise ValueError("Missing manifest files: " + ", ".join(sorted(missing)))


def check_presets() -> None:
    presets = json.loads((ROOT / "CMakePresets.json").read_text(encoding="utf-8"))
    for group, needed in (
        ("configurePresets", {"debug", "release", "coverage"}),
        ("buildPresets", {"debug", "release", "coverage"}),
        ("testPresets", {"debug", "release"}),
    ):
        actual = {entry["name"] for entry in presets[group]}
        if not needed <= actual:
            raise ValueError(f"Missing {group}: " + ", ".join(sorted(needed - actual)))


def verify_kit() -> None:
    checksums = manifest_entries()
    check_tree(checksums)
    check_presets()
    print(f"PASS: verified {len(checksums)} manifest files and filtered source dependencies.",
          flush=True)


def executable(name: str) -> Path:
    path = shutil.which(name)
    if not path:
        raise ValueError(f"Required tool {name} is not on PATH. See WINDOWS.md.")
    resolved = Path(path).resolve(strict=True)
    if resolved.suffix.lower() != ".exe":
        raise ValueError(f"Expected a Windows .exe for {name}, found {resolved}.")
    return resolved


def version_text(tool: Path, option: str = "--version") -> str:
    result = subprocess.run(
        [str(tool), option], cwd=ROOT, check=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        text=True, errors="replace",
    )
    return result.stdout.strip()


def require_version(name: str, tool: Path, pattern: str) -> None:
    version = version_text(tool)
    if not re.search(pattern, version, re.IGNORECASE | re.MULTILINE):
        raise ValueError(f"Unsupported {name} at {tool}: {version}. See WINDOWS.md.")
    print(f"{name}: {tool}\n  {version.splitlines()[0]}", flush=True)


def windows_toolchain() -> dict[str, Path]:
    if sys.platform != "win32":
        raise ValueError("Windows build gates require Windows. Use --check-only here.")
    if os.environ.get("VSCMD_ARG_TGT_ARCH", "").lower() not in {"x64", "amd64"}:
        raise ValueError("Open an x64 Visual Studio Developer Command Prompt and run again.")
    llvm_names = ("clang++", "clang-format", "clang-tidy", "llvm-cov", "llvm-profdata")
    names = ("cmake", "ctest", "ninja", "cl", "dumpbin", *llvm_names)
    tools = {name: executable(name) for name in names}
    for name in ("cmake", "ctest"):
        require_version(name, tools[name], rf"^{name} version 3\.31\.6\b")
    require_version("ninja", tools["ninja"], r"^1\.11\.1(?:$|[.+-])")
    for name in llvm_names:
        require_version(name, tools[name], r"\bversion 19\.1\.7\b")
        if tools[name].parent != tools["clang++"].parent:
            raise ValueError("Use clang++, format, tidy, coverage and profdata from one LLVM installation.")
    cl_version = version_text(tools["cl"], "/?")
    if re.search(r"\b19\.44\.\d+\b[^\r\n]*\bx64\b", cl_version, re.IGNORECASE) is None:
        raise ValueError("MSVC v14.44 x64 was not detected. See WINDOWS.md.")
    if tools["dumpbin"].parent != tools["cl"].parent:
        raise ValueError("Use dumpbin and cl from the same x64 MSVC toolchain directory.")
    print(f"MSVC x64: {tools['cl']}\n  {cl_version.splitlines()[0]}", flush=True)
    return tools


def invoke(tool: Path, *args: str) -> None:
    command = [str(tool), *args]
    print(f"> {subprocess.list2cmdline(command)}", flush=True)
    subprocess.run(command, cwd=ROOT, check=True)


def inspect_pe(path: Path) -> None:
    def align(value: int, alignment: int) -> int:
        return (value + alignment - 1) & -alignment

    def ensure_disjoint(ranges: list[tuple[int, int]], kind: str) -> None:
        ranges.sort()
        if any(previous[1] > current[0] for previous, current in zip(ranges, ranges[1:])):
            raise ValueError(f"Overlapping PE {kind} sections in {path}")

    with path.open("rb") as stream:
        length = os.fstat(stream.fileno()).st_size
        dos = stream.read(64)
        if len(dos) != 64 or dos[:2] != b"MZ":
            raise ValueError(f"Missing DOS header in {path}")
        pe_offset = struct.unpack_from("<I", dos, 60)[0]
        if pe_offset < 64 or pe_offset + 24 > length:
            raise ValueError(f"Invalid PE header offset in {path}")
        stream.seek(pe_offset)
        header = stream.read(24)
        if len(header) != 24 or header[:4] != b"PE\0\0":
            raise ValueError(f"Missing PE signature or COFF header in {path}")
        machine, sections = struct.unpack_from("<HH", header, 4)
        optional_size, flags = struct.unpack_from("<HH", header, 20)
        if machine != 0x8664 or not flags & 0x0002 or flags & 0x2000:
            raise ValueError(f"Expected an AMD64 PE executable: {path}")
        table_end = pe_offset + 24 + optional_size + sections * 40
        if not 1 <= sections <= 96 or optional_size < 112 or table_end > length:
            raise ValueError(f"Invalid PE header or section table size in {path}")
        optional = stream.read(optional_size)
        if len(optional) != optional_size or struct.unpack_from("<H", optional)[0] != 0x20B:
            raise ValueError(f"Expected a complete PE32+ optional header in {path}")
        (entry,) = struct.unpack_from("<I", optional, 16)
        section_align, file_align = struct.unpack_from("<II", optional, 32)
        image_size, headers_size = struct.unpack_from("<II", optional, 56)
        (directories,) = struct.unpack_from("<I", optional, 108)
        if 112 + directories * 8 > optional_size:
            raise ValueError(f"Truncated PE data directory table in {path}")
        if (not 512 <= file_align <= 65536 or section_align < file_align
                or file_align & (file_align - 1) or section_align & (section_align - 1)):
            raise ValueError(f"Invalid PE alignment in {path}")
        first_section = align(headers_size, section_align)
        if (not table_end <= headers_size <= length or headers_size % file_align
                or image_size <= first_section or image_size % section_align):
            raise ValueError(f"Invalid PE header or image bounds in {path}")

        raw_ranges: list[tuple[int, int]] = []
        virtual_ranges: list[tuple[int, int]] = []
        entry_found = False
        for _ in range(sections):
            section = stream.read(40)
            if len(section) != 40:
                raise ValueError(f"Truncated PE section table in {path}")
            virtual_size, address, raw_size, raw_offset = struct.unpack_from("<IIII", section, 8)
            (characteristics,) = struct.unpack_from("<I", section, 36)
            mapped_size = max(virtual_size, raw_size)
            mapped_end = address + align(mapped_size, section_align)
            if (not mapped_size or address < first_section or address % section_align
                    or mapped_end > image_size):
                raise ValueError(f"Invalid PE section virtual bounds in {path}")
            virtual_ranges.append((address, mapped_end))
            if raw_size:
                raw_end = raw_offset + raw_size
                if (raw_offset < headers_size or raw_offset % file_align
                        or raw_size % file_align or raw_end > length):
                    raise ValueError(f"Invalid PE section file bounds in {path}")
                raw_ranges.append((raw_offset, raw_end))
            backed_size = min(raw_size, virtual_size or raw_size)
            if characteristics & 0x20000000 and address <= entry < address + backed_size:
                entry_found = True
        ensure_disjoint(raw_ranges, "file")
        ensure_disjoint(virtual_ranges, "virtual")
        if not entry_found:
            raise ValueError(f"PE entry point is outside file-backed executable code in {path}")


def verify_build(tools: dict[str, Path]) -> None:
    cmake, ctest = tools["cmake"], tools["ctest"]
    disconnected = "-DFETCHCONTENT_FULLY_DISCONNECTED=ON"
    local_sources = (
        f"-DDJ_CATCH2_SOURCE_DIR={ROOT / '.tools' / 'Catch2'}",
        f"-DDJ_JUCE_SOURCE_DIR={ROOT / '.tools' / 'JUCE'}",
        f"-DCMAKE_MAKE_PROGRAM={tools['ninja']}",
    )
    for preset in ("debug", "release"):
        invoke(cmake, "--preset", preset, disconnected, *local_sources,
               f"-DCMAKE_C_COMPILER={tools['cl']}", f"-DCMAKE_CXX_COMPILER={tools['cl']}",
               f"-DDJ_CLANG_FORMAT={tools['clang-format']}", f"-DDJ_CLANG_TIDY={tools['clang-tidy']}")
        invoke(cmake, "--build", "--preset", preset)
        invoke(ctest, "--preset", preset, "--no-tests=error")
        if preset == "debug":
            invoke(cmake, "--build", "--preset", preset, "--target", "format-check", "lint")
    invoke(cmake, "--preset", "coverage", disconnected, *local_sources,
           f"-DCMAKE_CXX_COMPILER={tools['clang++']}",
           f"-DDJ_LLVM_COV={tools['llvm-cov']}", f"-DDJ_LLVM_PROFDATA={tools['llvm-profdata']}")
    invoke(cmake, "--build", "--preset", "coverage")
    destination = ROOT / "build" / "package" / "Windows"
    invoke(cmake, "--install", "build/release", "--prefix", str(destination))
    image = destination / "DJ Desktop.exe"
    inspect_pe(image)
    invoke(tools["dumpbin"], "/DEPENDENTS", str(image))
    print(f"{sha256(image)}  {image.relative_to(ROOT).as_posix()}", flush=True)
    print("PASS: local Windows x64 build, tests, analysis, coverage and PE inspection. "
          "Application launch and physical hardware were not tested.", flush=True)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check-only", action="store_true",
                        help="Validate the source kit without compiling or executing its contents")
    args = parser.parse_args()
    try:
        if sys.version_info < (3, 10):
            raise ValueError("Python 3.10 or newer is required.")
        if Path.cwd().resolve() != ROOT:
            raise ValueError("Run from the root of the freshly extracted Windows kit.")
        tools = None if args.check_only else windows_toolchain()
        verify_kit()
        if tools:
            verify_build(tools)
        else:
            print("No Windows build, test or runtime validation was performed.", flush=True)
        return 0
    except (OSError, ValueError, KeyError, TypeError, subprocess.CalledProcessError) as error:
        print(f"BLOCKED: {error}", file=sys.stderr, flush=True)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
