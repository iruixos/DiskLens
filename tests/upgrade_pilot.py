"""Exercise GUI upgrades on disposable DiskLens AppImages, with no network or service.

Only the temporary source copy contains the GUI driver and fixture transport.
No production build supports test feeds. Run as an ordinary desktop user.
"""
import argparse
import base64
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import secrets
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / 'packaging/updater'))
import releases
from package import build_version
VERSION, REVISION = build_version()
PREVIEW = VERSION if releases.channel_for(VERSION) == 'preview' else VERSION + 'rc1'
STABLE = '.'.join(map(str, releases.order(VERSION, REVISION)[:3]))
# Rehearse the actual previous stage, including beta → rc and rc → final.
# Only the labels come from the changelog. All images are disposable builds.
sections = re.split(r'^## (\S+)$', (ROOT / 'CHANGELOG.md').read_text(), flags=re.MULTILINE)
history = dict(zip(sections[1::2], sections[2::2]))


def revision_for(version):
    if version == VERSION:
        return REVISION
    revisions = re.findall(r'^\*\*Revision (\d+)\*\*', history.get(version, ''), re.MULTILINE)
    return max(map(int, revisions), default=1)


BASE = max((v for v in history if releases.VERSION.fullmatch(v)
            and releases.order(v, 1) < releases.order(PREVIEW, 1)),
           key=lambda v: releases.order(v, 1), default='0.0.0')
PRIOR = max((v for v in history if releases.VERSION.fullmatch(v) and releases.channel_for(v) == 'stable'
             and releases.order(v, 1) < releases.order(PREVIEW, 1)),
            key=lambda v: releases.order(v, 1), default='0.0.0')

# Exercise the normal HTTPS redirect and bounded response path, replacing only
# the connection at its network boundary with a local HTTP response.
TRANSPORT = r'''
import io
class FixtureConnection:
    def __init__(self, host, **kwargs):
        self.host = host

    def request(self, method, path, headers):
        assert method == 'GET' and 'Authorization' not in headers
        self.path = path
        with (Path.home() / 'requests').open('a') as log:
            print(self.host, path, file=log)

    def getresponse(self):
        failures = Path.home() / 'offline'
        if failures.exists() and int(failures.read_text()) >= len((Path.home() / 'requests').read_text().splitlines()):
            raise ConnectionError('no route to host')
        name = self.path.split('/')[-1]
        stable = Path.home() / 'release'
        preview = Path.home() / 'preview'
        # The feed and Latest routes are independent of the signed labels.
        root = '/iruixos/DiskLens/releases'
        content, location = None, None
        if self.host == 'api.github.com':
            assert self.path == '/repos' + root + '?per_page=30'
            content = json.dumps([dict(tag_name=(folder / 'github-tag').read_text(),
                                       published_at=f'2026-12-{day}T12:34:56Z', draft=False)
                                  for folder, day in ((stable, 18), (preview, 19)) if folder.exists()]).encode()
        elif self.host == 'github.com':
            if self.path == root + '.atom' and (Path.home() / "releases.atom").exists():
                content = (Path.home() / 'releases.atom').read_bytes()
            elif self.path == root + '/latest/download/' + name and stable.exists():
                location = 'https://github.com' + root + '/download/' + (stable / 'github-tag').read_text() + '/' + name
            else:
                for folder in (stable, preview):
                    if folder.exists() and self.path == root + '/download/' + (folder / 'github-tag').read_text() + '/' + name:
                        if (folder / name).is_file():
                            location = 'https://release-assets.githubusercontent.com/' + folder.name + '/' + name
                        break
        else:
            assert self.host == 'release-assets.githubusercontent.com'
            content = (Path.home() / self.path.lstrip('/')).read_bytes()
        if (self.host == 'api.github.com' and (Path.home() / 'rate-limit').exists()) or (Path.home() / 'throttled').exists():
            data = b'HTTP/1.1 429 Too Many Requests\r\nContent-Length: 0\r\n\r\n'
        elif content is None:
            status = '302 Found\r\nLocation: ' + location if location else '404 Not Found'
            data = f'HTTP/1.1 {status}\r\nContent-Length: 0\r\n\r\n'.encode()
        else:
            data = f'HTTP/1.1 200 OK\r\nContent-Length: {len(content)}\r\n\r\n'.encode() + content
        self.makefile = lambda mode: io.BytesIO(data)
        result = http.client.HTTPResponse(self)
        result.begin()
        if content and name.endswith('.AppImage'):
            # Give the offscreen event loop a chance to paint an intermediate chunk.
            read = result.read1
            def paced(size):
                # Hold one real byte boundary long enough to show progress, even
                # with the production updater's 200 ms reporting interval.
                received = len(content) - result.length
                mark = (len(content)*29 + 99)//100
                if received < mark:
                    size = min(size, mark - received)
                    if received and size == mark - received:
                        time.sleep(.22)
                elif received == mark:
                    time.sleep(.3)
                    if (Path.home() / 'interrupt').exists():
                        raise TimeoutError
                return read(size)
            result.read1 = paced
        return result

    def close(self):
        pass
http.client.HTTPSConnection = FixtureConnection
'''


