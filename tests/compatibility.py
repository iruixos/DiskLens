"""Test a trusted AppImage with one or more x86-64 glibc installations.

This exercises the actual launcher binary, bundled libraries and Qt plugins.
The host kernel and CPU are unchanged. Only use trusted build artifacts.
"""
import argparse
import os
import re
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "packaging/appimage"))
import build
import image


def test_inventory():
    with TemporaryDirectory() as work:
        root = Path(work)
        name = f"DiskLens-{root.name}-x86_64.AppImage"
        (root / name).touch()
        build.check_image_name(root, name)
        try:
            build.check_image_name(root, name.replace("x86_64", "x86_64-v3"))
        except SystemExit as err:
            assert "other CPU build" in str(err)
        else:
            raise AssertionError("Mixed AppImage architectures were allowed")
        plugins = root / "plugins"
        for path in (*build.PLUGINS, "platforms/libqwayland-generic.so",
                     "platforms/libqwayland-egl.so", "wayland-graphics-integration-client/libqt-plugin-wayland-egl.so"):
            (plugins / path).parent.mkdir(parents=True, exist_ok=True)
            (plugins / path).touch()
        assert "platforms/libqwayland-generic.so" in build.plugin_paths(plugins)
        (plugins / "platforms/libqwayland.so").touch()
        assert "platforms/libqwayland.so" in build.plugin_paths(plugins)
        (root / "common-licenses").mkdir()
        (root / "doc/libexample").mkdir(parents=True)
        (root / "doc/libexample/copyright").write_text("Example")
        file = Path("/usr/lib/x86_64-linux-gnu/libexample.so.1")
        manifest = []
        rows = [f"libexample:amd64: {file}\n", "libexample:amd64\t1.2+b3\tamd64\texample\t\t1.2\n"]
        with patch.object(image, "_output", side_effect=rows):
            assert image._debian_packages([file], root / "licenses", manifest, root / "doc") == 1
        assert (root / "licenses/libexample/copyright").read_text() == "Example"
        assert manifest[0].startswith("libexample\t1.2+b3\tamd64\texample\t")
        assert manifest[0].endswith("\t1.2\thttps://snapshot.debian.org/package/example/1.2/")
        for note, expected in (("x86 ISA needed: x86-64-baseline", 1),
                               ("x86 ISA used: x86-64-v4", 1),
                               ("x86 ISA needed: x86-64-baseline, x86-64-v3", 3)):
            with patch.object(image, "_output", return_value=note):
                assert image._x86_requirement(root) == expected
        build.check_portable(1, "2.39")
        for tier, glibc in ((2, "2.38"), (1, "2.40"), (3, "2.43")):
            try:
                build.check_portable(tier, glibc)
            except ValueError:
                continue
            raise AssertionError("A higher CPU or glibc requirement was accepted")


def render(app, command, env, platform, expected):
    # An explicit loader changes /proc/self/exe. Point Qt at this extraction
    # and check which platform plugin was actually loaded.
    plugins = app / "usr/lib/qt6/plugins"
    with TemporaryDirectory(prefix="disklens-probe-") as home:
        session = {"XDG_RUNTIME_DIR": home}
        if platform != "offscreen":
            for name in ("DISPLAY", "WAYLAND_DISPLAY", "XAUTHORITY", "XDG_RUNTIME_DIR", "QT_SCALE_FACTOR"):
                if name in os.environ:
                    session[name] = os.environ[name]
        session.update(env, HOME=home, XDG_CONFIG_HOME=home, QT_DEBUG_PLUGINS="1",
                       QT_QPA_PLATFORM=platform, QT_PLUGIN_PATH=str(plugins),
                       QT_QPA_PLATFORM_PLUGIN_PATH=str(plugins / "platforms"),
                       DBUS_SYSTEM_BUS_ADDRESS="disabled:", DBUS_SESSION_BUS_ADDRESS="disabled:")
        result = subprocess.run([*command, app / "usr/bin/disklens", "--check-compatibility"],
                                cwd=home, env=session, text=True, capture_output=True, timeout=15)
        out = result.stdout.strip()
        if result.returncode or f"glibc {expected} |" not in out or (
                f"platform {platform} | Landlock and seccomp active | dashboard rendered" not in out):
            print("Dashboard check failed", out, result.stderr[-900:])
            return False
        plugin = plugins / "platforms" / f"libq{platform}"
        if not any(str(plugin) in line and "loaded library" in line and "unloaded" not in line
                   for line in result.stderr.splitlines()):
            print("Could not verify the bundled platform plugin", plugin)
            return False
        if (Path(home) / "iruixos-disklens.conf").exists():
            raise RuntimeError("The diagnostic created a preference file")
        print(out)
        return True


def probe(app, runtime, env, platform="offscreen"):
    lib = app / "usr/lib"
    binary = app / "usr/bin/disklens"
    loader = runtime / "ld-linux-x86-64.so.2"
    command = [loader, "--inhibit-cache", "--library-path", f"{lib}:{runtime}"]
    version = subprocess.check_output([loader, "--version"], text=True, env=env).splitlines()[0]
    print(runtime, version, flush=True)
    expected = re.search(r"release version (\d+\.\d+)", version)
    if not expected:
        raise RuntimeError(f"Cannot identify glibc from {version}")
    for entry in [binary, *sorted((lib / "qt6/plugins").glob("*/*.so"))]:
        result = subprocess.run([*command, "--list", entry], text=True, capture_output=True, env=env)
        if result.returncode or "not found" in result.stderr + result.stdout:
            print("Incompatible", entry.name, (result.stderr or result.stdout).strip())
            return False
        for name in ("libc.so.6", "libm.so.6"):
            if entry == binary or f"{name} => " in result.stdout:
                if f"{name} => {runtime / name} " not in result.stdout:
                    raise RuntimeError(f"Unexpected fallback to host {name} in {entry.name}")
        for name, path in re.findall(r"^\s*(lib\S+) => (/\S+) ", result.stdout, re.M):
            if (lib / name).is_file() and Path(path) != lib / name:
                raise RuntimeError(f"Unexpected library for {entry.name}: {path}")
    if platform:
        return render(app, command, env, platform, expected[1])
    print(subprocess.check_output([*command, binary, "--version"], text=True, env=env).strip(),
          "loaded and Qt plugin dependencies resolved")
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("appimage", type=Path)
    parser.add_argument("runtime", type=Path, nargs="+", help="Directory containing ld-linux, libc and libm")
    parser.add_argument("--platform", choices=("offscreen", "wayland", "xcb"), default="offscreen",
                        help="Render the dashboard with this Qt backend (default: offscreen)")
    parser.add_argument("--loader-only", action="store_true", help="Skip rendering for builds before 0.10.0")
    args = parser.parse_args()
    env = {"LC_ALL": "C.UTF-8", "PATH": os.environ["PATH"]}
    with TemporaryDirectory() as work:
        subprocess.run([args.appimage.resolve(), "--appimage-extract"], check=True, cwd=work,
                       env=env, stdout=subprocess.DEVNULL)
        app = Path(work) / "squashfs-root"
        print((app / "usr/share/doc/disklens/APPIMAGE-BUILD.txt").read_text().strip())
        backend = None if args.loader_only else args.platform
        results = [probe(app, rt.absolute(), env, backend) for rt in args.runtime]
        return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
