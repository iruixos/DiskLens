# DiskLens release notes

## 1.1.1

- **Optional Verity sync.** Link DiskLens in Verity, then choose your schedule and release channel in either app. Verity handles scheduled checks. Use the footer version for manual checks and signed version changes.
- **Keep this version** pauses routine upgrades for the current AppImage. Returning to an older version sets that hold automatically when linked. The optional admin helper stays separate.

## 1.1.0

**Revision 2** fixes hard-to-read tooltips in Skyline. Hover text and backgrounds now follow the selected theme, including when you switch between light and dark themes.

**See what changed and where your space went.** Rescan the same target, then open **Changes → Summary** to see which folders grew, which files appeared or disappeared and how usage changed by drive and file type.

- **Drives and mounts.** Show or hide individual drives and mounts across all six results tabs without rescanning. Choose **Show all** to bring them back.
- **File types.** Right-click a category row or chart segment and choose **Show files** to see its files in **All items**. You can also right-click a File age range.
- **File age and selection totals.** Explore files by last modification time. In **All items**, Ctrl-click or Shift-click rows to see their combined allocated and apparent sizes. Selecting both a folder and a child counts the child once.
- **Faster browsing.** Sort by column headings, search large reports and compare scans while continuing to use the interface. Selected folders keep their expand and collapse arrows in **Drive tree** and **All items**. Both scan times remain visible in compact comparison views.
- **Appearance.** Choose from 13 themes, including Skyline and the Axi-inspired Developer theme. Saved highlight colours carry over.
- **AppImage updates.** Follow download progress in the footer, browse signed versions and return from a preview to stable. Scheduled checks retry temporary connection failures. Preview checks report incomplete verification and reject conflicting builds.

The 1.0.0 admin helper remains compatible. The optional 1.1.0 helper adds detail by mount for condensed scans. AppImage updates leave the helper in place.

## 1.1.0rc1

**DiskLens 1.1.0 RC1** is the first release candidate. It keeps the features and settings from Beta 11.

**Revision 3** updates **The Developer** in **Settings → Themes** to follow Axi. Flat charcoal panels, hard shadows and angular icons frame the results. The active map tile and chart selection use your highlight colour. Choose from 12 Axi presets or enter a hex value. Saved colours carry over. Choose **Highlight colour → Use default → Use colour → Save settings** to switch to Axi Gold.

**Revision 2** gives Skyline a brighter Storage map with dark labels on vivid tiles and white labels on deep blue. File types, File age and the summary icons use the same palette. In every theme, the Changes filters now make room for their counts the first time you open the tab.

- After an all-drives scan, open **Drives** to hide a drive or mount. Choose **Show all** to restore the full report without scanning again.
- Click column headings to sort results. Explore **File age** and **Changes → Summary** to find out what grew between scans.
- Choose **Skyline** in **Settings → Themes**, or use the diagonal tile to switch between iruixos Dark and Light.

Standard scans work without an admin helper. The 1.0.0 helper remains compatible. When you install the final stable release, DiskLens turns off **Include pre-releases** and keeps your update schedule.

## 1.1.0beta11

**Skyline** brings a blue city skyline, white rooftops and red highlights to DiskLens. Try it in **Settings → Themes**, first in the third row.

- The top left tile now holds both **iruixos Dark** and **iruixos Light**. Click either side of the diagonal or use the Left and Right arrow keys.
- All 13 themes fit in the same 12 tiles. Preview a theme, then choose **Save settings** to keep it or **Cancel** to go back.

Beta 11 keeps your current theme and any custom highlight for The Developer. The 1.0.0 admin helper remains compatible.

## 1.1.0beta10

**Faster results on large scans.** Beta 10 sorts files by size faster and reuses that order for unchanged files when you rescan.

- Find files sooner by typing part of a name in **All items** or choosing a category in **File types**.
- Sort long lists by **Name** faster in **All items** and **Drive tree**. Your selection stays with the same files.

Your settings stay the same. The 1.0.0 admin helper remains compatible.

## 1.1.0beta9

**Less waiting before an update starts downloading.** DiskLens now checks release files in parallel and reuses its GitHub connections during each check. This also speeds up checks when you’re already up to date.

- With **Include pre-releases** enabled, DiskLens checks up to three release tags at a time. It still compares verified versions and gives an available stable upgrade priority when you’re on a beta.
- Only the selected AppImage downloads. You still choose when to restart and install it.

The faster checks start once you’re running Beta 9. Your current version handles the download of Beta 9 itself. The 1.0.0 admin helper remains compatible.

## 1.1.0beta8

