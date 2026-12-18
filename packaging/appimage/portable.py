"""Build both desktop packages in an offline Debian 13 root on an Arch host."""
import argparse
from hashlib import sha256
import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "packaging"))
from admin.build import arch
from package import (admin_names, build_version, check_image_name, embed_admin_packages, release_directory,
                     source_files, verify_admin_package, write_checksums)


def isolated(system, work, *args):
    # Only the temporary source copy is writable. The build gets no access
    # to the host's session, home directory, package manager or devices.
    command = [
        "bwrap", "--unshare-all", "--die-with-parent", "--new-session", "--clearenv",
        "--ro-bind", system, "/", "--proc", "/proc", "--dev", "/dev",
        "--tmpfs", "/tmp", "--tmpfs", "/run", "--tmpfs", "/home", "--dir", "/home/build",
        "--bind", work, "/tmp/work", "--chdir", "/tmp/work",
        "--setenv", "HOME", "/home/build", "--setenv", "LANG", "C.UTF-8",
        "--setenv", "PATH", "/usr/bin:/bin", "--setenv", "TZ", "UTC",
        "--setenv", "CXXFLAGS", "-O2 -g0 -march=x86-64 -mtune=generic",
        "--", *args,
    ]
    subprocess.run(command, check=True)


def build_environment():
    if not os.getenv("DEBIAN_ROOT"):
        raise SystemExit("Set DEBIAN_ROOT to a trusted Debian 13 amd64 build root. See README.md.")
    system = Path(os.environ["DEBIAN_ROOT"]).resolve()
    version = system / "etc/debian_version"
    if system == Path("/") or not version.is_file() or not version.read_text().startswith("13."):
        raise SystemExit("Expected a separate Debian 13 amd64 build root. See README.md.")
    for path in ("usr/bin/make", "usr/bin/qmake6", "usr/bin/mksquashfs", "usr/bin/openssl",
                 "usr/bin/dpkg-deb", "usr/bin/bsdtar", "usr/bin/rpmbuild", "usr/bin/rpm",
                 "usr/lib/x86_64-linux-gnu/libQt6Test.so.6", "var/lib/dpkg/status"):
        if not (system / path).is_file():
            raise SystemExit(f"Missing {path} in DEBIAN_ROOT. See README.md for build dependencies.")
    if not shutil.which("bwrap"):
        raise SystemExit("Install bubblewrap on the build host.")
    jobs = os.environ.get("PORTABLE_JOBS", "3")
    if not jobs.isdecimal() or int(jobs) < 1:
        raise SystemExit("PORTABLE_JOBS must be a positive integer.")
    return system, int(jobs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Check the build root before packaging the helper")
    args = parser.parse_args()
    system, jobs = build_environment()
    if args.check:
        return
    dist = release_directory()
    version = dist.name
    stem = f"DiskLens-{version}"
    revision = build_version()[1]
    image = f"{stem}-x86_64" + (f"-r{revision}" if revision > 1 else "") + ".AppImage"
    check_image_name(dist, image)
    with TemporaryDirectory(prefix="disklens-portable-") as tmp:
        work = Path(tmp)
        for path in source_files(ROOT):
            (work / path).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(ROOT / path, work / path)
        make = ["make", f"-j{jobs}", "PORTABLE=1"]
        isolated(system, work, *make, "build/disklens-scan")
        isolated(system, work, "python3", "-B", "packaging/admin/build.py", "--portable")
        scanner = work / "build/disklens-scan"
        arch(work / "build", version, scanner)
        packages = [work / "build" / name for name in admin_names(version).values()]
        for archive in packages:
            verify_admin_package(ROOT, archive, version, scanner)
        embed_admin_packages(work / "build", packages, version)
        isolated(system, work, *make, "test-admin", "appimage")
        # Retain a separate test harness so make test-release can verify this
        # build again after the disposable build environment is gone.
        built = work / "dist" / version
        source = f"{stem}-source.zip"
        native = f"{stem}-linux-x86_64"
        cache = ROOT / "build/portable" / version
        cache.mkdir(parents=True, exist_ok=True)
        for name in ("disklens", "disklens-scan", "check", "admin-check", "authorization-check"):
            shutil.copy2(work / "build" / name, cache / name)
        qt_test = system / "usr/lib/x86_64-linux-gnu/libQt6Test.so.6"
        shutil.copy2(qt_test, cache / qt_test.name)
        (cache / "source.sha256").write_text(sha256((built / source).read_bytes()).hexdigest() + "\n")
        for name in (native, native + ".tar.gz", source, image):
            shutil.copy2(built / name, dist / name)
        embed_admin_packages(ROOT / "build", packages, version)
        for archive in packages:
            shutil.copyfile(archive, dist / archive.name)
            write_checksums(dist, dist / archive.name)
        write_checksums(dist, dist / image)
        print("Portable release in", dist)


if __name__ == "__main__":
    main()
