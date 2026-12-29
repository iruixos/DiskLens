"""Build the x86-64 DiskLens AppImage with Debian or Arch family packages."""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

from image import RUNTIME_SHA256, build_image, write_notices

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT))
from package import DOCUMENTATION, build_version, check_image_name, release_directory, write_checksums
sys.path.insert(0, str(ROOT / "packaging/updater"))
from installation import identity
from releases import EDITIONS, channel_for, suffix

RUNTIME = HERE / "portable-runtime-x86_64"
PLUGINS = (
    "platforms/libqxcb.so", "platforms/libqoffscreen.so",
    "wayland-shell-integration/libxdg-shell.so", "wayland-decoration-client/libbradient.so",
    "imageformats/libqsvg.so", "iconengines/libqsvgicon.so",
)
# Keep fontconfig with the desktop's /etc/fonts rules and cache format.
# As with glibc and the graphics drivers, copying the builder's version
# can break newer hosts even when all the necessary symbols are present.
HOST_LIBS = re.compile(
    r"ld-linux-.*|linux-vdso.*|lib(c|m|dl|rt|pthread|resolv|util|mvec|anl)\.so\..*"
    r"|libfontconfig\.so\..*"
    r"|lib(GL|EGL|GLX|OpenGL|GLdispatch|GLESv[12]|drm\w*|gbm|vulkan|cuda|nvidia-.*)\.so\..*"
)


def command(*args):
    return subprocess.check_output(args, text=True, env={**os.environ, "LC_ALL": "C.UTF-8"}).strip()


def copy(source, dest):
    dest.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, dest)


def plugin_paths(plugins):
    # Some versions of Qt split the Wayland backend into generic and EGL plugins.
    wayland = ("platforms/libqwayland.so",)
    if not (plugins / wayland[0]).is_file():
        wayland = ("platforms/libqwayland-generic.so", "platforms/libqwayland-egl.so",
                   "wayland-graphics-integration-client/libqt-plugin-wayland-egl.so")
    portal = "platformthemes/libqxdgdesktopportal.so"
    paths = PLUGINS + wayland + ((portal,) if (plugins / portal).is_file() else ())
    missing = [p for p in paths if not (plugins / p).is_file()]
    if missing:
        raise RuntimeError("Missing Qt plugins: " + ", ".join(missing))
    return paths


def stage(appdir, version):
    prefix = appdir / "usr"
    binary = prefix / "bin/disklens"
    copy(ROOT / "build/disklens", binary)
    binary.chmod(0o755)
    copy(HERE / "AppRun", appdir / "AppRun")
    (appdir / "AppRun").chmod(0o755)
    desktop = prefix / "share/applications/disklens.desktop"
    copy(ROOT / "assets/disklens.desktop", desktop)
    with desktop.open("a") as entry:
        entry.write(f"X-AppImage-Version={version}\n")
    copy(ROOT / "assets/disklens.svg", prefix / "share/icons/hicolor/scalable/apps/disklens.svg")
    copy(ROOT / "assets/LICENSE-iruixos.txt", prefix / "share/licenses/disklens/LICENSE-iruixos.txt")
    copy(ROOT / "assets/licenses/Axi.txt", prefix / "share/licenses/disklens/Axi.txt")
    copy(ROOT / "LICENSE", prefix / "share/licenses/disklens/LICENSE")
    for path in DOCUMENTATION:
        copy(ROOT / path, prefix / "share/doc/disklens" / path)
    for name, path in {
        "disklens.desktop": "usr/share/applications/disklens.desktop",
        "disklens.svg": "usr/share/icons/hicolor/scalable/apps/disklens.svg",
        ".DirIcon": "disklens.svg",
    }.items():
        (appdir / name).symlink_to(path)
    subprocess.run(["desktop-file-validate", appdir / "disklens.desktop"], check=True)
    (binary.parent / "qt.conf").write_text("[Paths]\nPrefix=..\nPlugins=lib/qt6/plugins\n")

    plugins = Path(command("qmake6", "-query", "QT_INSTALL_PLUGINS"))
    paths = plugin_paths(plugins)
    inputs = {(plugins / path).resolve() for path in paths}
    for path in paths:
        copy(plugins / path, prefix / "lib/qt6/plugins" / path)
    libraries = {}
    for item in [binary, *sorted(inputs)]:
        for line in command("ldd", item).splitlines():
            if "not found" in line:
                raise RuntimeError(f"Missing dependency for {item.name}: {line}")
            match = re.match(r"\s*(lib[^/\s]+) => (/.+) \(0x[\da-f]+\)$", line)
            if match and not HOST_LIBS.fullmatch(match[1]):
                library = Path(match[2]).resolve()
                if libraries.setdefault(match[1], library) != library:
                    raise RuntimeError(f"Conflicting versions of {match[1]}")
    for name, library in libraries.items():
        copy(library, prefix / "lib" / name)
        inputs.add(library)
    return write_notices(appdir, inputs)


