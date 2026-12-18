"""Assemble source packages for the libraries in the portable DiskLens release."""
import argparse
import csv
import hashlib
import io
from pathlib import Path
import re
import subprocess
import sys
import tarfile
from tempfile import TemporaryDirectory
from typing import NamedTuple

from image import RUNTIME_COMMIT

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from package import build_version, release_directory, write_checksums

INDEX = ROOT / "docs/source-files.tsv"
PACKAGES = "usr/share/doc/disklens/PORTABLE-PACKAGES.tsv"
RUNTIME_SOURCES = {"type2-runtime", "fuse", "squashfuse", "musl", "mimalloc", "zstd", "zlib"}


class Source(NamedTuple):
    size: int
    digest: str
    url: str
    package: tuple[str, str]


def sources(inventory):
    """Match dpkg's source identity, including epochs and binary-only rebuilds."""
    packages = csv.DictReader(io.StringIO(inventory.decode()), delimiter="\t")
    required = {(p["Package base"], p["Source version"]) for p in packages}
    supplied = set()
    descriptors = set()
    runtime = set()
    files = {}
    for row in csv.DictReader(INDEX.read_text().splitlines(), delimiter="\t"):
        path = row["Path"]
        package = (row["Component"], row["Source version"])
        item = Source(int(row["Bytes"]), row["SHA256"], row["URL"], package)
        if (not re.fullmatch(r"(debian|runtime)/[A-Za-z0-9][A-Za-z0-9._+~-]*", path)
                or path in files or item.size <= 0 or not re.fullmatch(r"[0-9a-f]{64}", item.digest)
                or not all(package) or not item.url.startswith("https://")):
            raise ValueError(f"Invalid or duplicate source record for {path}")
        files[path] = item
        if path.startswith("debian/"):
            supplied.add(package)
            if path.endswith(".dsc"):
                if package in descriptors:
                    raise ValueError(f"Duplicate descriptor for {package}")
                descriptors.add(package)
        else:
            runtime.add(package[0])
            if package[0] == "type2-runtime" and not package[1].startswith(RUNTIME_COMMIT):
                raise ValueError("Wrong AppImage runtime source revision")
    if not required or supplied != required or descriptors != required:
        raise ValueError(f"Update the source index for this build. Missing {sorted(required - descriptors)}, "
                         f"extra {sorted(supplied - required)}")
    if runtime != RUNTIME_SOURCES:
        raise ValueError(f"Check AppImage runtime sources: {sorted(runtime ^ RUNTIME_SOURCES)}")
    return files


def check_descriptor(text, package, files):
    """Check the source package's own file list, even when the index omits a file."""
    name, version = package
    lines = text.splitlines()
    if f"Source: {name}" not in lines or f"Version: {version}" not in lines:
        raise ValueError(f"Incorrect source descriptor for {package}")
    parts = {path.removeprefix("debian/"): (item.digest, str(item.size))
             for path, item in files.items()
             if path.startswith("debian/") and item.package == package and not path.endswith(".dsc")}
    for line in lines[lines.index("Checksums-Sha256:") + 1:]:
        if not line.startswith((" ", "\t")):
            break
        digest, size, filename = line.split()
        if parts.pop(filename, None) != (digest, size):
            raise ValueError(f"Missing or mismatched source file {filename}")
    if parts:
        raise ValueError(f"Unlisted source files for {name}: {sorted(parts)}")


def documents(files, inventory):
    docs = {"THIRD_PARTY.md": (ROOT / "THIRD_PARTY.md").read_bytes(),
            "docs/source-files.tsv": INDEX.read_bytes(), "PORTABLE-PACKAGES.tsv": inventory}
    hashes = {path: item.digest for path, item in files.items()}
    hashes.update({path: hashlib.sha256(data).hexdigest() for path, data in docs.items()})
    docs["SHA256SUMS"] = "".join(f"{digest}  {name}\n" for name, digest in sorted(hashes.items())).encode()
    return docs


