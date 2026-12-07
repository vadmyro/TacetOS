# Sync

How the app copies the library to an iPod: which iPod can be synced, what is sent, how the library and the iPod are compared, the check of the free space, the copy of each file, the mirror mode with its preview, the eject at the end, the window and the button of the card, the journal, and the tests. It takes the copy part of `library-rules.md` section 12 (the reference) with the choices of D66 (Q9 fixed, Q20 and Q21 kept, Q22 fixed), and adds what a window needs that a script did not.

The words of `library.md` (library, root, areas, worker, cache) and of `device-state.md` (displayed state, operation, hold, journal) are used as they are. The look of the window is that of `home-screen.md` ("home" below) and `install-screens.md` section 1 ("screens" below).

**What is not here.** The sort of the inbox (`library-rules.md`): a sync never sorts, the files of `To Add/` are not sent (D74 point 3: nothing moves without a click). The conversion of the formats the firmware cannot read (P7.7) is section 17; the playlists (P7.5, `playlists.md`) and the music database (P7.8, `music-database.md`) plug into the places that section 3.3 keeps for them.

## 1. Words

- **Library side**: the four areas of the library, read from the disk at the time of the sync (not from the cache).
- **iPod side**: the same four folders on the music volume of the iPod.
- **Relative path**: a path from the root of the library or of the volume, with `/`, starting with the area: `Music/Rap/FR/Artist/Album/01 Title.mp3`.
- **Plan**: what a sync would do, made by comparing both sides (section 4). It only reads.
- **Run**: the writes of a plan on the iPod (section 6).
- **Mirror**: the mode where the run also removes from the iPod what the library does not have (section 7).

## 2. Which iPod

### 2.1 When Sync is offered

The card of an iPod shows a **Sync** button when all of these hold:

1. The displayed state is `ready` (`device-state.md` section 1.1): the music volume is mounted, readable and writable (detection gives `read-only` as `attention`, which has no Sync).
2. The file system of the volume is FAT32 (`vfat`, `msdos` or `fat32`, the kind of detection). An HFS+ volume is `attention` with `mac-format` and has no Sync.
3. The firmware line is `tacetos` or `custom` (`detection.md` section 10). Apple's firmware reads its own database and never sees files copied into `Music/`: on such an iPod the card offers Install TacetOS first (D75).
4. No progress file of the wizard exists for this iPod: a flow in progress comes first (screens section 1.1).

The state of the library does not hide the button: when the library is not `ready`, the window says so (section 9.1).

### 2.2 Which volume

The volume is the music volume that detection chose (`DetectedIpod.volume`), at its `mountPoint`. The app never looks for a volume by its label, as the reference did. The model of the iPod changes nothing in the sync: every model with TacetOS reads the same four folders.

### 2.3 What is never touched

**Only the four area folders are read, written or removed on the iPod**: `Music/`, `Podcasts/`, `Audiobooks/`, `Playlists/` at the root of the volume. The firmware folder, the folders of Apple's firmware, every other folder and every file at the root are never read or changed. The one later exception is the database of P7.8, which its own spec writes in the firmware folder at the end of a run (section 3.3).

An area folder is found on the iPod without regard to letter case (`music/` is `Music/`, and is renamed to `Music/`, section 4.4). To find it, the names of the folders at the root are listed; nothing below them is opened but the four areas. An area that is missing on the iPod is created, even when the library area is empty.

## 3. What is sent

### 3.1 The library side

The four areas, in the order `Music`, `Podcasts`, `Audiobooks`, `Playlists`, walked recursively. Each **regular file** and each **folder** is an entry, folders included even when empty (Q21: the genre folders appear on the iPod ready to receive files). `To Add/`, `Artists.tsv`, `Library.json` and anything else at the root of the library are never sent.

Left out, and never counted as anything (they are not music):

- names that start with `.` (hidden files, the `.<name>.tacetos-tmp` of a tag write, `library.md` section 5.3);
- `Thumbs.db` and `desktop.ini`, in any letter case;
- names that end with `.tacetos-rename` (a rules job, `library-screens.md` section 10.3.1).

Left out and **counted as skipped** (section 4.5): symbolic links (to a file or a folder: they are not followed, as the walk of `library.md` section 3), and folders that cannot be read (their entries are unknown). What the iPod holds at the path of such a link or folder is kept by a mirror, since what the library has there is unknown. When the library itself cannot be read, the mirror removes nothing.

Each entry carries its relative path, whether it is a folder, and for a file its size and modification time, read when the plan is made.

### 3.2 The iPod side

The same walk in the four area folders of the volume, with no name left out: hidden files are entries there (a mirror removes them like any other file, section 7.1). Symbolic links are skipped. A folder that cannot be read is counted, and nothing below it is removed by a mirror; neither is the folder itself, nor the folders above it.

### 3.3 Places kept for later steps

- **Conversion (P7.7).** The plan is made from a list of **sources**: for each file, the relative path it gets on the iPod, its size, its time, and the path of the file to read. Before P7.7 the list is the library side as it is. P7.7 changes only how the list is built (a file the firmware cannot read, or a lossless file with "save space" on, comes from the cache of converted copies, with an `.mp3` name). A converted copy keeps the time of its original, so the rule of section 4.2 works on it; when the size of the copy is not known yet, the times alone decide (section 17.4).
- **Playlists (P7.5).** The files of `Playlists/` in the library are not sent as they are: the app builds one iPod playlist per playlist of the library from the paths of this list of sources, stages it in the data folder and adds it to the list as a source (`playlists.md` section 7). The library side keeps only the folder `Playlists`.
- **Database (P7.8).** After the copies of a run that ended `done` or `done-with-errors`, a step `database` writes the music database in the firmware folder (`music-database.md` section 11). A plan with nothing else to do still compares the database with the iPod and, when it differs, holds one item **database** and is not up to date (`music-database.md` section 11.1). The step checks its own space (`music-database.md` section 11.3).

## 4. The differences

The plan is a **pure function** of the two sides and the mirror choice: `planSync(library, ipod, mirror)`. It reads no file itself, so every row below is a test on lists written by hand, sizes of 4 GiB included.

### 4.1 Matching

An entry of the library and an entry of the iPod **match** when their relative paths are equal without regard to letter case (Q9: FAT32 does not tell `Song.mp3` from `song.mp3`). Case is compared with the simple case folding of Unicode (`QString::compare` with `Qt::CaseInsensitive`), the way the file system of the iPod compares long names.

### 4.2 When a file is sent

A library file is **sent** when it has no match on the iPod (**copy**), or when its match differs (**replace**). Two files are the **same** when their sizes are equal and their times are equal within the slack:

