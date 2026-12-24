"""Boundaries between the panel, independent AppImage process and release signer."""
from concurrent.futures import ThreadPoolExecutor
from dataclasses import replace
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
from releases import Choice, Release, UpdateError, VersionList, order
sys.path.pop(0)


class SessionTests(unittest.TestCase):
    def setUp(self):
        dates = patch('supervisor.publication_dates', return_value={})
        self.dates = dates.start()
        self.addCleanup(dates.stop)
        self.item = Release('1.2.4', 1, 60, 'a'*64, 'DiskLens-1.2.4-x86_64-v3.AppImage')
        self.install = Mock(release=self.item, selected=None, current=order('1.2.3', 2),
                            info={'channel': 'stable'}, choices={})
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

    def test_progress_identifies_confirmed_target_even_before_first_byte(self):
        def check(report, **kwargs):
            for count in (0, 18, 60):
                report(self.item, count)
            return self.item
        self.install.check.side_effect = check
        for auto in (False, True):
            _, messages = self.session(self.started, dict(type='preferences', preferences=self.auto),
                                       dict(self.check, automatic=auto))
            progress = [m for m in messages if m['type'] == 'progress']
            self.assertEqual(progress, [dict(type='progress', version=self.item.version,
                             revision=1, id=self.item.digest, received=n, total=self.item.size) for n in (0, 18, 60)])
            self.assertEqual(messages[-1]['type'], 'ready')
        self.dates.assert_not_called()

    def test_dates_are_display_only_cached_and_optional(self):
        latest = replace(self.item, label='release-1.2.4')
        older = replace(self.item, version='1.2.2', digest='b'*64, source_tag='published-older', label='other')
        selected = Choice(older, False)
        self.install.release, self.install.selected = older, selected
        self.install.list_versions.return_value = VersionList([Choice(latest, False), selected], '')
        stamp, corrected = '2026-12-17T10:11:12Z', '2026-12-18T11:12:13Z'
        self.dates.side_effect = [UpdateError('limited'), {latest.label: stamp, older.source_tag: corrected},
                                  UpdateError('offline')]
        browse = dict(type='versions', refresh=False)
        refresh = dict(browse, refresh=True)
        _, replies = self.session(self.started, browse, browse, refresh, refresh, dict(type='select', id=older.digest))
        self.assertEqual(self.dates.call_count, 3)
        self.assertEqual([[r['published_at'] for r in m['items']] for m in replies if m['type']=='versions'],
                         [['', ''], ['', ''], [stamp, corrected], [stamp, corrected]])
        self.assertEqual(replies[-1]['type'], 'ready')
        self.assertNotIn('published_at', replies[-1])
        self.assertEqual(replies[-1]['id'], older.digest)

    def test_launch_arguments_and_environment(self):
        image = Path('/home/user/Apps/My DiskLens.AppImage')
        env = dict(DISKLENS_APPIMAGE_EXTRACTED='1', APPIMAGE='stale', APPDIR='/tmp/stale', ARGV0='--choose-target',
                   DISKLENS_UPDATE_ACK='99', DISKLENS_UPDATE_FD='77,89', DISKLENS_UPDATE_RESULT='updated', HOME='/home/user')
        with patch.dict(os.environ, env, clear=True):
            self.assertEqual(command(image), [str(image), '--appimage-extract-and-run'])
            self.assertEqual(clean_env(), {'HOME': '/home/user'})

    def test_manual_switch_has_distinct_approval_and_stable_tag(self):
        self.install.info['channel'] = 'preview'
        self.install.current = order('1.3.0beta2', 1)
        older = replace(self.item, source_tag='release-1.2.4')
        selected = Choice(older, False)
        self.install.list_versions.return_value = VersionList([selected], 'offline')
        self.install.release, self.install.selected = older, selected
        browse = dict(type='versions', refresh=True)
        choose = dict(type='select', id=older.digest)
        for bad in (self.approve, dict(type='switch', id='0'*64), dict(type='switch', id=older.digest, url='bad')):
            refused, _ = self.session(self.started, browse, choose, bad)
            self.assertIsNone(refused.confirmed)
        self.install.prepare.assert_not_called()
        approved, messages = self.session(self.started, browse, choose, dict(type='switch', id=older.digest))
        self.assertEqual([m['type'] for m in messages], ['hello', 'versions', 'ready', 'quit'])
        self.assertEqual(messages[1]['warning'], 'offline')
        self.assertTrue(messages[1]['items'][0]['downgrade'])
        self.assertFalse(messages[2]['prerelease'])
        self.assertTrue(messages[2]['leave_previews'])
        self.assertIsNotNone(approved.confirmed)
        self.assertFalse(self.path.exists())

    def test_normal_install_cannot_downgrade_or_authorize_a_switch(self):
        self.install.current = order('1.3.0beta2', 1)
        for kind in ('install', 'switch'):
            session, messages = self.session(self.started, dict(self.approve, type=kind))
            self.assertIsNone(session.confirmed)
            self.assertEqual(messages[-1]['type'], 'error')
        self.install.prepare.assert_not_called()

    def test_transition_disables_previews_before_launch_and_preserves_schedule(self):
        enabled = dict(self.auto, interval=24, include_prereleases=True)
        with patch.dict(os.environ, XDG_CONFIG_HOME=str(self.home)):
            for manual in (False, True):
                supervisor.save_choices(enabled)
                self.install.info['channel'] = 'preview'
                self.install.release = replace(self.item, source_tag='older') if manual else self.item
                self.install.selected = Choice(self.install.release, False) if manual else None
                def check(install, result):
                    self.assertEqual(result, 'updated')
                    self.assertEqual(supervisor.load_choices()[0], dict(enabled, include_prereleases=False))
                    return 'started'
                with patch('supervisor.launch', side_effect=check) as launch:
                    self.assertEqual(supervisor.restart(self.install), 0)
                    launch.assert_called_once()

    def test_staying_on_same_channel_keeps_preference(self):
        enabled = dict(self.auto, include_prereleases=True)
        with patch.dict(os.environ, XDG_CONFIG_HOME=str(self.home)), patch('supervisor.launch', return_value='started'):
            supervisor.save_choices(enabled)
            for source, tag in (('stable', None), ('stable', 'test'), ('preview', 'test')):
                self.install.info['channel'] = source
                self.install.release = replace(self.item, source_tag=tag)
                self.assertEqual(supervisor.restart(self.install), 0)
                self.assertEqual(supervisor.load_choices()[0], enabled)

    def test_profile_or_swap_failure_keeps_the_previous_channel(self):
        self.install.info['channel'] = 'preview'
        self.install.image = self.home / 'DiskLens.AppImage'
        self.install.image.touch(mode=0o700)
        self.install.original = self.install.image.stat()
        self.install.check_dirs.side_effect = UpdateError('changed')
        enabled = dict(self.auto, include_prereleases=True)
        with (patch.dict(os.environ, XDG_CONFIG_HOME=str(self.home)),
              patch('supervisor.launch') as launch, patch('builtins.print')):
            supervisor.save_choices(enabled)
            with patch('supervisor.write_choices', side_effect=OSError()):
                self.assertEqual(supervisor.restart(self.install), 1)
            self.install.swap.assert_not_called()
            self.assertEqual(supervisor.load_choices()[0], enabled)
            self.install.swap.side_effect = UpdateError('changed')
            self.assertEqual(supervisor.restart(self.install), 1)
            self.assertEqual(supervisor.load_choices()[0], enabled)
            launch.assert_not_called()

    def test_failed_start_does_not_undo_another_windows_edits(self):
        enabled = dict(self.auto, include_prereleases=True)
        newer = dict(self.auto, interval=1)
        self.install.info['channel'] = 'preview'
        def fail_or_recover(install, result):
            if result == 'updated':
                self.assertFalse(supervisor.load_choices()[0]['include_prereleases'])
                supervisor.save_choices(newer)
                return 'failed'
            return 'started'
        with patch.dict(os.environ, XDG_CONFIG_HOME=str(self.home)), patch('supervisor.launch', side_effect=fail_or_recover):
            supervisor.save_choices(enabled)
            self.install.image_fd = os.open(os.devnull, os.O_RDONLY)
            self.assertEqual(supervisor.restart(self.install), 0)
            self.install.restore.assert_called_once()
            self.assertEqual(supervisor.load_choices()[0], newer)

    def test_changed_picker_consent_cancels_the_list(self):
        def change(**kwargs):
            supervisor.save_choices(self.auto)
            return VersionList([Choice(self.item, True)], '')
        self.install.list_versions.side_effect = change
        self.install.choices = {self.item.digest: Choice(self.item, True)}
        session, messages = self.session(self.started, dict(type='versions', refresh=False))
        self.assertEqual(messages[-1], dict(type='preferences_changed', preferences=self.auto))
        self.assertFalse(self.install.choices)
        self.dates.assert_not_called()
        self.assertIsNone(session.confirmed)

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
            report(self.item, 1)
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
