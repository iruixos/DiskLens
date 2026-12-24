"""Isolated, synthetic drives for the scanner and the offscreen GUI."""
import os
from hashlib import sha256
from pathlib import Path
import subprocess
import tempfile
import time
from io import BytesIO

BUILD = Path(__file__).resolve().parents[1] / "build"


def create(base, name, content=""):
    path = base / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content)
    return path


def disks(base):
    # Fake kernel device hierarchy, with an encrypted drive and a fixed USB disk.
    for name, number, where in [
        ("nvme0n1", "259:0", "pci"),
        ("sdb", "8:16", "pci/usb1"),
        ("sdc", "8:32", "pci/usb2"),
        ("sdd", "8:48", "pci/usb3"),
        ("dm-0", "254:0", "virtual")
    ]:
        device = base / "sys/devices" / where / name
        create(device, "dev", number)
        create(device, "removable", "0")
        block = base / "sys/class/block"
        block.mkdir(parents=True, exist_ok=True)
        (block / name).symlink_to(device)
    create(block, "dm-0/dm/name", "storage")
    create(block, "dm-0/dm/uuid", "CRYPT-LUKS2-test-storage")
    create(block, "nvme0n1/device/model", "Example NVMe   \n")
    create(block, "nvme0n1/queue/rotational", "0")
    create(block, "sdb/queue/rotational", "1")
    (block / "dm-0/slaves").mkdir()
    create(block, "nvme0n1/nvme0n1p3/partition", "3")
    (block / "dm-0/slaves/nvme0n1p3").symlink_to(block / "nvme0n1/nvme0n1p3")
    def pool(tree, uuid, *names):
        root = base / tree
        if tree != "sys" and not (root / "class").exists():
            root.mkdir()
            (root / "class").symlink_to(base / "sys/class")
        group = root / "fs/btrfs" / uuid
        (group / "devices").mkdir(parents=True)
        for i, name in enumerate(names, 1):
            (group / "devices" / name).symlink_to(block / name)
            create(group, f"devinfo/{i}/missing", "0\n")
        return group

    pool("sys", "encrypted", "dm-0")
    pool("sys", "other", "nvme0n1")
    pool("mixed", "mirror", "sdb", "dm-0")
    pool("mixed", "separate", "nvme0n1")
    degraded = pool("degraded", "mirror", "dm-0")
    create(degraded, "devinfo/2/missing", "1\n")
    pool("incomplete", "mirror", "dm-0", "gone")
    pool("ambiguous", "one", "dm-0")
    pool("ambiguous", "two", "sdb", "dm-0")
    pool("unlisted", "other", "sdc")
    create(base, "mirror-mounts", """30 2 0:28 / / rw - btrfs /dev/mapper/storage rw
31 2 0:29 /@home /home rw - btrfs /dev/sdb rw
32 2 0:30 / /other rw - btrfs /dev/nvme0n1 rw
""")
    create(base, "udev/b8:32", "E:ID_FS_TYPE=vfat\nE:ID_FS_VERSION=FAT32\n")
    create(base, "udev/b8:48", "E:ID_FS_TYPE=ntfs\n")
    create(base, "udev/b254:0", "E:ID_FS_LABEL_ENC=System\\x20Disk\n")
    samples = ["ext2", "ext3", "ext4", "xfs", "f2fs", "hfsplus", "ntfs", "ntfs3",
               "fuse.ntfs-3g", "exfat", "btrfs", "fat32", "vfat", "fuse.exfat"]
    create(base, "formats", "".join(
        f"{n} 2 259:0 / /{fs} rw - {fs} /dev/nvme0n1 rw\n"
        for n, fs in enumerate(samples, 100)) +
        "200 2 8:32 / /media/card rw - vfat /dev/sdc rw\n"
        "201 2 0:71 / /media/data rw - fuseblk /dev/sdd rw\n"
        "202 2 0:72 / /media/remote rw - fuse.sshfs remote rw\n")
    create(base, "mountinfo", r"""23 2 0:28 / / rw,noatime - btrfs /dev/mapper/storage rw
24 2 0:29 /@home /home rw,noatime - btrfs /dev/mapper/storage rw
25 2 8:16 / /media/Travel\040disk rw,relatime - exfat /dev/sdb rw
26 2 0:32 / /proc rw - proc proc rw
27 2 0:33 / /cloud rw - nfs net rw
28 2 0:34 / /other rw - ext4 /dev/unknown rw
""")
    create(base, "canary", "unchanged")
    create(base, "Travel/External.txt", "External")
    # Distinct logical Btrfs devices on the same unprivileged fixture.
    for name in ("Work/Downloads/Linux images.iso", "Work/Documents/Journal.pdf",
                 "Work/Projects/Build cache.tar", "Studio/Videos/Expedition.mkv",
                 "Studio/Music/Travel.flac", "Studio/Media/Last render.mkv",
                 "Vault/Games/Game library.dat", "Vault/Pictures/Import.raw"):
        create(base, name)
    exports = base / "Archive/Studio/Exports"
    exports.mkdir(parents=True)
    for n in range(3072):
        (exports / f"frame-{n}.png").touch()
    create(base, "Storage/Historical/old.bin").write_bytes(os.urandom(7*1024*1024))
    create(base, "Ordinary/.snapshots/notes.txt", "ordinary folder")
    for version in [41,42]:
        root = f"History/.snapshots/{version}"
        create(base, root + "/info.xml", "metadata")
        create(base, root + "/snapshot/shared.bin")
        for n in range(80):
            create(base, f"{root}/snapshot/dir{n}/historical.bin", "old")
    create(base, "History/Documents/live.txt").write_bytes(os.urandom(163840))
    for n in range(36):
        create(base, f"History/Project{n:02d}/data.bin").write_bytes(os.urandom(4096*(n+1)))
    # A large first tree, then seven other roots on the same filesystem.
    for n in range(36):
        group = f"Mount0/Branch{n}/Child"
        create(base, group + "/data").write_bytes(os.urandom(8192*(n+1)))
        for j in range(12):
            create(base, f"{group}/{j}")
    for n in range(1,8):
        create(base, f"Mount{n}/Folder/data").write_bytes(os.urandom(65536*n))
    os.link(base / "Mount0/Branch0/Child/data", base / "Mount7/repeated")
    create(base, "Library/Games/Adventure/drive_c/Program Files/Adventure/Data.bin", "data")
    create(base, "Library/Deep/" + "Folder/" * 18 + "Last.txt", "deep")
    (base / "Library/Games/Empty").mkdir()
    create(base, "Library/Notes.txt")
    create(base, "Map fixture/" + "Folder-" * 24 + "<b> & more/100% #1.txt", "sample")
    create(base, "Backup/Games/Adventure/Data.bin", "copy")
    create(base, "Backup/Notes.txt")
    for n in range(600):
        (base / "NewMount" / f"Folder{n:03d}").mkdir(parents=True)
    storage = base / "Storage"
    for item, kib in [
        ("Movies/Aurora.mkv", 6400), ("Movies/River crossing.mp4", 1900),
        ("Music/Live recording.flac", 4200), ("Music/Session #1 100%.txt", 4),
        ("Projects/Design/Atlas.psd", 3910), ("Projects/Archive.tar", 700),
        ("Downloads/OS image.iso", 3500), ("Pictures/Winter panorama.tif", 3040),
        ("Documents/Reference.pdf", 770), ("Documents/Empty", 0)
    ]:
        path = create(storage, item)
        # Random bytes keep physical allocation meaningful on compressed filesystems.
        with path.open("wb") as f:
            for pos in range(0, kib, 256):
                f.write(os.urandom(min(256, kib-pos)*1024))
    os.truncate(create(storage, ".cache/sparse"), 2**34)
    os.link(storage / "Documents/Reference.pdf", storage / "Documents/Paper.pdf")
    types = base / "Types"
    for name, kib in [
        ("Films/Orion.MKV", 3200), ("Clips/Walk.mp4", 650), ("Games/World.pak", 2824),
        ("Studio/Assistant.gguf", 2130), ("Backups/Home.tar.zst", 1600),
        ("Camera/Trail.jpeg", 844), ("Camera/Morning.webp", 302), ("Downloads/os.img.xz", 840),
        ("Music/Evening.flac", 505), ("Documents/Manual.pdf", 177), ("Cache/assets.dat", 370),
        ("History/Original.MKV", 900), ("History/Notes.odt", 540),
        ("History/Install.pkg.tar.zst", 320), ("History/Studio.qcow2", 187)
    ]:
        create(types, name).write_bytes(os.urandom(kib*1024))
    os.link(types / "Films/Orion.MKV", types / "Clips/Orion.mkv")
    for name, days in [("Films/Orion.MKV", 215), ("Clips/Walk.mp4", 45), ("Games/World.pak", 13),
                       ("Backups/Home.tar.zst", 480), ("Camera/Morning.webp", 550), ("Camera/Trail.jpeg", 70),
                       ("Downloads/os.img.xz", 24), ("Music/Evening.flac", 150), ("Cache/assets.dat", 260)]:
        stamp = int(time.time()) - 86400 * days
        os.utime(types / name, (stamp, stamp))
    create(types, "Documents/Empty.txt")
    create(types, ".jpg")
    (types / "link.iso").symlink_to(types / "Films/Orion.MKV")
    for n in range(260):
        create(base, f"Type index/{n}/chunk.tar.xz", "part")
        create(base, f"Type index/{n}/Empty.mkv")
        create(base, f"Type index/History/{n}.py", "pass")
    os.truncate(create(base, "Type index/Empty.safetensors"), 2**34)
    # Under fixtureRankingSizes each byte denotes one GiB in the test report.
    for name, size in [
        ("Games/Adventure/World.pak", 99), ("Games/Launcher.vpk", 1),
        ("Movies/Expedition.mkv", 42), ("Downloads/Studio.iso", 31),
        ("Projects/Design/Atlas.kra", 24), ("Music/Concert.flac", 18),
        ("Backups/Work.tar.zst", 14), ("Library/Notes.pdf", 0),
        ("History/Games/Earlier.pak", 120), ("History/Readme.txt", 3),
        ("History/Nested/Archive.tar", 72)
    ]:
        create(base, "Rankings/" + name, "x"*size)
    os.link(base / "Rankings/Movies/Expedition.mkv", base / "Rankings/Movies/Copy.mkv")
    for name, size in [
        ("Films/Northern Lights 01.mkv", 18), ("Films/Northern Lights 02.MKV", 12),
        ("Films/Northern Lights 03.mp4", 10), ("Films/Northern Lights 04.mkv", 2),
        ("Films/Northern Lights 05.mkv", 1), ("Clips/Northern Lights trailer.mp4", 4),
        ("Clips/Café ☀.mp4", 6), ("Clips/Café 🌙.mp4", 7), ("Clips/Café ?.mp4", 8),
        ("Clips/.mix.MKV", 16), (".outtakes/Extra.mkv", 19), (".outtakes/Edit/Film.mp4", 20),
        ("Projects/.config", 0), ("Projects/Notes.md", 0), ("Projects/Source.tar.gz", 24),
        ("Projects/archive.gz/plan.txt", 2), ("History/Northern Lights 01.mkv", 30),
        ("History/.outtakes/Film.mp4", 9)
    ]:
        create(base, "Filters/" + name, "x"*size)
    for path in ("Films/Northern Lights 04.mkv", "History/Northern Lights 01.mkv"):
        os.utime(base / "Filters" / path, (1000000000, 1000000000))
    os.link(base / "Filters/Projects/Source.tar.gz", base / "Filters/Projects/Copy.TAR.GZ")
    for path in ("Films/Expedition.mkv", "Films/Concert.mp4", "Projects/Sensor data.bin",
                 "Projects/Empty.txt", "Studio/Take 01.raw", "Studio/Take 02.raw",
                 "Archive/Original.tar", "History/Take 01.raw", "History/Previous.img"):
        create(base, "Sizes/" + path)
    create(base, "Sizes/Projects/Notes.md", "x"*28)
    for path in ("Games/Game library.dat", "Downloads/Linux images.iso", "Videos/Expedition.mkv",
                 "Videos/Last render.mkv", "Documents/Journal.pdf", "Pictures/Import.raw",
                 "Projects/Build cache.tar", "Music/Travel.flac", "History/Last week.img"):
        create(base, "Changes/" + path)
    os.link(base / "Sizes/Archive/Original.tar", base / "Sizes/Archive/Mirror.tar")
    for name, gib in (("Studio.qcow2", 64), ("Pocket.img", 4)):
        with create(base, "Sizes/Virtual machines/" + name).open("wb") as disk:
            disk.truncate(gib << 30)
    # One deep branch crowds the top 20. Hundreds of small files force
    # repeated compaction while their containing folders are still open.
    for scope in ["", "History/"]:
        root = base / "Rank stress" / scope
        create(root, "Collection/" + "Branch/"*25 + "Large.bin", "x"*250)
        for n in range(34):
            create(root, f"Set{n:02}/Small.bin", "x"*(1+n%5))
            for part in range(n+2):
                create(root, f"Collection/Album{n:02}/chunk-{part}", "x")
    (storage / "shortcut").symlink_to(base / "Travel")
    (storage / "cycle").symlink_to(storage)
    os.mkfifo(storage / "pipe")
    for name in ["Storage", "Storage/Movies", "Storage/Movies/Aurora.mkv", "Travel", "Work", "Studio", "Vault"]:
        os.utime(base / name, (1000000000, 1000000000))


