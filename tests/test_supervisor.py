"""Boundaries between the panel, independent AppImage process and release signer."""
from concurrent.futures import ThreadPoolExecutor
import fcntl
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch, Mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'packaging/updater'))
import supervisor
from installation import clean_env, command
from releases import Release, UpdateError
sys.path.pop(0)


class SessionTests(unittest.TestCase):
    def setUp(self):
        self.item = Release('1.2.4', 1, 60, 'a'*64, 'DiskLens-1.2.4-x86_64-v3.AppImage')
        self.install = Mock(release=self.item)
        self.install.check.return_value = self.item
        self.started = dict(type='started', version='1.2.3', revision=2)
        home = tempfile.TemporaryDirectory()
        self.addCleanup(home.cleanup)
        self.home = Path(home.name)
        self.path = self.home / 'iruixos-disklens-updates.json'
        self.auto = dict(supervisor.DEFAULTS, automatic=True)
        self.check = dict(type='check', automatic=False)
        self.approve = dict(type='install', id=self.item.digest)

    def session(self, *messages, **env):
        reader, sender = os.pipe()
        receiver, writer = os.pipe()
        session = supervisor.Session((reader, writer), self.install, dict(version='1.2.3', revision=2))
        with os.fdopen(sender, 'wb') as stream:
            for data in messages:
                stream.write(data if isinstance(data, bytes) else json.dumps(data).encode() + b'\n')
        with patch.dict(os.environ, dict(env, XDG_CONFIG_HOME=str(self.home)), clear=True):
            session.serve()
        with os.fdopen(receiver, 'rb') as replies:
            return session, [json.loads(line) for line in replies]

    def test_wrong_version_and_unframed_commands_never_start(self):
        for message in [self.check, dict(self.started, version='1.2.0'), dict(self.started, revision=1), b'[]\n', b'{}', b'a'*4097]:
            session, replies = self.session(message, self.check)
            self.assertFalse(replies)
            self.assertIsNone(session.confirmed)
        self.install.check.assert_not_called()

    def test_acknowledge_bound_to_primary_and_matching_revision(self):
        reader, writer = os.pipe()
        with os.fdopen(reader, 'rb') as ack:
            _, messages = self.session(self.started, DISKLENS_UPDATE_RESULT='updated', DISKLENS_UPDATE_ACK=str(writer))
            self.assertEqual(ack.read(), b'1.2.3 2\n')
        self.assertEqual(messages[0]['result'], 'updated')
        _, messages = self.session(self.started, DISKLENS_UPDATE_RESULT='updated')
        self.assertEqual(messages[0]['result'], '')

    def test_exact_consent_required_for_replacement(self):
        for bad in [dict(self.approve, id='0'*64), dict(self.approve, path='/tmp/other'), dict(type='install')]:
            session, messages = self.session(self.started, self.check, bad)
            self.assertEqual(messages[-1], dict(type='error', code='changed'))
            self.assertIsNone(session.confirmed)
        self.install.prepare.assert_not_called()

    def test_preparation_failure_never_requests_exit(self):
        self.install.prepare.side_effect = UpdateError('busy')
        session, messages = self.session(self.started, self.check, self.approve)
        self.assertIsNone(session.confirmed)
        self.assertEqual(messages[-1], dict(type='error', code='busy'))

    def test_preview_preference_and_restart(self):
        self.install.check.side_effect = lambda *a, **kw: setattr(self.install, 'release', self.item) or self.item
        request = dict(type='preferences', preferences=dict(self.auto, include_prereleases=True))
        session, messages = self.session(self.started, request, self.check, self.approve)
        self.install.check.assert_called_once_with(session.progress, include_prereleases=True)
        self.assertEqual([m['type'] for m in messages], ['hello', 'saved', 'checking', 'ready', 'quit'])
        self.assertEqual(messages[-1]['id'], self.item.digest)
        self.assertIsNotNone(session.confirmed)

    def test_launch_arguments_and_environment(self):
        image = Path('/home/user/Apps/My DiskLens.AppImage')
        env = dict(DISKLENS_APPIMAGE_EXTRACTED='1', APPIMAGE='stale', APPDIR='/tmp/stale', ARGV0='--choose-target',
                   DISKLENS_UPDATE_ACK='99', DISKLENS_UPDATE_FD='77,89', DISKLENS_UPDATE_RESULT='updated', HOME='/home/user')
        with patch.dict(os.environ, env, clear=True):
            self.assertEqual(command(image), [str(image), '--appimage-extract-and-run'])
            self.assertEqual(clean_env(), {'HOME': '/home/user'})

    def test_failed_launch_and_slow_launch_are_distinct(self):
        with patch('supervisor.launch', return_value='waiting'):
            self.assertEqual(supervisor.restart(self.install), 0)
        self.install.restore.assert_not_called()
        with patch('supervisor.launch', side_effect=['failed', 'started']) as launch, patch('supervisor.os.close'):
            self.assertEqual(supervisor.restart(self.install), 0)
            self.install.restore.assert_called_once()
            self.assertEqual(launch.call_args.args[1], 'restored')

    def test_matching_process_exit_and_consent(self):
        # The control window cannot authorize a swap through its exit code alone.
        info = json.dumps(dict(version='1.2.3', revision=1)).encode()
        for code, consent, expected in [(0, True, None), (42, False, None), (43, True, None), (42, True, True)]:
            proc = Mock()
            proc.wait.return_value = code
            def respond(session):
                session.confirmed = supervisor.time.monotonic() if consent else None
                for fd in session.channel:
                    os.close(fd)
            with self.subTest(code=code, consent=consent), \
                 patch.object(Path, 'read_bytes', return_value=info), patch('supervisor.signal.signal'), \
                 patch('supervisor.os.umask'), patch('supervisor.Session.serve', respond), \
                 patch('supervisor.subprocess.Popen', return_value=proc), patch('supervisor.restart') as restart, \
                 patch('supervisor.threading.Thread') as thread:
                thread.side_effect = lambda target, **_: Mock(start=target)
                supervisor.main()
                if expected is None:
                    restart.assert_not_called()
                else:
                    restart.assert_called_once()

    def test_new_profile_has_no_network_and_no_writes(self):
        session, messages = self.session(self.started, dict(self.check, automatic=True))
        self.assertTrue(messages[0]['first'])
        self.assertEqual(messages[0]['preferences'], supervisor.DEFAULTS)
        self.assertEqual(messages[1], dict(type='error', code='preferences'))
        self.assertFalse(self.path.exists())
        self.install.check.assert_not_called()
        self.assertIsNone(session.confirmed)

    def test_manual_check_does_not_enroll(self):
        _, messages = self.session(self.started, self.check)
        self.assertEqual(messages[-1]['type'], 'ready')
        self.install.check.assert_called_once()
        self.assertFalse(self.path.exists())

    def test_automatic_interval_requires_explicit_choice(self):
        for hours in (0, 1, 6, 12, 24):
            value = dict(self.auto, interval=hours)
            request = dict(type='preferences', preferences=value)
            _, messages = self.session(self.started, request, dict(self.check, automatic=True))
            self.assertEqual([m['type'] for m in messages], ['hello', 'saved', 'checking', 'ready'])
            self.assertEqual(self.path.stat().st_mode & 0o777, 0o600)
            self.assertEqual(json.loads(self.path.read_bytes()), value)
            _, replies = self.session(self.started)
            self.assertFalse(replies[0]['first'])
            self.assertEqual(replies[0]['preferences'], value)

    def test_disabling_previews_revokes_download(self):
        self.install.check.side_effect = lambda *a, **kw: setattr(self.install, 'release', self.item) or self.item
        previews = dict(type='preferences', preferences=dict(self.auto, include_prereleases=True))
        stable = dict(type='preferences', preferences=self.auto)
        session, messages = self.session(self.started, previews, self.check, stable, self.approve)
        self.assertEqual(messages[-1], dict(type='error', code='changed'))
        self.assertIsNone(session.confirmed)
        self.install.prepare.assert_not_called()

    def test_two_windows_preserve_independent_edits_in_both_orders(self):
        start = dict(self.auto, include_prereleases=True)
        consent = supervisor.DEFAULTS.copy()
        interval = dict(start, interval=12)
        with patch.dict(os.environ, dict(XDG_CONFIG_HOME=str(self.home)), clear=True):
            for first, second in ((consent, interval), (interval, consent)):
                supervisor.save_choices(start)
                supervisor.save_choices(first, start)
                merged = supervisor.save_choices(second, start)
                self.assertEqual(merged, dict(consent, interval=12))
                self.assertEqual(supervisor.load_choices(), (merged, False))
            # Independent opens take the same profile lock even when writes overlap.
            with ThreadPoolExecutor(max_workers=2) as workers:
                for _ in range(12):
                    supervisor.save_choices(start)
                    jobs = [workers.submit(supervisor.save_choices, value, start) for value in (consent, interval)]
                    for job in jobs:
                        job.result(timeout=5)
                    self.assertEqual(supervisor.load_choices(), (dict(consent, interval=12), False))

    def test_channel_change_during_check_discards_the_candidate(self):
        request = dict(type='preferences', preferences=dict(self.auto, include_prereleases=True))
        def download(*args, **kwargs):
            supervisor.save_choices(supervisor.DEFAULTS)
            self.install.release = self.item
            return self.item
        self.install.check.side_effect = download
        session, messages = self.session(self.started, request, self.check)
        self.assertEqual(messages[-1], dict(type='preferences_changed', preferences=supervisor.DEFAULTS))
        self.assertEqual(session.choices, supervisor.DEFAULTS)
        self.assertIsNone(self.install.release)
        self.assertIsNone(session.confirmed)

    def test_unsafe_lock_is_rejected(self):
        target = self.home / 'other-file'
        target.write_text('unchanged')
        self.path.with_suffix('.lock').symlink_to(target)
        _, messages = self.session(self.started, dict(type='preferences', preferences=self.auto))
        self.assertEqual(messages[-1], dict(type='preferences_error'))
        self.assertFalse(self.path.exists())
        self.assertEqual(target.read_text(), 'unchanged')

    def test_wait_for_profile_lock_is_bounded(self):
        lock = self.path.with_suffix('.lock')
        lock.touch(mode=0o600)
        with lock.open() as file, patch('supervisor.time.monotonic', side_effect=[1, 3]):
            fcntl.flock(file, fcntl.LOCK_EX)
            _, messages = self.session(self.started, dict(type='preferences', preferences=self.auto))
        self.assertEqual(messages[-1], dict(type='preferences_error'))
        self.assertFalse(self.path.exists())

    def test_manual_choice_in_another_first_launch(self):
        original = supervisor.Session.send
        def enable_elsewhere(session, kind, **data):
            original(session, kind, **data)
            if kind == 'hello':
                supervisor.save_choices(dict(self.auto, interval=12))
        with patch.object(supervisor.Session, 'send', enable_elsewhere):
            _, messages = self.session(self.started, dict(type='initial_preferences', preferences=supervisor.DEFAULTS))
        self.assertEqual(messages[-1], dict(type='saved', preferences=dict(supervisor.DEFAULTS, interval=12)))

    def test_transfer_stops_on_changed_consent(self):
        def download(report, **kwargs):
            supervisor.save_choices(supervisor.DEFAULTS)
            report(1, 60)
            self.fail("Transfer continued after automatic checks were disabled")
        self.install.check.side_effect = download
        session, messages = self.session(self.started, dict(type='preferences', preferences=self.auto),
                                         dict(self.check, automatic=True))
        self.assertEqual([m['type'] for m in messages], ['hello', 'saved', 'checking', 'preferences_changed'])
        self.assertIsNone(session.confirmed)

    def test_reject_unsafe_or_malformed_settings(self):
        for bad in [dict(self.auto, interval=True), dict(self.auto, interval=2), dict(self.auto, path='/tmp'),
                    dict(self.auto, automatic=1), {}, None, dict(self.auto, include_prereleases='yes')]:
            _, messages = self.session(self.started, dict(type='preferences', preferences=bad))
            self.assertEqual(messages[-1], dict(type='preferences_error'))
            self.assertFalse(self.path.exists())
        self.path.write_text('{"automatic":true,"automatic":true,"interval":6,"include_prereleases":false}')
        self.path.chmod(0o600)
        _, messages = self.session(self.started)
        self.assertFalse(messages[0]['preferences']['automatic'])
        target = self.path.rename(self.home / 'other-file')
        target.write_text(json.dumps(self.auto))
        self.path.symlink_to(target)
        _, messages = self.session(self.started, dict(type='preferences', preferences=supervisor.DEFAULTS))
        self.assertEqual(messages[-1], dict(type='preferences_error'))
        self.assertFalse(messages[0]['preferences']['automatic'])
        self.assertEqual(json.loads(target.read_bytes()), self.auto)

    def test_ignored_paths_and_untrusted_commands(self):
        for request in [dict(self.check, path='download'), dict(type='run', argv=['disklens']),
                        dict(self.check, include_prereleases=True), dict(type='preferences', path='target')]:
            session, messages = self.session(self.started, request)
            self.assertIsNone(session.confirmed)
            self.assertEqual(messages[-1], dict(type='error', code='invalid'))
        self.assertFalse(self.path.exists())
        self.install.check.assert_not_called()
