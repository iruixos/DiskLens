"""Exercise publication safeguards using disposable keys and a synthetic image."""
from contextlib import redirect_stdout
from hashlib import sha256
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
from types import SimpleNamespace
from unittest import TestCase
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
import package
import sign_updates as signer
sys.path.pop(0)
sys.path.insert(0, str(ROOT / 'packaging/updater'))
from installation import identity
from releases import NAME, UpdateError, channel_for, release_label, suffix
sys.path.pop(0)


class PublisherTests(TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        root = Path(work.name)
        self.project = root / 'project'
        self.dest = self.project / 'dist' / signer.VERSION
        self.dest.mkdir(parents=True)
        self.public = self.project / 'public.pem'
        self.key = root / 'private.pem'
        self.password = root / 'passphrase'
        self.password.write_text('throwaway test key only\n')
        self.password.chmod(0o600)
        subprocess.run(['openssl', 'genpkey', '-algorithm', 'ED25519', '-aes-256-cbc',
                        '-pass', f'file:{self.password}', '-out', self.key], check=True)
        self.key.chmod(0o600)
        subprocess.run(['openssl', 'pkey', '-in', self.key, '-passin', f'file:{self.password}',
                        '-pubout', '-out', self.public], check=True)
        der = subprocess.check_output(['openssl', 'pkey', '-pubin', '-in', self.public, '-outform', 'DER'])
        self.info = dict(app='DiskLens', version=signer.VERSION, revision=signer.REVISION, edition='x86_64',
                         channel=channel_for(signer.VERSION), key_sha256=sha256(der).hexdigest())
        for name, value in [('PROJECT', self.project), ('PUBLIC', self.public)]:
            change = patch.object(signer, name, value)
            change.start()
            self.addCleanup(change.stop)
        self.image = self.dest / f'DiskLens-{signer.VERSION}-x86_64{suffix(signer.REVISION)}.AppImage'
        self.header = b'\x7fELF\x02\x01\0\0AI\x02' + b'\0'*7 + b'\x3e\0'
        self.image.write_bytes(self.header + identity(self.info))
        self.args = SimpleNamespace(action='create', key=self.key, passphrase_file=self.password, images=[self.image],
                                    tag=None, out=self.dest, days=180, github=False, prerelease=False)

    def sign(self):
        with redirect_stdout(io.StringIO()):
            signer.run(self.args)

    def test_sign_and_confirm_complete_release(self):
        self.sign()
        raw = (self.dest / NAME).read_bytes()
        self.assertEqual(json.loads(raw)['tag'], release_label(signer.VERSION, signer.REVISION))
        self.assertEqual(json.loads(raw)['channel'], channel_for(signer.VERSION))
        self.assertEqual((self.dest / (NAME + '.sig')).stat().st_size, 64)
        self.assertEqual(len((self.dest / 'SHA256SUMS').read_text().splitlines()), 3)
        with self.assertRaisesRegex(UpdateError, 'overwrite'):
            self.sign()
        self.args.action = 'verify'
        self.sign()
        (self.dest / NAME).write_bytes(raw+b'\n')
        with self.assertRaisesRegex(UpdateError, 'signature'):
            self.sign()

    def test_wrong_identity_and_key_are_rejected(self):
        for info in [dict(self.info, key_sha256='0'*64), dict(self.info, version='bogus'),
                     dict(self.info, revision=0), dict(self.info, edition='x86_64-v3')]:
            self.image.write_bytes(self.header + identity(info))
            with self.assertRaisesRegex(UpdateError, 'Wrong AppImage'):
                self.sign()
        self.image.write_bytes(self.header + identity(self.info))
        subprocess.run(['openssl', 'genpkey', '-algorithm', 'ED25519', '-aes-256-cbc',
                        '-pass', f'file:{self.password}', '-out', self.key], check=True)
        with self.assertRaisesRegex(UpdateError, 'signature'):
            self.sign()
        self.assertFalse((self.dest / NAME).exists())

    def test_refuse_exposed_or_embedded_secrets(self):
        for file in (self.key, self.password):
            file.chmod(0o644)
            with self.assertRaisesRegex(UpdateError, 'private'):
                self.sign()
            file.chmod(0o600)
        self.args.key = self.key.rename(self.project / 'secret.pem')
        with self.assertRaisesRegex(UpdateError, 'source tree'):
            self.sign()
        self.assertFalse((self.dest / NAME).exists())

    def test_source_selection_has_only_public_material(self):
        folder = self.project / 'packaging/updater'
        folder.mkdir(parents=True)
        for name in ('private.pem', 'passphrase', 'public.pem', 'unrelated.key'):
            (folder / name).touch()
        files = package.source_files(self.project)
        self.assertEqual(files, [Path('packaging/updater/public.pem')])

    def test_release_guard(self):
        self.sign()
        with patch.object(package, '__file__', str(self.project / 'package.py')), \
                patch('package.subprocess.check_output', return_value=f'DiskLens {signer.VERSION}'), \
                patch('package.build_version', return_value=(signer.VERSION, signer.REVISION)), \
                self.assertRaisesRegex(ValueError, 'already signed'):
            package.release_directory()