- the times differ by at most `SYNC_TIME_SLACK` (2 s, the time resolution of FAT32); or
- the times differ by a whole number of hours, from 1 to `SYNC_HOUR_SHIFT_MAX` (14), within `SYNC_TIME_SLACK` (D75). FAT32 stores local time, so a change of summer time, or a volume written on another system, shifts every time on the iPod by whole hours. Without this rule every file would be sent again.

The contents are never compared. The table of `library-rules.md` section 12, with the rows that TacetOS adds:

| # | Situation | Result |
|---|---|---|
| 1 | New file | copy |
| 2 | Same size, times 1 or 2 s apart | same |
| 3 | Same size, times 3 s apart | replace |
| 4 | Same size and time, other content | same |
| 5 | Different size | replace |
| 6 | File changed on the iPod, with another time (Q20, kept) | replace: the library version wins |
| 7 | Same size, times 1 h apart, or 2 h, or 14 h | same |
| 8 | Same size, times 1 h and 3 s apart | replace |
| 9 | Same size, times 15 h apart | replace |
| 10 | Same size and time, name differs by letter case only (`Song.mp3` and `song.mp3`) | same, and the iPod name is renamed (section 4.4) |
| 11 | Different size, name differs by letter case only | replace, under the name of the library |
| 12 | Empty folder in the library | folder created on the iPod |
| 13 | Folder in the library, file of the same name on the iPod | `type-clash`: see section 4.5 |

### 4.3 Folders

Every library folder that has no match on the iPod is **created**, parents first. A folder that matches is kept. Folders are never compared by time.

### 4.4 Letter case

When a library entry and its match on the iPod differ only by letter case, the iPod entry is **renamed** to the name of the library (a file or a folder), through a temporary name `<name>.tacetos-case` in the same folder, since FAT32 cannot rename a name to itself in another case in one step. A rename moves no data. When the file is also sent (row 11), the rename is not needed: the copy writes the new name (section 6.2).

Two library entries of one folder whose names differ only by letter case (possible on Linux) would be one entry on the iPod. The first in the order of the paths (`library-rules.md` Q5: sorted by full path, byte order of the UTF-8) is sent, the other is skipped with `name-clash`.

### 4.5 What is not sent

Each of these is **skipped**: not sent, not removed, listed in the preview with its reason, counted in the journal.

| Reason | When |
|---|---|
| `too-big` | A file of `FAT32_FILE_MAX` bytes or more (4 GiB: FAT32 cannot hold it) |
| `bad-name` | A name FAT32 refuses: one of `" * / : < > ? \ |`, a control character (below 32), a name that ends with a space or a dot, or a name longer than 255 UTF-16 units. A folder with a bad name is skipped with everything below it, counted as one entry |
| `name-clash` | Section 4.4 |
| `type-clash` | One side has a file and the other a folder of the same name. With the mirror on, the iPod entry is removed and the library entry is sent (it is not skipped); with it off, it is skipped |
| `link` | A symbolic link of the library (section 3.1) |
| `unreadable` | A library folder that could not be read (section 3.1) |
| `convert-clash` | Two library files that get the same iPod name once converted (section 17.3) |
| `no-converter` | A file the firmware cannot read, with no ffmpeg able to convert it (section 17.7) |

### 4.6 Removals

With the mirror on (section 7), every iPod entry of `Music/`, `Podcasts/` and `Audiobooks/` with no match in the library is **removed**, except the protected files of section 7.1. A folder with no match is removed with what it holds, and the preview lists each file of it.

With the mirror off, nothing is removed, but one kind: **leftovers** of an earlier run, the `.<name>.tacetos-part` files (section 6.2) in any of the four areas, `Playlists/` included. They are the app's own files and are always removed, mirror or not.

A `<name>.tacetos-case` entry (a rename of section 4.4 cut in the middle) is never removed: it can be a whole folder of music. It is listed on the iPod side under `<name>`, and the plan renames it to the name of the library that matches `<name>`, or back to `<name>` when none does. It goes in `renames`.

### 4.7 The plan

| Field | Content |
|---|---|
| `copies` | New files: relative path, source path, size, time |
| `replaces` | The same, plus the size of the file on the iPod |
| `renames` | iPod relative path and its new name |
| `folders` | Folders to create, parents first |
| `removals` | Files and folders to remove (mirror), with the size of each file. Folders last, deepest first |
| `leftovers` | The part files of section 4.6 |
| `skipped` | Relative path and reason |
| `same` | The count of files that are the same |
| `bytesToSend` | The sum of the sizes of `copies` and `replaces` |

Every list is in the order of the paths. The plan holds no file contents and no time of its making; two plans of the same sides are equal, which section 7.3 uses.

## 5. Space

The plan is checked against the free space of the volume **before anything is written**, and again when Sync is pressed (section 7.3). Sizes are rounded up to the cluster size of the volume (`QStorageInfo::blockSize`, `SYNC_CLUSTER_DEFAULT` when it is not known), since a file of 1 byte takes one cluster.

- **Needed** = the rounded size of each copy, plus, for each replace, its new rounded size minus the old one, plus one cluster per folder to create, minus the rounded size of each removal and leftover.
- **Peak** = the largest rounded size among the replaced files, new or old: during a replace the new file and the old one are both on the iPod for a moment (section 6.2).
- The run may start when **needed + peak + `SYNC_SPACE_MARGIN` ≤ free space**.
- A plan with no copy, no replace and no folder to create writes nothing: it always fits, without the margin (a full iPod that is up to date is not refused).

When it does not fit, the plan is refused with `no-space` and the missing amount, the preview says how much more space is needed, and Sync is off. Nothing is chosen to leave out: choosing what goes is for later (section 16).

## 6. The run

### 6.1 Order

1. **Check** (section 7.3): the plan is made again and compared with the one shown; the space is checked again.
2. **Hold**: the iPod is held (`device-state.md` section 2.6) until step 9 ends. The eject of step 10 is an operation, which holds the iPod again by itself.
3. **Convert** the files that need it, then check the space again (section 17.8). Nothing is written on the iPod before this step ends.
4. **Leftovers** removed.
5. **Removals** (mirror): files first, then folders, deepest first. Removing first frees the space the copies need.
6. **Renames** (section 4.4).
7. **Folders** created, parents first.
8. **Copies and replaces**, in the order of the paths, mixed.
9. **Database** (section 3.3).
10. **Eject**, when asked and when the run ended `done` (section 8).

A run is done by a `SyncWorker` that lives in its own thread, never the thread of the screens, the library worker or the operation runner. **One run at a time in the app**: while one iPod syncs, the Sync of the other cards is off, with the tooltip "Another iPod is syncing."

