"""Verify a trusted local release or compare it with GitHub release metadata."""
import argparse
from hashlib import file_digest, sha256
import json
import os
import re
import struct
import subprocess
import sys
import tarfile
import zipfile

import appimage
import component_sources
import run

ROOT = run.BUILD.parent
sys.path.insert(0, str(ROOT))
from package import COMMON, admin_names, build_version, source_files, verify_admin_package
from releases import EDITIONS, channel_for, release_label, suffix, verify_signature


def verification_directory(root, version, revision):
    # A clean build writes dist/<version>. Archived revisions can coexist
    # with the first signed release and have matching portable test folders.
    staged = root / "dist" / (version + suffix(revision))
    return staged if staged.exists() else root / "dist" / version


def verify_guides(root, version, revision):
    """Prevent stale upload instructions from shipping with a new release."""
    changelog = (root / "CHANGELOG.md").read_text()
    if changelog.splitlines().count(f"## {version}") != 1:
        raise ValueError(f"Expected one changelog entry for {version}")
    tag = release_label(version, revision)
    image = f"DiskLens-{version}-x86_64{suffix(revision)}.AppImage"
    sources = (f"DiskLens-{version}-source.zip", f"DiskLens-{version}-third-party-sources.tar")
    for name in ("README.md", "UPDATES.md", "THIRD_PARTY.md"):
        text = (root / name).read_text()
        if not re.search(r"(?<![\w.-])" + re.escape(tag) + r"(?![\w.-])", text):
            raise ValueError(f"Missing {tag} in {name}")
        required = [image, *sources]
        if name != "THIRD_PARTY.md":
            required.append(f"dist/{version}/")
        for item in required:
            if item not in text:
                raise ValueError(f"Missing {item} in {name}")
        for folder in re.findall(r"\bdist/([0-9][\w.+-]*)", text):
            if folder not in (version, version + suffix(revision)):
                raise ValueError(f"Stale release folder dist/{folder} in {name}")


def inventory(dist, version, revision):
    """A complete upload directory has exactly one edition and zero or two signing files."""
    if dist.is_symlink() or not dist.is_dir():
        raise ValueError(f"Expected a release directory at {dist}")
    stem = f"DiskLens-{version}"
    binary = dist / f"{stem}-linux-x86_64"
    native = dist / f"{binary.name}.tar.gz"
    source = dist / f"{stem}-source.zip"
    helpers = [dist / name for name in admin_names(version).values()]
    entries = set(dist.iterdir())
    for file in entries:
        if file.is_symlink() or not file.is_file():
            raise ValueError(f"Expected a regular file at {file}")
    images = entries & {dist / f"{stem}-{edition}{suffix(revision)}.AppImage" for edition in EDITIONS}
    if len(images) != 1:
        raise ValueError(f"Expected one AppImage for {version} revision {revision} in {dist}")
    image, = images
    metadata = (dist / "updates-v1.json", dist / "updates-v1.json.sig")
    if not entries.intersection(metadata):
        metadata = ()
    components = dist / f"{stem}-third-party-sources.tar"
    # The first portable build is checked before assembling the source
    # archive. A signed upload folder must always include it.
    if not metadata and components not in entries:
        components = None
    expected = {binary, native, source, *helpers, image, *metadata, dist / "SHA256SUMS"}
    if metadata:
        expected.add(dist / "SHA256SUMS.sig")
    if components:
        expected.add(components)
    expected.update(dist / (p.name + ".sha256") for p in (*helpers, image))
    if entries != expected:
        missing = sorted(p.name for p in expected - entries)
        extra = sorted(p.name for p in entries - expected)
        raise ValueError(f"Unexpected release contents in {dist}. Missing {missing}, extra {extra}")
    return binary, native, source, helpers, image, components, metadata


def verify_published(dist, version, revision, release):
    """Compare public metadata with all files in a previously verified signed folder."""
    if not inventory(dist, version, revision)[-1]:
        raise ValueError("Verify the signed release folder first.")
    if not isinstance(release, dict) or not isinstance(release.get("assets"), list):
        raise ValueError("Expected a single GitHub release response.")
    tag = release_label(version, revision)
    errors = []
    expected = dict(tag_name=tag, draft=False, prerelease=channel_for(version) == "preview",
                    html_url=f"https://github.com/iruixos/DiskLens/releases/tag/{tag}")
    for key, value in expected.items():
        if release.get(key) != value:
            errors.append(f"Expected {key} to be {value!r}")
    body = release.get("body") or ""
    if re.search(r"\]\(\s*<?(?:\.{0,2}/)*(?:Workshop|dist)/", body, re.IGNORECASE):
        errors.append("Replace local Workshop or dist links in the description with public links")
    remote = {asset["name"]: asset for asset in release["assets"]}
    if len(remote) != len(release["assets"]):
        errors.append("Duplicate GitHub asset names")
    files = {p.name: p for p in dist.iterdir()}
    for name in sorted(files.keys() - remote.keys()):
        errors.append(f"Missing on GitHub — {name}")
    for name in sorted(remote.keys() - files.keys()):
        errors.append(f"Unexpected on GitHub — {name}")
    for name in sorted(files.keys() & remote.keys()):
        asset, path = remote[name], files[name]
        with path.open("rb") as stream:
            digest = "sha256:" + file_digest(stream, "sha256").hexdigest()
        if (asset.get("state") != "uploaded" or asset.get("size") != path.stat().st_size
                or asset.get("digest") != digest):
            errors.append(f"Check upload state, size and SHA-256 — {name}")
    if errors:
        raise ValueError("\n".join(errors))
    return len(files)


