"""Build a Type 2 AppImage and record the bundled package versions."""
# Adapted from iruixos LinkWatch. See assets/LICENSE-iruixos.txt (MIT).
from __future__ import annotations

import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
from tempfile import TemporaryDirectory
from urllib.parse import quote


# Pinned to the build whose component license notices accompany this script.
RUNTIME_SHA256 = '617aa77314d57c8b8e4fae9c3f0b35af7b30d5529cb69e98f64f92510ed98a46'
RUNTIME_COMMIT = 'fedfad5'


def _output(*args) -> str:
    return subprocess.check_output(args, text=True, env={**os.environ, 'LC_ALL': 'C'})


def _elf_files(appdir: Path):
    for path in (appdir / 'usr').rglob('*'):
        if path.is_symlink() or not path.is_file():
            continue
        with path.open('rb') as source:
            if source.read(4) == b'\x7fELF':
                yield path


def _x86_requirement(appdir: Path) -> int:
    # A generic package name can still contain binaries compiled for v2/v3.
    # Only a *needed* note mandates a CPU tier. Libraries with optional
    # dispatch paths can also advertise higher tiers under "ISA used".
    binaries = [Path(__file__).with_name('portable-runtime-x86_64'), *_elf_files(appdir)]
    tier = 1
    for start in range(0, len(binaries), 64):
        notes = _output('readelf', '--wide', '--notes', *binaries[start:start + 64])
        for row in notes.splitlines():
            _, marker, needed = row.partition("x86 ISA needed:")
            if marker:
                for value in re.findall(r'x86-64-v(\d+)', needed.partition(';')[0]):
                    tier = max(tier, int(value))
    return tier


def _glibc_requirement(appdir: Path) -> tuple[str, list[str]]:
    binaries = list(_elf_files(appdir))
    versions = {}
    for start in range(0, len(binaries), 64):
        chunk = binaries[start:start + 64]
        current = chunk[0]
        rows = _output('readelf', '--wide', '--version-info', *chunk)
        for line in rows.splitlines():
            if line.startswith('File: '):
                current = Path(line[6:])
            match = re.search(r'Name: GLIBC_(2(?:\.\d+)+)\s+Flags:', line)
            if match:
                version = tuple(map(int, match[1].split('.')))
                versions.setdefault(version, set()).add(str(current.relative_to(appdir)))
    if not versions:
        raise ValueError('Bundled files have no glibc version requirements to report')
    return '.'.join(map(str, max(versions))), sorted(versions[max(versions)])


def _arch_packages(sources, licenses, manifest):
    packages = set()
    for start in range(0, len(sources), 128):
        packages.update(_output('pacman', '-Qqo', '--', *sources[start:start + 128]).splitlines())
    spdx = licenses / 'spdx'
    spdx.mkdir(parents=True, exist_ok=True)
    baseline = 1
    for desc in sorted(Path('/var/lib/pacman/local').glob('*/desc')):
        fields = {}
        for block in desc.read_text().strip().split('\n\n'):
            key, *values = block.splitlines()
            fields[key.strip('%')] = values
        name = fields['NAME'][0]
        if name not in packages:
            continue
        packages.remove(name)
        arch = fields['ARCH'][0]
        tier = re.fullmatch(r'any|x86_64(?:_v([234]))?', arch)
        if not tier:
            raise ValueError(f'Unsupported package architecture: {name} ({arch})')
        baseline = max(baseline, int(tier[1] or 1))
        base = fields.get('BASE', [name])[0]
        identifiers = fields.get('LICENSE', [])
        manifest.append('\t'.join([name, fields['VERSION'][0], arch, base,
                                   fields.get('URL', [''])[0], ' '.join(identifiers),
                                   fields['VERSION'][0], '']))
        for pkg in {name, base}:
            notice_dir = Path('/usr/share/licenses') / pkg
            if notice_dir.is_dir():
                shutil.copytree(notice_dir, licenses / pkg, dirs_exist_ok=True)
        for identifier in identifiers:
            standard = Path('/usr/share/licenses/spdx') / (identifier + '.txt')
            if standard.is_file():
                shutil.copy2(standard, spdx / standard.name)
    if packages:
        raise ValueError('Missing local package metadata: ' + ', '.join(sorted(packages)))
    return baseline