### 6.2 One file

1. Open the source. Its size and time are read from the open file, so the time written on the iPod belongs to the content that was copied.
2. Write the content to `.<name>.tacetos-part` in the target folder, `COPY_CHUNK` bytes at a time. The hidden name keeps it out of the file browser of the firmware.
3. Set the modification time of the part file to the time of the source (`QFile::setFileTime`), then close it. Permissions, owner and group are never copied (FAT32 has none).
4. For a replace, remove the old file. Then rename the part file to its name.
5. Check that the file under its name has the size of the source.

A failure at any step removes the part file (when the iPod is still there) and leaves the old file of a replace as it was when the failure came before step 4. The data is not flushed file by file: the eject (or the unmount of the system) writes it out, which is why the end of the window asks for an eject (section 9.3).

### 6.3 Progress

The worker sends `syncProgress` at most once every `PROGRESS_INTERVAL_MS` (`library.md` section 13), and once at the end of each phase:

| Field | Content |
|---|---|
| `phase` | `planning`, `converting` (section 17.8), `cleaning` (leftovers, removals, renames, folders), `copying`, `database`, `eject` |
| `filesDone`, `filesTotal` | Files sent so far and to send (copies and replaces), or entries removed in `cleaning` |
| `bytesDone`, `bytesTotal` | Bytes written to the iPod, and `bytesToSend` |
| `current` | The relative path of the file being sent (for the window only, never for the journal) |

The window shows the time left once `copying` has lasted `ETA_AFTER_S`: the bytes left divided by the mean rate since the start of `copying`, rounded up to the minute ("About 4 minutes left", "Less than a minute left").

### 6.4 Stop

`stop()` can be called from any thread. The worker checks it between two chunks and between two entries: the file being written stops, its part file is removed, and the run ends with `stopped`. What was done stays done: files sent, files removed. The eject is not done. A thread is never killed.

Closing the window during a run, or quitting the app, asks first: "Stop the sync? The files already copied stay on the iPod." with Stop and Go on. Stop stops the run and waits for it, which takes at most one chunk.

### 6.5 Errors

**One file.** A failure of one file does not end the run: the file is counted as failed, with its step (`convert` (section 17.5), `read`, `write`, `time`, `remove`, `rename`, `size`) and the error of the system, and the run goes on with the next entry. A failed removal or rename counts the same way.

**The whole run.** After any failure the worker looks at why, and ends the run in these cases:

| Outcome | When |
|---|---|
| `device-gone` | The mount point is gone, or the hook `stillThere()` given by the app says the iPod left (the tracker no longer sees it) |
| `full` | A write failed and the free space of the volume is below `COPY_CHUNK` |
| `too-many-errors` | `SYNC_FAIL_STREAK` failures in a row (a volume the system made read only after an error) |

**The iPod unplugged in the middle** gives `device-gone`, with no further write and no error per file after it; the file that was being written when the iPod left is not counted as failed either. The part file stays on the iPod: it is a leftover, removed by the next run (section 4.6). Since the iPod was held, the card shows `busy` until the run ends, then nothing more than an iPod that left (`device-state.md` section 2.6 rule 2); the window says what happened (section 9.3).

### 6.6 The end

| Outcome | Meaning |
|---|---|
| `done` | Every entry of the plan was done |
| `done-with-errors` | The run went to the end, with failed files |
| `stopped` | Section 6.4 |
| `device-gone`, `full`, `too-many-errors` | Section 6.5 |
| `refused` | The run did not start: `plan-changed` (section 7.3), `no-space` (section 5), `library-unavailable`, `ipod-not-ready` (the card is no longer `ready` with Sync offered, section 2.1), `playlists-failed` (the iPod playlists could not be staged, `playlists.md` section 7.4) |

The worker sends `syncFinished(SyncResult)` with the outcome, the reason of a refusal, the counts (`converted`, `copied`, `replaced`, `renamed`, `foldersCreated`, `removed` (files only, a removed folder is not counted), `leftoversRemoved`, `failed`, `skipped`), the plan it made (for `plan-changed`, the new plan the preview shows again), the bytes written, the failed files with their step and error (for the window), and the time of the run. Then the iPod is read again by detection, so the space of the card is up to date.

## 7. Mirror and its preview

### 7.1 What a mirror removes

The mirror removes from `Music/`, `Podcasts/` and `Audiobooks/` of the iPod every entry the library does not have (section 4.6). It never removes:

- anything in `Playlists/`, but one kind: playlists made on the iPod are kept. The exception (D76): a playlist written by the app, known by its mark, directly in `Playlists/`, that this run no longer sends, is removed (`playlists.md` section 7.4);
- the files the firmware writes beside the music: its bookmarks (`.bmark`, written next to the folder that was playing, which matters most in `Audiobooks/`) and the playlists saved on the iPod (`.m3u`, `.m3u8`), in any letter case. These are `MIRROR_KEEP`. A folder that holds one of them is kept, with only that file and the folders above it;
- anything outside the four areas (section 2.3).

### 7.2 The choice

A check box in the window, "Remove from the iPod what is no longer in the library", **on by default** (D75), kept per iPod (section 9.4).

### 7.3 Preview and confirmation

The plan is always shown before a run (section 9.2), with the removals listed: each file by its relative path, a folder as its path followed by "(folder, %n files)". When the plan has removals and Sync is pressed, a message box asks: "Remove %n files from the iPod? They are not in your library. Playlists made on the iPod are never removed." with "Remove and sync" (main) and "Cancel". With no removal, there is no question.

**Nothing is removed that was not shown.** When Sync is pressed (after the question), the worker makes the plan again before any write. If the removals of the new plan are not exactly those shown, the run is refused with `plan-changed`, nothing is written, and the preview shows the new plan with the line "The library or the iPod changed. Check the list again." Other differences (a file to send more or less) do not refuse the run: the new plan is run.

## 8. Eject

A check box, "Eject the iPod when the sync is done", **on by default** (D75), kept per iPod.

- The eject is the `eject` operation of `device-state.md` section 2.1, asked through the state model, after the hold of the run is released. It runs only when the outcome is `done`: after failures, a stop or an unplug the user has something to read or redo first.
- **Its result is said** (Q22 fixed): when it ends well, the end page says "You can unplug the iPod now."; when it fails, the end page says "The iPod could not be ejected." followed by the message of the error of `device-state.md` section 1.4, and offers an Eject button to try again. The reference printed "you can unplug" in both cases.
- Where the system has no `eject` operation yet (Windows and macOS until their ports), the check box is hidden and the end page says "Eject the iPod from the system before you unplug it."
- The end page of every outcome other than `refused` has an Eject button (secondary) when the eject was not done.

