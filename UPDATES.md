# Publishing DiskLens AppImage updates

**DiskLens 1.1.1** is a stable release with packaging revision 1. The [release description](RELEASE_NOTES.md) includes the versioned header. Keep all previous releases unchanged.

The desktop checks [iruixos/DiskLens](https://github.com/iruixos/DiskLens). It needs a published release with signed assets. A missing release leaves the running copy alone.

## Startup and connection failures

The first launch asks permission. With automatic checks enabled, the desktop queues the check immediately after the AppImage launcher confirms its settings. The launcher makes the network requests in the background. DiskLens does not contact a separate service to test connectivity.

Startup, scheduled and manual update checks fetch the Latest manifest and its signature together. When a preview search is needed, DiskLens checks up to three release tags at a time. It compares the signed versions in feed order even when replies arrive out of order. It requests one AppImage only after choosing and verifying a compatible update. Connections can be reused for the same host within that check and download. Each new check starts with fresh metadata.

If an automatic check or download cannot reach GitHub, the desktop schedules up to three retries while running, waiting 1, 5 and 15 minutes after successive failures. This applies only to periodic schedules. Manual checks, version switches and **Only on startup** are single checks. A metadata request can make a second attempt within a check. Rate limits, missing assets and verification errors do not start this retry schedule.

Click the installed version to see the [retry time](docs/update-offline.png) or try immediately. Disabling automatic checks cancels queued retries. A successful check or the end of the retry sequence restores the configured interval. An interrupted download is discarded. The next check starts again with the signed metadata.

## What to publish

Use the tested source tree on **`main`**, including the updater's original `public.pem`, the changelog, documentation and tests. Keep the earlier releases and their tags intact. Exclude local release records, build output, private keys, passwords, tokens and local update state. After pushing the reviewed commit, verify a clean tree and matching commit IDs.

```sh
git status --short --branch
git rev-parse HEAD
git ls-remote origin refs/heads/main
```

Create a new stable release for `release-1.1.1` from the reviewed main branch after committing. Use [the release notes](RELEASE_NOTES.md) for the description.

A clean build produces `dist/1.1.1/`. Check all sixteen assets before publication.

| Files | Count |
| --- | ---: |
| `DiskLens-1.1.1-x86_64.AppImage` and its `.sha256` | 2 |
| `updates-v1.json` and `updates-v1.json.sig` | 2 |
| `DiskLens-1.1.1-source.zip` and [`DiskLens-1.1.1-third-party-sources.tar`](THIRD_PARTY.md) | 2 |
| `DiskLens-1.1.1-linux-x86_64` and its `.tar.gz` | 2 |
| Three [helper packages](README.md#standalone-helper-packages) and their three `.sha256` files | 6 |
| `SHA256SUMS` and `SHA256SUMS.sig` | 2 |

GitHub generates two additional source downloads. The named source ZIP has its own contents and checksum and must be attached separately. Only the AppImage is an automatic update target. Its helper packages are embedded before signing.

Leave **Set as a pre-release** off and set this release as **Latest**. After publication, [check all the assets and the live update route](#verify-the-published-release).

## Build the next version

1. Set `version` in `src/window.hpp` and add a single matching `## x.y.z`, `## x.y.zalphaN`, `## x.y.zbetaN` or `## x.y.zrcN` entry to [CHANGELOG.md](CHANGELOG.md). The builder embeds up to 64 KiB of that entry for the offline confirmation. Use simple Markdown. Images and links cannot open external resources.
2. Set `packageRevision` to 1 for a new version. For a correction that keeps the same version, increment it in a clean tree. The revision adds a suffix such as `-r2` before `.AppImage`. Use the project release label, which retained the tag for 1.1.0 revision 2. Never change bytes under a previously signed version and revision.
3. Follow the [portable build instructions](README.md#verifying-a-complete-local-release). The standard edition is `x86_64`. A local CPU-specific build has its own identity and can only receive the matching edition. Preserve the portable build's CPU and library requirements.
4. Review and test the exact files before signing. The commands below assume Bash, the project root and an existing trusted Debian 13 build root. An already signed release skips this build step.

```bash
export DEBIAN_ROOT="$HOME/.cache/disklens-debian13"
PORTABLE_JOBS=3 make -j3 portable
python3 -B packaging/appimage/component_sources.py --cache "$HOME/.cache/disklens-sources" --fetch
make test-release
make test-update-pilot
```

Update the versioned links, download names, release folder and tag in `README.md`, `THIRD_PARTY.md` and this guide before building. If the build libraries changed, refresh [the list of source files](THIRD_PARTY.md#maintaining-the-source-archive) and rebuild from a clean source tree.

`make portable` runs the desktop, simulated administrator, updater and package tests. `make test-update-pilot` builds disposable AppImages using a temporary key and simulated GitHub responses. It exercises the real desktop, launch, signature checking, installation and rollback with temporary extraction. To repeat on a FUSE desktop use `python3 -B tests/upgrade_pilot.py --fuse`. Neither rehearsal needs a repository or the release key.

## Sign the finished AppImage

Use the **original DiskLens Ed25519 key**. LinkWatch and Vocum have separate keys. The SHA-256 of the DiskLens public key in DER form is `502ce8cb24f1da39930ac82c720e51deced084db8e5f42a2dd85766fcd846688`. Exporting another public key into the source tree breaks continuity for installed copies.

To test a recovered key, derive only the public fingerprint in a trusted offline environment. Compare the result with the hash above and the public key in the previous release. Use separate protected backups for the encrypted key and passphrase. Never paste either into GitHub.

```bash
openssl pkey -in /protected/path/to/private.pem -pubout -outform DER | sha256sum
openssl pkey -pubin -in packaging/updater/public.pem -outform DER | sha256sum
```

Set the release version to the one you built. Run the following checks on your own trusted build.

```bash
version=$(./build/disklens --version | cut -d' ' -f2)
out="dist/$version"
image=("$out"/DiskLens-"$version"-x86_64*.AppImage)
"${image[0]}" --appimage-extract-and-run --version
"${image[0]}" --appimage-extract-and-run --update-info
"${image[0]}" --appimage-extract-and-run --check-compatibility
```

Official releases use the configured DiskLens KDE Wallet signing workflow with the trusted project signer. It passes the unlock privately. Keep key material and backups outside the project. Verify an existing signed pair in place. If the pair is incomplete or differs from the intended build, stop and investigate before proceeding.

Signing checks the AppImage identity and matches the signature to the bundled public key. It creates both metadata files and refreshes `SHA256SUMS`. It refuses to overwrite existing metadata. The default signature lifetime is 180 days. Use `--days` from 1 to 365 at creation if needed. Check expiry before publishing a build kept locally for a long time. Plan a newer signed release before expiry. An expired manifest cannot authorize a new installation.

Sign the completed `SHA256SUMS` separately with the same DiskLens Ed25519 identity. This covers the native executable, archives, helper packages, AppImage and both update files. The four sidecar hashes must agree with this list. Preserve the exact signed bytes.

### Verify locally

```bash
python3 -B sign_updates.py verify --out "$out" "${image[@]}"
openssl pkeyutl -verify -pubin -inkey packaging/updater/public.pem -rawin \
  -in "$out/SHA256SUMS" -sigfile "$out/SHA256SUMS.sig"
(cd "$out" && sha256sum -c SHA256SUMS)
make test-release
```

The release verifier compares the archives with the matching source and build tree. Keep `build/portable/<version>/` for that check. The signer’s `verify` command also works on downloaded copies with just a trusted source tree, the matching AppImage and both metadata files.

## Verify the published release

Once the release is public, use the same local files and variables.

```bash
set -o pipefail
curl -fsSL https://api.github.com/repos/iruixos/DiskLens/releases/latest | python3 -B tests/release.py --published
python3 -B sign_updates.py verify --github --out "$out" "${image[@]}"
```

The first check compares the supplied GitHub response against the local signed folder. It checks release flags, tag, all 16 names, sizes, upload states and SHA-256 values, and flags links to local release files in the description. For a preview, use the API endpoint `releases/tags/<tag>` instead of `releases/latest`.

Only `verify --github` contacts GitHub from the signer. It compares the public metadata and streams the download through the same size and SHA-256 checks used in DiskLens. A numeric release deliberately marked as a pre-release also needs `--prerelease`. For signed preview versions the signer uses the preview route automatically.

- Stable checks use [GitHub’s Latest download links](https://docs.github.com/en/repositories/releasing-projects-on-github/linking-to-releases) under `https://github.com/iruixos/DiskLens/releases/latest/download/`. [Latest](https://docs.github.com/en/rest/releases/releases#get-the-latest-release) excludes drafts and pre-releases.
- With **Include pre-releases** enabled, a pre-release installation first takes a newer signed stable build if available. Otherwise DiskLens also reads [releases.atom](https://github.com/iruixos/DiskLens/releases.atom), tries up to five distinct release tags from this repository and chooses the highest compatible authenticated version. This works before the first stable release. Feed titles, dates and tags never determine version order.
- The client rejects different signed downloads for the same version, revision and edition. If a preview signature is missing or invalid and no verified upgrade is available, it reports the verification problem. Bare tags without manifests, expired releases and other editions are skipped.

For a live test, use separate writable copies of the 1.1.0 revision 2, 1.0.0 and RC1 revision 3. Check with **Include pre-releases** off and on. Each copy should offer 1.1.1 revision 1. Try **Later**, then select the pulsing version and **Restart & install**. Confirm the new version and bundled notes, then close and relaunch. The confirmation should appear only once.

## Return to stable

On a preview with the version picker, choose **Choose version… → Latest stable**. **Later** keeps your current settings. Installing the stable build turns off **Include pre-releases** and preserves the automatic check interval. Other copies share this profile. A failed launch restores the previous choice unless another copy has since changed it.

The picker reads Latest plus up to ten recent Atom links on demand. It displays up to ten verified alternatives for the current edition. When both channels have results, stable builds come first and pre-releases follow under a separate heading. Numeric versions ahead of Latest require preview consent and appear under **Pre-releases**.

When the picker has verified choices, it can request publication dates from the [GitHub Releases API](https://docs.github.com/en/rest/releases/releases#list-releases). One unauthenticated request covers up to 30 recent releases. The picker matches the GitHub tag or the signed label for Latest and displays `published_at` in local time. A missing date leaves the signed choice available. These dates have no role in ordering, signature checks or install approval. Startup, periodic checks and downloads skip this request.

Signed tag metadata and publication dates can be reused for five minutes in memory. **Refresh** requests a fresh list. An incomplete result carries a warning. The picker rechecks the chosen signed metadata before downloading. Neither the tag nor an arbitrary path from the desktop can authorize a downgrade.

Normal checks can only advance. A manual switch requires a separate request and explicit restart approval for the same digest. Existing automatic rollback protection stays in place. To keep a release selectable, leave its original AppImage, manifest and signature available. Expired or incompatible versions cannot be installed.

## Installation and recovery

`packaging/appimage/AppRun` starts an unprivileged parent process (`packaging/updater/supervisor.py`) for normal AppImage launches. It uses the host’s Python 3.10 or newer, OpenSSL 3 and trusted CA certificates. The desktop (`src/main.cpp`) still enables Landlock and seccomp before showing its window. The pipes allow update settings, checks and approval of a specific verified download. They do not accept filenames, shell commands or credentials.

The installer (`packaging/updater/installation.py`) checks the outer file identity, ownership, permissions and locks. Keep the executable in a directory you own where other accounts cannot write. Hard-linked files, read-only locations and unsupported environments require a manual update. Avoid using two tools to update the same copy.

After locking its staging directory, the installer removes any interrupted partial download before checking free space. It keeps the verified pending image and rollback files during this cleanup.

Progress messages include the version, revision and byte count from the signed manifest. The footer and update window show the same percentage during scheduled checks, manual checks and selected version changes. The installed version returns when the transfer finishes or stops. The ready reminder requires successful verification.

The installer stages a verified executable in an owner-only `.disklens-update-…` directory beside the AppImage. It rechecks the signed metadata, file identities and hashes before replacement. After explicit approval and a clean exit it uses Linux atomic file exchange, preserves the launch path and opens the new image without scan arguments. A failed startup restores the previous copy if the identities and locks still match. A slow process is left to finish without starting another GUI. A known failed build is blocked from an automatic retry.

Keep the hidden directory private and out of releases. It can contain the previous or deferred image plus recovery and rollback-protection records. If the machine loses power during installation, try the normal installed path first. If the copy cannot open, close all instances and install a trusted, verified public AppImage manually. Avoid running a leftover partial download or clearing the recovery state during an update.

## Sharing update choices

The AppImage supervisor uses coordination v1 after explicit linking in Verity. The file is `$XDG_STATE_HOME/org.iruixos.verity/coordination-v1/disklens.json`, falling back to `~/.local/state`. The shared directory is private. Writes use an exclusive advisory lock, a checked generation and atomic replacement. A separate `verity.json` supplies the global pause. The on-disk record contains release preferences and SHA-256 identifiers derived from absolute paths, never a launch command or download location.

Automatic checks move to Verity while linked. Manual operations still require this app’s normal approval and signature checks. Keep the original signing key and existing replay, failed-build and pending-trial checks. A version selection holds that copy. Selecting stable opts linked clients out of previews. A pause delays scheduled checks and reminders. A hold keeps routine upgrades off until resumed. A global pause and an app pause can overlap.

The supervisor listens for local changes while the GUI is open and checks again before acting. A changed generation invalidates existing offers and version selections. Reopen the update panel and review the current choices after a conflict. A malformed or insecure profile blocks the shared operation. Unlinking restores the independent client preferences. A release that predates coordination cannot read the profile. Use Verity to manage an older copy without an updater.

Run `python3 -B -m unittest discover -s tests -p test_coordination.py` to exercise both directions, stale edits, live linking, holds and calendar deadlines under a temporary account.
