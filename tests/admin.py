"""Test simulated approval with temporary storage and optional private D-Bus transport. No system changes."""
import os
import sys
from io import BytesIO
from pathlib import Path
import subprocess
import tempfile
from xml.etree import ElementTree as ET
from xml.sax.saxutils import escape

ROOT = Path(__file__).resolve().parents[1]
CONFIG = ROOT / "packaging/admin"


def test(build, *, environment=None, with_bus=False):
    bus_policy = ET.parse(CONFIG / "com.iruixos.DiskLens1.conf")
    methods = bus_policy.findall("policy/allow[@send_destination='com.iruixos.DiskLens1']")
    assert {method.get("send_member") for method in methods} == {"Scan", "ScanTarget", "ScanProfile", "ScanTargetProfile"}
    assert all(method.get("send_type") == "method_call" and
               method.get("send_interface") == "com.iruixos.DiskLens1" for method in methods)
    policy = ET.parse(CONFIG / "com.iruixos.disklens.policy")
    actions = policy.findall("action")
    assert {x.get("id") for x in actions} == {"com.iruixos.disklens.scan", "com.iruixos.disklens.scan-external"}
    for action in actions:
        assert action.findtext("defaults/allow_active") == "auth_admin"
        for key in ("allow_inactive", "allow_any"):
            assert action.findtext(f"defaults/{key}") == "no"
    with tempfile.TemporaryDirectory(prefix="disklens-admin-") as work:
        base = Path(work)
        folder = base / "Internal/Protected"
        folder.mkdir(parents=True)
        (folder / "Snapshot").mkdir()
        (folder / "Snapshot/previous").write_bytes(os.urandom(1024 * 1024))
        (folder / "Largest").write_bytes(os.urandom(512 * 1024))
        for n in range(2999):
            (folder / str(n)).touch()
        (base / "External").mkdir()
        (base / "External/External.txt").write_text("external")
        (base / "canary").write_text("unchanged")
        if not with_bus:
            standard = base / "Regular/Library/Projects"
            standard.mkdir(parents=True)
            (standard / "Notes.md").touch()
            (base / "Regular/Library/Other.txt").touch()
            large = base / "Large"
            large.mkdir()
            for n in range(9000):
                (large / str(n)).touch()
            for scope in ("Live", "Snapshot"):
                for n in range(38):
                    directory = base / "Ranked" / scope / f"Project{n:02d}"
                    directory.mkdir(parents=True)
                    (directory / "sample").write_bytes(os.urandom(4096 * (n + 1)))
            env = dict(os.environ if environment is None else environment,
                       HOME=work, XDG_CONFIG_HOME=work, XDG_RUNTIME_DIR=work, QT_QPA_PLATFORM="offscreen",
                       DBUS_SYSTEM_BUS_ADDRESS="disabled:", DBUS_SESSION_BUS_ADDRESS="disabled:")
            (base / "Authorization").mkdir()
            (base / "Authorization/sample").write_bytes(b"fixture")
            subprocess.run([build / "authorization-check"], cwd=work, env=env, check=True, timeout=20)
            previews = BytesIO(subprocess.check_output([build / "admin-check"], cwd=work, env=env, timeout=30))
            for name in ("admin-ready", "standard-empty", "admin-scan", "admin-results", "admin-circular"):
                size = int(previews.readline())
                png = previews.read(size)
                assert png.startswith(b"\x89PNG") and len(png) == size
                (build / (name + ".png")).write_bytes(png)
            assert not previews.read()
            assert (base / "canary").read_text() == "unchanged"
            return
        # Advertise the test service without ever launching a system executable.
        services = base / "services"
        services.mkdir()
        (services / "com.iruixos.DiskLens1.service").write_text(
            "[D-BUS Service]\nName=com.iruixos.DiskLens1\nExec=/bin/false\n")
        conf = base / "test.conf"
        conf.write_text(f"""<busconfig>
        <type>session</type><listen>unix:path={escape(work)}/testbus</listen>
        <auth>EXTERNAL</auth>
        <servicedir>{escape(str(services))}</servicedir>
        <policy context="default">
          <allow send_destination="*"/><allow receive_sender="*"/>
          <allow own="*"/>
        </policy>
        <include>{escape(str(CONFIG / 'com.iruixos.DiskLens1.conf'))}</include>
        </busconfig>""")
        bus = subprocess.Popen(["dbus-daemon", "--nofork", "--nopidfile", "--config-file", conf,
                                "--print-address=1"], stdout=subprocess.PIPE, text=True)
        try:
            address = bus.stdout.readline().strip()
            if not address:
                raise SystemExit("Private D-Bus tests did not run. Check the dbus-daemon error above.")
            assert address.startswith(f"unix:path={work}/testbus,")
            env = dict(os.environ, DBUS_SYSTEM_BUS_ADDRESS=address, DBUS_SESSION_BUS_ADDRESS=address,
                       HOME=work, XDG_RUNTIME_DIR=work, QT_QPA_PLATFORM="offscreen")
            subprocess.run([build / "admin-check", "--bus"], cwd=work, env=env, timeout=35, check=True)
            assert (base / "canary").read_text() == "unchanged"
        finally:
            bus.terminate()
            bus.wait()


if __name__ == "__main__":
    test(ROOT / "build", with_bus="--bus" in sys.argv)