## 9. The window

A window of its own per iPod, as the wizard (D43, screens section 1): not modal, one per USB serial, title "Sync: %1" with the name of the card. Header, body and footer as screens section 1 (footer 64 px, Close or Cancel on the right before the main button). The window opens on the page of section 9.1 or 9.2 and moves on by itself.

While the window is open, the card of its iPod shows `busy` and the single button "Show the sync", which brings the window to the front, the way the wizard does (screens section 1.1). The iPod is **held** only while a run is active (section 6.1): an unplug while the preview is shown ends the window's plan, and the page says "The iPod was unplugged." with Close.

### 9.1 The library is not ready

| Library | Text | Button |
|---|---|---|
| `not-set` | Choose your music folder first. | Go to the library (main) |
| `unavailable` | Your music folder cannot be found. | Go to the library (main) |

Go to the library brings the main window to the front on its Library page (`library-screens.md` section 3) and closes the sync window.

### 9.2 Preview

While the plan is made: "Comparing your library with the iPod..." and a thin indeterminate bar. Then:

```
  Sync: iPod Classic 120 GB (late 2008)

  To copy        845 files, 6.3 GB
  To replace      12 files, 81 MB
  To remove        3 files                [ Show ]
  Not sent         2 files                [ Show ]
  Up to date   6 310 files

  After the sync: 42.1 GB free of 119.2 GB

  [x] Remove from the iPod what is no longer in the library
  [x] Eject the iPod when the sync is done

  14 files wait in To sort. They are not sent.  [ Show To sort ]

                                        [ Close ]  [ Sync ]
```

- Each line is shown only when its count is not 0, except "Up to date". Sizes in decimal units as the card (home section 4), with one digit after the point.
- **Show** opens a list under the line (the relative paths, in the order of the plan); for "Not sent", each path is followed by its reason (section 12).
- **After the sync**: the free space the plan leaves. When it does not fit (section 5), the line is in `danger`: "Not enough space on the iPod: %1 more is needed.", and Sync is off.
- Unchecking the mirror box makes the plan again without removals; checking it again makes it with them.
- **To sort**: shown when the inbox holds tracks (the count of the sidebar, `library-screens.md` section 2); Show To sort opens that page of the main window.
- **Nothing to do** (no copy, replace, removal, rename, folder or leftover): the page says "The iPod is up to date." Sync is replaced by Eject (main) when the system can eject, and Close stays.

### 9.3 Run and end

During the run: the phase ("Cleaning the iPod", "Copying", "Writing the music database", "Ejecting"), a progress bar on the bytes, "%1 of %2 files, %3 of %4" and the time left (section 6.3), the current file in the secondary style, cut in the middle when too long. The footer has Stop (secondary) and no main button.

The end page says the outcome on its first line, then the counts that are not 0 ("845 copied, 12 replaced, 3 removed, 1 failed"), the space of the volume ("84.2 GB used of 119.2 GB, 35.0 GB free"), and the line of the eject (section 8):

| Outcome | First line |
|---|---|
| `done` | The iPod is up to date. |
| `done-with-errors` | Some files could not be copied. (and the list of failed files, each with the text of its step, section 12) |
| `stopped` | The sync was stopped. The files already copied stay on the iPod. |
| `device-gone` | The iPod was unplugged during the sync. Plug it in again and press Sync: the copy goes on where it stopped. |
| `full` | The iPod is full. |
| `too-many-errors` | The iPod stopped accepting files. Eject it, plug it in again, and try again. |

Buttons: Close (main), Sync again (secondary, makes a new plan) for every outcome but `done` and `device-gone`, and Eject (section 8).

The renames are not in the counts of the end page (they move no data). A run refused with `no-space` or `ipod-not-ready` shows the preview again, made anew.

### 9.4 What is kept

The two check boxes are kept per iPod in the settings of the app (`QSettings`), group `sync/<serial>` (the USB serial made safe for a file name, as the progress file of the wizard, `install-wizard.md` section 3.1), keys `mirror` and `eject`, both true when missing, and `saveSpace` (section 17.8), false when missing. An iPod with no serial gets the defaults each time, and nothing is written.

## 10. The card

Sync is added to the buttons of home section 6 and screens section 1.1. When it is shown (section 2.1), it becomes the **main** button, except beside Update, which stays main (an update comes first, `update-channel.md` section 8). Uninstall becomes secondary.

| Card | Buttons, from left to right (the last one is the main one) |
|---|---|
| `tacetos` or `custom`, Sync offered | The secondary buttons of today (Eject, More, Files, and the others when they are shown), Uninstall, Sync |
| The same, an update offered | The same secondary buttons, Uninstall, Sync, Update |
| The sync window is open | Show the sync |

Sync is off while the card is `busy`, and while another iPod syncs (section 6.1). It opens the window, or brings it to the front.

## 11. The library while a sync runs

The run reads the library files while it copies them, so the jobs of the library worker that move or remove files are **refused** from the start of a run to its end: the sort and the sort of some paths, the placing again, and the rules jobs (`library-screens.md` sections 8, 9 and 10). The refusal reason is `sync-running`, the screens say "A sync to an iPod is running. Try again when it ends." and the journal gets the refusal line of the job with that reason. Scans and tag writes go on: a tag write replaces the file (`library.md` section 5.3), the run copies the content it opened with its own time, and the next sync sends the new file.

The app tells the library controller when a run starts and ends (`setSyncRunning(bool)`).

## 12. Texts

Every text goes through `tr()`. A count in a text has its own text for 1 ("1 file", "Remove 1 file from the iPod? It is not in your library. Playlists made on the iPod are never removed.", "1 file waits in To sort. It is not sent."), as in the library screens: `%n` would give "1 files" with no translation loaded.

