"""Download the pinned source dependencies into the project-local .tools directory."""

import argparse
import hashlib
from pathlib import Path, PurePosixPath
import shutil
import tarfile
import tempfile
from urllib.request import urlopen
from zipfile import ZipFile


ROOT = Path(__file__).resolve().parents[1]
TOOLS = ROOT / ".tools"
SQLITE = "sqlite-amalgamation-3550000"
DEPENDENCIES = {
    "SQLite": (
        f"https://www.sqlite.org/2026/{SQLITE}.zip",
        "c3408626159420e3096ff78825648787eb92e3e1250ecbae1ea096cfeb1fd782",
        SQLITE,
    ),
    "Catch2": (
        "https://codeload.github.com/catchorg/Catch2/tar.gz/refs/tags/v3.8.1",
        "18b3f70ac80fccc340d8c6ff0f339b2ae64944782f8d2fca2bd705cf47cadb79",
        "Catch2-3.8.1",
    ),
    "JUCE": (
        "https://codeload.github.com/juce-framework/JUCE/tar.gz/refs/tags/8.0.8",
        "08abd711eb0345972974d589648f5c8829cb478bc513ddb34836664b0b36d152",
        "JUCE-8.0.8",
    ),
}
MEDIA = {
    ".mp3", ".wav", ".aif", ".aiff", ".flac", ".ogg", ".m4a", ".aac", ".mp4", ".mov",
    ".jpg", ".jpeg", ".png", ".gif", ".webp", ".bmp", ".ttf", ".otf", ".woff", ".woff2",
}


def wanted(name: str, relative: PurePosixPath) -> bool:
    parts = relative.parts
    if not parts or relative.suffix.lower() in MEDIA:
        return False
    if name == "JUCE":
        return (
            parts[0] in {"CMakeLists.txt", "LICENSE.md", "modules", "docs"}
            or parts[:2] == ("extras", "Build")
        )
    return parts[0] in {"CMakeLists.txt", "LICENSE.txt", "LICENSE.md", "CMake", "src", "extras"}


def verified_archive(name: str, offline: bool) -> Path:
    url, expected, _ = DEPENDENCIES[name]
    archives = TOOLS / "archives"
    archives.mkdir(parents=True, exist_ok=True)
    archive = archives / (name + (".zip" if name == "SQLite" else ".tar.gz"))
    if not archive.exists():
        if offline:
            raise ValueError(f"Missing cached archive: {archive}")
        with tempfile.NamedTemporaryFile(dir=archives, delete=False) as temporary:
            temporary_path = Path(temporary.name)
            try:
                with urlopen(url, timeout=60) as response:
                    shutil.copyfileobj(response, temporary)
            except Exception:
                temporary.close()
                temporary_path.unlink(missing_ok=True)
                raise
        try:
            verify_hash(temporary_path, expected)
            temporary_path.replace(archive)
        finally:
            temporary_path.unlink(missing_ok=True)
    verify_hash(archive, expected)
    return archive


def verify_hash(path: Path, expected: str) -> None:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    if digest.hexdigest() != expected:
        raise ValueError(f"SHA-256 mismatch for {path}")


def extract_sources(name: str, archive: Path, destination: Path) -> None:
    prefix = DEPENDENCIES[name][2]
    if destination.exists():
        raise FileExistsError(f"Destination already exists: {destination}")
    with tempfile.TemporaryDirectory(dir=destination.parent) as staging:
        root = Path(staging) / "sources"
        root.mkdir()
        if name == "SQLite":
            with ZipFile(archive) as source:
                for filename in ("sqlite3.c", "sqlite3.h"):
                    data = source.read(f"{prefix}/{filename}")
                    (root / filename).write_bytes(data)
            root.rename(destination)
            return
        with tarfile.open(archive, "r:gz") as source:
            for member in source:
                path = PurePosixPath(member.name)
                if (
                    path.is_absolute() or ".." in path.parts or "\\" in member.name
                    or any(":" in part for part in path.parts)
                    or not path.parts or path.parts[0] != prefix
                ):
                    raise ValueError(f"Unsafe archive path: {member.name}")
                if not (member.isdir() or member.isfile()):
                    raise ValueError(f"Unsupported archive entry: {member.name}")
                relative = PurePosixPath(*path.parts[1:])
                if not member.isfile() or not wanted(name, relative):
                    continue
                output = root.joinpath(*relative.parts)
                output.parent.mkdir(parents=True, exist_ok=True)
                contents = source.extractfile(member)
                if contents is None:
                    raise ValueError(f"Unreadable archive entry: {member.name}")
                with contents, output.open("xb") as stream:
                    shutil.copyfileobj(contents, stream)
                output.chmod(member.mode & 0o777)
        if not (root / "CMakeLists.txt").is_file():
            raise ValueError(f"Missing CMakeLists.txt in {name}")
        root.rename(destination)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--offline", action="store_true", help="Use cached archives only")
    parser.add_argument("dependencies", nargs="*", metavar="DEPENDENCY")
    args = parser.parse_args()
    if any(name not in DEPENDENCIES for name in args.dependencies):
        parser.error("Supported dependencies: Catch2 JUCE SQLite")
    TOOLS.mkdir(parents=True, exist_ok=True)
    for name in args.dependencies or DEPENDENCIES:
        destination = TOOLS / name
        if destination.exists():
            print(f"Keeping existing {destination}")
            continue
        archive = verified_archive(name, args.offline)
        extract_sources(name, archive, destination)
        print(f"Extracted {destination}")


if __name__ == "__main__":
    main()
