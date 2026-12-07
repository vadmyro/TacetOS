# iPod files

The files of an iPod in a window of the app, as in a file manager: the tree of the music volume, the hidden entries, the firmware folder that is never shown, the names FAT32 refuses, the operations (new folder, rename, move, delete, copy from the computer and to it), the space, the run of a write, and the same change offered in the library when it is made in `Music/`, `Podcasts/` or `Audiobooks/`. Then the window, its button on the card, the journal, the code and the tests.

Decisions: D72 (the tree in the app), D80 point 4 (the Files button and the More menu), D81 (the choices of this spec).

The words of `sync.md` (iPod side, relative path, area, source, mirror, run, part file) and of `library.md` (library, root, worker, cache, scan `own`) are used as they are. The look of the window is that of `home-screen.md` ("home" below) and `install-screens.md` section 1 ("screens" below).

**What is not here.** Copying a file inside the iPod (only moves), undo, the photos of the iPod, a search: section 14.

## 1. Words

- **Tree**: the folders and files of the music volume of one iPod, from its mount point (the root).
- **Mirrored area**: `Music/`, `Podcasts/` or `Audiobooks/` at the root, found without regard to letter case (`sync.md` section 2.3). A mirror sync removes what the library does not have there (`sync.md` section 7.1). `Playlists/` is an area but not a mirrored one.
- **Write**: an operation of section 6 that changes the iPod. Reading, listing and dragging out are not writes.
- **Counterpart**: the entry of the library that an entry of the iPod comes from (section 7.2).
- **Library side**: the same change made in the library (section 7).

## 2. When Files is offered

The card of an iPod shows **Files** in place 3 of home section 6 (where Show files was) when the displayed state is `ready`, whatever the firmware line: the tree is useful on an iPod with Apple's firmware too. The library side (section 7) is only offered when Sync is offered (`sync.md` section 2.1 conditions 2 and 3).

- Files opens the window of section 3, or brings it to the front. It is never the main button while Sync, Install TacetOS, Update or Resume is shown, as Show files before (home section 6).
- **More**: a small menu button right after Eject, with one item, "Show in your file manager", which does what Show files did (the mount point in the file manager of the system). It is shown when Files is shown.
- On `not-mounted` and `attention` with `mac-format`, Open and Open read only stay as they are: the tree needs a volume that is mounted and writable.
- Files is off while the card is `busy`, as every button.

## 3. The window

A window of its own per iPod, as the sync (`sync.md` section 9): not modal, one per USB serial (by port when there is no serial), title "Files: %1" with the name of the card. Header, body and footer as screens section 1 (footer 64 px). Opening it changes nothing on the card.

```
  Files: iPod Classic 120 GB (late 2008)

  [ New folder ] [ Add files... ] [ Add a folder... ]   [ ] Show hidden files

  Name                                           Size   Modified
  v Audiobooks
  v Music
      > Jazz
      v Rap
          > FR
  > Playlists
  > Podcasts
  > iPod_Control                                         (secondary, lock)
    notes.txt                                  2.1 KB   12/03/2026 18:04

  35.0 GB free of 119.2 GB                       3 items selected, 45.2 MB
                                                                [ Close ]
```

- **Columns**: Name (with the icon of the system for a folder or a file), Size (files only, in the decimal units of home section 4 with one digit after the point, "0 B" to "999 B" for small files), Modified (the short date and time of the locale). The Name column takes the free width.
- **Order**: folders first, then files, each by name without regard to letter case, numbers in names by value (`2` before `10`, `QCollator` with numeric mode). A click on a column header sorts by it; folders stay first.
- **Toolbar**: New folder, Add files..., Add a folder... (section 6.5), and on the right the check box Show hidden files (section 4.2). The buttons act on the **target folder**: the selected folder, or the folder of the selected file, or the root when nothing is selected. They are off when the target is protected (section 4.4).
- **Context menu** (right click on an entry, or on the empty space for the root): New folder, Rename, Delete, Cut, Paste, Show in your file manager. An item that does not apply to the selection is off (Rename with two entries selected, Paste with nothing cut, any write on a protected entry).
- **Status line** under the tree, in the secondary style: on the left the free space of the volume ("%1 free of %2"), read again after each write; on the right the selection ("1 item selected, %1" or "%n items selected, %1", the sum of the sizes of the selected files, folders counted as 0).
- **Footer**: Close (main). During a write, the progress of section 6.9 takes the place of the status line and the footer has Stop.
- **Changes from outside** (a file manager, the sync) show in the tree as they happen (section 12, the model watches the folders that are open). F5 reads the tree again.
- **Unplugged**: when the iPod leaves (the tracker no longer sees it, or the mount point is gone), the tree is emptied and the body says "The iPod was unplugged." with Close. Plugged in again, the card's Files opens a new tree.
- **A sync runs on this iPod** (`sync.md` section 6.1, the run, not the preview): the toolbar and every write of the menu are off, drops are refused, and a line under the toolbar says "A sync is running. Files can be changed again when it ends." The tree is read again when the run ends.