| Where | Texts |
|---|---|
| Card | Sync, Show the sync, Another iPod is syncing. |
| Window | Sync: %1, Comparing your library with the iPod..., To copy, To replace, To remove, Not sent, Up to date, Show, After the sync: %1 free of %2, Not enough space on the iPod: %1 more is needed., Remove from the iPod what is no longer in the library, Eject the iPod when the sync is done, %n files wait in To sort. They are not sent., Show To sort, The iPod is up to date., The library or the iPod changed. Check the list again., The iPod was unplugged., Choose your music folder first., Your music folder cannot be found., Go to the library |
| Question | Remove %n files from the iPod? They are not in your library. Playlists made on the iPod are never removed., Remove and sync, Cancel, Stop the sync? The files already copied stay on the iPod., Stop, Go on |
| Run | Cleaning the iPod, Copying, Writing the music database, Ejecting, %1 of %2 files, %3 of %4, About %n minutes left, Less than a minute left, Stop |
| End | the first lines of section 9.3, You can unplug the iPod now., The iPod could not be ejected., Eject the iPod from the system before you unplug it., Sync again, Eject, Close |
| Not sent | Too big for the iPod (4 GB or more), Name not allowed on the iPod, Same name as another file with other capital letters, A file and a folder have the same name, Link, not copied, Folder that cannot be read, Same name as another file once converted, Needs ffmpeg to be converted |
| Conversion (section 17) | To convert, about %1, Save space: send lossless files (FLAC, ALAC, WAV...) as MP3, Saving space needs ffmpeg with MP3 support., %n files need ffmpeg to be converted. They are not sent., Install ffmpeg with the package manager of your system., Copy, Check again, Converting for the iPod, %n converted, Timed out |
| Failed step | Could not convert the file, Could not read the file, Could not write to the iPod, Could not set the date, Could not remove the old file, Could not rename the file, Size check failed |
| Library | A sync to an iPod is running. Try again when it ends. |

## 13. Journal

A new domain, `sync` (`device-state.md` section 3.1), with the port of the iPod. Same rule as the library: **no name of a file, a folder, a track, an album or an artist**, only counts, sizes, outcomes, steps and errors of the system.

| Level | Text |
|---|---|
| info | `plan: <copies> to copy, <replaces> to replace, <removals> to remove, <renames> renamed, <folders> folders, <skipped> skipped, <same> same, <bytes> bytes, mirror <on or off>` |
| warning | `skipped: <n> too-big, <n> bad-name, <n> name-clash, <n> type-clash, <n> link, <n> unreadable, <n> convert-clash, <n> no-converter` (only the reasons that are not 0) |
| info | `converter: ffmpeg <version>, mp3 <yes or no>`, or `converter: missing`, each time it is looked for (section 17.7) |
| info | `convert: <n> to convert, <n> in cache, <bytes> bytes estimated` (with the plan, when a source is converted) |
| warning | `plan refused: <reason>` (`no-space <missing> bytes`, `plan-changed`, `library-unavailable`, `ipod-not-ready`, `playlists-failed`) |
| info | `sync start` |
| error | `file failed: <step>, <error text>` (for `convert`: `exit <code>` or `timeout`, never the output of ffmpeg, which holds the path), for the first `SYNC_LOG_FAILURES` failures, then one line `<n> more failures` at the end |
| info | `cache: <n> files, <bytes> bytes, <n> removed` (the cleaning of section 17.6) |
| info | `sync done: <converted> converted, <copied> copied, <replaced> replaced, <renamed> renamed, <removed> removed, <failed> failed, <bytes> bytes, <ms> ms` |
| warning | `sync <outcome>:` and the same counts, for every other outcome |
| info | `eject after sync`, then the lines of the operation (`op` domain) |

## 14. The code

The logic without a screen is a new module `src/sync/` (library `tacet_sync`: no user interface, Qt Core, plus Qt Gui for the images of the covers of section 17.5, linked with `tacet_library` for the area names and `tacet_device` for the constants of the volume), namespace `tacetos::sync`, tests in `tests/sync/`. The screens are in `app/sync/` (in `tacetos_ui`), tests in `tests/app/`.

| File | What |
|---|---|
| `src/sync/syncconstants.h` | the constants of section 16 |
| `src/sync/listing.h` | `SyncEntry`, `listLibrary(root)` and `listIpod(mountPoint)` (sections 3.1, 3.2), the sources of section 3.3 |
| `src/sync/plan.h` | `SyncPlan`, `planSync(library, ipod, mirror)` (section 4, pure), `checkSpace(plan, free, cluster)` (section 5), `sameRemovals(a, b)` (section 7.3) |
| `src/sync/runner.h` | `SyncWorker`: the run of section 6, progress, stop, errors, `SyncResult`; it takes a `SyncTarget` (free space, cluster size, `stillThere()`) and a test hook that can fail the n-th write with a given error |
| `app/sync/syncwindow.h` | the window of section 9, the check boxes kept, the question, the eject after the run |
| `app/sync/syncmanager.h` | one window per serial, one run at a time, the hold, `setSyncRunning` of the library, the card's "Show the sync" |

The card (`app/home/ipodcard.h`) gets Sync and "Show the sync" (section 10); `MainWindow` owns the `SyncManager`. The journal gets the `sync` domain in `src/journal/`. The library worker gets the `sync-running` refusal (section 11). The files of the conversion are in section 17.9.

## 15. What the tests need

All without a real iPod: the **fake iPod is a temporary folder** (a mounted volume is only a folder), the library is made by `tests/fixtures/make_fake_library.py` or by the test in a `QTemporaryDir`, never `~/Music`. A test that needs ffmpeg returns 77 when it is missing. File times are set by the test (`QFile::setFileTime`). No symbolic link on Windows (`QSKIP`).

- **Differences** (section 4, on lists written by hand): one test per row of the table of section 4.2; folders created parents first and empty ones kept (Q21); a case rename of a file, of a folder and of an area; a name clash in the library (the first path wins); each reason of section 4.5, `too-big` at exactly `FAT32_FILE_MAX` and not one byte below; `type-clash` with and without the mirror; removals with the mirror on, none with it off; `Playlists/` never in the removals; `MIRROR_KEEP` in mixed case, and a folder that holds one kept; leftovers removed with the mirror off; a `.tacetos-case` entry renamed to the library name, or back, and never removed; the order of every list; two plans of the same sides equal.
- **Listing** (section 3): the four areas and nothing else of the root (`To Add/`, `Artists.tsv`, `Library.json` left out); the names left out; a link and an unreadable folder counted (`QSKIP` on Windows); on the iPod side, hidden files listed and the root never read (a file and a firmware folder at the fake root, with a check that nothing under them is opened or changed).
- **Space** (section 5): needed, peak and margin with a cluster size given by the test; a plan that fits by one cluster and one that misses by one; removals that make it fit.
- **Copy** (section 6, on a fake iPod): new and replaced files with their content and their times within 2 s; the part file never left after a success; the order of section 6.1 (a hook records each step); progress at most once per interval, with a clock given by the test, and the counts at the end; a stop in the middle of a file (a small `COPY_CHUNK` given by the test) that removes its part file and keeps the files done; a source that cannot be read (`QSKIP` on Windows) failing alone; the hook that fails a write: one failure, `SYNC_FAIL_STREAK` in a row (`too-many-errors`), full (`full`); the fake iPod folder removed in the middle (`device-gone`, no further write); a leftover part file removed by the next run; a replace that fails before the removal keeps the old file.
- **Mirror and eject** (sections 7, 8): the preview list, folders with their file count; the question only with removals; `plan-changed` when a file is removed on the fake iPod between the preview and Sync, and a new plan run when only the copies changed; the eject asked after `done` only, never after the other outcomes; a failed eject (fake disk actions) shows its message and the Eject button (Q22); the check box hidden with no eject operation.
- **Window and card** (sections 9, 10): Sync shown for each case of section 2.1 and hidden otherwise; the main button of each row of section 10; "Show the sync" while the window is open; Sync off while another iPod syncs; each page of section 9; the check boxes kept per serial (settings of the test) and their defaults; the To sort line; the library refusal `sync-running` during a run, and a scan that still runs.
- **Journal** (section 13): no name of a fixture, a folder or a file in any line written by these tests.

