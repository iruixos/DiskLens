"""AppImage entry point. The desktop never receives signing credentials or file operations."""
from __future__ import annotations

from contextlib import contextmanager, nullcontext
import fcntl
import json
import os
from pathlib import Path
import select
import signal
import stat
import subprocess
import sys
import tempfile
import threading
import time

HERE = Path(__file__).resolve().parent
APPDIR = HERE.parents[1]
GUI = APPDIR / 'usr/bin/disklens'
KEY = HERE / 'public.pem'
EXIT_UPDATE = 42

# Run under Python -I so imports cannot come from the working directory.
sys.path.insert(0, str(HERE))
from coordination import Link, preferences
from installation import Installation, clean_env, command, digest, regular
from releases import PICKER_CACHE_SECONDS, UpdateError, publication_dates, require, unique

DEFAULTS = dict(automatic=False, interval=6, include_prereleases=False)


def valid_choices(value):
    return (type(value) is dict and value.keys() == DEFAULTS.keys()
            and type(value['automatic']) is bool and type(value['include_prereleases']) is bool
            and type(value['interval']) is int and value['interval'] in (0, 1, 6, 12, 24))


def config_path():
    root = Path(os.getenv('XDG_CONFIG_HOME', ''))
    if not root.is_absolute():
        root = Path(os.getenv('HOME', '')) / '.config'
    require(root.is_absolute(), 'preferences')
    return root / 'iruixos-disklens-updates.json'


def check_config(root):
    mode = root.lstat()
    require(stat.S_ISDIR(mode.st_mode) and mode.st_uid == os.getuid() and not mode.st_mode & 0o022, 'preferences')


def config_file(path):
    mode = path.lstat()
    require(stat.S_ISREG(mode.st_mode) and mode.st_uid == os.getuid() and mode.st_nlink == 1
            and not mode.st_mode & 0o077 and mode.st_size <= 1024, 'preferences')


def load_choices():
    """Never enroll on a missing, unsafe or malformed file. Visiting the dialog is read-only."""
    try:
        path = config_path()
        check_config(path.parent)
        config_file(path)
        value = json.loads(path.read_bytes(), object_pairs_hook=unique)
        require(valid_choices(value))
        return value, False
    except FileNotFoundError:
        return DEFAULTS.copy(), True
    except (OSError, UpdateError, ValueError, RecursionError):
        return DEFAULTS.copy(), False


@contextmanager
def locked_profile():
    path = config_path()
    path.parent.mkdir(mode=0o700, exist_ok=True)
    check_config(path.parent)
    # The profile is replaced by rename. Lock a stable sibling across the
    # read, merge and replace, independent of the AppImage's own directory.
    fd = os.open(path.with_suffix('.lock'), os.O_RDWR | os.O_CREAT | os.O_NOFOLLOW | os.O_NONBLOCK, 0o600)
    try:
        mode = os.fstat(fd)
        require(stat.S_ISREG(mode.st_mode) and mode.st_uid == os.getuid()
                and mode.st_nlink == 1 and not mode.st_mode & 0o077, 'preferences')
        deadline = time.monotonic() + 1
        while True:
            try:
                fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
                break
            except BlockingIOError:
                require(time.monotonic() < deadline, 'preferences')
                time.sleep(0.01)
        yield path
    finally:
        os.close(fd)


def save_choices(value, previous=None, *, initial=False):
    """Merge edits against the latest profile shared by all copies of the app."""
    require(valid_choices(value) and (previous is None or valid_choices(previous)))
    with locked_profile() as path:
        if previous is not None:
            current, _ = load_choices()
            # Manual only is an explicit decision even when it's also the
            # default shown in a second, still-open first-launch dialog.
            value = {k: value[k] if value[k] != previous[k] or (initial and k == 'automatic')
                     else current[k] for k in current}
        write_choices(path, value)
        return value


def write_choices(path, value):
    """Replace the profile while holding locked_profile and identify our own edit."""
    try:
        config_file(path)
    except FileNotFoundError:
        pass
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as out:
        try:
            out.write((json.dumps(value, sort_keys=True) + '\n').encode())
            out.flush()
            os.fsync(out.fileno())
            saved = os.fstat(out.fileno())
            os.replace(out.name, path)
            return saved
        finally:
            Path(out.name).unlink(missing_ok=True)


def acknowledge(info):
    raw = os.environ.pop('DISKLENS_UPDATE_ACK', '')
    if not raw.isdecimal() or len(raw) > 8 or int(raw) < 3:
        return
    fd = int(raw)
    try:
        if stat.S_ISFIFO(os.fstat(fd).st_mode):
            try:
                os.write(fd, f"{info['version']} {info['revision']}\n".encode())
                return True
            finally:
                os.close(fd)
    except OSError:
        pass