def _debian_packages(sources, licenses, manifest, docs=Path('/usr/share/doc')):
    owners = set()
    remaining = set(sources)
    for line in _output('dpkg-query', '-S', '--', *sources).splitlines():
        owner, _, file = line.partition(': ')
        if not re.fullmatch(r'[\w+.-]+(?::amd64)?', owner) or Path(file) not in remaining:
            raise ValueError('Ambiguous package owner: ' + line)
        remaining.remove(Path(file))
        owners.add(owner)
    if remaining:
        raise ValueError(f'Unowned libraries: {remaining}')
    fmt = r'${binary:Package}\t${Version}\t${Architecture}\t${source:Package}\t${Homepage}\t${source:Version}\n'
    for row in _output('dpkg-query', '-W', '-f=' + fmt, '--', *sorted(owners)).splitlines():
        owner, version, arch, base, url, source_version = row.split('\t')
        if not source_version or not base or arch not in ('amd64', 'all'):
            raise ValueError(f'Unsupported package architecture: {owner} ({arch})')
        owners.remove(owner)
        name = owner.split(':')[0]
        target = licenses / name
        target.mkdir(parents=True, exist_ok=True)
        shutil.copy2(docs / name / 'copyright', target / 'copyright')
        # Binary-only rebuilds can have a +bN suffix absent from the source.
        snapshot = f'https://snapshot.debian.org/package/{quote(base)}/{quote(source_version)}/'
        manifest.append('\t'.join([name, version, arch, base, url, f'See {name}/copyright',
                                   source_version, snapshot]))
    if owners:
        raise ValueError(f'Missing package metadata: {owners}')
    shutil.copytree(docs.parent / 'common-licenses', licenses / 'common-licenses', dirs_exist_ok=True)
    return 1


def write_notices(appdir: Path, inputs: set[Path]) -> tuple[int, str]:
    """Inventory installed packages supplying files; return CPU tier and glibc floor."""
    sources = sorted(path for path in inputs if path.is_file())
    if len(sources) != len(inputs) or not sources:
        raise ValueError('Expected package-owned source files for the AppImage inventory')
    licenses = appdir / 'usr/share/licenses'
    manifest = ['Package\tVersion\tArchitecture\tPackage base\tUpstream URL\tLicense identifiers\tSource version\tSource URL']
    if Path('/var/lib/pacman/local').is_dir() and shutil.which('pacman'):
        baseline = _arch_packages(sources, licenses, manifest)
    elif shutil.which('dpkg-query'):
        baseline = _debian_packages(sources, licenses, manifest)
    else:
        raise ValueError('Expected pacman or dpkg-query to inventory the bundled files')
    docs = appdir / 'usr/share/doc/disklens'
    docs.mkdir(parents=True, exist_ok=True)
    (docs / 'PORTABLE-PACKAGES.tsv').write_text('\n'.join(manifest) + '\n')
    glibc, limiting = _glibc_requirement(appdir)
    isa = _x86_requirement(appdir)
    (docs / 'APPIMAGE-BUILD.txt').write_text(
        f'Minimum glibc symbol version: {glibc}\nMaximum x86-64 package tier: v{baseline}\n'
        f'Highest required x86-64 ELF ISA note (baseline if absent): v{isa}\n'
        f'Files requiring GLIBC_{glibc}: {", ".join(limiting)}\n'
        f'Type 2 runtime: https://github.com/AppImage/type2-runtime/commit/{RUNTIME_COMMIT}\n'
        f'Runtime SHA256: {RUNTIME_SHA256}\n')
    return max(baseline, isa), glibc


def build_image(appdir: Path, runtime: Path, output: Path, marker: bytes) -> None:
    """Append a SquashFS filesystem to the pinned x86-64 runtime and set its digest."""
    runtime = runtime.resolve()
    with runtime.open('rb') as stream:
        if hashlib.file_digest(stream, 'sha256').hexdigest() != RUNTIME_SHA256:
            raise ValueError(f'Expected standalone AppImage runtime {RUNTIME_COMMIT} ({RUNTIME_SHA256})')
    headers = _output('readelf', '--wide', '--section-headers', runtime)
    section = re.search(r'\s\.digest_md5\s+PROGBITS\s+[0-9a-f]+\s+([0-9a-f]+)\s+000010\s', headers)
    if not section:
        raise ValueError('Runtime has no 16-byte AppImage digest section')
    digest_offset = int(section[1], 16)
    shutil.copytree(Path(__file__).with_name('runtime-licenses'), appdir / 'usr/share/licenses/AppImage-runtime',
                    dirs_exist_ok=True)
    output.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=output.parent, prefix='.disklens-appimage-') as staging:
        payload = Path(staging) / 'payload.squashfs'
        binary = Path(staging) / output.name
        subprocess.run(['mksquashfs', appdir, payload, '-noappend', '-no-xattrs', '-all-root',
                        '-no-progress', '-comp', 'zstd', '-processors', '2'], check=True)
        with binary.open('w+b') as image:
            for part in (runtime, payload):
                with part.open('rb') as stream:
                    shutil.copyfileobj(stream, image)
            # Cover the version, edition and public key marker with both digests.
            image.write(marker)
            image.seek(0)
            digest = hashlib.file_digest(image, 'md5').digest()
            image.seek(digest_offset)
            image.write(digest)
        binary.chmod(0o755)
        binary.replace(output)