## 16. Constants and open points

| Name | Value | Section |
|---|---|---|
| `SYNC_TIME_SLACK` | 2 s | 4.2 |
| `SYNC_HOUR_SHIFT_MAX` | 14 h | 4.2 |
| `FAT32_FILE_MAX` | 4 294 967 296 bytes (4 GiB): a file this size or larger is skipped | 4.5 |
| `SYNC_CLUSTER_DEFAULT` | 32 KiB | 5 |
| `SYNC_SPACE_MARGIN` | 64 MiB | 5 |
| `COPY_CHUNK` | 1 MiB | 6.2 |
| `SYNC_FAIL_STREAK` | 5 | 6.5 |
| `ETA_AFTER_S` | 10 s | 6.3 |
| `SYNC_LOG_FAILURES` | 20 | 13 |
| `MIRROR_KEEP` | `.bmark`, `.m3u`, `.m3u8` | 7.1 |
| Part file | `.<name>.tacetos-part`, in the target folder | 6.2 |
| Case rename | `<name>.tacetos-case`, next to the entry | 4.4 |
| Check boxes | `QSettings` group `sync/<serial>`, keys `mirror`, `eject` (and `saveSpace`, section 17.10) | 9.4 |

**Open points:**

- **Choosing what goes.** When the library does not fit, nothing is left out on purpose. Choosing areas, genres or playlists to send is for later, if asked.
- **Changes made on the iPod.** A file edited on the iPod is replaced (Q20), and with the mirror a file moved there is removed. The file browser of the app offers to make the same change in the library (`ipod-files.md` section 7); a change made with another tool is still undone without a warning.
- **Flushing.** The data is written out by the eject or the system. A sync stopped then unplugged without an eject can leave a last file short on the iPod; the next sync sees its size and sends it again.
- **Speed.** A sync of a whole library to a Classic is long (USB 2). The rate is to be measured on the real iPod in P7.6f; a larger `COPY_CHUNK` may help.

## 17. Conversion

D70: the original on the computer is never changed. Only the copy sent to the iPod is converted, by the `ffmpeg` of the system, to **MP3 VBR quality 2** (LAME, about 190 kb/s, the lightest format to decode, so the kindest to the battery). Converted copies are kept in a cache of the app (section 17.6). This section fills the place kept in section 3.3; what it changes in the sections above is said in each of them.

### 17.1 What the firmware reads

Facts read in the sources of the firmware base (v4.0): the table of audio formats and the list of decoders built. The 10 models build the same decoders for every format of the library (the few decoders left out of some models are for game music, which the library does not hold), so the rule below is the same for every model.

| Extension of the library (`library.md` section 3) | Read by the firmware |
|---|---|
| `mp3`, `flac`, `aac` (raw AAC), `opus`, `wav`, `aif`, `aiff`, `ape`, `wv`, `mpc` | yes |
| `m4a`, `m4b` | AAC (LC and HE) and ALAC: yes. Any other audio in the file: no |
| `ogg`, `oga` | Vorbis, Opus and Speex: yes. FLAC in Ogg, or any other stream: no |
| `wma` | WMA 1, WMA 2 and WMA Pro: yes. WMA Lossless and WMA Voice: no (the first has no decoder, the second is not built) |

HE-AAC: the Nano 2G and the Classic decode all of it; the other models play only its AAC core, with less treble. It plays, so it is not converted.

### 17.2 Which files are converted

A file of the library side (`Music/`, `Podcasts/`, `Audiobooks/`) is converted in two cases:

- **Not read**: the firmware cannot read it (section 17.1). Always, whatever the settings.
- **Save space**: the check box of section 17.8 is on and the file is **lossless**: `flac`, `wav`, `aif`, `aiff`, `ape`; `wv` unless TagLib says it is not lossless (the hybrid mode of WavPack); `m4a` and `m4b` holding ALAC. Lossy files are never converted to save space: a second lossy coding loses quality and saves little.

**How the codec is known.** For `m4a`, `m4b`, `ogg`, `oga`, `wma`, and `wv` with save space on, the file is **probed** with TagLib: the class of `library.md` section 4.1, then `MP4::Properties::codec()` (`AAC`, `ALAC` or unknown), the Ogg class that opened it (Vorbis, or FLAC), `ASF::Properties::codec()` (`WMA1`, `WMA2`, `WMA9Pro`, `WMA9Lossless` or unknown), `WavPack::Properties::isLossless()`. The probe also gives the duration, for section 17.5. A file is converted only when the probe **knows** it is not read: an MP4 or ASF file that TagLib opens with an unknown codec, an Ogg FLAC. A file TagLib cannot open at all (an Ogg Opus named `.ogg`, a broken file) is sent as it is, as before P7.7: the firmware decides.

A converted file whose size is not known (section 17.4) is probed too, for its duration. Probes are kept in the index of the cache (section 17.6) under the key of the file, so a file is probed again only when it changes.

### 17.3 Names on the iPod

A converted file keeps its relative path, with its extension replaced by `.mp3` in lower case: `Music/Jazz/EN/Artist/Album/01 Title.flac` gives `.../01 Title.mp3`. The rules of section 4.5 (`too-big`, `bad-name`) apply to that iPod path and to the size of the converted copy.

Two library files of one folder can end with the same iPod name (`Song.flac` converted and `Song.mp3`, or `Song.flac` and `Song.wma`, compared without regard to letter case as section 4.1). The file sent as it is wins; between two converted files, the first in the order of the paths. The other is skipped with the new reason `convert-clash`.

Turning save space on or off changes the iPod names of the lossless files: the plan copies the new names, and the mirror removes the old ones (`Song.flac` after `Song.mp3`, or the reverse). With the mirror off, both stay on the iPod.

### 17.4 The list of sources