def verify(archive, inventory):
    files = sources(inventory)
    docs = documents(files, inventory)
    expected = {path: (item.size, item.digest) for path, item in files.items()}
    expected.update({path: (len(data), hashlib.sha256(data).hexdigest()) for path, data in docs.items()})
    # Stream the exact files. Do not extract untrusted paths or accept an extra
    # archive entry just because the expected files also exist.
    with tarfile.open(archive, "r:") as tar:
        for member in tar:
            path = member.name.removeprefix(archive.stem + "/")
            if (member.name == path or path not in expected or not member.isfile()
                    or member.uid or member.gid or member.mode != 0o644):
                raise ValueError(f"Unexpected source archive entry {member.name}")
            size, digest = expected.pop(path)
            with tar.extractfile(member) as stream:
                if member.size != size or hashlib.file_digest(stream, "sha256").hexdigest() != digest:
                    raise ValueError(f"Source hash mismatch for {path}")
            if path.startswith("debian/") and path.endswith(".dsc"):
                with tar.extractfile(member) as stream:
                    check_descriptor(stream.read().decode(), files[path].package, files)
    if expected:
        raise ValueError(f"Missing source files {sorted(expected)}")
    return len(files)


def prepare(cache, path, item, fetch):
    file = cache / path
    if file.parent.is_symlink() or file.is_symlink():
        raise ValueError(f"Unexpected link in source cache at {file}")
    if not file.exists() and fetch:
        file.parent.mkdir(parents=True, exist_ok=True)
        with TemporaryDirectory(dir=file.parent) as work:
            part = Path(work) / "download"
            subprocess.run(["curl", "--disable", "-fsSL", "--proto", "=https", "--proto-redir", "=https",
                            "--max-filesize", str(item.size), "--retry", "2", "--output", part, item.url], check=True)
            with part.open("rb") as stream:
                if part.stat().st_size != item.size or hashlib.file_digest(stream, "sha256").hexdigest() != item.digest:
                    raise ValueError(f"Invalid download for {path}")
            part.rename(file)
    if not file.is_file() or file.stat().st_size != item.size:
        raise ValueError(f"Missing source or unexpected size at {file}")
    return file


def assemble(archive, inventory, cache, fetch=False):
    files = sources(inventory)
    docs = documents(files, inventory)
    with TemporaryDirectory(dir=archive.parent) as work:
        output = Path(work) / archive.name
        # Upstream tarballs are already compressed. Keep each original byte intact.
        with tarfile.open(output, "w") as tar:
            for name, data in docs.items():
                entry = tarfile.TarInfo(f"{archive.stem}/{name}")
                entry.size = len(data)
                tar.addfile(entry, io.BytesIO(data))
            for name, item in files.items():
                entry = tarfile.TarInfo(f"{archive.stem}/{name}")
                entry.size = item.size
                with prepare(cache, name, item, fetch).open("rb") as stream:
                    tar.addfile(entry, stream)
        verify(output, inventory)
        output.replace(archive)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, required=True, help="Local source cache with debian/ and runtime/")
    parser.add_argument("--fetch", action="store_true", help="Download missing files from the pinned HTTPS URLs")
    args = parser.parse_args()
    dist = release_directory()
    if args.cache.resolve().is_relative_to(dist.resolve()):
        parser.error("Keep the source cache outside the release directory")
    version, revision = build_version()
    name = f"DiskLens-{version}-x86_64" + (f"-r{revision}" if revision > 1 else "") + ".AppImage"
    # Only run this on the local, trusted output before signing.
    with TemporaryDirectory() as work:
        subprocess.run([dist / name, "--appimage-extract", PACKAGES], cwd=work, check=True, stdout=subprocess.DEVNULL)
        inventory = (Path(work) / "squashfs-root" / PACKAGES).read_bytes()
    out = dist / f"DiskLens-{version}-third-party-sources.tar"
    assemble(out, inventory, args.cache.resolve(), args.fetch)
    write_checksums(dist)
    print("Verified source archive", out)


if __name__ == "__main__":
    main()