## 4. What the tree shows

### 4.1 The root

The root is the mount point of the music volume (`DetectedIpod.volume`, as `sync.md` section 2.2). Every folder and file below it is shown, but for the entries of 4.2 and 4.3. Folders are listed when they are opened, never all at once (a Classic can hold 40 000 files). Symbolic links are shown as files and never followed (FAT32 has none; a link can only come from another file system).

### 4.2 Hidden entries

An entry is **hidden** when its name starts with `.`, or when the system marks it hidden (`QFileInfo::isHidden`: the hidden attribute of FAT32 on Windows and macOS). Hidden entries are not shown while **Show hidden files** is off (the default). The check box is kept in the settings of the app (`QSettings`, key `ipodFiles/showHidden`), for every iPod. It is also Ctrl+H.

When shown, a hidden entry is like any other: the part files of a sync cut in the middle, the trash folders other systems leave on the iPod (`.Trashes`, `.Trash-1000`), the files macOS writes (`._name`, `.DS_Store`) can be seen and deleted to free space.

### 4.3 The firmware folder

The **firmware folders** are the folders of `device::firmwareFolders` (every model's own folder, then the default one, `detection.md` section 7.3), at the root, compared without regard to letter case. They are **never shown**, not even with Show hidden files on, and **never changed** by the tree:

- they are not in the model of the tree, so they cannot be selected, dragged, renamed or deleted;
- a new folder, a rename, a move or a copy that would give an entry at the root one of these names is refused with `firmware-name` (section 6.7);
- a drop whose source is inside one of them (from a file manager) is refused the same way.

The free space of the status line counts them as used, as the card does.

### 4.4 Protected entries

Shown, but **nothing in them or about them can be changed**: they can be opened, selected, and dragged out to the computer (a copy, section 6.6), and that is all.

| Entry | Why |
|---|---|
| `iPod_Control/` at the root, any case | The folder of Apple's firmware. On a Classic with the double boot, Apple's firmware still reads it. Everything below it is protected too |
| `System Volume Information/` at the root, any case | Windows writes it and needs it |
| The four area folders themselves (`Music/`, `Podcasts/`, `Audiobooks/`, `Playlists/` at the root) | The sync and the firmware look for them by name. Their content is not protected: only the folder itself cannot be renamed, moved or deleted |

A protected entry is drawn in the secondary style, with a small lock after its name and the tooltip "Used by the iPod. It cannot be changed here." (for an area folder: "TacetOS and the iPod need this folder. What is inside can be changed."). A write that would change one is refused with `protected` (section 6.7).

## 5. Names

A name given in the tree (new folder, rename, the names of files copied from the computer) is checked by **`fatNameProblem(name)`**, the rule of `bad-name` of `sync.md` section 4.5, moved to a function of `src/sync/` that the plan of the sync and the tree both call, plus three checks the sync does not need:

| Problem | When | Message |
|---|---|---|
| `empty` | The name is empty, or is `.` or `..` | The name is empty. |
| `bad-character` | One of `" * / : < > ? \ |`, or a control character (below 32) | A name on the iPod cannot hold %1. (the characters found, each once, separated by a space) |
| `bad-end` | The name ends with a space or a dot | A name on the iPod cannot end with a space or a dot. |
| `too-long` | More than 255 UTF-16 units | This name is too long for the iPod. |
| `reserved` | The part before the first dot is `CON`, `PRN`, `AUX`, `NUL`, `COM1` to `COM9` or `LPT1` to `LPT9`, without regard to letter case | Windows cannot open a file with this name. |

`reserved` is checked by the tree only: the iPod reads such a name, but the user could no longer copy the file on Windows. The sync keeps its rule as it is. The name field of a new folder or a rename shows the message under it while it is typed, and its button is off while there is a problem. A name is never changed on the user's behalf: a file copied from the computer with a bad name is skipped (section 6.5).

## 6. Operations

Every write is checked in full **before anything is written** (section 6.7), then run by the worker of section 6.9. In a mirrored area, the question of section 7.3 comes after the checks and before the run.

### 6.1 New folder

The target folder gets a new folder. A small dialog: "New folder" title, a name field filled with "New folder" (selected), the message of section 5 under it, and the buttons of section 7.3 or Create (main) and Cancel. A name already used in the target folder, without regard to letter case, is refused: "An item with this name is already here."

### 6.2 Rename

One entry, by F2, the menu, or a slow second click on its name (the editor of the view, in place). The same checks as 6.1; the entry's own name in another letter case is allowed. A change of letter case only goes through `<name>.tacetos-case` in the same folder, as `sync.md` section 4.4: a rename cut in the middle leaves an entry the sync knows.

### 6.3 Move

Entries are moved by dragging them onto a folder of the tree (or onto the empty space, for the root), or by Cut (Ctrl+X) then Paste (Ctrl+V) with a folder selected. A move inside the volume is a rename of the path: no data is copied, it is fast whatever the size. A drag in the tree is always a move; there is no copy inside the iPod.

Refused, whole, before any write: a protected entry (section 4.4); a folder moved into itself or a folder below it (`into-itself`); a target folder that is protected; a target that already holds an entry with the same name, without regard to letter case (`exists`: "%1 is already in %2."; folders are never merged). A move onto the folder the entries are already in does nothing and asks nothing.

Cut marks the entries (drawn in the secondary style) until Paste, Esc, or another Cut. Cut writes nothing.

### 6.4 Delete

The selected entries, by the Delete key or the menu. A question first, with the counts made by the check (section 6.7), each file of a folder counted:

- one file: "Delete %1 from the iPod? It cannot be undone."
- else: "Delete %n items from the iPod (%2 files, %3)? They cannot be undone."

with Delete (main, in `danger`) and Cancel, or the buttons of section 7.3 in a mirrored area. The entries are **deleted for good** (D81 point 1): FAT32 has no trash, and a trash on the iPod would keep the space taken. Files first, then folders, deepest first.

### 6.5 Copy from the computer

Files and folders dropped on the tree (from a file manager or the desktop: the `text/uri-list` of local files), or chosen with Add files... (several files) or Add a folder... (one folder). The target is the folder under the drop (the folder of a file under it, the root on the empty space), or the target folder of section 3 for the buttons. A drop on a protected folder is not accepted (no drop marker).

- A folder is copied with everything below it. Left out, as the library side of the sync (`sync.md` section 3.1): names that start with `.`, `Thumbs.db` and `desktop.ini` in any letter case, and symbolic links (not followed, counted as skipped `link`).
- **Skipped**, listed at the end with their reason (the texts of the sync, `sync.md` section 12): `bad-name` (section 5; a folder with one is skipped with everything below it), `too-big` (`FAT32_FILE_MAX` or more), `unreadable` (a file or folder of the computer that cannot be read), `type-clash` (a file onto a folder of the same name or the reverse).
- **Already there**: when files of the copy have a match in the target (the same relative path without regard to letter case), one question before the run: "%n files are already on the iPod." with Replace (main), Skip and Cancel. A dropped folder that matches a folder is merged: its files go inside, each one checked.
- **One file** is copied as `sync.md` section 6.2: the part file `.<name>.tacetos-part`, `COPY_CHUNK` at a time, the time of the source set on it, the old file removed for a replace, the rename, the size checked. It is the same function as the sync's (section 12). Permissions are never copied.
- **A source inside this iPod** (dropped from a file manager showing the volume) is a move of section 6.3, not a copy. A source inside a firmware folder is refused (section 4.3).

### 6.6 Copy to the computer

Entries dragged out of the tree carry the `text/uri-list` of their real paths on the volume, with **`Qt::CopyAction` only**: the file manager that gets them copies them, and can never move them (a move would delete them from the iPod behind the app's back). Protected entries can be dragged out. The app itself writes nothing on the computer for this, so there is no progress in the window.

### 6.7 The check

`checkOperation(op, volume)` lists what the operation touches (the folders dropped from the computer, the folders to delete) and gives either a **refusal** or the **counts**: entries, files, folders, bytes to write, the files already there (6.5), the skipped ones. Nothing is written. A refusal shows a message box with its text and changes nothing.

| Refusal | When | Text |
|---|---|---|
| `firmware-name` | Section 4.3 | This name is used by the iPod. |
| `protected` | Section 4.4 | %1 is used by the iPod and cannot be changed here. |
| `bad-name` | Section 5 (new folder, rename) | the message of section 5 |
| `exists` | Sections 6.1 to 6.3 | the texts of those sections |
| `into-itself` | Section 6.3 | A folder cannot go into itself. |
| `no-space` | Section 6.8 | Not enough space on the iPod: %1 more is needed. |
| `gone` | An entry of the operation no longer exists (changed from outside) | %1 is no longer on the iPod. |
| `sync-running` | Section 3 | A sync is running. Files can be changed again when it ends. |
| `busy` | Another write of this window runs, or the card is `busy` (an operation, the wizard) | Wait for the current change to end. |
| `nothing` | A copy where every file is skipped | Nothing can be copied: (then the reasons, as section 6.5) |

### 6.8 Space

A copy from the computer is checked with the arithmetic of `sync.md` section 5, the same function: a `SyncPlan` holding only `copies`, `replaces` (when Replace was chosen) and `folders`, given to `checkSpace` with the free space and the cluster size of the volume (`SYNC_SPACE_MARGIN` included). New folder, rename, move and delete need no check (a folder takes one cluster, and is refused by the system when there is none).

### 6.9 The run

A write runs in a **`FilesWorker`** in its own thread, never the thread of the screens, the library worker or the sync.

1. **One write at a time per window**: the toolbar and the writes of the menu are off while one runs. Different iPods can each run one.
2. **Hold**: the iPod is held (`device-state.md` section 2.6) from the start of the write to its end, so an unplug is told in the window and not as an iPod-gone screen. While a write runs, the Sync of this card is off with the tooltip "Files are being changed on this iPod.", and a write is refused while a sync run holds the iPod (section 3). Eject, the boot logo, Uninstall, Install, Update and Resume of the card are off too, with the same tooltip. A write is refused with `busy` while an operation or the wizard has the iPod.
3. **Progress**: after `FILES_PROGRESS_AFTER_MS` of a write, the status line becomes a progress bar with "Copying %1 of %2 files, %3 of %4" (on the bytes), "Deleting %1 of %2" or "Moving %1 of %2" (on the entries), and the footer gets Stop (secondary). Sent at most once every `PROGRESS_INTERVAL_MS` (`library.md` section 13).
4. **Stop**: checked between two chunks and between two entries. The file being copied stops and its part file is removed. What was done stays done. A thread is never killed. Closing the window during a write asks "Stop the change? What is done stays done." with Stop and Go on.
5. **Errors**: a failed entry does not end the write: it is counted with its step (`read`, `write`, `time`, `remove`, `rename`, `size`, `mkdir`) and the error of the system, and the write goes on. The write ends early with `device-gone` (the mount point is gone, or `stillThere()` says no: no further write, no error per file after it), `full` (a write failed and the free space is below `COPY_CHUNK`), or `too-many-errors` (`SYNC_FAIL_STREAK` failures in a row), as `sync.md` section 6.5.
6. **The end**: `done`, `done-with-errors`, `stopped`, `device-gone`, `full` or `too-many-errors`. A `done` write with nothing left out shows no message. A `done` copy with skipped files says "1 item was not copied:" (or "%n items were not copied:") with their names and reasons, at most `FILES_LOG_FAILURES` of them, then "and %1 more". Every other outcome shows a message: its first line ("Some files could not be changed.", "The change was stopped. What is done stays done.", "The iPod was unplugged during the change.", "The iPod is full.", "The iPod stopped accepting changes. Eject it, plug it in again, and try again."), then the counts that are not 0 ("12 copied, 1 failed") the failed entries with the text of their step (the texts of `sync.md` section 12, plus "Could not create the folder"), and the skipped files. After every outcome the free space is read again, and the card reads the iPod again (its space bar), as after a sync.

A part file left by an unplug in a mirrored area or in `Playlists/` is removed by the next sync (`sync.md` section 4.6). Elsewhere it stays, hidden, until the user deletes it with Show hidden files on.

## 7. The same change in the library

In a mirrored area, the sync makes the iPod follow the library (`sync.md` section 4.2: a file only on the library side is copied again; section 7: with the mirror, a file only on the iPod is removed). A change made only on the iPod is therefore undone by the next sync. So the app offers to make **the same change in the library** (D72), with a question at each write (D81 point 2).

### 7.1 When it is offered

The library side is offered for a write when all of these hold:

1. Sync is offered for this iPod (`sync.md` section 2.1 conditions 2 and 3: FAT32, and the firmware line `tacetos` or `custom`). On an iPod with Apple's firmware the sync does nothing, so nothing would undo the change: no question beyond the ones of section 6.
2. The write touches a mirrored area: an entry it changes is in one, or its target is in one.
3. The library is `ready` (`library.md` section 2). When it is `not-set`, no question about it is asked (there is no sync to undo the change). When it is `unavailable`, the question of 7.3 is asked with the iPod buttons only and the line "Your music folder cannot be found: only the iPod is changed."
4. The library side of section 7.4 can be done. When the check of section 7.6 refuses it, the question shows its reason ("In your library: %1") and the iPod buttons only.

The whole library side is checked before the question: either it is offered whole, or not at all.

### 7.2 The counterpart

The counterpart of an iPod entry is found from its relative path, by `counterpart(ipodPath, library)`, on the listing of the library side of the sync (`listLibrary`, `sync.md` section 3.1). It reads no tag and no cache:

1. The library entry with the same relative path, without regard to letter case (`sync.md` section 4.1). When the library has two (letter case, possible on Linux), the first in the order of the paths, as the sync sends.
2. For a file with no such entry: the library files of the same folder whose name on the iPod after a conversion (`sync.md` section 17.3, `ipodName`) is this name. When there is exactly one, it is the counterpart (`Song.flac` for `Song.mp3`). When there are several, none.
3. A folder that has no entry in the library has no counterpart. A file that the library does not have (copied onto the iPod by another tool) has none.

An entry of a selection that is inside another one of it counts with it, on both sides. An operation on several entries uses the counterparts it finds; an entry with none is changed on the iPod only, and the question says how many have one (7.3).

### 7.3 The question

Each write in a mirrored area asks, after the checks of section 6.7 and the questions of section 6 that it replaces (the name dialog of 6.1 and 6.2 carries these buttons itself, the question of 6.4 too):

| Button | What |
|---|---|
| **Here and in the library** (main) | The library side (7.4), then the iPod (section 6) |
| **On the iPod only** | The iPod only. A line above the buttons says what the next sync does: "The next sync will undo this change: your library still has the old version." |
| **Cancel** | Nothing |

The text of each operation names the library side, with the counts made by the check:

| Operation | Text |
|---|---|
| New folder | Create %1 here and in your library? |
| Rename | Rename %1 to %2 here and in your library? |
| Move | Move %n items to %2 here and in your library? |
| Move of an artist (7.5) | Move %1 to %2 here and in your library? In the artist table, %1 now goes in %2. |
| Delete | Delete %n items from the iPod (%2 files, %3)? They cannot be undone. In your library, they go to the trash. |
| Copy from the computer | Copy %n files (%2) to the iPod and to your library? |

When only some entries have a counterpart: "%1 of them are in your library." under the text. The button labels for the dialogs of 6.1, 6.2 and 6.4 are the same three; with no library side (section 7.1), those dialogs keep their own buttons (Create, Rename, Delete, Move).

### 7.4 What is done in the library

| iPod operation | Library side |
|---|---|
| New folder in a mirrored area | The folder at the same relative path, with its missing parents |
| Rename in a mirrored area | The counterpart renamed. A converted file keeps its own extension: `Song.mp3` renamed `Tune.mp3` renames `Song.flac` to `Tune.flac`. When the new iPod name of a converted file does not end with `.mp3`, its library side cannot be done (`convert-name`, 7.6). A change of letter case only goes through `<name>.tacetos-rename` (`library-screens.md` section 10.3.1) |
| Move from a mirrored area to a mirrored area | Each counterpart moved into the counterpart of the target folder, or into the folder of the same relative path, made with its parents when the library has none. An artist folder: section 7.5 |
| Move from a mirrored area to anywhere else (`Playlists/`, the root, another folder) | Nothing in the library: the file leaves the areas the sync looks at. The question has no library button and says "The next sync will copy %1 again from your library." with Move and Cancel |
| Move from elsewhere into a mirrored area | The moved files copied from the iPod into the library at their new relative path (as a copy from the computer, below) |
| Delete in a mirrored area | Each counterpart moved to the trash of the system (`QFile::moveToTrash`): the app never deletes music of the library for good (D74 point 8). A folder goes to the trash whole |
| Copy from the computer into a mirrored area | The same files copied into the library **at the same relative path** (D81 point 4), not into `To Add/`: the library and the iPod stay the same, and the next sync has nothing to do for them. Their tags are not read for a place; the next scan reads them as any file of the library |

After the library side, a scan `own` (`library.md` section 7), so the list of the library and the counts of the sidebar follow.

### 7.5 An artist moved to another place

A move is a **move of an artist** (D81 point 3) when all of these hold:

1. One folder is moved, at `Music/<G>/<L>/<X>` (four levels, compared without regard to letter case), into `Music/<G2>/<L2>/`, with the same name.
2. `<G2>` is a genre and `<L2>` a language of `Library.json`, and `<G2>/<L2>` is not `<G>/<L>`.
3. The tracks of the cache under the counterpart of `<X>` all give, by the lookup of the artist table (`library-rules.md` section 6.3), **the same line**, and its place is `<G>/<L>`.

Then the library side is the change of place of that artist (`library-screens.md` section 10.5, D74 point 7): the line gets the place `<G2>/<L2>` (written by the rules of section 10.6), then those tracks are placed again (`library-screens.md` section 9). The files follow the artist table, so a later change of tags does not bring them back. When a track gives no line, or another line, it is not a move of an artist: the folder is moved as section 7.4 says, and the question adds "The artist table is not changed." when a line with the old place exists.

The placing can give paths that are not exactly those of the iPod (an album folder of another name, a cover copied). The next sync makes the iPod follow the library, as always.

### 7.6 Order and failures

**The library first, then the iPod.** If the iPod side then fails or is stopped, the library already has the change and the next sync finishes it on the iPod. The other way round, the sync would undo what was done.

The library side is a job of the library worker, `requestFileChange(change)`, exclusive (it waits for the end of a scan or a sort, as the rules jobs, `library-screens.md` section 10.1), refused with `sync-running` during a sync (`sync.md` section 11). It checks before it writes, and refuses whole, with nothing written:

| Refusal | When | Text (after "In your library: ") |
|---|---|---|
| `gone` | A counterpart no longer exists | %1 is no longer there. |
| `exists` | The target in the library already holds an entry with that name, without regard to letter case (but the entry itself, for a change of letter case) | %1 is already there. |
| `convert-name` | Section 7.4, rename | %1 is converted for the iPod: its name must end with .mp3. |
| `artist-table-changed` | `Artists.tsv` or `Library.json` changed since the check (`library-screens.md` section 10.1) | The artist table was changed outside TacetOS. Try again. |
| `broken-settings` | `Library.json` cannot be read (an artist move only) | the message of `library-screens.md` section 3 |

The check of section 7.1 point 4 runs the same tests before the question, so a refusal here is rare (a change in between). When the job is refused or fails in the middle, **nothing is done on the iPod**: a message says "The change stopped in your library." with the reason, then "Nothing was changed on the iPod." The reason of a failure in the middle is a sentence: "Could not create the folder %1.", "Could not rename %1.", "Could not copy %1.", "The artist table could not be written." or "Some files of the artist could not be moved." What the job did stays done (as a rules job, `library-screens.md` section 10.3.1), and the scan `own` runs. A trash the system refuses (no trash for that disk) is a failure of the job with the text of `library-screens.md` section 8.4: "This file cannot go to the trash: %1. Remove it yourself if you do not want it."

### 7.7 Playlists and the rest of the volume

- **`Playlists/`** is not mirrored: the sync keeps the playlists made on the iPod, so a change there is never undone and no library side is offered. One kind is undone: a playlist written by the app (its mark, `playlists.md` section 7.4) that is renamed or deleted on the iPod is sent again by the next sync. Such a write asks first: "This playlist comes from your library. The next sync will send it again. Change it in the Playlists of the library." with Go on and Cancel.
- **The root and the other folders** are never read by the sync: no question.

## 8. The tree and the music database

On an iPod with the music database of `music-database.md`, the Artists, Albums and Genres menus of the firmware are written by the sync. A change in a mirrored area makes them out of date until the next sync. After the first such write of a window, a line under the toolbar says: "The Artists, Albums and Genres menus of the iPod change at the next sync." It stays until the window closes.

## 9. Keyboard and screen readers

- The tree is a `QTreeView`: the arrows move and open folders, Enter opens a folder, type ahead selects by name.
- Keys: F2 rename, Delete delete, Ctrl+Shift+N new folder, Ctrl+X cut, Ctrl+V paste, Esc forgets the cut, F5 read again, Ctrl+H Show hidden files, Ctrl+A select all the entries of the open folder. Each item of the context menu shows its key.
- Every move by drag can be done with Cut and Paste, and every copy from the computer with Add files... and Add a folder..., so the mouse is never needed.
- A protected entry has its lock in its accessible name ("iPod_Control, protected"). The progress bar has an accessible name with its text. The name of each button and check box is its text.

## 10. Texts

Every text goes through `tr()`, in the context `files`. A count has its own text for 1 (as `sync.md` section 12).

| Where | Texts |
|---|---|
| Card | Files, More, Show in your file manager, Files are being changed on this iPod. |
| Window | Files: %1, New folder, Add files..., Add a folder..., Show hidden files, Name, Size, Modified, %1 free of %2, 1 item selected, %1, %n items selected, %1, The iPod was unplugged., A sync is running. Files can be changed again when it ends., The Artists, Albums and Genres menus of the iPod change at the next sync., Close |
| Menu | New folder, Rename, Delete, Cut, Paste, Show in your file manager |
| Protected | Used by the iPod. It cannot be changed here., TacetOS and the iPod need this folder. What is inside can be changed., %1, protected |
| Names | the messages of section 5, An item with this name is already here. |
| Dialogs | New folder, Create, Rename, Delete, Move, Cancel, Delete %1 from the iPod? It cannot be undone., Delete %n items from the iPod (%2 files, %3)? They cannot be undone., %n files are already on the iPod., Replace, Skip, Stop the change? What is done stays done., Stop, Go on |
| Library side | the texts of sections 7.3, 7.4, 7.6 and 7.7, Here and in the library, On the iPod only, Your music folder cannot be found: only the iPod is changed., In your library: %1, The artist table is not changed., The change stopped in your library. %1 Nothing was changed on the iPod., Your music folder cannot be found. |
| Refusals | the texts of section 6.7 |
| Run | Copying %1 of %2 files, %3 of %4, Deleting %1 of %2, Moving %1 of %2, Stop, the first lines of section 6.9 point 6, %1 copied, %1 deleted, %1 moved, %1 failed, Could not create the folder |

## 11. Journal

A new domain, `files` (`device-state.md` section 3.1), with the port of the iPod. Same rule as the sync: **no name of a file or a folder of the iPod or of the library**, only kinds, counts, sizes, outcomes, steps and errors of the system. The names of section 4.4 are written by their role (`apple-folder`, `system-folder`, `area-folder`).

| Level | Text |
|---|---|
| info | `open` and `close`, once per window |
| info | `<kind>: <n> entries, <n> files, <bytes> bytes, library <none, files or artist>` when a write starts (`<kind>`: `new-folder`, `rename`, `move`, `delete`, `copy-in`) |
| warning | `<kind> refused: <reason>` (section 6.7), with the role for `protected` |
| info | `library side: <kind>, <n> counterparts` before the library job, and `library side refused: <reason>` (warning) |
| error | `failed: <step>, <error text>`, for the first `FILES_LOG_FAILURES`, then `<n> more failures` at the end |
| info | `<kind> done: <n> done, <n> failed, <n> skipped, <bytes> bytes, <ms> ms` |
| warning | `<kind> <outcome>:` and the same counts, for every other outcome |

The library job writes its own lines in the `library` domain (`library.md` section 10): `ipod change: <kind>, <n> entries, <n> failed`.

## 12. The code

The logic without a screen is a new module `src/ipodfiles/` (library `tacet_ipodfiles`: no user interface, Qt Core, linked with `tacet_sync`, `tacet_library` and `tacet_device`), namespace `tacetos::ipodfiles`, tests in `tests/ipodfiles/`. The screens are in `app/ipodfiles/` (in `tacetos_ui`), tests in `tests/app/`. The writes are made by the app on the mounted volume, not by the helper (`helper.md` section 2.2), as the sync: `TACETOS_ALLOW_REAL_WRITES` does not concern them.

| File | What |
|---|---|
| `src/sync/fatnames.h` | `fatNameProblem(name)` (section 5, without `reserved`), now used by `planSync` in place of its own check, and `reservedName(name)` |
| `src/sync/filecopy.h` | the copy of one file of `sync.md` section 6.2 (part file, chunks, time, replace, size check, stop flag, the test hook that fails the n-th write), taken out of `SyncWorker` and used by it and by `FilesWorker` |
| `src/ipodfiles/filesconstants.h` | the constants of section 14 |
| `src/ipodfiles/entries.h` | `EntryKind classify(relativePath, firmwareFolders)` (`normal`, `firmware`, `protected`, `area-folder`), `isHidden(QFileInfo)`, `mirroredArea(relativePath)` |
| `src/ipodfiles/operation.h` | `FilesOperation` (kind, iPod entries or computer paths, target folder, new name, replace or skip), `checkOperation(op, volume)` and its `OperationCheck` (section 6.7), the `SyncPlan` of section 6.8 |
| `src/ipodfiles/worker.h` | `FilesWorker`: the run of section 6.9, progress, stop, errors, `FilesResult`; it takes a `FilesTarget` (free space, cluster size, `stillThere()`), as `SyncTarget` |
| `src/ipodfiles/libraryside.h` | `counterpart(ipodPath, listing)` (7.2), `planLibrarySide(op, listing, settings, table, tracks)` giving a `LibraryFileChange` (none, files, or artist, with its steps) or a refusal (7.4 to 7.6). Pure: it reads only what it is given |
| `src/library/filechange.h` | `LibraryFileChange` (its steps, or the artist line), `FileChangeReport` and `runFileChange`, the work of the job below |
| `src/library/worker.h` | `requestFileChange(LibraryFileChange)`: the job of section 7.6 (folders made, renames, moves, trash, copies in, or the line of the artist table and the placing), its refusals, then a scan `own`; it sends `fileChangeFinished` |
| `app/ipodfiles/filesmodel.h` | the model of the tree: a `QFileSystemModel` (read only, rooted at the mount point) behind a proxy that hides the firmware folders and, while the check box is off, the hidden entries, marks protected entries, sorts as section 3, and gives the drag data of section 6.6 |
| `app/ipodfiles/fileswindow.h` | the window of section 3, the dialogs of sections 6 and 7.3, the progress |
| `app/ipodfiles/filesmanager.h` | one window per serial, the hold of a write, the refusal during a sync and the Sync tooltip of section 6.9, the library side sent to the library controller |

The card (`app/home/ipodcard.h`) gets Files and More in place of Show files (section 2); `MainWindow` owns the `FilesManager`. The journal gets the `files` domain in `src/journal/`.

## 13. What the tests need

All without a real iPod: the **fake iPod is a temporary folder** (a mounted volume is only a folder), with a fake firmware folder (the default name read from the constants, never written in a test), an `iPod_Control/` and the four areas; the library is made by the test in a `QTemporaryDir` or by `tests/fixtures/make_fake_library.py`, never `~/Music`. File times are set by the test. No symbolic link on Windows (`QSKIP`), and no name Windows refuses on the disk: the checks of section 5 are tested on strings, never by making such a file.

- **Names** (5): each problem with its message; a name of exactly 255 UTF-16 units and one of 256; `CON`, `con.txt`, `Lpt9.mp3` refused, `CONSOLE` and `COM10` allowed; the sync plan gives the same `bad-name` results as before its check moved (its tests unchanged and passing).
- **Entries** (4): the firmware folder at the root in mixed case never in the model, even with hidden entries on, and every model's own folder too; a folder of the same name below the root shown; hidden by a dot; `iPod_Control/` and what is below it protected; the four areas protected as folders, their content not; the check box kept in the settings of the test.
- **Operations** (6), on a fake iPod: new folder, rename (a change of letter case through `.tacetos-case`), move of files and folders, delete of a folder with files, copy of a folder from a temporary "computer" folder with its times kept within 2 s; each refusal of section 6.7 with nothing written (a check that lists the fake iPod before and after); a move into itself; `exists` without regard to letter case; Replace and Skip for files already there; the left out names and the skipped reasons of 6.5; `no-space` with a free space and a cluster size given by the test, and a copy that fits by one cluster.
- **Run** (6.9): progress at most once per interval with a clock given by the test; a stop in the middle of a copy (small `COPY_CHUNK`) that removes its part file; one failed write (the hook) and `SYNC_FAIL_STREAK` in a row; `full`; the fake iPod removed in the middle (`device-gone`, no further write); the hold taken and released in every outcome; a write refused while a sync run holds the iPod, and the Sync tooltip while a write runs.
- **Library side** (7), on a fake iPod and a fake library with the same files: the counterpart by path in another letter case, by conversion (`Song.mp3` and `Song.flac`), none for two candidates, none for a file only on the iPod; each row of 7.4, the library changed then the iPod; delete to the trash (`QSKIP` when the test system has no trash); a copy from the computer that lands at the same path in the library and not in `To Add/`; a move out of the areas with no library side; Apple's firmware line, `not-set` and `unavailable` (section 7.1); the artist move with an `Artists.tsv` written by the test, its line changed byte for byte as `library-screens.md` section 10.6 and the tracks placed again, and the plain move when a track gives another line; each refusal of 7.6 with nothing written on either side, and a library job that fails in the middle with nothing done on the iPod; then a `planSync` of both sides with nothing to copy or remove (the change is not undone).
- **Window and card** (2, 3, 8): Files and More on `ready` only, in their places of home section 6, with Show files gone; one window per serial; drag out with `Qt::CopyAction` only; a drop on a protected folder not accepted; a drop of a path inside the fake iPod turned into a move; the question with its three buttons in a mirrored area and none in `Playlists/`; the playlist with the mark of the app; the line of section 8; the unplugged page; the writes off during a sync run.
- **Journal** (11): no name of a fixture, a folder or a file in any line written by these tests.

## 14. Constants and open points

| Name | Value | Section |
|---|---|---|
| `FILES_PROGRESS_AFTER_MS` | 500 ms | 6.9 |
| `FILES_LOG_FAILURES` | 20 | 11 |
| `PROTECTED_ROOT` | `iPod_Control`, `System Volume Information` (without regard to letter case) | 4.4 |
| `RESERVED_NAMES` | `CON`, `PRN`, `AUX`, `NUL`, `COM1` to `COM9`, `LPT1` to `LPT9` | 5 |
| Shown hidden entries | `QSettings` key `ipodFiles/showHidden`, false when missing | 4.2 |
| From `sync.md` | `COPY_CHUNK`, `FAT32_FILE_MAX`, `SYNC_SPACE_MARGIN`, `SYNC_FAIL_STREAK`, part file, case rename | 5, 6 |

**Open points:**

- **A copy inside the iPod**, undo, a search in the tree, folders merged by a move: not in v0.4, if asked.
- **Renaming an artist folder** in `Music/` renames it in the library too, but the tags of its tracks still give the old name: a later change of tags (placing again) brings the old name back. Changing the tags of those tracks from the tree is for later.
- **Photos.** The tree shows the pictures of the iPod as files. A view of them, and the photos of the card's space bar, are not in v0.4.
- **A part file left outside the areas** by an unplug stays hidden until the user deletes it (section 6.9). A cleaning of the whole volume is for later, if one is ever found on a real iPod.