The list of section 3.3 gets, for each converted file: the iPod relative path of section 17.3, the time of the **original**, the **key** of section 17.6, the reason (`not-read` or `save-space`), and a size:

- **known**: the index of the cache holds the size of the converted copy for this key (the copy itself may have been removed from the cache since, section 17.6);
- **unknown**: the file was never converted under this key. The size used for the space (section 5) is an **estimate**: the duration of the probe times `CONVERT_ESTIMATE_KBPS`, plus `CONVERT_ESTIMATE_EXTRA` for the tags and the cover; with no duration, the size of the original.

**Comparison** (changes section 4.2 for converted sources only): when the size is known, the rule of section 4.2 as it is. When it is unknown, **the times alone decide**, with the same slack and the same whole hours: a converted copy keeps the time of its original, so an iPod file at that name with that time is a conversion of the same original. A cache that was deleted therefore does not convert the whole library again.

The plan marks each copy and replace of a converted source with `convert`, and with `estimated` when its size is unknown. `bytesToSend` adds the estimates; the window says "about" before a size that holds one (section 17.8).

### 17.5 The conversion of one file

The converter works in the cache folder, never on the iPod and never in the library.

1. Read the size and time of the original. The key is made from them (section 17.6).
2. Run ffmpeg with `QProcess`, the arguments given as a list (never a shell), the paths absolute:

   `ffmpeg -nostdin -hide_banner -loglevel error -y -i <original> -map 0:a:0 -map_metadata -1 -map_chapters -1 -vn -sn -dn -c:a libmp3lame -q:a 2 [-ar <rate>] [-ac 2] -id3v2_version 0 -write_xing 1 -f mp3 <cache>/.<key>.part`

   - `-ar`: only when the sample rate of the original is above 48 000 Hz (MP3 stops there): 48 000 when the rate is a multiple of 48 000, 44 100 otherwise. A rate of 48 000 Hz or less is kept.
   - `-ac 2`: only when the original has more than 2 channels.
   - No tag and no picture come from ffmpeg (`-map_metadata -1`, `-vn`, `-id3v2_version 0`): its mapping of tags differs from one format to the other. The Xing header (`-write_xing 1`) gives the firmware the duration and the seek of a VBR file.
3. Wait for the end, at most `CONVERT_TIMEOUT_S`; past it, the process is killed. A stop (section 6.4) kills it too (`QProcess::kill`: a process, not a thread).
4. **Tags.** The app writes an ID3v2.3 tag to the part file with TagLib:
   - every field of the property map of the original (`properties()` then `setProperties()`), so the fields TacetOS does not know (ReplayGain, MusicBrainz...) go across too, but `WORK`, `GROUPING`, `CONTENTGROUP` and `CONTENT GROUP`, taken out of the map;
   - **Grouping** read as `library.md` section 4.3, written to `TIT1` (the frame the firmware reads), the values joined with `; `. The map is not used for it, since TagLib 1.13 and 2.x do not give `TIT1` the same name.
5. **Cover.** The first picture of type front cover of the original, or else its first picture (FLAC picture blocks, Ogg `METADATA_BLOCK_PICTURE`, MP4 `covr`, ID3v2 `APIC`, ASF `WM/Picture`), written as one `APIC` of type front cover. The firmware shows only **baseline JPEG** (no PNG, no progressive JPEG): a baseline JPEG is written as it is; any other picture is decoded with `QImage` and written as a baseline JPEG of quality `CONVERT_ART_QUALITY`, same size. A picture that cannot be decoded is left out. A folder cover (`cover.jpg`) is a file of the library and is sent as it is, like before.
6. **Check**: ffmpeg ended with code 0, and TagLib opens the part file as MPEG with a duration above 0.
7. Set the time of the part file to the time of the original (`QFile::setFileTime`), so that the copy of section 6.2, which reads the time from the open source, writes the time of the original on the iPod. Then rename it to `<key>.mp3` and write the entry of the index.

A failure at any step removes the part file. The file is counted as failed with the new step `convert`, and the window shows the last line of the error output of ffmpeg (or "Timed out"). The journal gets only the step and the exit code (that line holds the path). A failed conversion is not a failure of the iPod: it does not count in `SYNC_FAIL_STREAK`.

### 17.6 The cache

- **Where**: `sync/converted/` in the data folder. It can be deleted at any time (section 17.4 keeps the sync from converting everything again).
- **Key**: the first 32 hex digits of the SHA-256 of the text `<CONVERT_PROFILE>\n<relative path of the original>\n<size>\n<time in ms>`, in UTF-8. A changed original (a tag write replaces the file, `library.md` section 5.3), a moved one (sort, rules jobs) or a new profile gives a new key, and so a new conversion.
- **Files**: `<key>.mp3`, and `.<key>.part` while it is made.
- **Index**: `sync/converted/index.json`, written whole to a temporary file then renamed. For each key: `size` (of the converted copy, when made), `used` (ms of the last run that sent it or found it the same), and the probe of section 17.2 (`codec`, `lossless`, `durationMs`). An index that cannot be read is started again empty (the files of the folder with no entry are removed by the cleaning).
- **Cleaning**, at the end of every run that started (not `refused` before the conversion):
  1. Entries and files whose key is not the key of a file of the library side that a sync **could** convert (the files of section 17.2 with save space on, whatever the check box of this iPod) are removed: the original is gone, changed, moved, or the profile changed. The keys of save space are kept for the other iPods, whose box may be on.
  2. Files with no entry, and part files, are removed.
  3. While the files of the folder take more than `CONVERT_CACHE_MAX`, the file with the oldest `used` is removed. Its entry stays: its size is still known (section 17.4).
- The cache is not locked between two apps: one run at a time in the app (section 6.1), and a second app on the same data folder is not supported (the journal and the library are not either).

### 17.7 ffmpeg

**Found**: `QStandardPaths::findExecutable("ffmpeg")` (the `PATH`, `.exe` on Windows), then on macOS `/opt/homebrew/bin` and `/usr/local/bin`, which an app opened from the Finder does not have in its `PATH`. Then `ffmpeg -hide_banner -version` (the first line gives the version, for the journal) and `ffmpeg -hide_banner -encoders`, which must list `libmp3lame`. The answer is kept until the app quits, but it is looked for again when a sync window opens while it was missing, and by the Check again button. No version is required: the encoder is what counts.

**Missing** (D34), or found without `libmp3lame` (a build of ffmpeg without MP3):

- The files **not read** are skipped with the new reason `no-converter`. The rest of the sync goes on.
- **Save space on**: the plan is not made with the box on. The preview says, in `danger`, "Saving space needs ffmpeg with MP3 support." and Sync is off until the box is unchecked or ffmpeg is found.
- In both cases the preview shows the command to type, chosen as `install-wizard.md` section 4.4 (`ID`, then each word of `ID_LIKE`), with Copy and Check again:

