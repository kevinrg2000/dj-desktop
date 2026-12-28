"""Prepare the local Windows source kit from verified offline inputs."""

from hashlib import sha256
from pathlib import Path
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

import bootstrap
from source_package import DESTINATION as SOURCE_ARCHIVE, build_files
from verify_windows import valid_name

ROOT = Path(__file__).resolve().parents[1]
DESTINATION = SOURCE_ARCHIVE.with_name("DJ-Desktop-Windows-x64-sources.zip")
EXCLUDED = bootstrap.MEDIA | {
    ".aifc", ".alac", ".mid", ".midi", ".opus", ".wma", ".webm", ".mpg", ".mkv",
    ".zip", ".gz", ".exe", ".pdb", ".dll", ".djmap", ".db", ".sqlite", ".sqlite3",
}


def check_name(name, seen):
    path = valid_name(name)
    if path.suffix.lower() in EXCLUDED or name.casefold() in seen:
        raise ValueError(f"Unsafe, duplicate or excluded path: {name}")
    seen.add(name.casefold())


def inputs(work):
    yield from build_files()
    yield "WINDOWS.md", (ROOT / "docs/WINDOWS.md").read_bytes()
    for name in ("Catch2", "JUCE", "SQLite"):
        tree = work / name
        source = bootstrap.verified_archive(name, offline=True)
        bootstrap.extract_sources(name, source, tree)
        for path in sorted(tree.rglob("*")):
            if path.is_symlink():
                raise ValueError("A dependency contains a link")
            if path.is_file():
                yield ".tools/" + path.relative_to(work).as_posix(), path.read_bytes()


def build():
    DESTINATION.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=DESTINATION.parent) as temporary:
        work = Path(temporary)
        target = work / DESTINATION.name
        hashes = []
        seen = {"sha256sums"}
        with ZipFile(target, "x") as archive:
            for name, data in inputs(work):
                check_name(name, seen)
                hashes.append(f"{sha256(data).hexdigest()}  {name}\n")
                archive.writestr(ZipInfo(name), data, compress_type=ZIP_DEFLATED)
            archive.writestr(ZipInfo("SHA256SUMS"), "".join(hashes), compress_type=ZIP_DEFLATED)
        with ZipFile(target) as archive:
            if archive.testzip() is not None:
                raise ValueError("ZIP failed its CRC check")
        digest = sha256(target.read_bytes()).hexdigest()
        if DESTINATION.is_symlink():
            raise ValueError("Refusing to replace a symlink")
        target.replace(DESTINATION)
        print(f"{len(hashes)} files and a manifest, source only")
        print(f"{digest}  {DESTINATION.name}")


if __name__ == "__main__":
    build()