def launch(install, result):
    """Reopen on Ready to scan and wait for a matching GUI startup message."""
    env = clean_env()
    env['DISKLENS_UPDATE_RESULT'] = result
    read, write = os.pipe()
    try:
        env['DISKLENS_UPDATE_ACK'] = str(write)
        try:
            proc = subprocess.Popen(command(install.image), cwd=install.parent, env=env, pass_fds=(write,),
                                    stdin=subprocess.DEVNULL, start_new_session=True)
        except OSError:
            return 'failed'
        finally:
            os.close(write)
        expected = install.release if result == 'updated' else None
        ready = (f"{expected.version} {expected.revision}\n" if expected else
                 f"{install.info['version']} {install.info['revision']}\n").encode()
        if select.select([read], [], [], 40)[0] and os.read(read, 128) == ready:
            return 'started'
        try:
            proc.wait(timeout=2)
            return 'failed'
        except subprocess.TimeoutExpired:
            # A slow application may be waiting for a desktop or a user dialog.
            # Never start a second copy or overwrite an image with a live GUI.
            return 'waiting'
    finally:
        os.close(read)


def preview_target(install):
    # Historical stable downloads also use tag URLs. The picker verifies
    # their channel against the signed Latest release before offering them.
    if install.selected is not None:
        return install.selected.prerelease
    return install.release.source_tag is not None


def leave_previews(install):
    return not preview_target(install) and (install.info['channel'] == 'preview' or install.selected is not None)


def restart(install, link=None):
    saved = None
    try:
        # Another window may have opted out while this desktop was closing.
        # Serialize a preview exchange with that choice across install paths.
        # Linked copies use the shared profile lock and channel check in Link.swap.
        shared = link is not None and link.linked
        preview = not shared and preview_target(install)
        stable = not shared and leave_previews(install)
        with locked_profile() if preview or stable else nullcontext() as path:
            if preview and not load_choices()[0]['include_prereleases']:
                install.check_dirs()
                install.check_original()
                install.finish()  # No exchange took place. End the prepared trial.
                install.discard_preview(install.release)
                raise UpdateError('channel')
            if stable:
                # Persist the opt-out before the stable image becomes visible,
                # including to another launch from the same path.
                previous, _ = load_choices()
                if previous['include_prereleases']:
                    saved = write_choices(path, dict(previous, include_prereleases=False))
            try:
                link.swap(install) if link is not None else install.swap()
            except (OSError, UpdateError, ValueError):
                # A directory sync can fail after exchange. Only restore
                # preview consent if the original is actually back in place.
                if saved is not None and os.path.samestat(install.original, regular(install.image)):
                    write_choices(path, previous)
                raise
        status = launch(install, 'updated')
        if status == 'started':
            try:
                install.finish()
            except OSError:
                # The GUI already acknowledged this exact version. Leave the
                # recorded pair for reconciliation on the next update check.
                print('DiskLens started but could not finalize its update record.', file=sys.stderr)
        elif status == 'failed':
            install.restore()
            if saved is not None:
                try:
                    with locked_profile() as path:
                        # Another running copy may have saved a newer choice.
                        if os.path.samestat(saved, path.lstat()):
                            write_choices(path, previous)
                except (OSError, UpdateError):
                    print('DiskLens restored the AppImage. Please review update preferences.', file=sys.stderr)
            # The restored file is again the original, currently locked inode.
            os.close(install.image_fd)
            return int(launch(install, 'restored') == 'failed')
        return 0
    except (OSError, UpdateError, ValueError) as error:
        print(f'DiskLens could not complete the update ({error}).', file=sys.stderr)
        # Reopen only the positively identified original. A sync error can
        # happen after exchange, so do not assume which name it occupies.
        try:
            install.check_dirs()
            if (os.path.samestat(install.original, regular(install.image))
                    and digest(install.image) == install.old_hash):
                os.close(install.image_fd)
                return int(launch(install, 'unchanged') == 'failed')
        except (OSError, UpdateError):
            pass
        return 1


class PreferencesChanged(Exception):
    """Stop a transfer after the desktop has been sent the new preferences."""