def verify():
    version, revision = build_version()
    verify_guides(ROOT, version, revision)
    assert subprocess.check_output([run.BUILD / "disklens", "--version"], text=True).split()[1] == version
    dist = verification_directory(ROOT, version, revision)
    stem = f"DiskLens-{version}"
    try:
        binary, native, source, helpers, image, components, metadata = inventory(dist, version, revision)
    except ValueError as error:
        raise SystemExit(str(error)) from error

    # Check the original manifest and sidecars before executing the image.
    lines = []
    extras = [components] if components else []
    for file in (binary, native, source, *helpers, image, *extras, *metadata):
        if file in (binary, image):
            assert os.access(file, os.X_OK), f"Missing execute permission on {file}"
        with file.open("rb") as stream:
            line = f"{file_digest(stream, 'sha256').hexdigest()}  {file.name}"
        lines.append(line)
        if file in (*helpers, image):
            assert (dist / (file.name + ".sha256")).read_text().splitlines() == [line], file
    assert sorted((dist / "SHA256SUMS").read_text().splitlines()) == sorted(lines), "SHA256SUMS mismatch"
    if metadata:
        verify_signature((dist / "SHA256SUMS").read_bytes(), (dist / "SHA256SUMS.sig").read_bytes(),
                         ROOT / "packaging/updater/public.pem")
        subprocess.run([sys.executable, "-B", ROOT / "sign_updates.py", "verify", "--out", dist, image], check=True)
    build = run.BUILD
    if binary.read_bytes() != (build / "disklens").read_bytes():
        # Portable builds use a single Debian userspace for every executable.
        build = run.BUILD / "portable" / dist.name
        assert image.name == f"{stem}-x86_64{suffix(revision)}.AppImage"
        assert binary.read_bytes() == (build / "disklens").read_bytes(), binary
        assert (build / "source.sha256").read_text().strip() == sha256(source.read_bytes()).hexdigest()
    for helper in helpers:
        assert helper.read_bytes() == (run.BUILD / helper.name).read_bytes(), helper
        verify_admin_package(ROOT, helper, version, build / "disklens-scan")

    assert (ROOT / "LICENSE").read_bytes() == (ROOT / "assets/LICENSE-iruixos.txt").read_bytes()
    # Compare archives directly so no extracted file can change the working tree.
    with tarfile.open(native, "r:gz") as archive:
        members = {f"{binary.name}/{name}": ROOT / name for name in COMMON}
        members[f"{binary.name}/disklens"] = binary
        assert sorted(archive.getnames()) == sorted(members), native
        # The native archive shares the guides with the source ZIP, but
        # cannot resolve links into the source-only packaging directories.
        for guide in (path for path in COMMON if path.endswith(".md")):
            for ref in re.findall(r"\]\(([^)\s]+)\)", (ROOT / guide).read_text()):
                if not ref.startswith(("#", "https://")):
                    assert ref.split("#")[0] in COMMON, f"{guide} links to a missing file in the native archive: {ref}"
        for entry in archive:
            assert entry.isfile() and entry.uid == entry.gid == 0, entry.name
            assert entry.mode == (0o755 if members[entry.name] == binary else 0o644), entry.name
            assert archive.extractfile(entry).read() == members[entry.name].read_bytes(), entry.name
    with zipfile.ZipFile(source) as archive:
        files = {f"{stem}/{path}": ROOT / path for path in source_files(ROOT)}
        assert sorted(archive.namelist()) == sorted(files), source
        for name, path in files.items():
            assert archive.read(name) == path.read_bytes(), name
            entry = archive.getinfo(name)
            header, size, flags, timestamp = struct.unpack("<HHBI", entry.extra)
            assert (header, size, flags) == (0x5455, 5, 1) and timestamp > 0, name
    print(f"{stem} checksums, {len(helpers)} helpers, {len(members)} native and {len(files)} source files verified.", flush=True)
    packages = appimage.verify(image, with_admin=True, build=build)
    if components:
        count = component_sources.verify(components, packages)
        print(f"Verified {count} third-party source files against the AppImage inventory.")


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("Run the release checks with Python assertions enabled.")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--published", action="store_true", help="Read one GitHub release JSON response on stdin")
    if parser.parse_args().published:
        version, revision = build_version()
        try:
            dist = verification_directory(ROOT, version, revision)
            count = verify_published(dist, version, revision, json.load(sys.stdin))
        except (OSError, KeyError, TypeError, ValueError) as error:
            parser.error(str(error))
        print(f"{release_label(version, revision)} and all {count} files match the supplied GitHub release metadata.")
    else:
        verify()
