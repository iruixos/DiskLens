"""Create a native system-Qt release and a self-contained source tree."""
from hashlib import file_digest
from pathlib import Path
import platform
import re
import shutil
import struct
import subprocess
import tarfile
import time
import zipfile


# Use the same screenshots and instructions for every desktop package.
DOCUMENTATION = ["README.md", "CHANGELOG.md", "UPDATES.md", "LICENSE", "THIRD_PARTY.md",
                 "RELEASE_NOTES.md", "docs/readme-header-1.1.1.png", "docs/source-files.tsv", *(f"docs/{name}.png" for name in (
    "ready", "pending", "admin-ready", "profile", "profile-custom", "home", "standard-empty",
    "update-choice", "update-settings", "update-progress", "update-ready", "update-installed",
    "update-versions", "update-downgrade", "update-footer", "update-offline",
    "overview", "tree", "items", "admin-scan", "progress", "progress-paused", "progress-waiting",
    "progress-stopping", "circular", "pyramid", "disk-stack",
    "snapshots", "targets", "picker", "folder", "mounts", "settings", "settings-themes", "settings-dashboard",
    "settings-display", "settings-power", "settings-privacy", "settings-about", "settings-scanning",
    "top20", "helper-setup", "helper-update", "licences", "storage-map", "map-folder", "map-snapshots", "map-compact",
    "drive-dashboard", "drive-compact", "drive-pool", "drive-picker", "mount-picker", "drive-filtered", "file-types", "type-files",
    "type-snapshots", "type-compact", "file-age", "age-files", "rank-overall", "rank-independent",
    "rank-direct", "rank-compact", "filters", "filtered-items", "selected-items", "filters-compact",
    "size-ranking", "size-tree", "sizes-compact", "helper-review", "helper-terminal", "helper-success",
    "helper-input", "helper-debian", "helper-fedora", "helper-atomic", "helper-restart",
    "changes-ready", "changes", "changes-compact", "change-summary", "drive-summary",
    "sort-changes", "sort-items", "sort-tree",
    "theme-contrast", "theme-ultraviolet", "theme-terminal",
    "theme-light", "theme-solar", "theme-glacier", "theme-atlas", "theme-aurora", "theme-graphite",
    "theme-sea-glass", "theme-developer", "theme-skyline", "skyline-home", "developer-highlight")), "docs/circular-preview.gif"]
COMMON = ["assets/LICENSE-iruixos.txt", "assets/licenses/Axi.txt", "assets/disklens.desktop",
          "assets/disklens.svg", *DOCUMENTATION]

# Only the packaging tools and direct helper dependencies belong in the
# Arch build environment. makepkg records every visible package in .BUILDINFO.
ARCH_BUILD_PACKAGES = ("pacman", "fakeroot", "libarchive", "coreutils", "bash", "zstd",
                       "glibc", "gcc-libs", "libseccomp", "systemd-libs", "polkit", "dbus")


def source_files(root):
    patterns = ("src/*.cpp", "src/*.hpp", "assets/*.svg", "assets/resources.qrc", "assets/licenses/*",
                "assets/skyline.png", "assets/skyline-rooftops.png",
                "sign_updates.py", "packaging/updater/*.py", "packaging/updater/public.pem",
                "packaging/admin/PKGBUILD", "packaging/admin/build.py", "packaging/admin/*.service",
                "packaging/admin/control", "packaging/admin/daemon-reload", "packaging/admin/*.spec",
                "packaging/admin/*.conf", "packaging/admin/*.policy",
                "packaging/appimage/*.py", "packaging/appimage/AppRun",
                "packaging/appimage/portable-runtime-x86_64", "packaging/appimage/runtime-licenses/*",
                "tests/*.py", "tests/*.cpp", ".gitignore", "Makefile", "package.py", *COMMON)
    return sorted({p.relative_to(root) for pattern in patterns for p in root.glob(pattern)})


def build_version():
    """Read the same version and packaging revision used by the desktop."""
    header = (Path(__file__).resolve().parent / "src/window.hpp").read_text()
    version = re.search(r'inline constexpr auto version="([^"]+)";', header)
    revision = re.search(r'inline constexpr int packageRevision=([1-9][0-9]{0,8});', header)
    if not version or not revision:
        raise ValueError("Missing DiskLens version or packaging revision")
    return version[1], int(revision[1])


def admin_files(root, scanner=None):
    config = root / "packaging/admin"
    return {
        "usr/libexec/disklens-scan": scanner or root / "build/disklens-scan",
        "usr/share/licenses/disklens-admin/LICENSE": root / "LICENSE",
        "usr/lib/systemd/system/disklens-scan.service": config / "disklens-scan.service",
        "usr/share/dbus-1/system-services/com.iruixos.DiskLens1.service": config / "com.iruixos.DiskLens1.service",
        "usr/share/dbus-1/system.d/com.iruixos.DiskLens1.conf": config / "com.iruixos.DiskLens1.conf",
        "usr/share/polkit-1/actions/com.iruixos.disklens.policy": config / "com.iruixos.disklens.policy",
    }


