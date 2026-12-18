"""Small offline fixtures for the third-party release archive."""
import hashlib
import io
from pathlib import Path
import sys
import tarfile
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'packaging/appimage'))
import component_sources as src


class SourceArchiveTests(unittest.TestCase):
    inventory = b"Package\tVersion\tPackage base\tSource version\nlibfoo\t1:2-3+b1\tfoo\t1:2-3\n"
    name = "debian/foo_2.orig.tar.gz"

    def setUp(self):
        folder = TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.cache = Path(folder.name)
        self.dest = self.cache / "sources.tar"
        self.index = self.cache / "index.tsv"
        self.enterContext(patch.object(src, "INDEX", self.index))
        self.rows = ["Component\tSource version\tPath\tBytes\tSHA256\tURL"]
        for package in sorted(src.RUNTIME_SOURCES):
            version = src.RUNTIME_COMMIT if package == "type2-runtime" else "1"
            self.add(package, version, f"runtime/{package}.xz", package.encode())
        self.add("foo", "1:2-3", self.name, b"sample")
        digest = hashlib.sha256(b"sample").hexdigest()
        dsc = f"Source: foo\nVersion: 1:2-3\nChecksums-Sha256:\n {digest} 6 foo_2.orig.tar.gz\nFiles:\n"
        self.add("foo", "1:2-3", "debian/foo_2-3.dsc", dsc.encode())
        self.save(self.rows)

    def add(self, name, version, path, content):
        file = self.cache / path
        file.parent.mkdir(exist_ok=True)
        file.write_bytes(content)
        self.rows.append(f"{name}\t{version}\t{path}\t{len(content)}\t{hashlib.sha256(content).hexdigest()}\thttps://example.org/{path}")

    def save(self, rows):
        self.index.write_text("\n".join(rows) + "\n")

    def assemble(self):
        src.assemble(self.dest, self.inventory, self.cache)

    def test_binary_rebuild_uses_original_source_version(self):
        self.assemble()
        self.assertEqual(src.verify(self.dest, self.inventory), len(self.rows) - 1)
        with self.assertRaises(ValueError):
            src.verify(self.dest, self.inventory.replace(b"1:2-3\n", b"1:2-4\n"))

    def test_missing_parts_and_invalid_records(self):
        for rows in [self.rows[:-1], self.rows[:-2] + [self.rows[-1]], self.rows[:1] + self.rows[2:],
                     self.rows + [self.rows[-1]], self.rows[:-1] + [self.rows[-1].replace("https:", "http:")],
                     self.rows[:-1] + [self.rows[-1].replace("debian/foo", "debian/../foo")]]:
            self.save(rows)
            with self.assertRaises(ValueError):
                self.assemble()
            self.assertFalse(self.dest.exists())

    def test_corruption_and_links_preserve_previous_output(self):
        self.assemble()
        original = self.dest.read_bytes()
        file = self.cache / self.name
        file.write_bytes(b"broken")
        with self.assertRaises(ValueError):
            self.assemble()
        copy = file.with_suffix(".copy")
        copy.write_bytes(b"sample")
        file.unlink()
        file.symlink_to(copy)
        with self.assertRaises(ValueError):
            self.assemble()
        self.assertEqual(self.dest.read_bytes(), original)

    def test_extra_or_duplicate_members(self):
        for path in ("unexpected", self.name):
            self.assemble()
            with tarfile.open(self.dest, "a") as tar:
                tar.addfile(tarfile.TarInfo("sources/" + path), io.BytesIO())
            with self.assertRaises(ValueError):
                src.verify(self.dest, self.inventory)
