"""Build local helper packages without installing them or activating the scanner."""
import argparse
from pathlib import Path
import re
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT))
from package import (ARCH_BUILD_PACKAGES, admin_files, admin_names, build_version, distro_version, embed_admin_packages,
                     release_directory, verify_admin_package, write_checksums)


def run_makepkg(staging):
    """Keep the user's package list, home and build paths out of the public helper."""
    local = Path("/var/lib/pacman/local")
    config = staging / "pacman.conf"
    config.write_text("[options]\nArchitecture = auto\n")
    command = [
        "bwrap", "--unshare-all", "--die-with-parent", "--new-session", "--clearenv",
        "--ro-bind", "/usr", "/usr", "--ro-bind", "/etc/makepkg.conf", "/etc/makepkg.conf",
        "--ro-bind", config, "/etc/pacman.conf",
        "--symlink", "usr/bin", "/bin", "--symlink", "usr/lib", "/lib",
        "--symlink", "usr/lib", "/lib64", "--proc", "/proc", "--dev", "/dev",
        "--tmpfs", "/tmp", "--dir", "/home/build", "--dir", "/var/lib/pacman/sync",
        "--bind", staging, "/build", "--chdir", "/build",
        "--setenv", "HOME", "/home/build", "--setenv", "PATH", "/usr/bin:/bin",
        "--setenv", "LANG", "C.UTF-8", "--setenv", "PACKAGER", "Unknown Packager",
        "--setenv", "PKGDEST", "/build", "--setenv", "BUILDDIR", "/build",
    ]
    # makepkg still performs its dependency and package checks using the
    # actual installed versions. No post-processing of its archive is needed.
    records = subprocess.check_output(["pacman", "-Q", *ARCH_BUILD_PACKAGES], text=True)
    for line in records.splitlines():
        name, version = line.split()
        directory = local / f"{name}-{version}"
        command.extend(("--ro-bind", directory, directory))
    db_version = local / "ALPM_DB_VERSION"
    command.extend(("--ro-bind", db_version, db_version, "--", "makepkg", "--noconfirm", "--nosign"))
    subprocess.run(command, check=True)


def arch(destination, version, scanner):
    with TemporaryDirectory(prefix="disklens-arch-") as work:
        staging = Path(work)
        (staging / "admin-version").write_text(version + "\n", encoding="ascii")
        recipe = (HERE / "PKGBUILD").read_text()
        (staging / "PKGBUILD").write_text(recipe.replace("@VERSION@", version))
        for src in admin_files(ROOT, scanner).values():
            shutil.copy2(src, staging / src.name)
        run_makepkg(staging)
        package = staging / admin_names(version)["arch"]
        verify_admin_package(ROOT, package, version, scanner)
        shutil.copyfile(package, destination / package.name)


def baseline(scanner):
    """The host compiler must not raise the minimum CPU or library versions."""
    notes = subprocess.check_output(["readelf", "-nW", scanner], text=True)
    if re.search(r"x86 ISA needed:.*x86-64-v[234]", notes):
        raise RuntimeError("Admin scanner requires a newer CPU than the desktop")
    symbols = subprocess.check_output(["readelf", "-V", scanner], text=True)
    for lib, maximum in (("GLIBC", (2, 38)), ("GLIBCXX", (3, 4, 31)), ("LIBSYSTEMD", (243,))):
        required = [tuple(map(int, v.split("."))) for v in re.findall(rf"Name: {lib}_([\d.]+)", symbols)]
        if not required or max(required) > maximum:
            raise RuntimeError(f"Unexpected {lib} requirement in admin scanner: {required}")


def portable(destination, version, scanner):
    """Build and query real DEB and RPM files inside the offline Debian build root."""
    baseline(scanner)
    names = admin_names(version)
    release = distro_version(version)
    with TemporaryDirectory(prefix="disklens-helper-") as work:
        top = Path(work)
        stage = top / "SOURCES"
        for name, src in admin_files(ROOT, scanner).items():
            target = stage / name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(src, target)
            target.chmod(0o755 if src == scanner else 0o644)
        marker = stage / "usr/share/disklens/admin-version"
        marker.parent.mkdir(parents=True)
        marker.write_text(version + "\n", encoding="ascii")
        marker.chmod(0o644)
        for path in stage.rglob("*"):
            if path.is_dir():
                path.chmod(0o755)
        spec = top / "disklens-admin.spec"
        spec.write_text((HERE / spec.name).read_text().replace("@VERSION@", release))
        rpm_options = ["--define", f"_dbpath {top}/db", "--define", f"_tmppath {top}"]
        subprocess.run(["rpmbuild", "-bb", *rpm_options, "--define", f"_topdir {top}",
                        "--define", "_buildhost localhost", spec], check=True)
        package, = (top / "RPMS/x86_64").glob("*.rpm")
        rpm = top / names["rpm"]
        package.rename(rpm)
        def query(*args):
            return subprocess.check_output(["rpm", *rpm_options, "-qp", *args, rpm], text=True).strip()
        if (query("--qf", "%{NAME} %{VERSION}-%{RELEASE} %{ARCH} %{LICENSE}") != f"disklens-admin {release}-1 x86_64 MIT"
                or query("--scripts") or query("--triggers")):
            raise RuntimeError("Unexpected RPM metadata or scriptlets")
        deps = query("--requires").splitlines()
        for dep in ("systemd", "polkit", "dbus", "libseccomp.so.2", "libsystemd.so.0", "libstdc++.so.6"):
            if not any(item.split("(")[0] == dep for item in deps):
                raise RuntimeError(f"Missing RPM dependency: {dep}")
        verify_admin_package(ROOT, rpm, version, scanner)

        # Debian installs the complete notice under its conventional doc path.
        license_file = stage / "usr/share/licenses/disklens-admin/LICENSE"
        copyright_file = stage / "usr/share/doc/disklens-admin/copyright"
        copyright_file.parent.mkdir(parents=True)
        license_file.rename(copyright_file)
        license_file.parent.rmdir()
        license_file.parent.parent.rmdir()
        control = stage / "DEBIAN"
        control.mkdir(mode=0o755)
        (control / "control").write_text((HERE / "control").read_text().replace("@VERSION@", release))
        for action in ("postinst", "postrm"):
            shutil.copyfile(HERE / "daemon-reload", control / action)
            (control / action).chmod(0o755)
        deb = top / names["deb"]
        subprocess.run(["dpkg-deb", "--root-owner-group", "-Zxz", "--build", stage, deb], check=True)
        verify_admin_package(ROOT, deb, version, scanner)
        for archive in (deb, rpm):
            shutil.copyfile(archive, destination / archive.name)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--portable", action="store_true", help="Prepare DEB and RPM in the isolated build tree")
    args = parser.parse_args()
    scanner = ROOT / "build/disklens-scan"
    if args.portable:
        portable(ROOT / "build", build_version()[0], scanner)
        return
    dist = release_directory()
    arch(dist, dist.name, scanner)
    package = dist / admin_names(dist.name)["arch"]
    embed_admin_packages(ROOT / "build", [package], dist.name)
    write_checksums(dist, package)
    print(package)


if __name__ == "__main__":
    main()