def stage_updates(appdir, edition):
    """Bind one desktop version, edition, verification key and changelog entry to this image."""
    version, revision = build_version()
    if edition not in EDITIONS:
        raise ValueError(f"Unknown AppImage edition {edition}")
    updater = ROOT / "packaging/updater"
    target = appdir / "usr/updates"
    for name in ("public.pem", "coordination.py", "releases.py", "installation.py", "supervisor.py"):
        copy(updater / name, target / name)
    der = subprocess.check_output(["openssl", "pkey", "-pubin", "-in", target / "public.pem", "-outform", "DER"])
    info = dict(app="DiskLens", channel=channel_for(version), edition=edition, version=version,
                revision=revision, key_sha256=sha256(der).hexdigest())
    (target / "build.json").write_text(json.dumps(info, sort_keys=True, separators=(",", ":")), encoding="ascii")
    sections = re.split(r"^## (.+)$", (ROOT / "CHANGELOG.md").read_text(encoding="utf-8"), flags=re.M)
    notes = [body.strip() for name, body in zip(sections[1::2], sections[2::2]) if name == version]
    if len(notes) != 1 or not 0 < len(notes[0].encode()) <= 65536:
        raise ValueError(f"Expected a single changelog entry of 1 to 65536 bytes for {version}")
    (target / "changes.md").write_text(notes[0], encoding="utf-8")
    return info


def check_portable(tier, glibc):
    if tier != 1 or tuple(map(int, glibc.split("."))) > (2, 39):
        raise ValueError(f"Portable build needs baseline x86-64 and glibc <= 2.39. "
                         f"This payload requires x86-64-v{tier} and glibc {glibc}.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--portable", action="store_true", help="Enforce the release CPU and glibc limits")
    args = parser.parse_args()
    if platform.machine() != "x86_64":
        raise SystemExit("The packaged runtime requires an x86-64 build host.")
    if sha256(RUNTIME.read_bytes()).hexdigest() != RUNTIME_SHA256:
        raise SystemExit("Unexpected AppImage runtime digest")
    out = release_directory()
    version = out.name
    with TemporaryDirectory(prefix="disklens-package-") as tmp:
        workspace = Path(tmp)
        appdir = workspace / "DiskLens.AppDir"
        tier, glibc = stage(appdir, version)
        if args.portable:
            check_portable(tier, glibc)
        architecture = "x86_64" + (f"-v{tier}" if tier>1 else "")
        info = stage_updates(appdir, architecture)
        name = f"DiskLens-{version}-{architecture}{suffix(info['revision'])}.AppImage"
        check_image_name(out, name)
        image = workspace / name
        build_image(appdir, RUNTIME, image, identity(info))
        subprocess.run([sys.executable, "-B", ROOT / "tests/appimage.py", image], check=True)
        copy(image, out / name)
        write_checksums(out, out / name)
        print(f"{out / name} built with {architecture} libraries and glibc symbols through {glibc}")


if __name__ == "__main__":
    main()