def fingerprint(base):
    def attrs(name):
        s = (base / name).lstat()
        return s.st_atime_ns, s.st_mtime_ns, s.st_ctime_ns, s.st_size, s.st_mode
    return [attrs(name) for name in ("Storage", "Storage/Movies", "Storage/Movies/Aurora.mkv", "Travel", "canary",
                                     "Work", "Studio", "Vault",
                                     "Filters/Films", "Filters/Films/Northern Lights 04.mkv", "Filters/.outtakes",
                                     "Sizes/Virtual machines/Studio.qcow2", "Sizes/Projects", "Sizes/Projects/Notes.md")]


def progress_choices(build, base, env):
    config = base / "settings"
    env = dict(env, XDG_CONFIG_HOME=str(config))
    path = config / "iruixos-disklens.conf"

    def launch(expected, *options):
        subprocess.run([build / "check", "--expect-progress", expected, *options],
                       cwd=base, env=env, timeout=10, check=True)

    for command in ("--version", "--help"):
        subprocess.check_output([build / "disklens", command], cwd=base, env=env)
    assert not config.exists()
    launch("circular")
    saved = path.stat()
    assert saved.st_mode & 0o777 == 0o600
    launch("circular")
    launch("classic", "--progress=classic")
    launch("pyramid", "--progress=pyramid")
    launch("disk-stack", "--progress=disk-stack")
    assert path.stat().st_mtime_ns == saved.st_mtime_ns
    launch("circular", "--choose", "classic")
    assert path.read_bytes() == b"DiskLens.circular=0\n"
    launch("classic")
    launch("circular", "--progress=circular")
    launch("classic")
    pyramid = b"DiskLens.progress=P\n"
    launch("classic", "--settings", "pyramid")
    assert path.read_bytes() == pyramid and path.stat().st_ino == saved.st_ino
    launch("pyramid", "--settings", "load")
    stack = b"DiskLens.progress=D\n"
    launch("pyramid", "--settings", "disk-stack")
    assert path.read_bytes() == stack and path.stat().st_ino == saved.st_ino
    launch("disk-stack", "--settings", "load")
    launch("disk-stack", "--choose", "pyramid")
    assert path.read_bytes() == pyramid
    launch("circular", "--progress=circular")
    launch("pyramid", "--choose", "classic")
    # A user can explicitly save the already selected command-line override.
    launch("pyramid", "--progress=pyramid", "--choose", "pyramid")
    launch("pyramid")
    launch("disk-stack", "--progress=disk-stack", "--choose", "disk-stack")
    launch("disk-stack")
    assert path.read_bytes() == stack
    launch("circular", "--progress=circular", "--choose", "circular")
    launch("circular")
    assert list(config.iterdir()) == [path]
    # An existing animation-only file stays byte-for-byte unchanged on launch.
    legacy = b"DiskLens.circular=1\n"
    assert path.read_bytes() == legacy
    launch("circular", "--expect-profile", "Balanced")
    assert path.read_bytes() == legacy and path.stat().st_ino == saved.st_ino
    launch("classic", "--progress=classic", "--save-profile", "Custom")
    custom = b"DiskLens.scan.v1=C,17,06\n"
    assert path.read_bytes() == legacy + custom and path.stat().st_ino == saved.st_ino
    launch("circular", "--expect-profile", "Custom", "--save-profile", "Eco")
    assert path.read_bytes() == legacy + b"DiskLens.scan.v1=E,17,06\n"
    launch("circular", "--expect-profile", "Eco", "--choose", "classic")
    launch("classic", "--expect-profile", "Eco", "--save-profile", "Performance")
    launch("classic", "--expect-profile", "Performance", "--choose", "circular")
    assert path.read_bytes() == legacy + b"DiskLens.scan.v1=P,17,06\n"
    launch("circular", "--save-profile", "Balanced")
    expected = legacy + b"DiskLens.scan.v1=B,17,06\n"
    assert path.read_bytes() == expected
    launch("circular", "--choose", "pyramid")
    launch("classic", "--progress=classic", "--save-profile", "Eco")
    assert path.read_bytes() == pyramid + b"DiskLens.scan.v1=E,17,06\n"
    launch("pyramid", "--choose", "circular", "--save-profile", "Balanced")
    assert path.read_bytes() == expected
    path.chmod(0o400)
    launch("circular", "--choose", "classic", "--save-profile", "Custom", "--unsaved")
    launch("circular")
    assert path.read_bytes() == expected
    path.unlink()
    # Migrate both previous layouts through the real settings window. No
    # preference writes on startup, on cancel or for a one-launch override.
    ui = b"DiskLens.ui.v1=125,20,1,1,2,0,1,0,0,1,1\n"
    default_ui = b"DiskLens.ui.v1=100,05,0,0,A,1,0,1,1,0,1\n"
    default_profile = b"DiskLens.scan.v1=B,15,12\n"
    classic = b"DiskLens.circular=0\n"
    for old in (legacy, legacy + custom):
        path.write_bytes(old)
        before = path.stat()
        launch("circular", "--settings", "cancel")
        assert path.stat().st_mtime_ns == before.st_mtime_ns and path.read_bytes() == old
        launch("classic", "--progress=classic", "--settings", "save")
        records = legacy + (custom if old != legacy else default_profile)
        assert path.read_bytes() == records + ui and path.stat().st_ino == before.st_ino
        saved_ui = path.stat()
        launch("circular", "--settings", "load")
        assert path.stat().st_mtime_ns == saved_ui.st_mtime_ns
        launch("circular", "--settings", "rank")
        assert path.read_bytes() == records + ui.replace(b",20,", b",10,")
        launch("circular", "--settings", "map")
        assert path.read_bytes() == records + ui.replace(b",20,1,", b",10,3,")
        launch("circular", "--settings", "load")
        launch("circular", "--settings", "types")
        assert path.read_bytes() == records + ui.replace(b",20,1,", b",10,4,")
        launch("circular", "--settings", "load")
        launch("circular", "--settings", "changes")
        assert path.read_bytes() == records + ui.replace(b",20,1,", b",10,5,")
        launch("circular", "--settings", "load")
        launch("circular", "--settings", "privacy")
        off = classic + default_profile + default_ui[:-2] + b"0\n"
        assert path.read_bytes() == off
        launch("circular", "--save-profile", "Eco", "--choose", "pyramid")
        launch("circular", "--settings", "rank")
        assert path.read_bytes() == off
        launch("pyramid", "--progress=pyramid", "--settings", "privacy")
        assert path.read_bytes() == legacy + default_profile + default_ui
        launch("circular", "--settings", "pyramid")
        launch("pyramid", "--settings", "save")
        launch("pyramid", "--settings", "reset")
        assert path.read_bytes() == legacy + default_profile + default_ui
        path.unlink()
    # The theme record is optional. New choices append it without changing
    # older records, the inode or the one-launch progress override.
    theme = b"DiskLens.theme.v1="
    plain = classic + default_profile + default_ui
    for old in (legacy, legacy + custom, legacy + custom + default_ui):
        path.write_bytes(old)
        stamp = path.stat()
        launch("circular", "--settings", "cancel", "--expect-theme", "0")
        assert path.read_bytes() == old and path.stat().st_mtime_ns == stamp.st_mtime_ns
        launch("classic", "--progress=classic", "--settings", "theme")
        previous = legacy + (default_profile if old == legacy else custom) + default_ui
        saved_theme = previous + theme + b"6\n"
        assert path.read_bytes() == saved_theme and path.stat().st_ino == stamp.st_ino
        stamp = path.stat()
        launch("circular", "--settings", "load", "--expect-theme", "6")
        assert path.stat().st_mtime_ns == stamp.st_mtime_ns
        launch("circular", "--choose", "classic", "--expect-theme", "6")
        assert path.read_bytes() == classic + saved_theme[len(legacy):]
        launch("classic", "--settings", "race")
        assert path.read_bytes().endswith(default_ui.replace(b",05,0,", b",05,2,") + theme + b"2\n")
        launch("classic", "--settings", "privacy", "--expect-theme", "2")
        disabled = plain[:-2] + b"0\n" + theme + b"0\n"
        assert path.read_bytes() == disabled
        launch("circular", "--settings", "theme", "--expect-theme", "0")
        assert path.read_bytes() == disabled
        launch("circular", "--settings", "privacy")
        launch("circular", "--settings", "theme")
        launch("circular", "--choose", "pyramid", "--expect-theme", "6")
        assert path.read_bytes() == pyramid + default_profile + default_ui + theme + b"6\n"
        launch("pyramid", "--choose", "disk-stack", "--expect-theme", "6")
        assert path.read_bytes() == stack + default_profile + default_ui + theme + b"6\n"
        launch("disk-stack", "--settings", "reset", "--expect-theme", "6")
        assert path.read_bytes() == legacy + default_profile + default_ui + theme + b"0\n"
        path.unlink()
    # The extended colour record has the same size as the legacy theme.
    # Saving a familiar theme must retain the custom Developer highlight.
    extended = b"DL.theme.2="
    path.write_bytes(plain + theme + b"0\n")
    inode = path.stat().st_ino
    launch("classic", "--settings", "developer")
    assert path.read_bytes() == plain + extended + b"D,3b82f6\n"
    launch("classic", "--settings", "skyline", "--expect-theme", "11")
    assert path.read_bytes() == plain + extended + b"K,3b82f6\n"
    launch("classic", "--settings", "cancel", "--expect-theme", "12")
    assert path.read_bytes() == plain + extended + b"K,3b82f6\n"
    launch("classic", "--settings", "theme", "--expect-theme", "12")
    assert path.read_bytes() == plain + extended + b"6,3b82f6\n"
    launch("classic", "--settings", "reset", "--expect-theme", "6")
    assert path.read_bytes() == legacy + default_profile + default_ui + theme + b"0\n"
    assert path.stat().st_ino == inode
    # A saved R2 swatch remains an explicit RGB, including the former default.
    for rgb in ("ffc440", "3e81f6", "000000"):
        record = plain + extended + f"D,{rgb}\n".encode()
        path.write_bytes(record)
        launch("classic", "--settings", "cancel", "--expect-theme", "11", "--expect-highlight", rgb)
        assert path.read_bytes() == record
        launch("classic", "--settings", "theme")
        assert path.read_bytes() == plain + extended + f"6,{rgb}\n".encode()
    for index, key in enumerate("AUGSDK", 7):
        record = plain + extended + key.encode() + b",ffc53d\n"
        path.write_bytes(record)
        launch("classic", "--settings", "load", "--expect-theme", str(index))
        assert path.read_bytes() == record
    launch("classic", "--settings", "theme")
    assert path.read_bytes() == plain + theme + b"6\n"
    path.unlink()
    for bad in (b"DiskLens.circular=2\n", b"DiskLens.progress=X\n"):
        path.write_bytes(bad)
        launch("circular", "--choose", "pyramid", "--unsaved")
        assert path.read_bytes() == bad
        path.unlink()
    for bad in (extended + b"X,123456\n", extended + b"D,12f45g\n", extended + b"D:123456\n",
                extended + b"D,12345\n", extended + b"D,1234567\n",
                theme + b"7\n", theme + b"x\n", theme + b"1", theme + b"1\n ",
                theme.replace(b"v1", b"v0") + b"2\n", theme + b"2 "):
        path.write_bytes(plain + bad)
        launch("circular", "--settings", "theme", "--unsaved", "--expect-theme", "0")
        assert path.read_bytes() == plain + bad
        path.unlink()
    path.write_bytes(plain + theme + b"1\n")
    path.chmod(0o400)
    launch("classic", "--settings", "theme", "--unsaved", "--expect-theme", "1")
    assert path.read_bytes() == plain + theme + b"1\n"
    path.unlink()
    path.write_bytes(legacy + custom + default_ui)
    path.chmod(0o400)
    launch("circular", "--settings", "save", "--unsaved")
    assert path.read_bytes() == legacy + custom + default_ui
    path.unlink()
    for bad in (ui[:-1], ui + b"0", ui.replace(b"v1", b"v9"), ui.replace(b"125", b"999"),
                ui.replace(b",20,", b",99,"), ui.replace(b",20,1", b",20,7"),
                ui.replace(b",2,", b",X,"), ui.replace(b",", b";"),
                ui.replace(b",0,", b",9,"), ui[:-2] + b"0\n"):
        path.write_bytes(legacy + custom + bad)
        launch("circular", "--settings", "save", "--unsaved")
        assert path.read_bytes() == legacy + custom + bad
        path.unlink()
    for suffix in (custom[:-1], custom.replace(b"v1", b"v2"), custom.replace(b"C", b"X"),
                   custom.replace(b"17", b"00"), custom.replace(b"17", b"20"),
                   custom.replace(b"06", b"01"), custom.replace(b"06", b"31"),
                   custom.replace(b"06", b"0x"), custom.replace(b",", b";")):
        path.write_bytes(legacy + suffix)
        launch("circular", "--expect-profile", "Balanced", "--save-profile", "Eco", "--unsaved")
        assert path.read_bytes() == legacy + suffix
        path.unlink()
    target = create(base, "unrelated", "DiskLens.circular=0\n")
    for kind in ("symlink", "hardlink", "fifo", "malformed"):
        if kind == "symlink":
            path.symlink_to(target)
        elif kind == "hardlink":
            os.link(target, path)
        elif kind == "fifo":
            os.mkfifo(path)
        else:
            path.write_bytes(b"?" * saved.st_size)
        launch("circular", "--choose", "pyramid", "--save-profile", "Performance", "--unsaved")
        launch("circular", "--settings", "save", "--unsaved")
        assert target.read_text() == "DiskLens.circular=0\n"
        if kind == "malformed":
            assert path.read_bytes() == b"?" * saved.st_size
        path.unlink()
    env.pop("XDG_CONFIG_HOME")
    launch("circular", "--choose", "pyramid", "--save-profile", "Eco")
    launch("pyramid", "--expect-profile", "Eco")
    assert (base / ".config" / path.name).is_file()
    print("Settings, migration, session-only storage and preference isolation checks passed.")