**Sort your scan results.** Click any column heading in **All items**, **Drive tree** or either **Changes** table. Click the same heading again to reverse the order.

- **Trend** sorts by the size of a change in either direction. **Change** sorts from gains to losses or the reverse.
- File names sort naturally, so Chapter 2 comes before Chapter 10. Missing measurements stay at the bottom, separate from zero bytes.
- Expanded folders keep their contents together. Large lists sort in the background.
- You can also sort the tables in Overview, File types, File age, Drives and Scan target.

This is a pre-release. The 1.0.0 admin helper remains compatible.

## 1.1.0beta7

**Explore file age.** In **File types**, choose **File age** to see how much space files occupy by last modification date. Select a time range to open the matching files in **All items**.

- **Changes** adds a summary of the folders that grew most, storage changes by file type and drive, and files that appeared or disappeared between scans.
- **Automatic updates** start checking as soon as the AppImage updater is ready. If GitHub is unreachable, scheduled checks retry quietly after 1, 5 and 15 minutes. Manual checks and **Only on startup** stay one-shot.

This is a pre-release. The 1.0.0 admin helper remains compatible.

## 1.1.0beta6

**Five new themes.** Open **Settings → Themes** to preview Atlas, Aurora, Graphite, Sea Glass and The Developer alongside the original seven themes.

- **The Developer** pairs charcoal panels and square controls with an amber highlight. Select **Highlight colour** to try 12 presets or enter a six-digit hex colour. Choose **Use colour**, then **Save settings**. Other themes keep their own colours.
- **All items** shows allocated and apparent totals for your results. Ctrl-click individual rows or Shift-click a range to see their combined sizes alongside the full results. Press Esc or choose **Clear** to clear the selection.
- Selecting a folder includes its contents. Selecting a child as well counts it once. Snapshots are measured separately, and shared blocks can repeat.

This is a pre-release. The 1.0.0 admin helper remains compatible.

## 1.1.0beta5

**Focus on one mount after a scan.** Open **Drives** in the results toolbar and expand a drive to see its mounts. The button now appears even on a single drive if the scan includes two or more mounts.

- Highlight a mount such as `/home` and choose **Show only this**. Use **Invert selection** to see everything else or **Show all** to restore the full report.
- The selection applies to all six results tabs, including both scans in **Changes**. Switching views uses the results already in memory and requires no new administrator approval.
- When you select part of a drive, the summary shows the live files and folders counted on the visible mounts. Overview counts each shared filesystem’s capacity once.
- **Rescan** still scans the original target. DiskLens remembers hidden mounts that still match and shows new mounts automatically.

This is a pre-release. The 1.0.0 admin helper remains compatible.

## 1.1.0beta4

**Follow downloads in the footer.** DiskLens shows the version being downloaded and the percentage beside it. Click the version to open the update window, or close the window and keep using DiskLens.

- At 100%, DiskLens verifies the download. The usual reminder appears when the update is ready to install. You still choose when to restart.
- **Choose version…** shows each release’s publication date in your local time. Hover over a build for the time of day. If GitHub can’t provide a date, you can still select the verified build.

This is a pre-release. Choosing a stable version and installing it turns off **Include pre-releases** and keeps your update schedule.

## 1.1.0beta3

**Stable releases and pre-releases now have separate sections.** Click the version in the footer, then open **Choose version…**. When both kinds are available, stable builds appear first with a shield icon. Pre-releases appear below a divider with a stacked layers icon.

- Use the arrow keys to move between builds. The headings are labels and cannot be selected.
- **Refresh** keeps your selection if the same verified build is still available.
- To leave the beta, choose **Latest stable**. Installing it turns off **Include pre-releases** and keeps your update schedule.

This is a pre-release. Version switching requires a writable AppImage. The optional admin helper stays in place.

## 1.1.0beta2

**Return to stable from the app.** Select the DiskLens version in the footer, open **Choose version…** and select **Latest stable**. Choose **Prepare downgrade** to download and verify the AppImage. When you’re ready to clear the current scan results, choose **Restart & downgrade**. You can also choose **Later**.

- **Finish a beta cycle.** Installing stable from a pre-release turns off **Include pre-releases**, including when you upgrade to the final release. Your automatic check schedule stays the same. You can opt back in for a future beta.
- **Choose another version.** The list shows compatible, signed releases. Enable **Include pre-releases** to see early builds too. If GitHub returns an incomplete list, use **Refresh** to try again.
- **A smoother header.** The artwork fades in beside the DiskLens name and the admin badge across all seven themes.
- **DiskLens window icons.** The portable build sends the themed DiskLens logo to Wayland desktops that support window icons. Your desktop controls where icons appear.

