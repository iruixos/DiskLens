"""Check release folders, documentation and hosted asset metadata."""
from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from release import inventory, verification_directory, verify_guides, verify_published


class InventoryTests(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.dist = Path(temp.name)
        self.image = "DiskLens-1.2.3-x86_64.AppImage"
        for name in (self.image, "disklens-admin-1.2.3-1-x86_64.pkg.tar.zst",
                     "disklens-admin_1.2.3-1_amd64.deb", "disklens-admin-1.2.3-1.x86_64.rpm"):
            (self.dist / name).touch()
            (self.dist / (name + ".sha256")).touch()
        for name in ("DiskLens-1.2.3-linux-x86_64", "DiskLens-1.2.3-linux-x86_64.tar.gz",
                     "DiskLens-1.2.3-source.zip", "SHA256SUMS"):
            (self.dist / name).touch()

    def check(self, revision=1):
        return inventory(self.dist, "1.2.3", revision)

    def test_archived_revision_keeps_original_separate(self):
        original = self.dist / "dist" / "1.2.3"
        original.mkdir(parents=True)
        self.assertEqual(verification_directory(self.dist, "1.2.3", 2), original)
        revised = original.with_name("1.2.3-r2")
        revised.mkdir()
        self.assertEqual(verification_directory(self.dist, "1.2.3", 1), original)
        self.assertEqual(verification_directory(self.dist, "1.2.3", 2), revised)

    def test_old_release_path_or_label_in_guides(self):
        text = ("release-1.2.3 DiskLens-1.2.3-x86_64.AppImage dist/1.2.3/ "
                "DiskLens-1.2.3-source.zip DiskLens-1.2.3-third-party-sources.tar")
        (self.dist / "CHANGELOG.md").write_text("## 1.2.3\n")
        for guide in ("README.md", "UPDATES.md", "THIRD_PARTY.md"):
            (self.dist / guide).write_text(text)
        verify_guides(self.dist, "1.2.3", 1)
        for stale in (text + " dist/1.2.2/", text.replace("release-1.2.3", "release-1.2.2"),
                      text.replace("release-1.2.3", "release-1.2.3-rc1-r3")):
            (self.dist / "UPDATES.md").write_text(stale)
            with self.assertRaises(ValueError):
                verify_guides(self.dist, "1.2.3", 1)

    def public_release(self):
        for name in ("updates-v1.json", "updates-v1.json.sig", "SHA256SUMS.sig",
                     "DiskLens-1.2.3-third-party-sources.tar"):
            (self.dist / name).touch()
        return dict(tag_name="release-1.2.3", draft=False, prerelease=False,
                    html_url="https://github.com/iruixos/DiskLens/releases/tag/release-1.2.3",
                    assets=[dict(name=p.name, size=0, state="uploaded", digest="sha256:" + sha256().hexdigest())
                            for p in self.dist.iterdir()])

    def test_public_source_zip_and_description(self):
        release = self.public_release()
        self.assertEqual(verify_published(self.dist, "1.2.3", 1, release), 16)
        release["assets"] = [a for a in release["assets"] if not a["name"].endswith("-source.zip")]
        release["body"] = "[Guide](./Workshop/guide.md) [Download](dist/1.2.3/app)"
        with self.assertRaises(ValueError) as error:
            verify_published(self.dist, "1.2.3", 1, release)
        self.assertIn("DiskLens-1.2.3-source.zip", str(error.exception))
        self.assertIn("Workshop", str(error.exception))

    def test_public_release_flags_and_integrity(self):
        for change in (dict(prerelease=True), dict(draft=True), dict(tag_name="release-1.2.2"),
                       dict(body="[Download](../dist/1.2.3/app)")):
            with self.subTest(change=change), self.assertRaises(ValueError):
                verify_published(self.dist, "1.2.3", 1, self.public_release() | change)
        for change in (dict(size=1), dict(state="pending"), dict(digest=None), dict(digest="sha256:" + "0"*64)):
            release = self.public_release()
            release["assets"][0].update(change)
            with self.subTest(change=change), self.assertRaises(ValueError):
                verify_published(self.dist, "1.2.3", 1, release)

    def test_metadata_requires_both_files(self):
        self.assertFalse(self.check()[-1])
        (self.dist / "updates-v1.json").touch()
        with self.assertRaises(ValueError):
            self.check()
        (self.dist / "updates-v1.json.sig").touch()
        with self.assertRaises(ValueError):
            self.check()
        (self.dist / "DiskLens-1.2.3-third-party-sources.tar").touch()
        with self.assertRaises(ValueError):
            self.check()
        (self.dist / "SHA256SUMS.sig").touch()
        self.assertEqual(len(self.check()[-1]), 2)
        (self.dist / "updates-v1.json").unlink()
        with self.assertRaises(ValueError):
            self.check()

    def test_rejects_extra_missing_and_indirect_entries(self):
        for name in (".hidden", "debug.log", "DiskLens-1.2.2-source.zip", "DiskLens-1.2.3-x86_64-v2.AppImage"):
            extra = self.dist / name
            extra.touch()
            with self.assertRaises(ValueError):
                self.check()
            extra.unlink()
        for file in list(self.dist.iterdir()):
            file.unlink()
            with self.assertRaises(ValueError):
                self.check()
            file.symlink_to(next(path for path in self.dist.iterdir() if path.is_file()))
            with self.assertRaises(ValueError):
                self.check()
            file.unlink()
            file.touch()
        (self.dist / "unpacked").mkdir()
        with self.assertRaises(ValueError):
            self.check()

    def test_exact_revision_and_cpu_edition(self):
        other = "DiskLens-1.2.3-x86_64-v3-r2.AppImage"
        for ending in ("", ".sha256"):
            (self.dist / (self.image + ending)).rename(self.dist / (other + ending))
        with self.assertRaises(ValueError):
            self.check()
        self.assertEqual(self.check(2)[4].name, other)