| System | Command |
|---|---|
| Linux, `fedora` | `sudo dnf install ffmpeg-free` |
| Linux, `debian`, `ubuntu` | `sudo apt install ffmpeg` |
| Linux, `arch` | `sudo pacman -S ffmpeg` |
| Linux, anything else | no command: "Install ffmpeg with the package manager of your system." |
| macOS | `brew install ffmpeg` |
| Windows | `winget install --id Gyan.FFmpeg` |

The command is copied as it is; the app never runs it. The packages of the beta (P12.2) may ship ffmpeg; until then it is the one of the system.

### 17.8 The run and the window

**Run.** Step 3 of section 6.1, **Convert**: the files to send marked `convert` whose copy is not in the cache, `CONVERT_JOBS` at a time, in the order of the paths. Nothing is written on the iPod during it. Then the sizes are all known: a replace whose converted size and time now match the iPod file is dropped and counted `same`, and the space of section 5 is checked again with the real sizes; when it no longer fits, the run ends `refused` with `no-space` (the converted copies stay in the cache, so the next preview has their real sizes). The worker checks `stillThere()` between two files: an iPod unplugged during the conversion ends the run `device-gone`, with nothing written.

**Progress.** A new phase `converting`, before `cleaning`: `filesDone` and `filesTotal` count the conversions; `bytesDone` and `bytesTotal` stay at 0, and the bar of the window follows the files. The time left of section 6.3 is counted in the same way on the files, once `converting` has lasted `ETA_AFTER_S`. The phase `copying` then counts on the real sizes.

**Window.** In the preview of section 9.2:

- a line "To convert   120 files" under "To replace", when the plan converts files that are not in the cache (the files are also in "To copy" or "To replace");
- "about" before a size that holds an estimate ("To copy   845 files, about 6.3 GB"), and in the line "After the sync";
- a check box after the mirror box: "Save space: send lossless files (FLAC, ALAC, WAV...) as MP3", **off by default**, kept per iPod as section 9.4 (key `saveSpace`). Checking or unchecking it makes the plan again;
- the lines of section 17.7 when ffmpeg is missing.

The run page shows "Converting for the iPod" as the phase, and the end page counts "120 converted" when not 0. A failed conversion is in the list of failed files with the text "Could not convert the file" and the line of ffmpeg.

**Playlists.** They use the iPod names (`playlists.md` section 7). A track skipped with `no-converter` or `convert-clash` is `not-sent` there. A track whose conversion fails during the run stays in its playlist: the playlists are built before the run, and the file arrives at the next sync.

### 17.9 The code and the tests

| File | What |
|---|---|
| `src/sync/convertrule.h` | pure: `convertReason(extension, probe, saveSpace)` (17.1, 17.2), `ipodName(path)` and the clashes (17.3), `ffmpegArguments(...)` (17.5 step 2), `estimateSize(...)` (17.4), `installCommand(osRelease)` (17.7) |
| `src/sync/converter.h` | `findConverter()` (17.7), `probeFile` (17.2), `convertFile` (17.5) with stop, timeout and the tags and cover |
| `src/sync/convertcache.h` | the key, the index, the cleaning (17.6) |

`tacet_sync` gets TagLib through `tacet_library`. The sources of section 3.3 and the run of section 6 use them (P7.7c); the window gets the box and the lines (P7.7c).

**Tests** (`tests/sync/`, FLAC, ALAC and Ogg FLAC files made by ffmpeg of 1 to 2 s; 77 when ffmpeg or its MP3 encoder is missing):

- **Rules** (pure): every row of 17.1 and both cases of 17.2 on probes written by hand (WMA Lossless and WMA Voice included: ffmpeg cannot make them); `wv` hybrid; a file TagLib cannot open sent as it is; the iPod name, mixed case extension; each clash of 17.3; the arguments with and without `-ar` (44 100, 48 000, 88 200, 96 000, 192 000) and `-ac`; the estimate with and without a duration; the command of each system.
- **Converter**: a FLAC with every field of `library.md` section 4.2, a Grouping of two values and a PNG cover gives an MP3 with the same fields, `TIT1`, and a baseline JPEG `APIC` (marker `SOF0`); a progressive JPEG cover re-encoded; a baseline one kept byte for byte; 96 kHz 6 channels gives 48 kHz stereo; the time of the original on the cache file; a stop in the middle kills ffmpeg and leaves no part file; a broken input fails with step `convert`; a converter not found (a path given by the test) gives `no-converter`.
- **Cache**: same key for the same original, new key after a change of size, time, path or profile; a hit with the file and a hit without it (size known); the cleaning of each step, with a small `CONVERT_CACHE_MAX` given by the test; an index that cannot be read.
- **Sync** (P7.7c, on a fake iPod): unknown size compared by times alone; the convert step before any write; a replace dropped once its real size is known; `no-space` after the conversion; the progress of `converting`; save space on and off moves the names (with the mirror); the preview lines, the box kept per serial, Sync off with save space on and no ffmpeg.

### 17.10 Constants and open points

| Name | Value | Section |
|---|---|---|
| `CONVERT_PROFILE` | `mp3-v2-1` (a new value converts everything again) | 17.6 |
| `CONVERT_ESTIMATE_KBPS` | 200 | 17.4 |
| `CONVERT_ESTIMATE_EXTRA` | 256 KiB | 17.4 |
| `CONVERT_TIMEOUT_S` | 600 s | 17.5 |
| `CONVERT_ART_QUALITY` | 90 | 17.5 |
| `CONVERT_CACHE_MAX` | 2 GiB | 17.6 |
| `CONVERT_JOBS` | half of `QThread::idealThreadCount()`, at least 1, at most 4 | 17.8 |
| Cache | `sync/converted/` in the data folder, `index.json`, `<key>.mp3` | 17.6 |
| Check box | key `saveSpace` of the group `sync/<serial>`, false when missing | 17.8 |

**Open points:**

- **Heavy files.** The firmware reads APE at its highest levels, FLAC above 48 kHz or 24 bits, and more than 2 channels, but a slow model may not play them in real time. To measure on the real iPods (P7.10); converting them could then be a third case of section 17.2.
- **Covers of files sent as they are.** A PNG or progressive JPEG embedded in an original sent as it is shows no cover on the iPod. Converting only the cover would change the original's copy; to see with P7.8.
- **Large covers.** Covers are kept at their size. If the firmware is slow to show a large one, a maximum size could be added.