def run(build=BUILD, environment=None):
    version = subprocess.check_output([build / "disklens", "--version"], env=environment, text=True).split()
    assert len(version) == 2 and version[0] == "DiskLens"
    help_text = subprocess.check_output([build / "disklens", "--help"], env=environment)
    assert all(b"--progress=" + style in help_text for style in (b"classic", b"circular", b"pyramid", b"disk-stack"))
    assert b"--system-scale" in help_text and b"--check-compatibility" in help_text
    with tempfile.TemporaryDirectory(prefix="disklens-test-") as tmp:
        base = Path(tmp)
        disks(base)
        create(base, "helper version", version[1] + "\n")
        create(base, "older helper", "0.5.0\n")
        runtime = base / "runtime"
        runtime.mkdir(mode=0o700)
        env = dict(environment if environment is not None else os.environ, HOME=tmp, XDG_CONFIG_HOME=tmp,
                   XDG_RUNTIME_DIR=str(runtime), DBUS_SYSTEM_BUS_ADDRESS="disabled:", DBUS_SESSION_BUS_ADDRESS="disabled:",
                   QT_QPA_PLATFORM="offscreen", QT_STYLE_OVERRIDE="Fusion",
                   QT_SCALE_FACTOR=os.environ.get("DISKLENS_TEST_SCALE", "1"))
        diagnostic = subprocess.check_output([build / "disklens", "--check-compatibility"],
                                             cwd=tmp, env=env, text=True, timeout=12)
        assert f"DiskLens {version[1]} " in diagnostic
        assert "platform offscreen | Landlock and seccomp active | dashboard rendered" in diagnostic
        headless = env.copy()
        for name in ("DISPLAY", "WAYLAND_DISPLAY", "WAYLAND_SOCKET", "QT_QPA_PLATFORM"):
            headless.pop(name, None)
        result = subprocess.run([build / "disklens", "--check-compatibility"], env=headless, cwd=tmp,
                                capture_output=True, timeout=12)
        assert result.returncode == 1 and b"No desktop display detected" in result.stderr
        assert b"dashboard rendered" not in result.stdout
        assert not (base / "iruixos-disklens.conf").exists()
        # Both the native and extracted AppImage harnesses must see the exact
        # archives staged with the resources. Plain source builds omit them.
        resources = BUILD / f"admin-{version[1]}.qrc"
        if resources.is_file():
            from xml.etree import ElementTree
            for entry in ElementTree.parse(resources).iter("file"):
                package = BUILD / entry.text
                env["DISKLENS_TEST_PACKAGE_" + package.name] = sha256(package.read_bytes()).hexdigest()
        before = fingerprint(base)
        progress_choices(build, base, env)
        subprocess.run([build / "check", "--choose-target"], cwd=tmp,
                       env=dict(env, HOME=str(base / "Storage/Movies")), check=True, timeout=12)
        create(base, "Restricted/Home/Document", "readable via own folder")
        (base / "Restricted").chmod(0o111)
        try:
            # One process exercises all themes and renders 88 screenshots.
            # Allow for software rendering at fractional desktop scales.
            data = subprocess.check_output([build / "check"], cwd=tmp, env=env, timeout=120)
        finally:
            (base / "Restricted").chmod(0o700)
        assert before == fingerprint(base)
        previews = BytesIO(data)
        for name in ["ready", "overview", "home", "top10", "tree", "items", "compact", "pending", "snapshots", "deep",
                     "scan-close", "discovering", "progress-menu", "circular-compact", "progress", "pyramid", "disk-stack", "circular",
                     "progress-paused", "progress-waiting", "progress-stopping", "targets", "picker", "folder", "mounts",
                     "profile", "profile-custom", "helper-update", "settings", "settings-themes", "settings-scanning", "settings-dashboard",
                     "settings-display", "settings-power", "settings-privacy", "settings-about", "helper-setup", "licences",
                     "settings-compact", "top20", "storage-map", "map-folder", "map-snapshots",
                     "drive-dashboard", "map-compact", "drive-compact", "drive-pool",
                     "file-types", "type-files", "type-snapshots", "type-compact", "file-age", "age-files",
                     "rank-overall", "rank-independent", "rank-direct", "rank-compact",
                     "filters", "filtered-items", "selected-items", "filters-compact",
                     "size-ranking", "size-tree", "sizes-compact", "helper-review", "helper-terminal", "helper-success",
                     "helper-input", "helper-debian", "helper-fedora", "helper-atomic", "helper-restart",
                     "changes-ready", "changes", "change-summary", "changes-compact",
                     "drive-picker", "drive-filtered", "drive-filtered-compact", "drive-changes", "drive-summary", "mount-picker",
                     "theme-contrast", "theme-ultraviolet", "theme-terminal",
                     "theme-light", "theme-solar", "theme-glacier"]:
            size = int(previews.readline())
            png = previews.read(size)
            assert png[:4] == b"\x89PNG" and len(png) == size
            (build / (name+".png")).write_bytes(png)
        assert not previews.read()
        print("Read-only checks passed.")


if __name__ == "__main__":
    run()