class Session:
    def __init__(self, channel, install, info):
        self.channel = channel
        self.install = install
        self.link = None
        self.info = info
        self.confirmed = None
        self.choices = DEFAULTS.copy()
        self.dates = {}
        self.dates_until = 0

    def send(self, kind, **data):
        os.write(self.channel[1], (json.dumps(dict(type=kind, **data)) + '\n').encode())

    def progress(self, item, received):
        if self.preferences_changed():
            raise PreferencesChanged
        self.send('progress', version=item.version, revision=item.revision, id=item.digest,
                  received=received, total=item.size)

    def version_rows(self, choices, refresh):
        # One optional request per list, never during scheduled checks or installation.
        if choices and (refresh or time.monotonic() >= self.dates_until):
            try:
                self.dates = publication_dates()
            except (UpdateError, OSError):
                # Rate limiting or missing dates must not hide a verified version.
                pass
            self.dates_until = time.monotonic() + PICKER_CACHE_SECONDS
        return [dict(self.describe(choice), published_at=self.dates.get(
                choice.release.source_tag or choice.release.label, '')) for choice in choices]

    def invalidate(self, choices):
        item = self.install.release
        preview = item and preview_target(self.install)
        self.install.release = self.install.selected = None
        self.install.choices.clear()
        if preview and not choices['include_prereleases']:
            try:
                self.install.discard_preview(item)
            except (OSError, UpdateError):
                # The choice still applies if a moved or changed cache cannot be removed.
                pass

    def preferences_changed(self):
        if self.link.linked:
            if self.link.refresh():
                self.share()
                return True
            return False
        latest, _ = load_choices()
        if latest == self.choices:
            return False
        self.choices = latest
        self.invalidate(latest)
        self.send('preferences_changed', preferences=latest)
        return True

    def describe(self, choice):
        item = choice.release
        return dict(version=item.version, revision=item.revision, id=item.digest,
                    prerelease=choice.prerelease, latest=item.source_tag is None,
                    downgrade=item.number < self.install.current)

    def share(self, *, saved=False, conflict=False):
        """Invalidate every offer and picker selection tied to an old generation."""
        self.choices = preferences(self.link.data) if self.link.linked else load_choices()[0]
        self.invalidate(self.choices)
        self.send('coordination', verity=self.link.describe(), preferences=self.choices,
                  saved=saved, conflict=conflict)

    def serve(self):
        try:
            with os.fdopen(self.channel[0], 'rb') as stream:
                started = False
                self.link = Link('DiskLens', self.install)
                for line in self.link.messages(stream):
                    if line is None:
                        changed = self.link.refresh()
                        if started and changed:
                            self.share()
                        continue
                    if len(line) > 4096 or not line.endswith(b'\n'):
                        break
                    msg = json.loads(line, object_pairs_hook=unique)
                    if not isinstance(msg, dict):
                        break
                    kind = msg.get('type')
                    if not started:
                        if (set(msg) != {'type', 'version', 'revision'}
                                or kind != 'started' or msg.get('version') != self.info['version']
                                or type(msg.get('revision')) is not int or msg['revision'] != self.info['revision']):
                            break
                        started = True
                        restarted = acknowledge(self.info)
                        self.choices, first = load_choices() if self.install else (DEFAULTS.copy(), False)
                        if self.link.linked:
                            self.choices, first = preferences(self.link.data), False
                        self.send('hello', supported=self.install is not None, verity=self.link.describe(), revision=self.info['revision'],
                                  preferences=self.choices, first=first,
                                  result=os.environ.get('DISKLENS_UPDATE_RESULT', '') if restarted else '')
                        continue
                    try:
                        require(self.install, 'manual')
                        if self.link.refresh():
                            self.share(conflict=True)
                            continue
                        if kind == 'sync_preferences':
                            try:
                                self.link.save(msg)
                            except (UpdateError, OSError, ValueError, RecursionError):
                                self.link.refresh()
                                self.share(conflict=True)
                            else:
                                self.share(saved=True)
                            continue
                        generation = msg.pop('verity_generation', None)
                        if ((self.link.linked and (type(generation) is not int
                                                  or generation != self.link.data['generation']))
                                or (not self.link.linked and generation is not None)):
                            self.share(conflict=True)
                            continue
                        self.link.validate_request(msg)
                        if (kind == 'preferences' or (first and kind == 'initial_preferences')) and set(msg) == {'type', 'preferences'}:
                            require(not self.link.linked, 'sync')
                            value = msg.get('preferences')
                            try:
                                value = save_choices(value, self.choices, initial=kind == 'initial_preferences')
                            except (OSError, ValueError, UpdateError):
                                self.send('preferences_error')
                                continue
                            if self.choices['include_prereleases'] != value['include_prereleases']:
                                self.invalidate(value)
                            self.choices = value
                            first = False
                            self.send('saved', preferences=value)
                        elif kind == 'versions' and set(msg) == {'type', 'refresh'}:
                            if self.preferences_changed():
                                continue
                            require(type(msg['refresh']) is bool)
                            choices = self.install.list_versions(
                                include_prereleases=self.choices['include_prereleases'], refresh=msg['refresh'])
                            if self.preferences_changed():
                                continue
                            rows = self.version_rows(choices, msg['refresh'])
                            if not self.preferences_changed():
                                self.send('versions', warning=choices.warning, items=rows)
                        elif kind == 'select' and set(msg) == {'type', 'id'}:
                            if self.preferences_changed():
                                continue
                            require(type(msg['id']) is str, 'selection')
                            self.install.select(msg['id'], self.progress,
                                                include_prereleases=self.choices['include_prereleases'])
                            if not self.preferences_changed():
                                self.send('ready', selected=True, leave_previews=leave_previews(self.install),
                                          **self.describe(self.install.selected))
                        elif kind == 'check' and set(msg) == {'type', 'automatic'}:
                            # A second copy may have disabled an automatic check.
                            if self.preferences_changed():
                                continue
                            require(type(msg.get('automatic')) is bool
                                    and (not msg['automatic'] or self.choices['automatic']), 'preferences')
                            previews = self.choices['include_prereleases']
                            self.send('checking')
                            release = self.install.check(self.progress, include_prereleases=previews)
                            if self.preferences_changed():
                                continue
                            if release:
                                self.send('ready', version=release.version, revision=release.revision,
                                          prerelease=release.source_tag is not None, id=release.digest,
                                          leave_previews=leave_previews(self.install))
                            else:
                                self.send('current')
                        elif kind in ('install', 'switch'):
                            if self.preferences_changed():
                                continue
                            item = self.install.release
                            require(item and set(msg) == {'type', 'id'} and msg.get('id') == item.digest, 'changed')
                            # The automatic-update handshake cannot approve a downgrade.
                            require((kind == 'switch') == (self.install.selected is not None), 'selection')
                            require(kind == 'switch' or item.number > self.install.current, 'downgrade')
                            choices = self.choices if self.link.linked else load_choices()[0]
                            require(not preview_target(self.install) or choices['include_prereleases'], 'channel')
                            if self.link.refresh():
                                self.share(conflict=True)
                                continue
                            self.install.prepare()
                            self.confirmed = time.monotonic()
                            self.send('quit', id=item.digest)
                            return
                        else:
                            self.send('error', code='invalid')
                    except PreferencesChanged:
                        continue
                    except UpdateError as exc:
                        self.send('versions' if kind == 'versions' else 'error', code=str(exc))
                    except (ValueError, OSError, TypeError, RecursionError) as exc:
                        print(f'DiskLens update error ({type(exc).__name__}).', file=sys.stderr)
                        self.send('versions' if kind == 'versions' else 'error', code='storage')
        except (ValueError, UpdateError, OSError, RecursionError):
            pass
        finally:
            os.close(self.channel[1])


