# DiskLens 1.1.0rc1 licences and source code

The Debian 13 build generates Wayland client bindings from the system `wayland-protocols` XML files for `xdg-shell` and `xdg-toplevel-icon-v1`. Their MIT notices are included in `assets/licenses/Libraries.txt` in the source ZIP and in **Settings → About**. Rebuild them with the [portable build dependencies](README.md#verifying-a-complete-local-release).

DiskLens and its optional admin helper are © 2026 iruixos, released under the MIT licence in `LICENSE`. This includes the portions adapted from iruixos LinkWatch and Vocum. The bundled third-party software keeps its own copyright and licence terms.

**The Developer** adapts the [Axi design guidelines](https://github.com/darkharasho/axi-design/blob/c1aee40d7e7cc64ab363607dabdc8ab017ff86d8/docs/RULES.md), [accent presets](https://github.com/darkharasho/axi-design/blob/c1aee40d7e7cc64ab363607dabdc8ab017ff86d8/accents.json) and icons by darkharasho. The Axi and Lucide notices appear in **Settings → About → Licences**, in `assets/licenses/Axi.txt` in the source and native archives and in `usr/share/licenses/disklens/Axi.txt` inside the AppImage.

## Downloads

Get both source archives from the [DiskLens 1.1.0 RC1 revision 3 release](https://github.com/iruixos/DiskLens/releases/tag/release-1.1.0-rc1-r3). You can also use [the source file list](docs/source-files.tsv) to download individual components. Each row gives the component name, source version, relative path, byte count, SHA-256 and download URL.

| File | Contents |
| --- | --- |
| `DiskLens-1.1.0rc1-source.zip` | Desktop, scanner, helper, update client, packaging scripts, build and test instructions, pinned AppImage launcher and notices |
| `DiskLens-1.1.0rc1-third-party-sources.tar` | Source packages for the bundled libraries, AppImage runtime sources, build instructions, package inventory and checksums |

You only need the AppImage to run DiskLens. To inspect the third-party sources, verify the downloads against the release’s `SHA256SUMS` and unpack the tar in a fresh directory.

```sh
tar -xf DiskLens-1.1.0rc1-third-party-sources.tar
cd DiskLens-1.1.0rc1-third-party-sources
sha256sum -c SHA256SUMS
```

## Qt and the other shared libraries

DiskLens uses the shared Qt 6.8.2 libraries and plugins under the [GNU Lesser General Public License, version 3](https://spdx.org/licenses/LGPL-3.0-only.html). The [Qt distribution guide](https://www.qt.io/development/open-source-lgpl-obligations) explains the terms. **Settings → About → Licences** includes the LGPLv3 and GPLv3 texts. You may replace the shared libraries with compatible modified versions and reverse engineer the application to debug modifications to the LGPL libraries.

To use your own compatible Qt build, extract a trusted copy of the AppImage in an empty folder. Replace the appropriate shared libraries in `squashfs-root/usr/lib/` and the matching plugins in `squashfs-root/usr/lib/qt6/plugins/`. Run `./squashfs-root/AppRun` as your normal user. You can also compile the native desktop against a different Qt installation using the instructions in the source ZIP. A native build loads the system’s libraries.

```sh
./DiskLens-1.1.0rc1-x86_64-r3.AppImage --appimage-extract
ls squashfs-root/usr/share/licenses
cat squashfs-root/usr/share/doc/disklens/PORTABLE-PACKAGES.tsv
```

In this portable build, 61 Debian binary packages supply libraries and plugins. Their 39 source packages are in `debian/` in the third-party tar. `PORTABLE-PACKAGES.tsv` maps each installed package to its source name, version and [Debian Snapshot](https://snapshot.debian.org/) page. The source version can differ from the binary version after a rebuild. After extraction, see `usr/share/licenses/<package>/copyright` for individual notices and `usr/share/licenses/common-licenses/` for shared licence texts.

The archive includes the original source files, Debian packaging and patches for Qt Base, SVG and Wayland. For example, in the unpacked third-party directory with Debian’s `dpkg-dev` installed, run the following command.

```sh
dpkg-source -x debian/qt6-base_6.8.2+dfsg-9+deb13u2.dsc
```

Each `.dsc` lists the associated files and build dependencies. With those dependencies installed in a suitable build environment, run `dpkg-buildpackage -b -us -uc` from the unpacked component directory. See `debian/rules` there for the package-specific build and configuration steps. DiskLens takes the shared objects from the binary packages without modifying their code.

## AppImage launcher

The pinned [Type 2 runtime](https://github.com/AppImage/type2-runtime/commit/fedfad51acc2860b2916a1eef32ba4a500ff31ef) is separate from the desktop. Its licence and the notices for libfuse, squashfuse, musl, mimalloc, zlib and zstd are in `packaging/appimage/runtime-licenses/` in the source ZIP and `usr/share/licenses/AppImage-runtime/` inside the image.

The third-party tar includes `runtime/type2-runtime-fedfad5.tar.gz`, libfuse 3.15.0, squashfuse 0.5.2 and upstream sources for the other runtime libraries. See the runtime’s `scripts/common/install-dependencies.sh` for the libfuse patch and static build options, `scripts/build-runtime.sh` for the launcher build and `src/runtime/Makefile` for linking. These are starting points for rebuilding or changing the launcher. The Alpine build environment and toolchain can affect the resulting bytes.

To test an independently rebuilt x86-64 runtime, work in a separate copy of the DiskLens source. Replace `packaging/appimage/portable-runtime-x86_64` and update the matching `RUNTIME_SHA256` and `RUNTIME_COMMIT` in `packaging/appimage/image.py`. Follow the AppImage build instructions in `README.md`. You can also use the extracted application directly, without running the launcher.

## Maintaining the source archive

For each portable release, compare `PORTABLE-PACKAGES.tsv` with `docs/source-files.tsv`. For each Debian source name and version obtain every file in its `Checksums-Sha256` section in Debian’s signed archive metadata, including the descriptor. Check the [archive signing keys](https://ftp-master.debian.org/keys.html) and verify the index against the signed release. When a mirror retires a version, use Debian Snapshot with the recorded hashes. Review runtime sources and notices whenever the runtime changes.

Run `python3 -B packaging/appimage/component_sources.py --cache /path/to/cache --fetch` after `make portable` and before signing. The command compares the index with the actual AppImage, checks hashes and writes the tar and release checksums. You can populate the cache with the `debian/` and `runtime/` directories from a matching source archive and omit `--fetch` for an offline build. Keep both archives available alongside the matching binary release.