def admin_names(version):
    """Keep release asset names URL-safe. Package metadata uses native version ordering."""
    if not re.fullmatch(r"\d+\.\d+\.\d+(?:(?:alpha|beta|rc)\d+)?", version):
        raise ValueError(f"Invalid admin version {version!r}")
    return {
        "arch": f"disklens-admin-{version}-1-x86_64.pkg.tar.zst",
        "deb": f"disklens-admin_{version}-1_amd64.deb",
        "rpm": f"disklens-admin-{version}-1.x86_64.rpm",
    }


def distro_version(version):
    # Both dpkg and rpm sort 1.0.0~rc1 before 1.0.0, but 1.0.0rc1 after it.
    return re.sub(r"(alpha|beta|rc)(\d+)$", r"~\1\2", version)


def verify_admin_package(root, archive, version, scanner=None):
    """Verify the complete filesystem payload even on hosts without rpm or dpkg."""
    kinds = {name: kind for kind, name in admin_names(version).items()}
    kind = kinds.get(archive.name)
    if not kind or archive.is_symlink() or not archive.is_file():
        raise ValueError(f"Expected a matching helper package: {archive}")
    files = {name: path.read_bytes() for name, path in admin_files(root, scanner).items()}
    files["usr/share/disklens/admin-version"] = (version + "\n").encode("ascii")
    payload = None
    if kind == "deb":
        files["usr/share/doc/disklens-admin/copyright"] = files.pop("usr/share/licenses/disklens-admin/LICENSE")
        if subprocess.check_output(["bsdtar", "-tf", archive]).splitlines() != [
                b"debian-binary", b"control.tar.xz", b"data.tar.xz"]:
            raise RuntimeError("Unexpected Debian archive")
        payload = subprocess.check_output(["bsdtar", "-xOf", archive, "data.tar.xz"])
        control = subprocess.check_output(["bsdtar", "-xOf", archive, "control.tar.xz"])
        if sorted(subprocess.check_output(["bsdtar", "-tf", "-"], input=control).splitlines()) != [
                b"./", b"./control", b"./postinst", b"./postrm"]:
            raise RuntimeError("Unexpected Debian control files")
        for item in ("postinst", "postrm"):
            script = subprocess.check_output(["bsdtar", "-xOf", "-", "./" + item], input=control)
            if script != (root / "packaging/admin/daemon-reload").read_bytes():
                raise RuntimeError("Unexpected Debian maintenance script")
        expected = (root / "packaging/admin/control").read_text().replace("@VERSION@", distro_version(version))
        if subprocess.check_output(["bsdtar", "-xOf", "-", "./control"], input=control) != expected.encode():
            raise RuntimeError("Unexpected Debian package identity")
    data = "-" if payload else archive
    listing = subprocess.check_output(["bsdtar", "-tvf", data], input=payload).decode().splitlines()
    members = {}
    for row in listing:
        mode, _, user, group, *_, path = row.split()
        name = path.removeprefix("./")
        if user not in ("0", "root") or group not in ("0", "root"):
            raise RuntimeError(f"Bad helper ownership: {row}")
        if mode.startswith("d") and (not name or any(p.startswith(name.rstrip("/") + "/") for p in files)):
            if mode != "drwxr-xr-x":
                raise RuntimeError(f"Bad directory mode: {row}")
            continue
        expected_mode = "-rwxr-xr-x" if name == "usr/libexec/disklens-scan" else "-rw-r--r--"
        if name in members or mode != expected_mode:
            raise RuntimeError(f"Unexpected helper file: {row}")
        members[name] = path
    extra = [".MTREE", ".PKGINFO", ".BUILDINFO"] if kind == "arch" else []
    if sorted(members) != sorted([*files, *extra]):
        raise RuntimeError(f"Unexpected admin package contents in {archive.name}: {list(members)}")
    for name, expected in files.items():
        if subprocess.check_output(["bsdtar", "-xOf", data, members[name]], input=payload) != expected:
            raise RuntimeError(f"Admin package differs from the build at {name}")
    if kind == "arch":
        manifest = subprocess.check_output(["bsdtar", "-xOf", archive, ".BUILDINFO"], text=True).splitlines()
        installed = [line.removeprefix("installed = ").rsplit("-", 3)[0]
                     for line in manifest if line.startswith("installed = ")]
        expected = {"startdir = /build", "builddir = /build", "packager = Unknown Packager"}
        if sorted(installed) != sorted(ARCH_BUILD_PACKAGES) or not expected.issubset(manifest):
            raise RuntimeError("Unexpected Arch build environment in .BUILDINFO")
        fields = subprocess.check_output(["bsdtar", "-xOf", archive, ".PKGINFO"], text=True).splitlines()
        if [line for line in fields if line.startswith("license = ")] != ["license = MIT"]:
            raise RuntimeError("Unexpected Arch helper licence")
        identity = subprocess.check_output(["pacman", "-Qp", archive], text=True).strip()
        if identity != f"disklens-admin {version}-1":
            raise RuntimeError(f"Unexpected helper package identity: {identity}")