This is a pre-release. Version switching requires a writable AppImage. It leaves the optional system admin helper in place. Older versions may lack newer fixes and features.

## 1.1.0beta1

**Choose which drives appear in your results.** After scanning two or more drives, open **Drives** in the results toolbar. Uncheck a drive to hide it from every tab. Choose **Show all** to bring it back. DiskLens keeps the original scan in memory, so you can change your selection without scanning again or authorizing another admin scan.

- **Overview** recalculates capacity, counts and rankings for the visible drives. A shared storage pool stays together and its space counts once.
- **Drive tree**, **All items**, **Storage map** and **File types** follow the same selection. You can still search and filter within those results.
- **Changes** applies the selection to both scans. Hiding a drive never counts as deleting its files.
- **Rescan** still scans the original target. Matching drives keep their visibility. **Scan details** covers the full scan.

The 1.0.0 admin helper remains compatible. The optional beta helper keeps per-drive file type totals and direct folder rankings for large, condensed scans. With an older helper, affected views show **Indexed only**.

This is a pre-release. To try it alongside the stable version, keep a separate copy of each AppImage.

## 1.0.0

**DiskLens 1.0 is here.** Find out where your disk space went, explore the folders that use it and see what changed between scans. DiskLens opens in standard mode and waits for you to start a read-only scan.

- **Explore your storage.** Zoom into the Storage map, follow a file into the Drive tree, or filter All items by size, type and date. Compare allocated space with file length to understand sparse files.
- **Compare two scans.** Use Rescan & compare to see what grew, shrank, appeared or disappeared. DiskLens flags partial results and keeps Btrfs snapshots separate from live files.
- **Choose what to scan.** Start with a folder, Home or mounted drives. External drives and snapshots are opt-in. Results stay in memory.
- **Use one Linux AppImage.** The x86-64 download includes the optional admin helper packages. Choose when to install a helper and authorize each admin scan separately.
- **Stay up to date.** Select the version in the footer to check for signed updates. Choose manual or scheduled checks, then restart when you’re ready.

**Upgrading from 0.10.1?** Your preferences carry over and your existing admin helper remains compatible. Home offers the matching 1.0.0 helper as an optional update. On Bazzite and Fedora Atomic, a staged helper update takes effect after a system restart.

Cancelling an admin scan keeps your previous results and no longer suggests a helper upgrade. The Arch helper package now records only the packaging tools and direct dependencies in its build metadata.

Open **Settings → About → Licences** for copyright and source information. The release includes the MIT-licensed DiskLens source and a separate source archive for the bundled libraries.

## 0.10.1

**DiskLens 0.10.1 fixes scan boundaries, update settings and several desktop issues.** Your saved settings carry over.

- **External drives.** If any member of a Btrfs pool is external, scanning it requires **Include external drives**. DiskLens skips pools whose members it cannot identify reliably.
- **File sizes.** When Linux cannot report allocated space, DiskLens shows a dash for the missing value and marks the totals as partial. Known file lengths remain visible. A missing measurement no longer looks like freed space.
- **AppImage updates.** Changing the check interval in one window preserves automatic update and pre-release choices made in another. Retrying an interrupted download reclaims its temporary space first.
- **Home and Settings.** Scan controls and the helper notice stay separate on shorter screens. You can close the target picker during discovery and use Settings while DiskLens checks the helper.
- **Helper setup.** If the installer asks an unfamiliar question before confirmation, choose **End input**. Wait for it to finish, then use **Back to review** and **External terminal…** if needed.
- **Release checks.** The release verifier now flags missing files, unexpected extras and symbolic links.

For the same scan fixes in **Admin mode**, choose **Review update…** on Home to update the optional helper separately. Bazzite and Fedora Atomic activate a staged helper update after a system restart. Standard scans use the fixes immediately.

## 0.10.0

**DiskLens 0.10.0 is the stable release of the 0.10 series.** If you used RC1, the features and your saved settings carry over.

- **Storage map.** More distinct tile colors make neighboring files and folders easier to tell apart. This release also fixes stray pixels when hovering at fractional display scales.
- **Scan progress.** Circular is the default. Preview Classic, Circular, Pyramid or Disk Stack in **Settings → Appearance**. Slow scans show when the counts last changed.
- **AppImage updates.** Select the version in the footer to check manually or schedule background downloads. DiskLens verifies each update and waits for you to choose **Restart & install**. Leave **Include pre-releases** off for stable releases only.
- **Admin mode.** One AppImage includes optional helper packages for Arch, CachyOS, Debian, Ubuntu, Linux Mint, Fedora and Bazzite. The Beta 1 and RC1 helpers remain compatible. You can review an optional helper upgrade on Home. Bazzite and Fedora Atomic apply a staged helper update after a system restart.

