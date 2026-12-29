<p align="center">
  <img src="assets/disklens.svg" alt="DiskLens icon" width="180" height="180" />
</p>

<h1 align="center">DiskLens</h1>

<p align="center">
  <strong>See what’s using your disk space and what changed since your last scan.</strong>
</p>

<p align="center">
  <a href="https://iruixos.com/#disklens"><img src="https://img.shields.io/badge/website-iruixos.com-00a884?style=flat-square" alt="Visit DiskLens on iruixos.com" /></a>
  <a href="https://github.com/iruixos/DiskLens/releases/latest"><img src="https://img.shields.io/github/v/release/iruixos/DiskLens?style=flat-square&amp;color=00a884&amp;display_name=release" alt="Latest DiskLens release" /></a>
  <a href="LICENSE"><img src="https://img.shields.io/github/license/iruixos/DiskLens?style=flat-square&amp;color=f07832" alt="MIT license" /></a>
  <a href="https://github.com/iruixos/DiskLens/releases"><img src="https://img.shields.io/github/downloads/iruixos/DiskLens/total?style=flat-square&amp;color=00a884" alt="Total downloads of GitHub release assets" /></a>
</p>

<p align="center">
  <img src="docs/storage-map.png" alt="DiskLens storage map with Movies selected. Larger tiles represent items that use more disk space." width="800" />
</p>

DiskLens is a read-only desktop app for Linux. Explore a folder, a mounted drive or your whole system. Scan results stay in memory.