def main():
    os.umask(0o077)
    info = json.loads((HERE / 'build.json').read_bytes())
    install = None
    try:
        require(Path(os.environ['APPDIR']).resolve() == APPDIR, 'manual')
        require(APPDIR.name.startswith(('.mount_', 'appimage_extracted_')), 'manual')
        install = Installation(Path(os.environ['APPIMAGE']), info, KEY)
    except UpdateError as exc:
        # An exclusive image lock spans the old GUI's shutdown and exchange.
        # Don't race that handoff by starting another primary in the middle.
        if str(exc) == 'busy':
            return 0
    except (KeyError, ValueError, OSError):
        pass  # Use manual updates for read-only installations.
    from_gui, send = os.pipe()
    receive, to_gui = os.pipe()
    session = Session((from_gui, to_gui), install, info)
    env = dict(os.environ, DISKLENS_UPDATE_FD=f'{receive},{send}', LD_LIBRARY_PATH=str(APPDIR / 'usr/lib'))
    for name in ('DISKLENS_UPDATE_ACK', 'DISKLENS_UPDATE_RESULT'):
        env.pop(name, None)
    proc = subprocess.Popen([GUI, *sys.argv[1:]], env=env, pass_fds=(receive, send))
    os.close(receive)
    os.close(send)
    for sig in (signal.SIGTERM, signal.SIGINT, signal.SIGHUP):
        signal.signal(sig, lambda number, frame: proc.send_signal(number))
    # Network waits cannot hold a normal quit open. Only the installer handshake
    # can request a swap, and the child must also return the reserved exit code.
    worker = threading.Thread(target=session.serve, daemon=True)
    worker.start()
    result = proc.wait()
    if (result == EXIT_UPDATE and session.confirmed is not None
            and time.monotonic() - session.confirmed < 60):
        worker.join(timeout=1)
        return restart(install, session.link)
    return result if result >= 0 else 128 - result


if __name__ == '__main__':
    sys.exit(main())