DiskLens starts in standard mode. Choose **Start scan** when ready.

## 0.10.0rc1

**First release candidate for DiskLens 0.10.0**

RC1 keeps the Beta 1 feature set and your saved settings. The focus is upgrade reliability and Linux compatibility.

- **Scan progress.** Circular remains the default. Preview Classic, Circular, Pyramid or Disk Stack in **Settings → Appearance**. Pyramid and Disk Stack remain experimental.
- **Admin scans.** The Beta 1 helper remains compatible. Home offers an optional upgrade to the RC1 helper. Updating the AppImage leaves the system package in place.
- **Updates.** To receive release candidates through the app, select the version in the footer and enable **Include pre-releases**.

## 0.10.0beta1

**Choose your scan animation**

- Preview all four indicators in **Settings → Appearance → Progress indicator** without starting a scan. Circular is the default for new settings. Your saved choice carries over.
- Try **Disk Stack (experimental)**. Three platters turn as a band of light travels between them. **Pyramid (experimental)** traces the edges of a rotating pyramid. Both use your theme colors and turn gold during an administrator scan.
- Switch styles with the gear while scanning. The animations show activity without estimating a percentage. Pause freezes them, and Reduce motion keeps them still.
- This build also addresses stray pixels that could appear around the Storage map and other controls at fractional display scales.

The Alpha 4 admin helper remains compatible. Updating DiskLens leaves the installed helper in place.

## 0.10.0alpha4

**Admin mode on more Linux desktops**

- One x86-64 AppImage now carries the optional admin helper for Arch Linux, CachyOS, Debian, Ubuntu, Linux Mint, Fedora and Bazzite.
- Open **Settings → About → Install admin helper…**. Review the package and follow the progress inside DiskLens. Home offers **Review update…** when an older helper is installed.
- Fedora users can scan protected folders with SELinux enforcing. The helper uses private, one-way connections to transfer scan results and control messages.
- Bazzite and Fedora Atomic stage the helper for the next boot. When you see **Restart required**, restart your computer when convenient and reopen DiskLens. You can keep using standard scans in the meantime.
- Installing or updating the app leaves the system helper alone. The Alpha 3 helper remains compatible. Each administrator scan still requires your approval.

## 0.10.0alpha3

**AppImage updates**

- Select the DiskLens version in the footer to check GitHub for a signed update. Choose manual checks or let DiskLens check on startup and download updates in the background.
- Choose startup only, hourly, or every 6, 12 or 24 hours. Turn on **Include pre-releases** for alpha, beta and release candidate builds.
- A pulsing version number means the download is verified. With reduced motion, a steady dot and underline mark the update.

**Restart when you’re ready**

- Update prompts wait for scans and administrator requests to finish. Choose **Later** to keep reviewing your results.
- **Restart & install** reopens the same AppImage in standard mode. In-memory scan results are cleared. You’ll see the new version and its release notes here.
- The optional admin helper stays separate. Existing Alpha 1 and Alpha 2 helpers remain compatible.

## 0.10.0alpha2

- Storage map tiles use more distinct colors in every theme.
- The scanner checks for Stop between more storage requests and explains delays while waiting for the system.

## 0.10.0alpha1

- The portable x86-64 AppImage includes Qt, Wayland and X11 support.
- A compatibility check renders the dashboard without starting a scan.
- The toolbar adapts to different fonts. Home recognizes the system alias used by some Atomic desktops.

## 0.9.0alpha2