def embed_admin_packages(build, archives, version):
    """Only use the matching packages verified by the release builder."""
    names = [p.name for p in archives]
    if not names or len(set(names)) != len(names) or set(names) - set(admin_names(version).values()):
        raise ValueError("Expected matching, distinct helper packages")
    build.mkdir(exist_ok=True)
    for archive in archives:
        if archive.parent != build:
            shutil.copyfile(archive, build / archive.name)
    entries = "".join(f"<file>{name}</file>" for name in names)
    (build / f"admin-{version}.qrc").write_text(
        f'<RCC><qresource prefix="/admin">{entries}</qresource></RCC>\n', encoding="ascii")


def release_directory():
    root = Path(__file__).resolve().parent
    version = subprocess.check_output([root / "build/disklens", "--version"], text=True).split()[1]
    if not re.fullmatch(r"[0-9][0-9A-Za-z.+_-]*", version):
        raise ValueError(f"Invalid release version: {version!r}")
    dist = root / "dist" / version
    if version != build_version()[0]:
        raise ValueError("Rebuild DiskLens before packaging this version")
    if any((dist / name).exists() for name in ("updates-v1.json", "updates-v1.json.sig")):
        raise ValueError("This release is already signed. Build a new version or stage a revision in a clean tree.")
    dist.mkdir(parents=True, exist_ok=True)
    return dist


def check_image_name(dist, name):
    """Keep CPU-specific builds out of the same release as the portable one."""
    for other in dist.glob(f"DiskLens-{dist.name}-*.AppImage"):
        if other.name != name:
            raise SystemExit(f"Move the other CPU build out of the release folder first: {other}")


def write_checksums(dist, standalone=None):
    """Keep the version manifest current regardless of which package was built last."""
    version = re.escape(dist.name)
    artifact = re.compile(
        rf"DiskLens-{version}-(?:linux-[\w-]+(?:\.tar\.gz)?|source\.zip|third-party-sources\.tar|[\w-]+\.AppImage)"
        rf"|disklens-admin-{version}-[\d.]+-[\w-]+\.pkg\.tar\.zst"
        rf"|disklens-admin_{version}-1_amd64\.deb|disklens-admin-{version}-1\.x86_64\.rpm"
        r"|updates-v1\.json(?:\.sig)?"
    )
    lines = []
    for file in sorted(dist.iterdir()):
        if not artifact.fullmatch(file.name) or file.is_symlink() or not file.is_file():
            continue
        with file.open("rb") as stream:
            line = f"{file_digest(stream, 'sha256').hexdigest()}  {file.name}\n"
        lines.append(line)
        if file == standalone:
            (dist / (file.name + ".sha256")).write_text(line, encoding="ascii")
    (dist / "SHA256SUMS").write_text("".join(lines), encoding="ascii")


def main():
    executable = Path("build/disklens")
    dist = release_directory()
    stem = f"DiskLens-{dist.name}"
    platform_name = f"{stem}-linux-{platform.machine()}"
    binary = dist / platform_name
    shutil.copyfile(executable, binary)
    binary.chmod(0o755)

    def portable_metadata(entry):
        entry.uid = entry.gid = 0
        entry.uname = entry.gname = ""
        return entry

    archive = dist / f"{platform_name}.tar.gz"
    with tarfile.open(archive, "w:gz") as tar:
        tar.add(binary, f"{platform_name}/disklens", filter=portable_metadata)
        for name in COMMON:
            tar.add(name, f"{platform_name}/{name}", filter=portable_metadata)

    source = dist / f"{stem}-source.zip"
    with zipfile.ZipFile(source, "w", compression=zipfile.ZIP_DEFLATED) as out:
        for file in source_files(Path.cwd()):
            # A UTC build's ordinary ZIP timestamps can look hours in the
            # future on extraction, confusing make. Preserve Unix mtimes too.
            entry = zipfile.ZipInfo.from_file(file, f"{stem}/{file}")
            timestamp = int(file.stat().st_mtime)
            entry.date_time = time.gmtime(timestamp)[:6]
            entry.extra = struct.pack("<HHBI", 0x5455, 5, 1, timestamp)
            out.writestr(entry, file.read_bytes(), compress_type=zipfile.ZIP_DEFLATED)
    write_checksums(dist)
    print(f"Release files and checksums in {dist}")


if __name__ == "__main__":
    main()