def run(*args, **kwargs):
    return subprocess.run(args, check=True, **kwargs)


def prepare(work):
    src = work / 'disklens'
    for name in ('packaging', 'src', 'assets'):
        shutil.copytree(ROOT / name, src / name, ignore=shutil.ignore_patterns('__pycache__'))
    for name in ('Makefile', 'package.py', 'sign_updates.py', 'CHANGELOG.md', 'tests/update_driver.cpp'):
        (src / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(ROOT / name, src / name)
    main = src / 'src/main.cpp'
    content = main.read_text().replace('int main(int argc', '#include "../tests/update_driver.cpp"\nint main(int argc')
    content = content.replace('    window.startUpdates();',
                              '    if (qEnvironmentVariable("PILOT_FAIL")==lens::version) return 9;\n'
                              '    window.startUpdates();\n    driveUpdates(window);')
    main.write_text(content)
    with (src / 'packaging/updater/releases.py').open('a') as stream:
        stream.write(TRANSPORT)
    phrase = work / 'password'
    phrase.write_text(secrets.token_hex(32))
    phrase.chmod(0o600)
    key = work / 'test.key'
    run('openssl', 'genpkey', '-algorithm', 'ED25519', '-aes-256-cbc', '-pass', f'file:{phrase}', '-out', key)
    key.chmod(0o600)
    run('openssl', 'pkey', '-in', key, '-passin', f'file:{phrase}', '-pubout',
        '-out', src / 'packaging/updater/public.pem')
    return src


def make_release(src, version):
    revision = revision_for(version)
    tag = releases.release_label(version, revision)
    print('Building disposable image', tag, flush=True)
    header = src / 'src/window.hpp'
    header.write_text((ROOT / 'src/window.hpp').read_text()
                      .replace(f'version="{VERSION}"', f'version="{version}"')
                      .replace(f'packageRevision={REVISION}', f'packageRevision={revision}'))
    if version == VERSION:
        shutil.copy2(ROOT / 'CHANGELOG.md', src / 'CHANGELOG.md')
    else:
        (src / 'CHANGELOG.md').write_text(f'# Pilot\n\n## {version}\n\n' +
                                          '- This is a temporary pilot build.\n' * 45)
    run('make', '-s', '-j7', 'build/disklens', cwd=src)
    # Use host Qt to keep test images small. All launch and update code is real.
    out = src / 'dist' / version
    out.mkdir(parents=True)
    image = out / f'DiskLens-{version}-x86_64{releases.suffix(revision)}.AppImage'
    app = src / 'AppDir'
    (app / 'usr/bin').mkdir(parents=True, exist_ok=True)
    shutil.copy2(src / 'build/disklens', app / 'usr/bin/disklens')
    shutil.copy2(src / 'packaging/appimage/AppRun', app / 'AppRun')
    run(sys.executable, '-B', '-c',
        'import sys; from pathlib import Path; sys.path.insert(0, "packaging/appimage"); '
        'from build import stage_updates, identity, build_image, RUNTIME; '
        'app=Path("AppDir"); info=stage_updates(app,"x86_64"); '
        'build_image(app,RUNTIME,Path(sys.argv[1]),identity(info))', image, cwd=src, stdout=subprocess.DEVNULL)
    run(sys.executable, '-B', 'sign_updates.py', 'create', '--key', src.parent / 'test.key',
        '--passphrase-file', src.parent / 'password', '--out', out, image, cwd=src, stdout=subprocess.DEVNULL)
    run(sys.executable, '-B', 'sign_updates.py', 'verify', '--out', out, image, cwd=src, stdout=subprocess.DEVNULL)
    signed = json.loads((out / 'updates-v1.json').read_bytes())
    assert signed['tag'] == tag and signed['targets'][0]['revision'] == revision
    return image


def exercise(work, images, screenshots, fuse):
    home = work / 'test home'
    home.mkdir(mode=0o700)
    runtime = home / 'run'
    runtime.mkdir(mode=0o700)
    apps = home / 'My Apps'
    apps.mkdir()
    image = apps / 'My copy – DiskLens.AppImage'
    profile = home / '.config/iruixos-disklens-updates.json'
    requests = home / 'requests'
    env = dict(HOME=str(home), TMPDIR=str(runtime), XDG_RUNTIME_DIR=str(runtime), PATH='/usr/bin:/bin',
               LANG='C.UTF-8', TZ='UTC', QT_QPA_PLATFORM='offscreen', QT_SCALE_FACTOR='1.25',
               DBUS_SESSION_BUS_ADDRESS='unix:path=/no-test-bus', DBUS_SYSTEM_BUS_ADDRESS='unix:path=/no-test-bus')
    if screenshots:
        screenshots.mkdir(parents=True, exist_ok=True)
        env['PILOT_SHOTS'] = 'yes'
    args = [] if fuse else ['--appimage-extract-and-run']

    def scenario(action, expect, version='', **opts):
        requests.write_text('')
        print('Checking', action, version, flush=True)
        test = dict(env, PILOT_ACTION=action, PILOT_EXPECT=version, PILOT_REVISION=str(revision_for(version)),
                    PILOT_LONG=str(int(version != VERSION)), **opts)
        proc = subprocess.run([image, *args], cwd=home, env=test, timeout=62, capture_output=True)
        trace = []
        for row in proc.stdout.splitlines():
            if row.startswith(b'PNG ') and screenshots:
                _, key, payload = row.split(b' ')
                assert key in (b'update-choice', b'update-ready', b'update-installed', b'update-settings',
                               b'update-progress', b'update-versions', b'update-groups', b'update-downgrade',
                               b'update-footer', b'update-footer-compact', b'update-footer-downgrade', b'update-offline')
                if version in ('', VERSION) or key in (b'update-versions', b'update-groups', b'update-downgrade',
                                                        b'update-footer-downgrade'):
                    (screenshots / (key.decode() + '.png')).write_bytes(base64.b64decode(payload))
            else:
                trace.append(row.decode(errors='replace'))
        log = requests.read_text()
        assert proc.returncode == 0 and any(line.startswith(expect) for line in trace), (
            action, proc.returncode, trace, log, proc.stderr.decode(errors='replace')[-1600:])
        return log

    def publish(version, name='release', preview_tag='preview-without-a-version'):
        folder = home / name
        shutil.copytree(images[version].parent, folder, dirs_exist_ok=True)
        tag = releases.release_label(version, revision_for(version)) if name == 'release' else preview_tag
        (folder / 'github-tag').write_text(tag)
        if name != 'release':
            (home / 'releases.atom').write_text(
                '<feed xmlns="http://www.w3.org/2005/Atom"><entry>'
                f'<link href="https://github.com/iruixos/DiskLens/releases/tag/{tag}"/></entry></feed>')

    def install(version):
        # The FUSE runtime may still be unmounting an inode after its GUI exits.
        # Never truncate a live executable, even when resetting a test fixture.
        scratch = apps / 'fresh.AppImage'
        shutil.copy2(images[version], scratch)
        scratch.replace(image)
        return sha256(image.read_bytes()).digest()

    def choices(auto=True, early=False, interval=6):
        profile.write_text(json.dumps(dict(automatic=auto, interval=interval, include_prereleases=early)))
        profile.chmod(0o600)

    def same(digest):
        assert sha256(image.read_bytes()).digest() == digest

    # Check the actual executable, dialog and launcher without an existing release.
    original = install(VERSION)
    run(image, *args, '--check-compatibility', env=env, cwd=home, stdout=subprocess.DEVNULL)
    assert not profile.exists() and not requests.exists()
    assert not scenario('choose', 'CHOICE')
    assert not json.loads(profile.read_text())['automatic']
    assert not scenario('idle', 'QUIET')
    shared = home / '.local/state/org.iruixos.verity/coordination-v1/disklens.json'
    shared.parent.mkdir(mode=0o700, parents=True)
    initial = dict(schema=1, app='DiskLens', linked=True, generation=1, holds=[],
                   automatic=True, interval=12, include_prereleases=False, pause_until=0)
    shared.write_text(json.dumps(initial))
    shared.chmod(0o600)
    saved = profile.read_bytes()
    assert not scenario('linked', 'SHARED')
    value = json.loads(shared.read_text())
    assert value['generation'] == 4 and value['include_prereleases'] and value['pause_until'] > 1
    assert value['holds'] == [sha256(os.fsencode(image)).hexdigest()]
    assert profile.read_bytes() == saved
    shared.unlink()
    assert 'releases/latest/download/updates-v1.json' in scenario('missing', 'HANDLED')
    assert not list(apps.glob('.disklens-*'))
    profile.unlink()
    assert '/latest/download/updates-v1.json' in scenario('enroll', 'CHOICE')
    assert json.loads(profile.read_text()) == dict(automatic=True, interval=12, include_prereleases=True)
    for action, failures, attempts in [('offline', 4, 4), ('recover', 1, 2), ('disable', 1, 1),
                                       ('startup-only', 1, 1), ('manual-retry', 1, 2)]:
        choices(interval=0 if action == 'startup-only' else 6)
        # Each attempt requests a manifest and a signature together. An
        # offline check retries that pair once before returning to the GUI.
        (home / 'offline').write_text(str(failures * 4))
        log = scenario(action, 'OFFLINE')
        for leaf in ('updates-v1.json', 'updates-v1.json.sig'):
            assert log.count('/latest/download/' + leaf + '\n') == attempts + failures, log
        assert json.loads(profile.read_text())['automatic'] == (action != 'disable')
        assert not list(apps.glob('.disklens-*'))
        same(original)
    choices(auto=False)
    (home / 'offline').write_text('4')
    assert scenario('manual-offline', 'HANDLED').count('/latest/download/updates-v1.json\n') == 2
    (home / 'offline').unlink()
    choices()
    (home / 'throttled').touch()
    assert scenario('throttled', 'HANDLED').count('/latest/download/updates-v1.json\n') == 1
    (home / 'throttled').unlink()
    choices()
    log = scenario('schedule', 'SCHEDULE')
    assert log.count('/latest/download/updates-v1.json\n') == 2 and '.atom' not in log, log
    assert not json.loads(profile.read_text())['automatic']
    same(original)
    image.chmod(0o555)
    assert not scenario('manual', 'MANUAL')
    image.chmod(0o755)

    original = install(BASE)
    publish(PREVIEW, 'preview')
    choices(early=True)
    (home / 'interrupt').touch()
    log = scenario('interrupted', 'INTERRUPTED', PREVIEW)
    assert '.AppImage' in log and 'api.github.com' not in log
    assert not list(apps.glob('.disklens-*/partial')) and not list(apps.glob('.disklens-*/pending'))
    same(original)
    (home / 'interrupt').unlink()
    log = scenario('defer', 'LATER', PREVIEW)
    assert 'api.github.com' not in log
    assert '/releases.atom' in log and '/download/preview-without-a-version/' in log
    pending, = apps.glob('.disklens-*/pending')
    assert sha256(pending.read_bytes()).digest() == sha256(images[PREVIEW].read_bytes()).digest()
    same(original)
    log = scenario('optout', 'OPTED OUT', PREVIEW)
    assert '.AppImage' not in log and not json.loads(profile.read_text())['include_prereleases']
    assert not pending.exists()  # Only the verified, now-revoked preview is removed.
    same(original)
    # Exercise both an arbitrary discovered tag and the actual release label.
    tag = releases.release_label(PREVIEW, revision_for(PREVIEW))
    publish(PREVIEW, 'preview', tag)
    choices(early=True)
    log = scenario('install', 'UPDATED', PREVIEW)
    assert 'api.github.com' not in log
    assert f'/download/{tag}/' in log and '.AppImage' in log
    same(sha256(images[PREVIEW].read_bytes()).digest())
    choices(False)
    assert not scenario('idle', 'QUIET')  # success notice appears once

    # Only a verified, explicitly confirmed choice can go back to stable.
    # Use a different installed path, preserving the automatic-update trial below.
    upgraded = image
    image = apps / 'Return to stable.AppImage'
    original = install(PREVIEW)
    publish(PRIOR)
    extra = BASE if BASE != PRIOR else ''
    if extra:
        publish(extra, 'preview', releases.release_label(extra, revision_for(extra)))
    choices(False)
    (home / 'rate-limit').touch()
    log = scenario('pick-back', 'UNCHANGED', PRIOR)
    assert '.AppImage' not in log and log.count('api.github.com') == 1
    same(original)
    choices(early=True)
    log = scenario('pick-later', 'DEFERRED', PRIOR, PILOT_OTHER=extra)
    assert log.count('api.github.com') == 2  # open, Refresh, then cached on reopening
    assert '/releases.atom' in log and '.AppImage' in log
    assert json.loads(profile.read_text())['include_prereleases']
    same(original)
    (home / 'rate-limit').unlink()
    log = scenario('pick-stable', 'UPDATED', PRIOR, PILOT_OTHER=extra)
    assert '.AppImage' not in log and '/releases.atom' in log
    same(sha256(images[PRIOR].read_bytes()).digest())
    assert json.loads(profile.read_text()) == dict(automatic=True, interval=6, include_prereleases=False)
    log = scenario('schedule', 'SCHEDULE', PILOT_SHOTS='')
    assert '.atom' not in log and '.AppImage' not in log
    image = upgraded
    choices(False)

    # Stable uses GitHub Latest. A bad signature cannot produce an executable.
    publish(STABLE)
    signature = home / 'release/updates-v1.json.sig'
    proof = signature.read_bytes()
    signature.write_bytes(bytes(64))
    log = scenario('invalid', 'HANDLED')
    assert '.atom' not in log and '.AppImage' not in log
    signature.write_bytes(proof)
    choices()
    log = scenario('blocked', 'LATER', STABLE)
    stable_tag = releases.release_label(STABLE, revision_for(STABLE))
    assert f'/download/{stable_tag}/' in log and '.atom' not in log
    scenario('minimized', 'LATER', STABLE)
    before = sha256(image.read_bytes()).digest()
    choices(early=True)
    scenario('rollback', 'RESTORED', STABLE, PILOT_FAIL=STABLE)
    same(before)
    assert json.loads(profile.read_text())['include_prereleases']
    choices(False)
    scenario('quarantine', 'HANDLED')
    same(before)
    # Independent copies can upgrade directly or from the last preview.
    # A preview installation can follow Latest with pre-releases switched off.
    for start in dict.fromkeys((PRIOR, BASE, PREVIEW)):
        image = apps / f'Copy from {start}'
        original = install(start)
        if start == PREVIEW:
            choices(False)
            log = scenario('defer', 'LATER', STABLE)
            assert f'/download/{stable_tag}/' in log and '.atom' not in log
            same(original)
        choices(early=start == PREVIEW)
        log = scenario('install', 'UPDATED', STABLE)
        assert '/latest/download/updates-v1.json' in log and '.atom' not in log
        if start == PREVIEW:
            assert '.AppImage' not in log  # reuse the verified stable download
            assert json.loads(profile.read_text()) == dict(automatic=True, interval=6, include_prereleases=False)
        same(sha256(images[STABLE].read_bytes()).digest())
        choices(False)
        assert not scenario('idle', 'QUIET')
        same(sha256(images[STABLE].read_bytes()).digest())
    assert not list(apps.glob('.disklens-*/partial'))
    print("AppImage consent, schedules, picker, downgrade, stable opt-out, restart, rollback and quarantine passed.")


if __name__ == '__main__':
    if not __debug__ or os.getuid() == 0:
        raise SystemExit('Run as a regular user with Python assertions enabled')
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--screenshots', type=Path)
    parser.add_argument('--fuse', action='store_true', help='Run via FUSE instead of extract-and-run')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='disklens-pilot-') as tmp:
        work = Path(tmp)
        src = prepare(work)
        images = {v: make_release(src, v) for v in dict.fromkeys((BASE, PREVIEW, STABLE, PRIOR))}
        exercise(work, images, args.screenshots, args.fuse)