- **Preview seven themes.** Open [Settings → Appearance](README.md#choosing-a-theme), click a tile or use the arrow keys. The dashboard and Settings change together. Save the theme or press Escape to go back.
- **Keep your place.** Change themes while reviewing a scan. The open tab, search, expanded drives, map position and selected file type stay in place. The scan does not run again.
- **Choose how much detail to see.** [High Contrast](docs/theme-contrast.png) has stronger outlines, a simpler header and a solid scan sweep. [iruixos Light](docs/theme-light.png) uses light surfaces with dark text. **Reduce motion** works with every theme.

**Upgrading from 0.9.0alpha1**

Close DiskLens and launch the [Alpha 2 AppImage](README.md#running-the-appimage) or [native build](README.md#running-the-native-linux-build). Your existing settings carry over. The installed Alpha 1 helper works with Alpha 2. The [Home notice](README.md#admin-helper-updates-on-home) offers the matching package because its version changed. The scanner is unchanged, so upgrading the helper is optional.

If you still use older builds, see [preferences and older versions](README.md#preferences-and-older-versions) before saving a new theme.

## 0.9.0alpha1

- **Install the optional helper inside DiskLens.** Use **Install here** or **Update here** in the [package review](README.md#installing-the-admin-helper). Your desktop handles authentication. Read the transaction, answer pacman and see the verified result in one dialog. **External terminal…** is still available.
- **See what changed between scans.** The new [Changes tab](README.md#comparing-two-scans) shows previous size, current size and the difference. Find growth, reductions, new paths and paths that disappeared. Switch between files and folders, live data and snapshots, or allocated space and apparent length.
- **Understand the gaps.** DiskLens checks that both scans cover the same target, mounts, access mode and options. Partial coverage and condensed lists are flagged. A missing row under an incompletely indexed folder doesn’t get a **Gone** label.

**Upgrading from 0.8.0alpha4**

Close DiskLens and open the [new AppImage](README.md#running-the-appimage) or native executable. Saved preferences carry over. The previous 0.8.0alpha4 helper already supplies both size measurements, so updating the helper is optional. If you plan to return to 0.8.x, save a first results tab other than **Changes** before switching back.

[Preview the in-app terminal](docs/helper-terminal.png) · [Compare two scans](docs/changes.png) · [Compact view](docs/changes-compact.png)

## 0.8.0alpha4

**Drive tree** and **All items** now show **Allocated** and **Apparent** side by side. In this example the highlighted disk image is 64 GiB long and has no data blocks allocated. The virtual machine folder uses 4 KiB for its directory.

![Drive tree sorted by apparent size, showing a sparse 64 GiB image with 0 B allocated](docs/size-tree.png)

- Select either size heading to sort. The arrow shows the active column and direction. In Drive tree, **% of parent** follows that choice.
- Choose **Apparent** on [Overview](docs/size-ranking.png) to rank files and folders by file length. **Allocated** remains the default.
- Give [size filters](README.md#filtering-results) their own measurement. You can find disk images over 10 GiB long, then sort the matches by the blocks they use.
- Compare sizes using the [same scan](README.md#comparing-allocated-and-apparent-sizes). DiskLens keeps the selected item and expanded folders when you change the order.

**Upgrading from Alpha 3.** Close DiskLens and open the [Alpha 4 AppImage](README.md#running-the-appimage) or native executable. Saved preferences carry over. Standard scans show both sizes immediately. The Alpha 3 admin helper still provides allocated sizes and modification dates. For apparent sizes in Admin mode, choose **Home → Review update…**, [update the helper](README.md#installing-the-admin-helper) and start a fresh administrator scan.

## 0.8.0alpha3

Open **All items → Filters** after a scan. Find large files, narrow the list by extension or modification date, or separate hidden items and snapshots. The [filter guide](README.md#filtering-results) includes examples.

- Choose **Files > 1 GiB**, **Files > 10 GiB** or **Last 30 days**. Combine these shortcuts with the current drive, file category or name search.
- Search names with several terms, quoted phrases, `*` and `?`. For example, `holiday *.mp4` finds MP4 files with “holiday” in their names.
- See each match and its location on one row. **Show in tree** takes you to the surrounding folder. **Indexed only** flags searches on a condensed list.
- [Home](README.md#admin-helper-updates-on-home) now shows the installed and available helper versions when an update is available. **Review update…** opens the package details.

**Upgrading from Alpha 2.** Close DiskLens and launch the Alpha 3 AppImage or native executable. Saved preferences carry over. Standard scans support all filters immediately. The Alpha 2 helper can still run administrator scans. To use modification dates on those scans, update the optional helper from Home and run a fresh administrator scan.

![All items showing four matching videos and the filters in use](docs/filtered-items.png)

## 0.8.0alpha2

The [directory ranking menu](README.md#directory-ranking-modes) on **Overview** lets you see where your space goes in three ways. Switch views instantly using the same scan.

- **Largest overall** keeps the familiar list of the biggest folders, including everything below them.
- **Independent folders** gives each branch one place in the list. When one game fills several of the top spots, use this view to see what else takes up space.
- **Direct contents** counts files immediately inside each folder. Use it to find where the large files actually sit.

The **Largest files** list keeps its order and scroll position when you switch modes. Your directory choice stays with the report when you return from Home or rescan the same target.

Administrator scans with a helper older than Alpha 2 can show **Indexed only** for some rankings on condensed lists. See [helper compatibility](README.md#installing-the-admin-helper).

You can choose **File types** under **Settings → Dashboard → First results tab**. Before returning to 0.7.x, save a different first tab so the older build can read your preferences. Choose one of the original three tabs for 0.6.x.