[Download DiskLens 1.1.1](https://github.com/iruixos/DiskLens/releases/tag/release-1.1.1) · [Quick start](#quick-start) · [Linux compatibility](#linux-compatibility) · [Upgrade](#upgrading-to-111) · [Release notes](RELEASE_NOTES.md) · [Build from source](#building-from-source)

## Quick start

1. Download **`DiskLens-1.1.1-x86_64.AppImage`** and its `.sha256` file from the same release. [Verify and run the AppImage](#running-the-appimage) as your regular user.
2. On **Ready to scan**, choose **Scan target → Home** for a first look at your files. Or leave **All drives** selected to scan mounted internal drives. External drives and Btrfs snapshots are opt-in.
3. Select **Start scan**. Follow a large folder into **Drive tree** or zoom into the **Storage map**. Select **Rescan & compare** to see [what changed](#comparing-two-scans).

![Ready to scan with target, scan profile, external drive and snapshot controls](docs/ready.png)

| What you want to do | Where to go |
| --- | --- |
| Show or hide drives and mounts after scanning | [Drives in the results toolbar](#showing-and-hiding-drives) |
| Find large files, filter by date or narrow results by type | [All items → Filters](#filtering-results) and [File types](docs/file-types.png) |
| Total a selection of files and folders | [Results and selection sizes](#results-and-selection-sizes) |
| Understand why a file’s size and disk usage differ | [Allocated and apparent sizes](#comparing-allocated-and-apparent-sizes) |
| See the biggest folders and files side by side | [Overview](#directory-ranking-modes) and [Top 20](docs/top20.png) |
| Change the theme, progress animation or scan speed | [Settings](#settings) |
| Scan a protected location | [Optional admin helper](#installing-the-admin-helper) |
| Check for updates, change the schedule or return to stable | [Version number in the footer](#appimage-updates) |

## Upgrading to 1.1.1

**DiskLens 1.1.1** can [share update choices with Verity](#appimage-updates). On a writable, supported DiskLens AppImage, select the version in the footer and choose **Check for updates**. You can leave **Include pre-releases** off. Finish reviewing open scans before you choose **Restart & install**. The app reopens in standard mode and shows the release notes.

DiskLens keeps your preferences. Scan results and drive visibility last for the current session. When you upgrade from Beta 2 or a later preview through the updater, DiskLens turns off **Include pre-releases** and keeps your update schedule. On earlier builds or after a manual replacement, check that setting if you want stable releases only.

After scanning, use [Drives](#showing-and-hiding-drives) to hide or show specific drives and mounts across all six results tabs. Choose **Show all** to restore the complete report. You can [sort results](#sorting-scan-results) by clicking a column heading, explore [file age](#file-age) and open [Changes → Summary](#comparing-two-scans) after rescanning to see which drives and file types grew.

Open **Settings → Themes** to try [Skyline](docs/theme-skyline.png) or [The Developer](docs/theme-developer.png). [Change the highlight](#choosing-a-theme) or keep your saved colour.

The **1.0.0 admin helper remains compatible**. The optional current helper includes per-mount detail for condensed scans. Home offers the matching package under **Review update…**. Updating the AppImage leaves the system helper in place. Bazzite and Fedora Atomic activate a staged helper upgrade after a system restart.

## Using DiskLens

Local builds are grouped by version under `dist/`. Run the [AppImage](#running-the-appimage) commands from `dist/1.1.1/`. If you downloaded the files separately, use your download folder.

1. Open DiskLens as your normal desktop user. Choose any options before selecting **Start scan**. With **All drives**, the **Space used** card shows filesystem usage and capacity. When you choose specific drives, mounts, Home or a folder, it shows the space counted inside your selection. The other cards show the directories, files and skipped entries encountered by the scan. You can **Pause** and **Resume** a scan, or press **Stop** to inspect partial results.
2. On **Overview**, expand a drive to inspect its mounts. Choose **Allocated** or **Apparent** above the lists to change the [ranking measurement](#comparing-allocated-and-apparent-sizes). Use the [menu beside Directories](#directory-ranking-modes) to change how folders are ranked. Choose **Top 5** (the default), **Top 10** or **Top 20** to change both lists instantly. Each list scrolls independently when space is tight. DiskLens remembers this choice when preference storage is enabled. Select a result to reveal it in **Drive tree**. The bars compare each entry to the largest in its group.
3. Expand a mount or directory in **Drive tree** to see its immediate contents, largest first. The **% of parent** column compares each item with its immediate parent using the active size column. If a 100 GB folder contains a 99 GB subfolder, the child accounts for 99% of the parent's total. On partial scans, the percentage covers only the data the scanner could count.
4. Use **All items** to compare top-level folders and files across mounts. Click an arrow, double-click a folder or press Enter to expand or collapse it. Each level starts largest first. Click [any column heading](#sorting-scan-results) to change the order. **Collapse all** closes every branch. Choose [Filters](#filtering-results) to find files or folders that meet specific conditions.
5. To include mounted external storage, turn on **Include external drives** before starting. Change it any time between scans in **All drives**, then select **Rescan** to update the results. External drives are off on every launch.
6. Turn on **Include snapshots** to list historical files on Btrfs. It defaults to off. A three-second reminder appears when you change the switch. Select **Start scan** or **Rescan** to apply it. Until then, the counts, rankings and **Scan details** still describe the previous scan. If the report contains snapshots, you can switch between **Live** and **Snapshots** rankings instantly.
7. Open **Storage map** and click a folder to zoom in. Use the back arrow or Backspace to go up a level.
8. Open **File types** to group files by extension or last modification time. Choose **Show files** for an extension or click a time range under **File age**.
9. Choose **Changes** to [compare the latest two scans](#comparing-two-scans). From the first report, select **Rescan & compare** to measure the same target again.
10. Check **Scan details** for filesystem usage, mounts sharing storage, exclusions, skipped locations and the reasons for incomplete results. The dialog lists up to 24 examples.

![DiskLens overview showing the five largest directories and files on sample storage](docs/overview.png)

![The reminder to rescan after enabling snapshots](docs/pending.png)

![Drive tree revealing a selected file, its ancestors and their shares of the parent folder](docs/tree.png)

### Sorting scan results

Click a heading to sort. Click it again to reverse direction. The active heading shows **↑** for ascending or **↓** for descending. A **…** means a large list is still sorting in the background. You can pick a different column while it works.

- In **Changes → Files** or **Folders**, click **Folder** to group paths by location or **Status** to gather entries such as **Gone** or **New path**. **Previous** and **Current** use exact byte counts. Missing paths stay last in both directions, separate from measured zeroes.
- **Trend** starts with the longest bars, whether the entry grew or shrank. **Change** starts with the largest gains. Click **Change** again to see the largest reductions first. Sorting keeps the same scale for the bars.
- In [All items](docs/sort-items.png), choose **Name**, **Drive / mount**, **Location**, **Type**, **Allocated** or **Apparent**. Names sort without regard to case, with Chapter 2 before Chapter 10. Choose **Files** to sort individual files across folders. Selected items keep their totals when they move.
- In [Drive tree](docs/sort-tree.png), each folder sorts its own contents. The tree stays expanded. **% of parent** uses the last size measurement you chose. Mounts have no parent, so that heading leaves them in scan order.

![Changes sorted by Folder with an upward arrow in the heading](docs/sort-changes.png)

The tables in **Overview**, **File types**, **File age**, **Drives** and **Scan target** also have clickable headings.

### Showing and hiding drives

After a scan with two or more mounts, open **Drives** in the results toolbar. This works even if you have just one SSD. Each drive has a checkbox. Expand a drive to see its individual mount points. A dash in the drive checkbox means some of its mounts are visible.

![A single NVMe drive with /home and /var/cache selected out of eight mounts](docs/mount-picker.png)

- Click a row or use the arrow keys and Space to toggle it. To focus on your home files, highlight `/home` and choose **Show only this**. On a drive row that button shows all mounts on that drive.
- **Invert selection** exchanges visible and hidden mounts. From a view of `/home` alone, this shows everything else. Keep at least one mount visible. **Show all** restores the full report.
- The selection takes effect immediately, without a new scan or administrator prompt. Choose **Done** to close the list. The toolbar shows **Mounts 2/8** for a partial drive or **Drives 2/3** for [two of three whole drives](docs/drive-picker.png). On a narrow window, look for the filter icon and fraction.
- **Overview**, **Drive tree**, **All items**, **Storage map**, **File types** and both scans in **Changes** use the same mounts. Search terms and file filters stay in place. Hiding the specific mount selected in All items expands the search to **All visible mounts**.
- When you show part of a drive, **Space used** shows the allocated size of live files and folders on the visible mounts. Identified snapshots are separate. Shared blocks can repeat. The drive card still shows whole filesystem usage. Each shared filesystem counts once, even if you hide its first mount.
- **Rescan** uses the full target. DiskLens keeps matching mounts hidden and shows new mounts. A different target starts with all its mounts visible. **Include external drives** controls the next scan.
- **Scan details** always covers the original scan, including timings. The filter is unavailable for a stopped scan with only totals left. A condensed admin scan from an older helper may show **Indexed only** for file types and Direct contents.

![Filtered overview showing two of three drives](docs/drive-filtered.png)

### Comparing two scans

1. Scan a target, then open **Changes**. [Ready to compare](docs/changes-ready.png) uses this scan as the starting point.
2. Choose **Rescan & compare** when you want the second measurement. **Rescan** on any results tab also prepares a comparison. There is no background scanning. Each administrator scan requires a fresh approval.
3. Select **Summary** to see the five folders that grew most and the net changes by file type and drive. Select a folder to find it in **Drive tree**. The two file counts open the lists of added and missing files.
4. Select **Folders** or **Files** for the full tables. **Changes** initially sorts by the size of the difference. **Growth** and **Reduction** show one direction. **Unchanged** lists entries with the same measured size. **New** and **Gone** include paths that appeared or disappeared, even at zero bytes. Choose **Allocated** for blocks or **Apparent** for file lengths. An older admin helper may support only allocated space.
5. Select a current path and press Enter or choose **Show in tree**. At smaller window sizes the full location is available below the table and in the tooltip. If the previous path is gone, its former location remains visible and the tree button is disabled.

![Changes summary with growing folders, net change by file type and three drives](docs/drive-summary.png)

Each column in the [summary](docs/change-summary.png) scales its bars to that column’s largest change. The signed numbers give the exact direction. **Net by file type** groups comparable file paths by extension. **Net by drive** uses scan totals for the visible mounts and keeps shared pools together. It can include directory blocks and condensed content absent from the file list. A dash means the total couldn’t be measured reliably.

![Changes tab with growth and reduction bars and exact previous and current sizes](docs/changes.png)

The bar extends right for growth and left for a reduction. Its scale follows the largest change in the selected list. **New path** means an entry appeared at that path. **Gone** means a previously indexed path is absent in the new scan. A rename or move can produce both. DiskLens compares metadata by path and never reads file contents to match them. An empty file can appear or disappear with a change of 0 B. A dash marks the absent side.

**Live total** and **Snapshot total** show the difference for the entire selected scope. A folder’s size includes its descendants, so adding folder rows can count some entries more than once. Hard links count once, and filesystems can share extents. The difference can diverge from the change in free space. Enable **Include snapshots** on both scans to compare historical data separately.

**Limited comparison** means some entries were skipped, condensed or unavailable. DiskLens omits uncertain rows and withholds totals that it cannot measure reliably. Condensed folders can still have complete size totals. Use **Scan details** to investigate missing coverage. If two indexes would require too much memory, choose a smaller target and scan it twice.

Each rescan compares with the immediately preceding scan in the same access mode. Changing the target, mount identity, external drive option or snapshot option starts a new pair. **Home → Back to results** keeps the comparison. Leaving **Admin mode** clears protected paths and restores your standard results when available. Closing DiskLens discards all comparisons. To open this tab first, choose **Settings → Dashboard → First results tab → Changes**.

[Compact file comparison](docs/changes-compact.png) · [How the two measurements work](#comparing-allocated-and-apparent-sizes)

### Comparing allocated and apparent sizes

| Measurement | File | Folder |
| --- | --- | --- |
| **Allocated** | Disk blocks that Linux reports for this file. | The directory’s own blocks plus allocations for its scanned contents. |
| **Apparent** | The file length in bytes. This includes gaps in sparse files. | The sum of file lengths below the folder. Directory blocks add nothing. |

A small text file can be 28 bytes long and occupy a full block. A sparse virtual disk can be many gigabytes long and use only a few blocks. A compressed file can report the same value in both columns. The filesystem decides what to report. Reflinks and snapshots can share storage, so neither column predicts how much space deleting a file would free.

![All items at the compact window size, with both columns visible and the longest file selected](docs/sizes-compact.png)

- **Drive tree** and **All items** each start with the largest allocated values first. Click a size heading, or focus the table and press **Alt+1** for Allocated or **Alt+2** for Apparent. Repeat to reverse the order. Each folder sorts its own children. Mounts start in scan order until you choose a heading. Hover over a row for exact byte counts.
- **Overview** uses one measurement for both lists, including [all three folder modes](#directory-ranking-modes). Changing it leaves the other tabs and filters alone. [Space used](#what-the-sizes-mean), drive capacities, Storage map and File types retain their original measurements.
- **Filters** uses its own size selector for both limits and preset buttons. The summary names that measurement. Changing the sort order leaves the matches unchanged.
- **Home → Back to results** and a rescan of the same target keep compatible choices. These view choices stay with the report. **Scan details** lists live totals per mount.
- A dash in **Apparent** means the length or total is unavailable. Unknown values stay last in both directions. Apparent rankings and apparent size limits skip them. If an older helper did the scan, update it and rescan to collect lengths. A real **0 B** is a measured value.

### Directory ranking modes

Open **Overview → Directories** and choose a mode. For example, suppose **Games** uses 100 GiB. It contains 1 GiB of files plus an **Adventure** subfolder using 99 GiB. **Movies** sits next to Games and uses 42 GiB. The links below show the same scan in each mode.

| Mode | What appears in the list |
| --- | --- |
| [Largest overall](docs/rank-overall.png) | Games ranks first at 100 GiB. Adventure ranks second at 99 GiB. Its **↳ In #1** marker means Games already includes those bytes. |
| [Independent folders](docs/rank-independent.png) | Games ranks first at 100 GiB. Movies takes second place at 42 GiB. Adventure stays inside Games even when a parent and child tie in size. |
| [Direct contents](docs/rank-direct.png) | Adventure ranks first at 99 GiB. Games contributes just 1 GiB and moves down the list. Hover over a size to compare direct files with the whole folder. |

![Independent folders at a compact window size, with Games and Movies at the top](docs/rank-compact.png)

**Largest overall** is the default for a new scan target or a new session. The **Top 5**, **Top 10** and **Top 20** choices work in every mode. Each list can scroll independently. Select a folder to open it in **Drive tree**, where its size always includes subfolders.

**Direct contents** sums the selected measurement for files immediately inside the folder. It excludes subfolders and the space used by the directory itself. A folder containing an empty file can appear with 0 B. Folders with no directly counted files are left out. A hard link counts under the first name encountered. The scan root itself stays out of all three lists.

The **Live** and **Snapshots** lists stay separate. Each identified snapshot starts its own ranking branch, even inside another snapshot. Shared blocks can appear in several snapshots. These numbers cannot predict how much space deleting a folder would free.

### Reading File types

#### File age

Select **File age** to see which files changed recently and how much space older files occupy. Click a range, right-click it and choose **Show files**, or use the arrow keys and Enter to open the [matching files in All items](docs/age-files.png). The list keeps your visible drives and **Live** or **Snapshots** choice. Like **Show files**, this starts a fresh search. Choose **All types** to remove the age filter.

![File age chart showing file counts, allocated space and the share of measured bytes in five time ranges](docs/file-age.png)

The chart uses the last modification time, which can differ from creation or last use. It fixes the reference time when DiskLens indexes the scan. The ranges end at 7, 30, 180 and 365 elapsed days of 24 hours each. **Future dates** and **Unknown date** appear separately when needed. Files without a measured size count toward the file count. Their sizes are excluded from the percentages. **Indexed only** means the chart covers the files available to open individually in a condensed report. A hard-linked file counts once.

#### By extension

![Live file allocations with an interactive doughnut chart and a ranked table](docs/file-types.png)

Select a segment to highlight its row, or use the arrow keys, Home and End in the table. The centre of the chart shows the category, size and share. Hovering previews another category without changing your selection. The details below show exact bytes and examples of recognized extensions. In a [compact window](docs/type-compact.png), scroll the table to see the remaining rows.

Right-click a category in the table or a segment of the chart and choose **Show files** to open the [matching files](docs/type-files.png) in **All items**. You can also select the category and click **Show files**, press Enter or double-click its row. This starts a fresh search in the selected category, clearing the name, mount and advanced filters. You can search within the category, change the visible drives or mounts or select **All types** to leave the category. Switching tabs and filtering reuse the completed report.

**Reading the numbers**

- **Live** ranks files by allocated bytes. The share is relative to all file bytes in the selected view. Directory blocks are excluded. A hard-linked file counts once, under the first name encountered. The Files card at the top counts all file entries, including repeated names and any scanned snapshots.
- **[Snapshots](docs/type-snapshots.png)** shows historical references separately when the scan includes identified snapshots. Blocks may be shared with live files or other snapshots. These sizes cannot predict how much space a deletion would free.
- **Condensed list** means the table can include more files than you can open individually. The selected row shows how many were indexed. **Show indexed files** is available when at least one matching file was retained. With an older helper, **Indexed only** means the breakdown covers just those retained names.
- **Partial** covers files counted up to a stop or skip. If a scan stopped before the list was ready, the chart can still show the collected totals. A dash in the Share column means the selected view has no allocated file bytes.

**How names are classified**

DiskLens recognizes video, games, AI models, archives, virtual machines, disk images, documents, pictures, audio, source code and packages. Matching ignores ASCII case and uses the longest recognized suffix. For example, `system.img.xz` is a disk image, `backup.tar.zst` is an archive and `app.pkg.tar.zst` is a package. **Unclassified** includes missing, ambiguous or unknown extensions such as `.dat` and `.bin`. A leading dot alone does not count as a file extension. A name is only a hint about the contents.

### Reading the storage map

Each rectangle represents the allocated space of one item at the current level. A large folder can show smaller previews of its children inside the same rectangle. Its total already includes those children. With a single mount the map opens inside it. With several, choose a mount first. The breadcrumb trail above the map lets you jump back to a parent or **All mounts**.

Tile colors help separate neighbors, even when every file has the same extension. The map picks shades from your theme to suit the layout, so colors can change when you resize or zoom. A thicker outline marks the active tile. Use **File types** to explore categories.

- Click a folder or a group of smaller items to zoom in. Use the back arrow, Backspace or Alt+Left to go up. In the map or **Contents** list, use the arrow keys to select an item and Enter to open a folder or reveal a file in **Drive tree**.
- Hover over a tile or select an item to see its path, exact bytes and share of this level. The list includes tiny and zero-byte items. A zero-byte item has no area on the map. A mount marked **Size unavailable** has no reliable reading. See **Scan details** for skipped locations or a stopped scan.
- Choose **Show in tree** to see the selection in context. **Open location** takes you to your file manager. Right-click or press Shift+F10 for the location menu.
- Use **Live** and **Snapshots** to switch between current allocations and historical references. Each view remembers its own folder and selection until you start a new report. The second view is available when the report includes snapshots. Nested snapshots appear separately. Shared blocks can repeat, so the displayed size cannot tell you how much space deleting an item would free.

On a condensed scan, **Unlisted** entries account for space whose individual names fell outside the index. **Directory blocks** represents the folder's own allocation. Repeated hard links contribute once. Partial scans can show only what was counted. A stopped scan with totals only has no items to draw.

[Inside a folder](docs/map-folder.png) · [Snapshot references](docs/map-snapshots.png) · [Compact map](docs/map-compact.png)

### Drive capacity on Overview

![Internal and external drives with an expanded partition table](docs/drive-dashboard.png)

Select a drive card to show its partitions or devices, filesystems, mount paths, encryption and usage. Select it again to collapse it. The arrows beside the cards move between drives. If there are many mounts, scroll inside the table. Changing units or decimal places updates the numbers in place. Hover over a card or a row to read the full details.

Each card shows the usage of the whole mounted filesystems in the report. When you scan a folder, the **Space used** summary above the cards shows only the allocations found inside your selection. Free space on a drive can include blocks reserved by the filesystem. Unmounted space is outside the report.

- Btrfs subvolumes can share a filesystem. **Shared with** names the mount whose capacity is counted. If DiskLens identifies multiple member drives for one filesystem, a **Shared pool** card counts that capacity once.
- Drive model and storage type depend on the device information Linux exposes. **dm-crypt** means DiskLens detected an encrypted device mapping. **Unknown** means it could not establish the encryption status. **Partial** flags missing capacity measurements.

[Compact drive controls](docs/drive-compact.png) · [Nine mounts sharing one filesystem](docs/drive-pool.png)

### Settings

Click the **gear** on **Ready to scan** or beside **Rescan**. Choose **Save settings** to apply the entire window. **Cancel** or Escape discards pending edits, including **Restore defaults**. Resetting to defaults preserves your choice about storing preferences. Settings never starts a scan. Installing the optional helper has a separate confirmation.

![Settings showing thirteen themes in twelve tiles, with Dark and Light sharing the top left tile](docs/settings-themes.png)

| Section | What you can change |
| --- | --- |
| [Appearance](docs/settings.png) | See your current theme, **Browse themes…** or [preview a scan indicator](#choosing-a-progress-indicator). **Reduce motion** keeps the indicator and footer cube still. Counts, time and rate continue updating. Interface size ranges from 80% to 150% of the desktop scale and applies next launch. |
| [Themes](docs/settings-themes.png) | [Choose a theme](#choosing-a-theme) or change the highlight colour for The Developer. |
| [Scanning](docs/settings-scanning.png) | Select a [profile](#choosing-a-scan-profile) for the next manual scan. **Admin helper…** opens the helper controls on About. |
| [Dashboard](docs/settings-dashboard.png) | Choose Top 5, 10 or 20 and the first tab for a new report. A rescan of the same target in the same mode preserves your current tab and navigation. |
| [Display](docs/settings-display.png) | Choose binary units (KiB, MiB, GiB) or decimal units (kB, MB, GB), automatic precision or 0–2 decimal places, and whether to show **% of parent** in Drive tree. Changes apply to the open report immediately after saving. |
| [Power](docs/settings-power.png) | Control sleep and shutdown protection independently. Both default to on. Review the [live lock status](#sleep-restart-and-shutdown) when scanning. |
| [Privacy](docs/settings-privacy.png) | Remove **Show folder** during scans, or turn off local preference storage. The mount label and completed results remain visible. |
| [About](docs/settings-about.png) | Check DiskLens, Qt and helper versions, open the [helper installer](#installing-the-admin-helper), read [licence notices](docs/licences.png) or visit iruixos on the web. |

If the window is too large for your display, launch with `--system-scale` once, choose **100% · System size** in Appearance and save. The option ignores the saved size for one launch.

#### Choosing a theme

Open **Settings → Themes** between scans. You can also choose **Browse themes…** from Appearance. Click a preview or use Tab to focus the selected theme. The arrow keys move through the grid. Home and End jump to the first and last choices. A checkmark identifies the selection, and the keyboard focus underlines its name.

The first tile splits diagonally. Click the dark half on the left for **iruixos Dark** or the light half on the right for **iruixos Light**. Left and Right move between the halves. Down from either half goes to Solar Flare. **Skyline** is first in the third row, where Light used to be.

Choose **Save settings** to keep the theme. **Cancel**, Escape and the window close button bring back your starting theme. **Restore defaults** previews iruixos Dark along with the other defaults. You can cancel that change too.

| Theme | Preview |
| --- | --- |
| iruixos Dark | [Pink and tangerine on Overview](docs/overview.png) |
| iruixos Light | [Light drive tree with dark labels](docs/theme-light.png) |
| Midnight Terminal | [Phosphor green drive cards and rankings](docs/theme-terminal.png) |
| Glacier | [Blue peaks and a file type chart](docs/theme-glacier.png) |
| Solar Flare | [Amber storage map on charcoal](docs/theme-solar.png) |
| Ultraviolet | [Violet scan dial and progress readings](docs/theme-ultraviolet.png) |
| High Contrast | [Black background, bright boundaries and a labelled admin badge](docs/theme-contrast.png) |
| Skyline | [Blue city skyline and Storage map](docs/theme-skyline.png) · [Rooftop home screen](docs/skyline-home.png) |
| Atlas | [Contour lines on warm paper](docs/theme-atlas.png) |
| Aurora | [Northern lights over navy panels](docs/theme-aurora.png) |
| Graphite | [Lime highlights and precision markings](docs/theme-graphite.png) |
| Sea Glass | [Pale blue and green facets](docs/theme-sea-glass.png) |
| The Developer | [Axi Gold on charcoal panels with square controls and a terminal header](docs/theme-developer.png) |

**The Developer** follows the [Axi design guidelines](https://github.com/darkharasho/axi-design/blob/c1aee40d7e7cc64ab363607dabdc8ab017ff86d8/docs/RULES.md). It uses solid panels, hard shadows and angular icons. The other themes keep their own colours.

Open **Highlight colour** below the previews to choose one of 12 Axi swatches or enter six hexadecimal digits with an optional `#`. Try `#3B82F6` for Electric Blue. DiskLens keeps the exact swatch and lightens dark colours where text needs more contrast. Saved colours, including the old Amber Gold (`#FFC440`), carry over. **Use default** selects Axi Gold (`#FFC53D`).

![The Developer highlight picker with Axi Gold selected and a custom hex field](docs/developer-highlight.png)

Choose **Use colour** to return to Themes and **Save settings** to keep the change. Cancelling the colour dialog restores the previous highlight. Cancelling Settings also undoes any colour you just accepted. Switching to another theme keeps your choice for the next time you use The Developer.

The header, in-app icons, charts and scan indicators follow the theme immediately. The desktop launcher keeps the original package icon. During a scan, the gear offers only [progress indicator choices](#choosing-a-progress-indicator).

#### Preferences and older versions

If you save Skyline and go back to Beta 10 or earlier, the older build uses session defaults and leaves your saved settings intact. To keep using your preferences in Betas 6–10, save another theme before switching back.

The seven original themes with the default highlight use the original `DiskLens.theme.v1` record. Saving a new theme or a custom highlight uses `DL.theme.2` in the same space. Older builds, including 1.0.0 and Beta 5, use session defaults and leave the file intact when they encounter that record. To share preferences with those builds again, select **The Developer → Highlight colour → Use default → Use colour**, choose one of the original seven themes and save. Previewing and cancelling leaves the file unchanged.

DiskLens keeps its preferences in `$XDG_CONFIG_HOME/iruixos-disklens.conf`, normally `~/.config/iruixos-disklens.conf`. Upgrading retains the existing animation and any saved scan profile and custom pacing. The AppImage and native build share the file. **Remember desktop preferences on this device** is on by default. Turning it off and saving resets the stored values and keeps only the opt-out. Other changes last until you close this window. If the file is unavailable, use **Apply for session**. Interface size needs writable storage.

The [AppImage update choices](#appimage-updates) are saved separately. Turning off desktop preferences leaves those choices unchanged.

No scan paths, selected targets, filters, results, administrator access, external drive or snapshot choices are saved. The scan and authentication controls always require explicit action.

### Returning Home

Choose **Home** to the left of **Overview** to return to **Ready to scan**. In a narrow window, look for the house icon. Home keeps your selected target, performance profile, switches and scan mode. From there you can adjust the options or choose **Scan target** to select something else.

Use **Back to results** to return to the same tab, search and selection. If the report contains protected data, the button reads **Back to admin results**. Neither action starts a scan or asks for a password. Home is unavailable while a scan or authorization request is in progress.

![Ready to scan with a Back to results button under the scan controls](docs/home.png)

#### Admin helper updates on Home

**Ready to scan** shows **Admin helper update available** when DiskLens recognises an older installed helper. The message includes the installed version and the version that ships with this build.

![Home showing the installed and available admin helper versions and the Review update button](docs/helper-update.png)

Choose **Review update…** to see the [package and installation command](#installing-the-admin-helper). Close the dialog to defer the update. You can keep using standard scans. Opening the dialog leaves your previous results and scan options intact.

DiskLens checks local version information in the background at launch, when you return Home and when the app regains focus on Home. On Bazzite and Fedora Atomic, **Restart required** replaces the update offer when a helper change is staged. The notice clears after DiskLens detects the new version. If an installation is in progress, wait for the final result in the installer. For a first-time install or an unknown version, open **Settings → About**.

### Choosing what to scan

Open **Scan target** from the start screen or beside **Rescan** after a scan finishes or stops. In a narrow results window, look for the folder button. The **Home** tab inside this picker selects your Linux home folder. The house button in the main window opens [scan setup](#returning-home). To open the picker directly on launch, use the following command or add `--choose-target` to the native launcher. **Cancel** returns to the screen you came from without scanning.

```sh
./DiskLens-1.1.1-x86_64.AppImage --choose-target
```

| Tab | What DiskLens scans |
| --- | --- |
| **All drives** | All supported internal mounts. Enable **Include external drives** to include removable storage. |
| **Drives & mounts** | Check a drive to select its current mounts or choose individual mount points. **Rescan** repeats that selection. Reopen the picker to add newly mounted volumes. |
| **Home** | Your own home folder, including hidden entries on that mount. |
| **Folder** | Expand a mount and select a folder, or type an absolute path or a path such as `~/Games`. |

![Selecting a drive or individual mounts in the target picker](docs/targets.png)

**To browse somewhere else after a Home or folder scan**, clear the path in **Folder**. The available mounts return immediately. You can also type a path and press **Tab** to see its subfolders. Browsing leaves the current results in place.

![Choosing a folder from an expanded mount](docs/picker.png)

DiskLens looks up the mounts each time you open **Scan target**. It lists one folder at a time with your normal desktop permissions. In administrator mode the picker can also show protected folders already in the current report. Turning off **Admin mode** clears protected results and paths.

Choose **Start scan** or **Scan as admin** in the picker to begin. External drives always require opt-in. DiskLens checks the selection again before scanning. If a mount has changed or disconnected, choose it again. Folder scans stay on one mount, skip symbolic links and reject paths inside identified snapshots or unverified Btrfs subvolumes. To inspect historical data, scan the containing mount with **Include snapshots** enabled.

Right-click a live folder on Overview, Drive tree, All items or Storage map and choose **Rescan this folder** to create a separate report. This can reveal entries missing from a condensed list. DiskLens replaces the previous report when the scan succeeds. **Stop** or an unavailable folder restores the previous view during a focused rescan in the same mode. To return to a full scan, choose **Scan target** → **All drives**. The selection lasts for this session only.

**Space used** follows the target shown above the card. For example, if two selected mounts share a Btrfs filesystem, DiskLens adds the live entries it can scan on those two mounts. Other mounts on the same filesystem contribute nothing to this subtotal. A folder scan counts the entries inside the folder and leaves out the starting directory itself.

**Partial** marks an incomplete count. If you see a dash, DiskLens has no usable measurement yet. A successfully scanned empty folder shows **0 B**. Open **Scan details** for skipped paths, per-mount counts and the separate **Whole filesystem usage** figure.

![A partial selection of two mounts showing the space counted on the accessible mount](docs/mounts.png)

![The Space used card for a single folder](docs/folder.png)

### Sleep, restart and shutdown

**Before sleeping, restarting, shutting down or logging out, wait for the scan to finish or press Stop and wait for the results screen.** Pausing keeps the scan and its protections active.

DiskLens requests the protections selected in **Settings → Power** only when a scan starts. The line below **Pause** shows whether each lock is held, unavailable or off. Turning off shutdown protection also disables DiskLens’s session logout cancellation request. The close button still asks you to confirm stopping an active scan.

- DiskLens requests separate [systemd-logind locks](https://systemd.io/INHIBITOR_LOCKS/) for sleep and shutdown. The shutdown lock covers restart too. A desktop can start closing applications before it asks the system to restart.
- On KDE Plasma Wayland, **Plasma logout guard active** means DiskLens has registered with the local session manager. DiskLens asks it to [cancel logout](https://github.com/KDE/plasma-workspace/blob/v6.8.4/ksmserver/logout.cpp#L188-L258) before [Plasma closes Wayland windows](https://github.com/KDE/plasma-workspace/blob/v6.8.4/startkde/plasma-shutdown/shutdown.cpp#L44-L105). If the guard is unavailable, other applications may close before Plasma reaches DiskLens.
- If the desktop or the window's close button asks DiskLens to quit during a scan, choose **Keep scanning** or **Stop scan**. After results appear you can close DiskLens normally. If Plasma also displays **Cancel Logout**, choose that option promptly to stay signed in. [KWin 6.8.4 can proceed after two minutes](https://github.com/KDE/kwin/blob/v6.8.4/src/sm.cpp#L392-L425) when waiting for windows to close.

DiskLens releases these protections when the scan finishes, stops or fails. The requests run as your desktop user and leave power settings unchanged. Scans can continue with limited protection. Forced actions, lid-close policies or a desktop that bypasses these requests can still interrupt a scan.

### Choosing a scan profile

On **Ready to scan**, click the gauge button labelled **Balanced** or your current profile. Pick a tab and select **Use profile**. You can also open **Settings → Scanning** before a scan or while reviewing results and choose **Save settings**.

| Profile | Worker priority | Break length | When to use it |
| --- | --- | --- | --- |
| Eco | Nice +19 | 24 ms | Give other apps more time while you work. |
| Balanced (default) | Nice +15 | 12 ms | Keep the usual pace for everyday use. |
| Performance | Nice +15 | 3 ms | Finish sooner when you can spare more disk activity. |
| Custom | Nice +15 to +19 | 2 to 30 ms | Adjust the two sliders independently. |

In **Custom**, moving either slider right reduces the impact on other apps. A higher nice value gives the worker lower CPU priority. Longer breaks spread disk requests out over more time. DiskLens remembers your custom values even when you choose a preset.

![Balanced preset showing worker CPU priority and break length](docs/profile.png)

![Custom profile with both sliders enabled](docs/profile-custom.png)

The profile takes effect when you choose **Start scan** or **Rescan**. Your current report stays visible and **Scan details** lists the profile that produced it. You can change the profile again after a scan finishes or stops. While waiting for authentication, scanning or paused, the profile is locked.

These settings apply to standard and administrator scans, including selected folders and snapshots. For administrator scans with different pacing from Balanced, install [helper 0.6.0alpha5 or newer](#installing-the-admin-helper). Changing the profile never starts a scan or asks for a password.

### Reading scan progress

The mount name and volume counter show where DiskLens is working. For example, **Volume 2 of 8 · 1 finished** means DiskLens has finished visiting one mount and is working on the second. A finished mount may have skipped entries. The number of files on each mount is unknown in advance, so the animation shows activity without a percentage or an estimated finish time.

![Classic bar and live progress on the second of two sample mounts](docs/progress.png)

| Reading | Meaning |
| --- | --- |
| Entries processed | Files and directories counted across the selected mounts, including entries in condensed results. Skipped entries have their own counter. |
| Recent rate | Entries per second over the last three seconds of traversal. A dash appears while the sample builds up, during pauses and while preparing results. |
| Active time | Time since the scan began, excluding pauses. The final time in the footer includes pauses. |
| App memory | Current resident memory of the desktop process, sampled about once a second. A dash means the reading is unavailable. |
| Helper peak | Highest resident memory reported by the separate administrator helper during this scan. The two processes can share memory. |

**Show folder** reveals an abbreviated directory name for this scan only. DiskLens samples the open folder about twice a second and shows up to two trailing components. Choose **Hide folder** to hide it immediately. Each new scan starts with folder names hidden. Turn on **Always hide folder names during scans** under **Settings → Privacy** to remove the reveal button. **Mount names remain visible**, and the results screen shows paths when the scan ends. Keep that in mind when sharing your screen.

During a scan, [Counts unchanged](docs/progress-waiting.png) appears after five seconds without a change in the number of files, directories or skipped entries reported on the current volume. A slow device can take time to respond. DiskLens keeps working and never stops a scan just because the counts have stayed the same.

**Pause** freezes the counters and active time. **Resume** starts a fresh rate sample. [See the paused view in a small window](docs/progress-paused.png).

**Stop** changes to [Stopping](docs/progress-stopping.png) immediately. A disk operation already in progress can take time to return. Wait for the results screen before closing DiskLens or putting the computer to sleep. The footer tells you which [results](#system-impact) will be kept.

### Choosing a progress indicator

Open **Settings → Appearance → Progress indicator** to preview each animation without starting a scan. Select **Save settings** to keep your choice or **Cancel** to leave it unchanged.

- **[Circular](docs/circular.png)** is the default for new preferences and **Restore defaults**. Two rings turn in opposite directions around the DiskLens icon. Administrator scans show a gold shield.
- **Pyramid (experimental)** rotates in three dimensions. Light travels down the edges, around the square base and back to the tip. Each corner lights up as the wave reaches it. The colors follow your theme and turn gold for an administrator scan.
- **[Disk Stack (experimental)](docs/disk-stack.png)** shows three rotating platters. A sweep of light moves from one platter to the next. Each platter reflects your theme colors, with gold highlights during administrator scans.
- **[Classic bar](docs/progress.png)** shows a moving bar beneath the scan icon.

The animations loop to show activity without estimating a percentage. **Pause** freezes the animation and **Resume** continues it. **Reduce motion** keeps the preview and the scan indicator still. [Preview the standard and administrator dials](docs/circular-preview.gif).

While scanning or paused, click the gear to switch styles immediately. Between scans, right-click the gear for the same menu. DiskLens keeps your selection when preference storage is enabled. To override it for one launch, use `--progress=circular`, `--progress=classic`, `--progress=pyramid` or `--progress=disk-stack`.

```sh
./build/disklens --progress=disk-stack
```

![Three illuminated platters during a sample scan](docs/disk-stack.png)

![Pyramid lighting up during a sample scan with Show folder enabled](docs/pyramid.png)

**Returning to an older build.** If you save Pyramid or Disk Stack, Alpha 4 and earlier builds use their defaults and leave the settings file alone. Save Circular or Classic in Beta 1 or later before switching back if you want to keep sharing settings.

### Scanning protected folders

**Admin mode** appears in the footer only when the system bus lists the DiskLens helper as available to start. DiskLens checks at launch, when you return to the app and when you start a normal scan. These checks run without starting the helper or asking for a password.

You can choose **Admin mode** before your first scan or after a standard scan skips protected folders. Switching it on leaves any standard results visible. Choose **Start scan**, **Rescan** or a specific **Scan target** when ready. Each administrator scan can include files and folders owned by other accounts.

![Admin mode selected on the start screen before authentication](docs/admin-ready.png)

#### Installing the admin helper

**The AppImage is enough.** The 1.1.1 AppImage and native x86-64 release carry all three helper packages. DiskLens selects one using the host distribution and package tools. Standard scans and power protection work without a helper.

1. Open **Settings → About → Install admin helper…**. **Settings → Scanning → Admin helper…** leads to the same page. For an older installed helper, choose **Update admin helper…** or **Review update…** on [Home](#admin-helper-updates-on-home).
2. Review the package, version and command. Choose **Install here** or **Update here**. Use **Yes** or **No** when prompted. Your desktop handles authorization. DiskLens has no password field.
3. Keep DiskLens open until the package manager finishes. Wait for [confirmation](docs/helper-success.png) or review the output if setup stops. Open **Settings → About → Check again** to refresh the version.
4. Close Settings. Once the system bus offers the helper, **Admin mode** appears in the footer. Turn it on and [start a scan](#running-an-administrator-scan) when ready. Installing the helper leaves your scan mode and results unchanged.

| Desktop | What to expect |
| --- | --- |
| Arch Linux and CachyOS | [Review the Arch package](docs/helper-review.png). Confirm [pacman’s transaction](docs/helper-terminal.png) in the dialog and wait for the final package hooks. |
| Debian, Ubuntu and Linux Mint | [Review the DEB](docs/helper-debian.png). Confirm before `dpkg` begins. The required system libraries and services must be present. |
| Fedora Workstation and other conventional Fedora desktops | [Review the RPM](docs/helper-fedora.png). DNF uses the local package and asks for confirmation. |
| Bazzite Desktop Mode and Fedora Atomic | [Review the local RPM](docs/helper-atomic.png). Confirm before `rpm-ostree` stages the change. [Restart the computer](docs/helper-restart.png) when ready, then reopen DiskLens. |

**Bazzite and Fedora Atomic** use a system image. [Layered packages](https://docs.bazzite.gg/Installing_and_Managing_Software/rpm-ostree/) can slow down or block system upgrades if dependencies change. DiskLens uses the local cache and leaves reboot timing to you. After staging, Home and About show **Restart required**. The current system keeps its existing helper, if any, until restart. Reopening the app alone cannot activate the change. If the next boot cannot be checked, review `rpm-ostree status` and use **Check again**. Finish an existing system transaction before retrying.

**Package trust.** Only install a build you trust. The [signed update metadata](UPDATES.md) authenticates the whole AppImage, including the embedded packages. The local packages have no separate distribution signatures. DNF may display an OpenPGP warning. If your system policy requires a signed package, leave that policy in place and use standard scans.

**How setup works.** DiskLens presents the chosen package from [sealed memory](https://man7.org/linux/man-pages/man2/memfd_create.2.html). RPM tools require a filename ending in `.rpm`, so systemd exposes the bytes as a [read-only credential](https://man7.org/linux/man-pages/man5/systemd.exec.5.html) for the transaction. The desktop app keeps its read-only protections. A user service launches [pkexec](https://man.archlinux.org/man/pkexec.1.en) with terminal authentication disabled. Pacman also uses [util-linux script](https://man.archlinux.org/man/script.1.en) for a pseudo-terminal. The dialog displays plain text, retains recent output in memory and sends only explicit yes/no answers. Package managers keep their normal system logs.

If pacman or DNF asks a question the dialog cannot answer before confirmation, choose [**End input**](docs/helper-input.png). This closes the input stream without answering. Wait for the process to finish. If setup is still needed, choose **Back to review** and **External terminal…**. DiskLens keeps the window open during an active transaction.

**Other installation options**

- If desktop authentication is unavailable, choose **Back to review** and **External terminal…** after the attempt ends. The external terminal uses `sudo`. Where the in-app tools are missing, [the review window](docs/helper-setup.png) offers **Install in terminal** or **Update in terminal**. Wait for **You can safely close this terminal window.**
- **Copy command** copies the displayed command. The `/proc/…/fd/…` path belongs to this running DiskLens process. Keep it open until the command finishes. Copy a fresh command each time you reopen DiskLens.
- For a source build without a bundled package, or if your system blocks the in-memory path, see [standalone packages](#standalone-helper-packages). On an unrecognized system DiskLens leaves installation to your distribution and keeps standard scans available.

**Helper compatibility**

Helpers from **0.10.1** onward check Btrfs pool membership and detect missing block counts during administrator scans. Earlier helpers can report missing allocations as zero. DiskLens checks the active helper before requesting authorization for affected pools. It asks for an upgrade if it cannot confirm their scope. Other compatible scans remain available.

The helper uses two private, one-way Unix socket channels to pass scan controls and results on systems such as Fedora with SELinux enforcing. It speaks the same protocol as 0.10.0 and its previews from Alpha 3 onward and keeps the additional Stop checks introduced in **0.10.0alpha2**. The 0.9.0alpha1, 0.9.0alpha2 and 0.10.0alpha1 helpers still support all report features and the new progress display. Standard scans always use the scanner in the desktop app.

The **0.8.0alpha4** helper adds file lengths for **Apparent**. Earlier helpers still support **Allocated**. With one of those reports, DiskLens shows a dash in the apparent column and disables the apparent measurement in Overview and Filters. Updating the helper affects the next scan.

Helpers from **0.8.0alpha3** onward send modification times with indexed rows. With an earlier helper, **Modified** and **Last 30 days** are unavailable for that report.

The **0.8.0alpha2** helper and later versions retain the top folders for all three modes even when DiskLens condenses the index. With an older helper, the desktop can still compute all three from a full index. If folder rows are missing, **Independent folders** uses the retained folders. If file or folder rows are missing, **Direct contents** uses the retained files. DiskLens marks these rankings **Indexed only** and explains the limit in **Scan details**.

Helpers from **0.8.0alpha1** onward send the complete file category totals collected during a scan. Earlier compatible helpers supply the retained file names, so the desktop can reconstruct complete totals when all file rows are available.

Helpers from **0.6.0alpha8** onward preserve the Top 20 for **Largest overall** and **Largest files** in condensed administrator scans. The **0.6.0alpha7** helper supports full live progress but can retain fewer than 20 candidates per group when the index fills up. Earlier compatible helpers show **Basic progress** during traversal, with volume number, counts, recent rate, active time and app memory.

The **0.6.0alpha5** and **0.6.0alpha6** helpers still support all scan profiles. For earlier compatible helpers, choose **Balanced**. Custom settings identical to Balanced use the same request.

Helpers 0.6.0alpha2 through 0.6.0alpha4 support selected targets and show the live subtotal during snapshot scans. The 0.6.0alpha1 helper supports selected targets and returns the final total when the scan finishes. If a helper cannot accept your target or profile, DiskLens keeps your results and waits for you to choose how to proceed. It never retries with a different profile or expands a request to all drives.

For **All drives**, helpers 0.5.3 through 0.5.6 still support **Include snapshots**. Helpers 0.5.0 through 0.5.2 support all-drive scans with snapshots off. Close earlier versions of DiskLens before installing the helper.

#### Standalone helper packages

For a manual installation, download **only** the matching package and its `.sha256` file from the same trusted release. Open a terminal in their folder. Review the command for your distribution. The install runs only if the checksum matches. Each helper package has version `1.1.1-1`.

**Arch Linux and CachyOS**

```sh
file=disklens-admin-1.1.1-1-x86_64.pkg.tar.zst
sha256sum -c "$file.sha256" && sudo pacman -U --needed "./$file"
```

**Debian, Ubuntu and Linux Mint**

```sh
file=disklens-admin_1.1.1-1_amd64.deb
sha256sum -c "$file.sha256" && sudo dpkg --refuse-downgrade --install "./$file"
```

**Fedora with DNF 5**

```sh
file=disklens-admin-1.1.1-1.x86_64.rpm
sha256sum -c "$file.sha256" && sudo dnf '--disablerepo=*' install --no-allow-downgrade "./$file"
```

**Bazzite and Fedora Atomic**

```sh
file=disklens-admin-1.1.1-1.x86_64.rpm
sha256sum -c "$file.sha256" && sudo rpm-ostree install --cache-only "./$file"
```

When replacing an older local layer, add `--uninstall=disklens-admin` after `--cache-only` in that same command. Restart your computer once the new deployment is ready. To remove the layer later, use `rpm-ostree uninstall disklens-admin` and restart.

**Older release only**

If you are using DiskLens 0.4.0, its original helper command is included here for reference.

```sh
sha256sum -c disklens-admin-0.4.0-1-x86_64.pkg.tar.zst.sha256 &&
sudo pacman -U ./disklens-admin-0.4.0-1-x86_64.pkg.tar.zst
```

#### Running an administrator scan

Launch DiskLens normally, including after installation. The desktop window refuses to start as root. The system bus starts the helper on demand. There is no service to enable at boot.

- Enable **Admin mode**, then choose **Start scan** or **Rescan**. If you use the target picker, choose **Scan as admin** there. Authenticate in your desktop's [polkit](https://polkit.pages.freedesktop.org/polkit/polkit.8.html) prompt. The supplied policy requests fresh administrator authentication for each scan in an active local session. DiskLens never handles your password. If you cancel or access is denied, your previous results and the options you chose before opening the picker remain in place.
- The helper checks the requested CPU priority and break length against the same limits as the desktop app. It discovers mounted drives itself and checks the requested mount identities, folder path and external-drive permissions against its own inventory. It also accepts snapshot and scan controls. It passes names, sizes, filesystem usage and scan metadata back to the requesting window and exits. After drive discovery, a second filesystem restriction prevents the helper from opening regular files for reading. Protected names and paths may be sensitive, so take care when sharing screenshots.
- On the start screen, **Admin selected** means DiskLens is waiting for your scan request. While viewing standard results, the gold **Admin mode** button indicates your choice for the next scan. A gold **Admin scan** banner appears after authorization and stays visible while paused. **Admin results** identifies the completed report.
- Changing **Include snapshots** or **Include external drives** keeps the current mode and report. Only starting another administrator scan requests authorization again.
- Turn off **Admin mode** to clear protected results and the administrator target. DiskLens restores your previous standard report, including the original target, tab, search, filters and selection. The report shows the earlier scan. Select **Rescan** to refresh it.
- If your first scan used Admin mode, the standard dashboard shows empty rankings and dashes until you choose **Start scan**. Only **Home** takes you back to setup. Switching modes while already on Home keeps you there.
- Every launch starts in standard mode. Opening a location always uses your desktop permissions, so protected paths can still be inaccessible in Dolphin.
- **Scan details** can still report skipped entries. Locked volumes, excluded filesystems, disconnected drives, memory limits and additional security restrictions can prevent a complete scan. If authentication is unavailable, check the helper installation, system D-Bus and your desktop's polkit agent.

![An administrator scan with gold accents and a separate memory reading for the helper](docs/admin-scan.png)

![Standard dashboard after turning off Admin mode without an earlier standard scan](docs/standard-empty.png)

### Opening a location

Select a row in **Drive tree** or **All items** and choose **Open file location** or **Open folder location**. You can also right-click a result on any tab. A file is revealed in its parent directory. A folder opens directly. DiskLens checks the path and mount before handing off to the desktop. Rescan if a drive has been unplugged or remounted.

DiskLens requests [FileManager1](https://www.freedesktop.org/wiki/Specifications/file-manager-interface/) through the desktop session bus. On KDE this can open Dolphin. If the service is unavailable, DiskLens asks the [desktop portal](https://flatpak.github.io/xdg-desktop-portal/docs/doc-org.freedesktop.portal.OpenURI.html) to open the directory. That fallback may leave the file unselected. The external file manager runs with its usual permissions.

The footer shows the version and links to [iruixos.com](https://iruixos.com). The box opens on hover and keyboard focus when motion is enabled.

### Filtering results

1. After a scan, open **All items**. Choose a drive or leave **All drives and mounts** selected. You can also start from [File types → Show files](#reading-file-types).
2. Open **Filters**. Choose **Allocated size** or **Apparent size**. Try **Files > 1 GiB**, enter `mkv, mp4` under **File extensions**, then select **Apply filters**. Combine it with **Last 30 days** to find recently changed videos.
3. Refine the search by name at any time. When advanced filters are active, **Clear all** removes the name, type, drive and advanced filters. Inside the dialog, **Reset** clears just the dialog choices. **Cancel** or Escape leaves the current results unchanged.

![Filter items dialog with quick choices and controls for type, extensions, size, hidden items, source and dates](docs/filters.png)

| Filter | How it works |
| --- | --- |
| Name | Each word must occur somewhere in the filename or folder name. Word order and letter case do not matter. Use `"river crossing"` for a phrase. |
| Wildcards | A pattern matches a whole name. `*` matches any length and `?` matches one Unicode code point. Try `backup-??.tar.*`. Put a wildcard in quotes to find it literally. |
| File extensions | List the suffixes to match, separated by commas, spaces or semicolons. `mkv`, `.MKV` and `*.mkv` are equivalent. `tar.gz` matches that full suffix. A dotfile such as `.config` has no extension. |
| [Allocated or apparent size](#comparing-allocated-and-apparent-sizes) | **Larger than** excludes the limit. **Up to and including** includes it. Leave either blank for no limit. Each accepts decimals and its own unit from B to TiB. Folder sizes include the scanned contents, even when the contents do not match the filter. |
| Hidden items | Include, exclude or show only names starting with a dot and items inside dot folders below the scan root. |
| Source | Choose live data, snapshots or both. Enable **Include snapshots** before scanning to search identified Btrfs snapshots. A File types category fixes the source. Choose **Files** to change it. |
| Modified | **Last 30 days** runs from the same local time 30 days ago through now. Specific dates include the entire local day at each end. A folder uses its own modification time. Hover over an item for the recorded time. Entries without a date are omitted only when a date filter is active. |

Advanced filters list each matching row separately. The [compact layout](docs/filters-compact.png) keeps the active filters visible. Hover over a shortened summary for the full list. The scan totals above the list stay unchanged. **Indexed only** means some items contributed to the scan totals without retaining searchable rows. Scan a smaller target for more detail.

These filters use the metadata in memory. They do not read file contents, initiate another scan or save search terms to preferences. A rescan of the same target reapplies compatible filters. Switching off snapshots for the next scan clears any snapshot-only selection. If the next report has no file lengths, DiskLens clears apparent bounds and keeps the other compatible filters.

### Results and selection sizes

The bar below **All items** shows the allocated and apparent sizes of your current results. Adjust the search, filters or visible mounts to narrow the total. The summary above the table still describes the scan on the visible drives.

![Four results totalling 44 GiB, with two selected files totalling 28 GiB](docs/selected-items.png)

- **Ctrl-click** to add or remove individual rows. **Shift-click** selects a range. **Ctrl+A** selects the rows in the current view. The second total shows the selection alongside all results.
- **Clear** or **Esc** clears the selection and keeps the search. **Clear all** removes the filters. **Open location** and **Show in tree** require one selected row.
- Sorting preserves selected items. Replacing the result set clears a group selection. DiskLens can restore a single path after a rescan.

Hover over a total for exact byte counts. Folder sizes include their contents even if a filter hides some children. Selecting a folder and a child counts the child once. A hard link marked as already counted adds no extra bytes. Snapshot roots have their own sizes, separate from the live folder. Shared blocks can repeat, so totals cannot predict how much space a deletion would free.

**≥** marks a lower bound and **—** means the measurement is unavailable. With **Indexed only**, totals use retained rows. A retained folder can include unlisted content.

### Finding an item

**All items** starts with folders collapsed. Expanding a folder reveals its direct children. Their space is already included in the folder size. The item count includes entries inside closed folders. Browsing uses the existing scan.

- **Search by name** looks inside closed folders too. In the grouped view, matching folders appear once. Expand one to browse its contents, including any further matches. The result count reflects these groups. After a short typing delay, DiskLens searches the current scan in the background. While **Searching…** is visible, the previous list stays on screen. Only the latest query and filters can replace it.
- **Files** lists individual files across folders, largest first by default. **Directories** hides files and keeps the hierarchy until an advanced filter is active. Use the drive selector to limit either view to one mount.
- **Show in tree** reveals a selection under its mount in **Drive tree**. You can switch back to **All items** without losing the branches you opened.

When you rescan the same target in the same mode, DiskLens remembers the tab, directory ranking mode, search, filters, sort order, expanded drive, both trees, the active map location and the current file category. It matches folders and selections by mount and path. A removed drive, renamed entry or condensed list can leave a selection unavailable. If the selected mount disappears, the filter returns to all mounts. Switching between standard and admin scans clears the search and saved paths. Closing the app discards this navigation state.

![DiskLens All items with one folder expanded and other folders collapsed](docs/items.png)

Screenshots use synthetic test data.

## Reading the timers

- With **All drives**, **Space used** shows how long Linux took to answer the `fstatvfs()` calls. This measurement can appear before the folder scan finishes.
- For a specific target, **Space used** updates as DiskLens counts entries. The `fstatvfs()` timing appears beside the whole-filesystem measurement in **Scan details**.
- **Directories**, **Files** and **Skipped** share one scan. Each **Last at** time marks when that particular count most recently increased, measured from the start of the directory walk. For example, if the final skipped entry occurs 5 seconds into a 90-second scan, its timer stays at 5 seconds.
- These times exclude pauses, authentication and the final sort. A dash means no event occurred or the helper did not provide timing data. The footer shows total elapsed scan time, including pauses and ranking. Longer scans use minutes and seconds (for example, **15m 23s**) and include hours after the first hour.

## What the sizes mean

For **All drives**, **Space used** comes from the [filesystem statistics](https://man7.org/linux/man-pages/man3/statvfs.3.html) Linux reports at scan start. DiskLens subtracts free blocks from total blocks and multiplies by the fragment size. It counts each measured filesystem once, even when it has several mounts. For example, a Btrfs filesystem mounted at both `/` and `/home` contributes once. A separate boot partition contributes its own usage and capacity.

In **All drives**, **Space used · Partial** means that Linux supplied usage and capacity for only some filesystems. **Scan details** lists unavailable mounts. During an admin scan the partial subtotal appears when the helper returns the mount details.

For a specific target, **Space used** sums allocated blocks for live files and folders in the selection. A directory and its descendants contribute their own allocations once each. Hard links count once and shared blocks from reflinks can still appear more than once. This subtotal does not measure how much storage you could recover. **Partial** means entries were skipped, the scan stopped or DiskLens could not identify some subvolumes. The **Directories** and **Files** counters include historical entries when you choose to scan snapshots.

### Btrfs snapshots

[Btrfs snapshots](https://btrfs.readthedocs.io/en/latest/btrfs-subvolume.html) can reference blocks that are also used by live files and other snapshots. By default DiskLens leaves identified nested snapshots out of the lists, rankings and item counts. This avoids walking historical copies during a normal scan. Whole-filesystem usage includes snapshot storage as reported by Linux. A selected target's **Space used** excludes identified nested snapshots, even while viewing the **Snapshots** rankings.

DiskLens checks the parent UUID of nested Btrfs subvolumes. Ordinary folders named `.snapshots`, live subvolumes and separately mounted roots remain eligible. If the kernel cannot identify a candidate, DiskLens keeps it in the scan. **Snapshots uncertain** appears on Overview in both ranking views. Unidentified snapshots may contribute to live totals. See **Scan details** for the warning.

With **Include snapshots** on, each identified snapshot starts a separate size calculation. For example, a `.snapshots` folder containing two snapshots and index files shows only the live folder and index sizes. **Drive tree** and **All items** label that subtotal **Live only**. Expand the folder to see each snapshot and its contents. A snapshot root has no percentage of its parent because its bytes are counted separately.

**Snapshot references** in **Scan details** adds the file allocations across historical copies. If two snapshots each reference the same 10 GiB file, those references can add up to 20 GiB even if the file occupies only 10 GiB. This figure can exceed drive capacity. DiskLens cannot determine the exclusive storage of a snapshot or how much deleting it would free. For overall usage, open **Scan details** or choose **All drives**.

![Snapshot rankings shown separately from live results](docs/snapshots.png)

### File and directory sizes

- The scanner reads directory entries and file metadata. The same metadata request supplies both [allocated and apparent sizes](#comparing-allocated-and-apparent-sizes). Changing the display units or rounding leaves the byte counts, sort order and filter results unchanged.
- A dash in the allocated size column means that the [kernel measurement](https://man7.org/linux/man-pages/man2/statx.2.html) is missing. DiskLens retains any known file length, marks totals as partial and excludes missing values from allocated size rankings and change estimates. A valid zero, for example for a sparse file, still counts as zero.
- Whole-folder sizes include descendants up to each mount or snapshot boundary. In **Largest overall**, parent and child sizes overlap. Adding these rows together will overstate usage. Each mount is scanned separately. Mount roots appear in **Scan details** and stay out of the rankings.
- Hard links appear as separate names with both sizes. Their blocks and file length count once in totals and rankings, under the first name encountered. Repeat directory identities such as bind aliases are skipped. Copy-on-write snapshots and reflinks can share physical blocks across different files. DiskLens cannot tell how much space removing an entry would free.
- Results cover the accessible entries seen during the scan. Files can change mid-scan. Filesystem metadata, reserved blocks, compression and inaccessible entries can affect the difference from the system's usage total.

## System impact

Every [scan profile](#choosing-a-scan-profile) uses one worker and visits volumes sequentially. DiskLens requests [lower CPU priority](https://man7.org/linux/man-pages/man2/setpriority.2.html) and [idle I/O priority](https://man7.org/linux/man-pages/man2/ioprio_set.2.html) for that worker. It keeps an existing lower CPU priority. Support for I/O priorities varies by scheduler. During traversal the worker takes a break after 512 directory steps or about 6 ms of work, whichever comes first. The profile sets the break length, including during large sorts. The dashboard refreshes four times per second during a scan.

Scanning still involves disk access and can wake a sleeping disk. Pause and Stop take effect between operations. A slow or stalled device may delay them. Once a scan finishes, DiskLens stops scanning and polling. It keeps the current results in memory for browsing.

During the initial scan or an all-drives rescan, **Stop** keeps the counts and mount totals collected so far. When a focused rescan can restore a previous report, that report takes precedence. If you stop during collection with up to 8,192 indexed entries, DiskLens can finish ranking that small list. Larger interrupted scans and interruptions while condensing or ranking can show **Stopped · Totals only**. Open **Scan details** for the totals or **Rescan** to browse individual entries. The scan protections stay active until processing ends.

The scanner sets an estimated index budget of one eighth of available memory at scan start, capped at 1 GiB per scan. It also considers visible cgroup v2 memory limits. The budget accounts for indexing, sorting and filtering. An all-drives rescan can retain a compact copy of the previous paths and sizes in memory. DiskLens skips the comparison when its reference or temporary indexes exceed the estimated budget. The desktop interface and libraries use additional memory. During an administrator scan, DiskLens can keep one previous standard report in memory so you can return to it instantly. Home reuses the current report. Closing DiskLens releases these reports.

When the index fills up, DiskLens keeps scanning the remaining folders and selected mounts. In a **Condensed list**, totals and folder sizes include entries that no longer have individual rows. The desktop scanner and matching helper keep up to 20 candidates per measurement and ranking mode for Live and Snapshots separately. A long sparse file can still lead the apparent ranking when its allocation is small. Search and browsing cover only the retained rows. **Scan details** shows how many files and directories were counted without individual rows on each mount.

**Partial results** means some entries could not be counted or the scan was stopped. For example, if the space reserved for tracking hard links fills up, DiskLens skips new hard links it cannot count reliably and reports them as skipped. Condensed and partial results can occur together.

## Filesystem coverage

DiskLens works with **mounted local volumes** on identifiable block devices. Linux must already have a driver for the filesystem. The drive name identifies the backing disk, such as `nvme0n1`. Each mount point has a separate entry in **Drive tree**, including nested mounts and separately mounted Btrfs subvolumes. Hover over an entry to see its mount path, volume label when available, and device. A repeated bind mount is marked **Already counted** when the same directory was reached through another path. Recognised network shares appear as excluded.

| Filesystem family | Recognised formats |
| --- | --- |
| Linux | Btrfs, ext2, ext3, ext4, XFS, F2FS, JFS, NILFS2, bcachefs and ReiserFS |
| Windows and removable storage | FAT12, FAT16, FAT32, exFAT and NTFS, including [NTFS3](https://docs.kernel.org/filesystems/ntfs3.html) and NTFS-3G |
| Other local storage | HFS, HFS+, UDF, EROFS and SquashFS on supported devices |

Linux can identify a [FAT volume](https://docs.kernel.org/filesystems/vfat.html) as `vfat`. When udev provides the version, DiskLens displays FAT12, FAT16 or FAT32. Similarly, NTFS-3G and other FUSE block drivers can appear as `fuseblk`. DiskLens uses available udev type information to label those volumes. It keeps a generic label when the information is missing.

DiskLens uses Linux mount information, kernel device data and available udev properties. It follows the backing devices of encrypted volumes, LVM and software RAID. USB, SD, removable and detected external devices are opt-in. Unusual hardware bridges can make physical drive classification ambiguous.

For Btrfs, DiskLens checks the [member devices and their missing flags](https://btrfs.readthedocs.io/en/latest/Administration.html#uuid-devinfo). If any member is external, the whole pool requires **Include external drives**, including subvolumes and folder targets. When a device is missing or the pool cannot be identified reliably, DiskLens excludes that filesystem from both scan modes. See **Scan details** for exclusions.

The scanner includes hidden files. It excludes symbolic links, special files, virtual filesystems, network shares, unsupported filesystems and unidentified storage. It never mounts, unlocks or repairs a drive. A volume must already be mounted and visible to the scanner.

## Read-only protections

The scanner cannot edit, move or delete scanned items. It never opens scanned regular files to read their contents. DiskLens keeps no scan database and sends no telemetry.

When you request or enable [AppImage updates](#appimage-updates), a separate process running as your user contacts GitHub over HTTPS. GitHub receives the normal connection information and requests for release metadata and matching assets. DiskLens sends no scan paths, results, account tokens or administrator credentials. The updater stores only the automatic check choice, interval and pre-release choice in `$XDG_CONFIG_HOME/iruixos-disklens-updates.json` or `~/.config/iruixos-disklens-updates.json`. Windows sharing a profile use a sibling `iruixos-disklens-updates.lock` file when saving preferences. Downloads and recovery records stay in a private directory beside the AppImage. The updater has no administrator role.

The desktop app opens its own preferences file before applying [Landlock](https://docs.kernel.org/userspace-api/landlock.html). It keeps that file descriptor to update the animation byte and optional fixed-length scan and interface records. Opening an existing file preserves its contents until you explicitly change a choice. Older releases can reject a newer settings format. It refuses to overwrite unrecognised files, symbolic links and hard links. The administrator helper receives only the requested scan options and has no access to the preferences file through this mechanism.

Before drive discovery or UI startup, Landlock blocks opening paths for writing, truncating files, creating files and removing items. A seccomp filter blocks metadata changes. Scanning requires both protections.

On mounts where reading directories can update access times, the scanner uses [O_NOATIME](https://man7.org/linux/man-pages/man2/open.2.html). Linux may deny that flag on directories owned by another account, even when their contents would otherwise be readable. DiskLens skips them. When scanning a whole mount, if a parent directory blocks traversal, DiskLens also tries your home folder on that same mount. A scan of a specific folder stays inside that folder. On some systems, only your home directory may be visible. One skipped directory can represent a whole subtree.

## Linux compatibility

Use the **x86-64 AppImage** for standard scans across the distributions below. It needs **glibc 2.39 or newer**, a desktop with Fontconfig and working OpenGL/EGL libraries, and a kernel that allows [Landlock ABI 3 or newer](https://docs.kernel.org/userspace-api/landlock.html) and seccomp filters. DiskLens stops if either protection is unavailable. The baseline CPU test used a virtual x86-64 CPU with SSE2 and no AVX.

| Distribution | Coverage during the 0.10 series |
| --- | --- |
| [Debian 13](https://www.debian.org/releases/trixie/) | Built the desktop on 13.8. Tested kernel 6.12, glibc 2.41 and Qt 6.8.2. |
| [Ubuntu 24.04 LTS](https://releases.ubuntu.com/24.04/), [26.04 LTS](https://releases.ubuntu.com/26.04/) and [26.10](https://releases.ubuntu.com/26.10/) | Tested the respective kernel and glibc pairs 6.8 / 2.39, 7.0 / 2.43 and 7.3 / 2.44. |
| [Fedora 44 and 45](https://packages.fedoraproject.org/pkgs/glibc/glibc/) | Tested Fedora 7.3.9 kernels, their FUSE modules and glibc 2.43 and 2.44 respectively. |
| Arch Linux and CachyOS | Tested both rolling library sets with glibc 2.44. CachyOS is the packaging host for the Arch package. |
| [Linux Mint 22.3](https://linuxmint.com/download_all.php) | Tested Mint release metadata with the Ubuntu 24.04 base. Tested Cinnamon’s Muffin window manager separately on X11. |
| [Bazzite 45](https://github.com/ublue-os/bazzite/releases/tag/45.20261217) | Use [Desktop Mode](https://docs.bazzite.gg/Installing_and_Managing_Software/AppImage/). Tested Fedora 45 libraries and a separate Btrfs [`/var/home` mount](https://docs.bazzite.gg/General/Installation_Guide/manual_partitioning/). See the field report below for standard scans. |

These checks used isolated runtime libraries, minimal virtual machines and virtual displays. The same AppImage rendered with KWin, Mutter and Cage on Wayland, and with Muffin and Xvfb on X11. The interface tests covered 80%, 100%, 125%, 135%, 150% and 200% scaling. Real graphics drivers, desktop power and logout policies, and file manager integration can vary. There are no separate KDE Plasma, GNOME or Cinnamon downloads.

**Helper coverage.** All the distributions above now have an [installer path](#installing-the-admin-helper) in the same AppImage. The helper needs systemd, the system D-Bus, polkit, libseccomp and compatible system libraries. The in-app installer uses the systemd user manager and a desktop authentication agent. The service is idle until you start an administrator scan.

During 0.10 development, the Qt setup window in isolated x86-64 guests drove real package transactions on Debian 13, Ubuntu 24.04, 26.04 and 26.10, Fedora 44 and 45 and an Arch-family system using CachyOS packages. A Mint 22.3 test used its release files on Ubuntu 24.04. A Fedora Atomic test verified staging, reboot and service activation for the Bazzite path. A Fedora 45 guest with SELinux enforcing tested installation and a scan of a protected folder. These tests ran offscreen with simulated authorization.

For 1.0.0, a Debian 13.8 virtual machine with an X11 desktop and a local user session also exercised the graphical polkit prompt. The in-app DEB upgrade from 0.10.1 succeeded. Cancelling an admin scan kept the previous report, approving it showed the protected file, and returning to standard mode hid it. A virtual USB disk required external-drive opt-in.

A Bazzite user reported regular use of DiskLens in standard mode on a computer with multiple drives. The report did not specify the Bazzite version. The optional admin helper was never installed on that system. Testing the helper on Bazzite and testing physical removable drives remain open.

## Running the AppImage

Put the AppImage and its matching SHA-256 file in the same directory. Verify the download, make the launcher executable if necessary, and run it as your normal desktop user.

```sh
sha256sum -c DiskLens-1.1.1-x86_64.AppImage.sha256
chmod +x DiskLens-1.1.1-x86_64.AppImage
./DiskLens-1.1.1-x86_64.AppImage
```

If you manage AppImages with Gear Lever, give it a copy of the AppImage to keep the original download alongside its checksum. Update the **iruixos DiskLens** entry. If you still see a separate **DiskLens** entry from before the rename, check that it points to the older AppImage before removing it in Gear Lever. The bundled helper is optional and requires a separate installation through [Settings](#installing-the-admin-helper).

The AppImage normally mounts its bundled files through FUSE before DiskLens starts. If FUSE is unavailable, you can [run with temporary extraction](#checking-your-desktop) or use the native build. Both use the same read-only scanner.

DiskLens supplies the themed window icon on X11 and on Wayland desktops that support the [XDG toplevel icon protocol](https://wayland.app/protocols/xdg-toplevel-icon-v1). The desktop decides where to display it. On other Wayland desktops, integrating the AppImage with your application menu can help the desktop find its icon. DiskLens does not install a launcher on startup.

### AppImage updates

**Optional Verity integration.** In Verity, open **Settings**, find DiskLens and choose **Link…**. Review the starting channel and schedule. Open the version in the footer in DiskLens to change them from either app. Verity handles scheduled checks for linked AppImages. Keep Verity running for those checks. A manual check still works when checks are paused. Each installation needs separate confirmation.

- **Keep this version** holds just this copy. Selecting a specific version also creates a hold. Resume updates to follow the channel again.
- Pause checks for 6 or 12 hours, one day, one or two weeks, one calendar month or indefinitely. Resume a global pause in Verity. Any individual pause stays in effect.
- Back up your settings and data before going back. Older releases may lack fixes or use different settings. Builds without Verity support keep their own preferences. If a version has no updater, use Verity to resume or select a newer compatible version.

The link shares update preferences locally through **coordination v1**. Unlink in Verity to use the app’s independent settings again. Verity never accepts an installation path or executable instruction from this record. [Technical details](UPDATES.md#sharing-update-choices)

On the first launch of a writable AppImage, choose **Manual only** or **Enable automatic checks**. Automatic checks are off until you enable them. Either choice lets you select the **DiskLens version** beside the iruixos logo at the bottom of the main window to check for updates when idle. The choices are saved immediately. In 0.10.1 and later, changing one setting preserves other settings edited in another open copy. Close older builds before changing these choices.

![First-launch choice for automatic GitHub checks](docs/update-choice.png)

**Check and download updates on startup** starts a background check as soon as the AppImage updater is ready. **Check again** selects startup only, hourly, or every 6, 12 or 24 hours while DiskLens is running. The default interval is six hours. **Include pre-releases** is off by default. Enable it to receive alpha, beta and release candidate builds, even if you already use a pre-release.

![Update interval and pre-release controls](docs/update-settings.png)

Updates come from [GitHub Releases](https://github.com/iruixos/DiskLens/releases). While a suitable signed release is unavailable, automatic checks stay quiet. A manual check reports the outcome. If you enable pre-releases, DiskLens reports incomplete verification when it cannot confirm that your copy is current. It rejects conflicting downloads for the same version, revision and edition. No GitHub account is needed. The desktop and scanner can run offline.

#### Checking for updates offline

If DiskLens cannot reach GitHub, you can keep scanning. Click the version in the footer for the [connection status and retry time](docs/update-offline.png). Choose **Try again** once you’re online. A failed download leaves the installed AppImage unchanged.

With periodic checks enabled, DiskLens waits one minute after a connection failure, then five minutes after the next failure, then 15 minutes. After those three retries or a successful check, the usual interval resumes. **Only on startup** and manual checks do not schedule extra retries. Turning off automatic checks cancels pending retries.

#### Download and restart

**Follow a download in the footer.** The version button shows the build being downloaded and the percentage received. Click it to see the same progress in the update window. Closing that window lets the download continue. At 100%, DiskLens verifies the file before offering a restart.

![Footer showing a DiskLens update downloading at 29 percent](docs/update-footer.png)

After verification the installed version returns and pulses until you decide to install. **Reduce motion** uses a steady dot and underline. **The Developer** always uses a steady diamond and underline. The restart dialog waits while DiskLens is minimized, another dialog is open, or a scan or authorization request is in progress. **Later** keeps the verified download. Select the version to return. Turning off **Include pre-releases** cancels the current preview offer and discards that pending preview. A normal quit leaves the installed version unchanged.

The footer, [progress display](docs/update-progress.png) and restart example below use temporary test builds. If you have a version earlier than 0.10.0alpha3, [install the AppImage manually](#running-the-appimage) first.

![Verified update with Later and Restart and install](docs/update-ready.png)

**Restart & install clears in-memory results**, including comparisons and administrator results. DiskLens reopens at **Ready to scan** in standard mode, with no scan started. The confirmation contains the new version and the notes included with that build. It appears once.

![Confirmation with scrollable offline release notes](docs/update-installed.png)

#### Choosing an AppImage version

Select the version in the footer and choose **Choose version…**. The list shows up to ten compatible, signed builds other than the installed one. Turn on **Include pre-releases** in the update window to see early builds too.

The list groups **Stable releases** above **Pre-releases** when both are available. A shield marks stable builds, with **Latest stable** first when available. A stack of layers marks pre-releases. The arrow keys skip the headings. **Refresh** retries an incomplete list and keeps the selected build if it is still available. **Back** keeps any update already waiting for you.

The date beside each version is its publication date on GitHub in your local time. Hover over a row for the time of day. If the date is unavailable, the verified build stays selectable.

![Version picker showing publication dates for stable releases and pre-releases](docs/update-versions.png)

Select a version and choose **Prepare downgrade** or **Prepare update**. DiskLens rechecks the release and verifies the AppImage. **Later** leaves the running version and update channel unchanged. **Restart & downgrade** or **Restart & install** replaces the current copy at its existing path and clears the current scan. Older releases may lack recent fixes or ignore newer settings.

![Verified downgrade awaiting restart](docs/update-downgrade.png)

**Finishing a beta cycle.** A newer stable release takes priority during normal checks from a pre-release. Installing stable from a pre-release automatically turns off **Include pre-releases**, whether you downgrade or update to the final release. Choosing a stable build explicitly also turns it off. This setting applies to all copies that share your update preferences. Your automatic check schedule stays the same, so a newer stable version may be offered again. Opt back in when you want to test another beta. Simply turning the option off leaves the installed version in place.

Keep the AppImage executable and writable in a directory you own, such as `~/Applications`. In-app installation needs Python 3.10 or later, OpenSSL 3, trusted HTTPS certificates and a filesystem that supports atomic exchange. Use manual updates if the file is managed by another tool or your environment cannot replace it. Source and native installs always use their normal manual upgrade path. The [optional admin helper](#installing-the-admin-helper) is a separate system package.

See [publishing, signature verification and recovery](UPDATES.md) for the release files and steps to test an upgrade.

### Checking your desktop

Run this from a terminal in your desktop session. The dashboard should appear once, close on its own and print a line ending in `dashboard rendered`. The check skips preferences, starts no scan and requests no administrator access.

```sh
./DiskLens-1.1.1-x86_64.AppImage --check-compatibility
```

If the launcher reports a FUSE error, try the same image with temporary extraction. To open DiskLens normally this way, omit the final `--check-compatibility` flag.

```sh
./DiskLens-1.1.1-x86_64.AppImage --appimage-extract-and-run --check-compatibility
```

The helper field reports the selected package manager and setup path. This check does not install a package, request authorization or test a protected scan. The platform field reports `wayland` or `xcb` (X11 or XWayland). On a machine without a display, `QT_QPA_PLATFORM=offscreen` checks rendering in memory only. If the check fails, include its terminal output and your distribution and desktop versions in a bug report. You can omit personal information and paths. `--version` alone skips the display and protection checks.

## Running the native Linux build

The 1.1.1 native package targets x86-64 Linux. It uses system Qt 6.8 or newer (Widgets, D-Bus, SVG and your desktop platform plugin), libSM, libICE, libseccomp, glibc 2.38 or newer and a libstdc++ providing `GLIBCXX_3.4.31`. The kernel must allow Landlock ABI 3 or newer and seccomp filters. The desktop program runs directly. You can optionally install the bundled administrator helper from Settings on the [supported distributions](#installing-the-admin-helper).

Extract the native archive and run the executable from the extracted directory.

```sh
./disklens
```

If no window appears, run `./disklens` in a terminal and read any startup errors. DiskLens checks its read-only protections before opening the dashboard and waits for you to start a scan. Use `./disklens --version` to check the version without starting the interface or testing those protections. If the package needs a newer runtime than your distribution provides, build from source.

## Building from source

The [1.1.1 release](https://github.com/iruixos/DiskLens/releases/tag/release-1.1.1) includes [`DiskLens-1.1.1-source.zip`](https://github.com/iruixos/DiskLens/releases/download/release-1.1.1/DiskLens-1.1.1-source.zip) for the desktop, scanner and helper. The separate [`DiskLens-1.1.1-third-party-sources.tar`](https://github.com/iruixos/DiskLens/releases/download/release-1.1.1/DiskLens-1.1.1-third-party-sources.tar) contains the [bundled library and runtime sources](THIRD_PARTY.md).

Use a C++20 compiler with `std::jthread`, GNU Make, pkg-config, Linux userspace headers, Qt 6 development packages for Widgets, D-Bus and SVG, Qt's resource compiler, and development files for libseccomp, libSM and libICE. The tests also use Qt Test, the Qt offscreen platform plugin and Python 3.11 or newer.

For the Qt 6.8 Wayland icon support, install the matching Qt Base private headers, Wayland client development files, `wayland-scanner` and the Wayland protocols package containing `xdg-toplevel-icon-v1.xml`. The Debian 13 portable build requires these at build time. Other Qt versions use their own platform plugin for window icons.

```sh
make -j3
make test
./build/disklens
```

If Qt's resource compiler is installed in a different directory, pass `RCC=/path/to/rcc` to Make. Build and test tools create files in the project and in a disposable test directory. Tests simulate mounted volumes, device metadata, power locks and desktop logout requests. They never start a system-wide scan, log out the user or restart the machine.

`make benchmark-changes` compares one million synthetic file paths in memory. It measures the cost of storing a reference and comparing both sizes, peak process memory and gaps in a 5 ms Qt timer. The test checks 100,000 growing files, 900,000 unchanged files and 1,000 folders.

`make benchmark-search` generates one million file records in memory. It measures how long DiskLens takes to rank files, build the tree, filter results and sort by Name, Location and Type. It also reports event loop responsiveness and peak process memory. The All items and Files searches, Video category and combined filters must each return 76,924 matches. The benchmark excludes drive access, typing delay and painting.

`make benchmark-large` runs both search and comparison against two million synthetic files and 2,000 folders. It verifies 153,847 search results and 200,000 growing files.

`make benchmark-profiles` creates 8,192 empty files in 64 temporary folders. It compares each profile with and without a simulated delay on metadata queries. The report includes elapsed time, CPU time, gaps between Qt timer events, peak memory, metadata requests per second, input blocks and worker priority. Set `TMPDIR` to a writable test directory to choose the filesystem. Results depend on the cache, scheduler and storage device.

`make release` runs the tests and packages the native executable, an archive with documentation and the source ZIP. Each packaging command updates `dist/<version>/SHA256SUMS` using the version reported by `build/disklens`. To verify the current build from the project root, run the following command.

```sh
(cd dist/1.1.1 && sha256sum -c SHA256SUMS)
```

The desktop entry and icon in `assets/` are available to distribution packagers.

`make appimage` builds a Type 2 AppImage from the current machine’s libraries and packages the native executable and source. It requires Python 3.11+, OpenSSL 3, pacman or dpkg-query, qmake6, Qt Wayland and SVG plugins, binutils, desktop-file-utils and squashfs-tools. The CPU and glibc requirements depend on the build host. Use the portable workflow below for the cross-distribution release.

### Verifying a complete local release

Use a normal account on an x86-64 Arch Linux or CachyOS host with the development dependencies above, the [helper build tools](#building-the-optional-admin-helper), bubblewrap and working unprivileged user namespaces. The release workflow compiles the scanner and desktop in a separate, trusted Debian 13 amd64 filesystem. It uses the host only to wrap the baseline scanner in a pacman package and verify the release.

Prepare the Debian root once outside the source tree. For example, on a Debian machine with [mmdebstrap](https://manpages.debian.org/trixie/mmdebstrap/mmdebstrap.1.en.html), current Debian archive keys and user namespaces configured, create an archive in an empty working directory.

```sh
tools=build-essential,pkg-config,python3,openssl,ca-certificates,binutils,libseccomp-dev,libsm-dev,libice-dev,libsystemd-dev,dpkg-dev,rpm,libarchive-tools,xz-utils
qt=qt6-base-dev,qt6-base-private-dev,qt6-base-dev-tools,qt6-qpa-plugins,qt6-svg-dev,qt6-svg-plugins,qt6-wayland,qmake6,libwayland-dev,libwayland-bin,libffi-dev,wayland-protocols
desktop=fontconfig,fonts-dejavu-core,libegl1,libgl1,libopengl0,libgles2,dbus-daemon,desktop-file-utils,squashfs-tools
mmdebstrap --mode=unshare --variant=minbase --architectures=amd64 \
  --include="$tools,$qt,$desktop" trixie disklens-debian13.tar https://deb.debian.org/debian
```

Transfer the trusted archive to the build host. Extract into a new empty directory as your normal user. Keep package metadata, licences and library symlinks intact. Refresh this environment as Debian publishes updates.

```sh
export DEBIAN_ROOT="$HOME/.cache/disklens-debian13"
mkdir -p "$DEBIAN_ROOT"
tar --no-same-owner --exclude='./dev/*' --exclude='dev/*' -xf disklens-debian13.tar -C "$DEBIAN_ROOT"
```

From a fresh DiskLens source tree on the Arch host, build and verify the release.

```sh
DEBIAN_ROOT="$HOME/.cache/disklens-debian13" PORTABLE_JOBS=3 make -j3 portable
python3 -B packaging/appimage/component_sources.py --cache "$HOME/.cache/disklens-sources" --fetch
(cd dist/1.1.1 && sha256sum -c SHA256SUMS)
make test-release
```

`make portable` builds the scanner with `-march=x86-64 -mtune=generic` in an offline bubblewrap sandbox. It uses `dpkg-deb` and `rpmbuild` there, then `makepkg` on the host. It compares the scanner, version marker, MIT notice and policy files in all three packages before embedding them in the native executable and AppImage. The Arch packaging step also runs offline in bubblewrap. Its private package database exposes the packaging tools and direct dependencies listed in `ARCH_BUILD_PACKAGES` in `package.py`. The release verifier checks that `.BUILDINFO` contains only those records and the generic build path. The Debian build also runs the desktop and helper tests. The builder checks package architectures, ELF CPU requirements and glibc symbols. It rejects builds above the baseline x86-64 tier or glibc 2.39. Only one CPU build belongs in a version folder.

The initial portable build produces 12 files. The [third-party source archive](THIRD_PARTY.md#maintaining-the-source-archive) brings the count to 13. With `--fetch` the archive builder uses curl to download any missing inputs. To use an existing archive, unpack its `debian/` and `runtime/` directories into the cache and omit `--fetch`. If the build root has changed, update the source file list before packaging.

After signing, `make test-release` requires exactly 16 regular files, including the signed checksum list. Leave extracted folders, symlinks and extra files outside that directory. The check verifies both signatures, all four standalone checksum files, launch permissions, archive contents, helper version and policies. It compares the desktop artifacts with the matching build and runs synthetic scan and admin tests with both system Qt and the extracted AppImage. You can repeat this step while `build/portable/<version>/` and the host build are available. That folder holds local test programs and the matching Qt Test library. Keep it out of the release. [Private D-Bus](#building-the-optional-admin-helper) and live desktop authentication are separate checks.

For [signed GitHub releases](UPDATES.md), update [CHANGELOG.md](CHANGELOG.md) with the exact version before building. Run `make test-updates` for offline protocol checks and `make test-update-pilot` for a disposable desktop upgrade and rollback. Sign the final image once. Re-run `make test-release` to verify both metadata files and the complete release. A signed version is protected against accidental repackaging.

### Testing AppImage compatibility

To build just the desktop on a Debian 13 amd64 system with the packages above, start in a fresh tree and run the following command. This omits the bundled helper packages.

```sh
CXXFLAGS='-O2 -g0 -march=x86-64 -mtune=generic' make -j3 PORTABLE=1 appimage
```

For other trusted library sets, provide directories containing matching copies of `ld-linux-x86-64.so.2`, `libc.so.6` and `libm.so.6`. Include that system’s graphics and Fontconfig libraries to test them too.

```sh
image=dist/1.1.1/DiskLens-1.1.1-x86_64.AppImage
python3 -B tests/compatibility.py "$image" /path/to/runtime/lib/x86_64-linux-gnu
```

The script checks the executable and every bundled Qt plugin, confirms the selected libc and libm, and renders the dashboard offscreen. Add `--platform wayland` or `--platform xcb` in the corresponding session. Use `--loader-only` for earlier DiskLens versions. These tests share the host CPU and kernel. Also run the [desktop check](#checking-your-desktop) on the actual target with FUSE and with extraction. The AppImage records the limiting files in `usr/share/doc/disklens/APPIMAGE-BUILD.txt` and carries licences in `usr/share/licenses/`.

### Building the optional admin helper

The helper additionally uses the libsystemd development files. Run `make test-admin` for the read-only restrictions, authorization, transfer checks and desktop controls. A separate test executable exercises the helper’s four scan methods with in-memory D-Bus messages. It checks approval, denial, malformed replies, timeouts and missing caller identities for both internal and external drive requests.

`make test-admin-bus` also exercises the transport on a disposable private bus with a test authorizer. It requires `dbus-daemon` and permission to bind a local socket. Both suites run as a normal user with synthetic drives. Neither installs the service or invokes your system’s authentication agent.

For an Arch-only development build, `make admin-package` runs the simulated tests and builds an unsigned local CachyOS/Arch package using makepkg, fakeroot, pacman, bsdtar and bubblewrap with unprivileged user namespaces. It verifies the packaged files and relinks the desktop with a copy of that package. Use `make portable` for the multi-distribution release. A source build without the archives still offers a checksum and installation command for the selected package. The standalone package and checksum go into the same version folder as the app. Other Linux packagers can build `make build/disklens-scan` and use the file destinations and modes in `packaging/admin/PKGBUILD`. Install the helper, service definitions and policies together in root-owned system paths. The helper has no setuid bit. Standard scans work without the package.

## Licences and source code

DiskLens and the optional admin helper use the [MIT licence](LICENSE). The iruixos cube, wordmark, animated credit, header layout, AppImage packaging and updater include work adapted from iruixos LinkWatch and Vocum. The AppImage uses shared Qt libraries under LGPLv3. See [third-party notices, source downloads and instructions for replacing libraries](THIRD_PARTY.md) or open **Settings → About → Licences** in DiskLens.
