"""Validate the AppImage and rerun the fixture tests with its Qt runtime."""
from hashlib import sha256
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

import run
import compatibility
import admin
sys.path.insert(0, str(run.BUILD.parent))
from package import DOCUMENTATION, build_version
from component_sources import PACKAGES
from installation import matches
from releases import channel_for, suffix


def verify_updater(image, app, env, tier):
    source = run.BUILD.parent / "packaging/updater"
    folder = app / "usr/updates"
    scripts = {"coordination.py", "releases.py", "installation.py", "supervisor.py", "public.pem"}
    assert {p.name for p in folder.iterdir()} == scripts | {"build.json", "changes.md"}
    for name in scripts:
        assert (folder / name).read_bytes() == (source / name).read_bytes()
    der = subprocess.check_output(["openssl", "pkey", "-in", source / "public.pem", "-pubin", "-outform", "DER"])
    version, revision = build_version()
    edition = "x86_64" + (f"-v{tier}" if tier > 1 else "")
    expected = dict(app="DiskLens", channel=channel_for(version), version=version, revision=revision,
                    edition=edition, key_sha256=sha256(der).hexdigest())
    data = subprocess.check_output([image, "--appimage-extract-and-run", "--update-info"], env=env)
    assert json.loads(data) == expected and data == (folder / "build.json").read_bytes()
    assert image.name == f"DiskLens-{version}-{edition}{suffix(revision)}.AppImage"
    assert matches(image, expected)
    notes = (folder / "changes.md").read_text()
    assert notes and notes in (run.BUILD.parent / "CHANGELOG.md").read_text().split(f"\n## {version}\n")[1].split("\n## ")[0]


def verify(image, *, with_admin=False, build=run.BUILD):
    compatibility.test_inventory()
    with TemporaryDirectory(prefix="DiskLens package ") as work:
        env = dict(os.environ, TMPDIR=work)
        for key in ("APPDIR", "APPIMAGE", "LD_LIBRARY_PATH", "QT_PLUGIN_PATH", "QT_QPA_PLATFORM_PLUGIN_PATH"):
            env.pop(key, None)
        subprocess.run([image, "--appimage-extract"], env=env, cwd=work, check=True,
                       stdout=subprocess.DEVNULL)
        app = Path(work) / "squashfs-root"
        binary = app / "usr/bin/disklens"
        metadata = (app / "usr/share/doc/disklens/APPIMAGE-BUILD.txt").read_text()
        version, files = compatibility.image._glibc_requirement(app)
        assert f"Minimum glibc symbol version: {version}\n" in metadata
        assert files and all(path in metadata and (app / path).is_file() for path in files)
        assert binary.read_bytes() == (build / "disklens").read_bytes()
        isa = compatibility.image._x86_requirement(app)
        baseline = int(metadata.split("Maximum x86-64 package tier: v")[1].splitlines()[0])
        verify_updater(image, app, env, max(baseline, isa))
        assert f"Highest required x86-64 ELF ISA note (baseline if absent): v{isa}\n" in metadata
        if build != run.BUILD:
            assert "Maximum x86-64 package tier: v1\n" in metadata
            compatibility.build.check_portable(isa, version)
        for name in DOCUMENTATION:
            assert (app / "usr/share/doc/disklens" / name).read_bytes() == (run.BUILD.parent / name).read_bytes()
        licences = app / "usr/share/licenses"
        assert (licences / "disklens/LICENSE").read_bytes() == (run.BUILD.parent / "LICENSE").read_bytes()
        assert (licences / "disklens/Axi.txt").read_bytes() == (run.BUILD.parent / "assets/licenses/Axi.txt").read_bytes()
        for notice in (run.BUILD.parent / "packaging/appimage/runtime-licenses").iterdir():
            assert (licences / "AppImage-runtime" / notice.name).read_bytes() == notice.read_bytes()
        packages = (app / PACKAGES).read_bytes()
        if build != run.BUILD:
            for row in packages.decode().splitlines()[1:]:
                name, _, _, _, _, _, ver, url = row.split("\t")
                assert ver and url.startswith("https://snapshot.debian.org/package/")
                assert (licences / name / "copyright").stat().st_size > 0
            for name in ("GPL-3", "LGPL-3"):
                assert (licences / "common-licenses" / name).read_bytes() == (run.BUILD.parent / "assets/licenses" / name).read_bytes()
        assert (app / ".DirIcon").is_file() and (app / "disklens.desktop").is_file()
        entry = (app / "disklens.desktop").read_text().splitlines()
        assert {"Name=iruixos DiskLens", "Icon=disklens", "StartupWMClass=disklens"} <= set(entry)
        assert (app / ".DirIcon").read_bytes() == (run.BUILD.parent / "assets/disklens.svg").read_bytes()
        assert (app / "usr/share/icons/hicolor/scalable/apps/disklens.svg").samefile(app / ".DirIcon")
        version = subprocess.check_output([app / "AppRun", "--version"], env=env)
        assert "X-AppImage-Version=" + version.decode().split()[1] in entry
        assert version == subprocess.check_output([image, "--appimage-extract-and-run", "--version"], env=env)
        print(version.decode().strip(), "launcher passed")
        lib = app / "usr/lib"
        assert not any(compatibility.build.HOST_LIBS.fullmatch(p.name) for p in lib.iterdir())
        env["LD_LIBRARY_PATH"] = str(lib)
        for name in ("libQt6Widgets.so.6", "libQt6Svg.so.6", "libseccomp.so.2", "libstdc++.so.6",
                     "libSM.so.6", "libICE.so.6"):
            assert (lib / name).is_file()
        for seed in [binary, *(lib / "qt6/plugins").glob("*/*.so")]:
            deps = subprocess.check_output(["ldd", seed], env=env, text=True)
            if "not found" in deps:
                raise RuntimeError(f"Missing dependencies for {seed.name}\n{deps}")

        # Only the temporary extraction receives a test harness. It uses the
        # bundled qt.conf and plugins. Qt Test must match the portable build,
        # and is never included in the distributed image.
        if build != run.BUILD:
            assert not (lib / "libQt6Test.so.6").exists()
            shutil.copy2(build / "libQt6Test.so.6", lib / "libQt6Test.so.6")
        shutil.copy2(build / "check", binary.parent / "check")
        run.run(build=binary.parent, environment=env)
        if with_admin:
            for name in ("admin-check", "authorization-check"):
                shutil.copy2(build / name, binary.parent / name)
            admin.test(binary.parent, environment=env)
        return packages


if __name__ == "__main__":
    verify(Path(sys.argv[1]).resolve())
