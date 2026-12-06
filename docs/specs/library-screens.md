# Library screens

The screens of the library in the main window: how the user goes from the iPods to the library, the library when it has no folder yet, the list of tracks with its search and filters, the cover art, the tag editor, the files left in the inbox and how to place them in one click, and the editor of the rules. They sit on `library.md` (the folder, the cache, the scan, the tags, the settings) and `library-rules.md` (the sort). The look is the one of `home-screen.md` sections 7 and 8: same palettes, same type, no other colour.

Decision: D74 (the choices of this spec), on top of D66, D67 and D73.

## 1. Words

- **Library**, **inbox**, **artist table**, **root**, **area**, **track**, **category**, **cache**, **scan**: as in `library.md` section 1.
- **Page**: what the right part of the main window shows (section 2).
- **Place**: a genre and a language of the settings, written `Genre/Language` (`library-rules.md` section 6).
- **Place of a track**: for a track under `Music/<Genre>/<Language>/`, both names exactly as in the lists of the settings, that genre and that language. A track under `Music/<Genre>/` whose next folder is not a language has the genre only. Any other track (podcasts, audiobooks, a folder of `Music/` that is not a genre) has no place.
- **Looked-up name**: the name the rules look up for a track: its album artist, else its artist (`library-rules.md` section 6.3). Its **first name** is the one of section 6.3 (main artist, then the first cut).
- **Placing again**: moving a track already in `Music/` (or an `m4b` in `Audiobooks/`) to where the rules put it now (section 9).
- **Rules job**: a change of the genres, the languages, the categories or the artist table, run by the worker (section 10.1).

## 2. The main window

```
+------------------------------------------------------------------------+
| (mark) TacetOS                                            [ Rescan ]   |  header, 56 px
+------------------+-----------------------------------------------------+
|  iPods         1 |                                                     |
| >Library    6310 |   the page (sections 3 to 10)                       |
|  To sort      14 |                                                     |
|  Rules           |                                                     |
|                  |                                                     |
|                  |                                                     |
| Reading          |                                                     |
| 1 204 of 6 310   |                                                     |
| [=====     ] Stop|                                                     |
+------------------+-----------------------------------------------------+
```

- **Header**: the one of home section 1, over the whole width. Its button on the right depends on the page: Refresh on iPods (home section 6), Rescan on Library and To sort (a scan with the reason `request`, `library.md` section 8), none on Rules.
- **Sidebar** (left): 200 px wide, the `window` colour, a 1 px `border` line on its right, 12 px of inner margin. Four items, in this order: **iPods**, **Library**, **To sort**, **Rules**. Each item is 36 px high, one line of body text with a count on the right in the secondary style:

| Item | Count | Page |
|---|---|---|
| iPods | the number of cards, hidden at 0 | the home screen of `home-screen.md`, unchanged |
| Library | the number of tracks in `Music/`, `Podcasts/` and `Audiobooks/` | the list (section 5) |
| To sort | the number of tracks in the inbox, hidden at 0 | the files of the inbox (section 8) |
| Rules | none | the editor of the rules (section 10) |

- The item of the page shown has the `card` colour as background, a 3 px `accent` bar on its left edge and its text in weight 600. The others have no fill; under the mouse, the `border` colour.
- When the library is not `ready` (section 3), Library shows its page with the state, To sort and Rules are disabled (text in `text-secondary`), and the counts are hidden.
- **Status of the scan**, at the bottom of the sidebar (section 4).
- **Page** (right): the `card` colour, no frame.
- **Start**: the app always opens on iPods, as before this spec. An iPod plugged in while another page is shown only changes the count of iPods: the page never changes by itself.
- **Size**: 1100 x 720 px at the first start, at least 900 x 600 px (this replaces the minimum of home section 1).
- **The wizard** keeps its own window per iPod (D43, `install-screens.md` section 1), and so do Health and the boot logo. Closing the main window stays refused during a write of the wizard (`install-screens.md` section 1.3).

### 2.1 Where the library lives

One `LibraryController` belongs to the main window, made by `attachLibrary(dataFolder)` (as `attachHealth`, a test gives its own folder and a reader). It owns the `LibraryWorker` and the `LibraryWatcher` of `library.md`, reads `location.json` at start, and gives the pages what they show. Without `attachLibrary`, the sidebar shows iPods only.

- At start with a library `ready`: the worker starts and a scan runs with the reason `start`.
- When the main window becomes active: the `window` trigger of `library.md` section 8.
- **Quitting** stops the scan (`stopScan`) and waits for the job that runs: a sort, a write or a rules job is never cut in the middle of a file, and none of them is long between two files. Nothing is shown for it.
- The mount points of the iPods of the state model are given to the checks of a chosen folder (refusal `on-ipod`, `library.md` section 2).

## 3. When the library is not ready

The Library page shows one of these, centred like the empty state of home section 3 (mark 64 px, large style, then the secondary style, then the buttons 20 px below):

| State | Large line | Second line | Buttons |
|---|---|---|---|
| `not-set` | Choose your music folder. | TacetOS sorts it in folders of its own and copies it to your iPods. Your files stay on this computer. | Choose a folder (main) |
| `unavailable` | Your music folder cannot be found. | %1 (the path, the home folder as `~`). Plug in its disk, or choose another folder. | Choose another folder (secondary), Try again (main) |

- **Choose a folder** opens the folder dialog of the system (`QFileDialog::getExistingDirectory`), starting in the home folder. Cancel in the dialog changes nothing.
- The chosen folder goes through the checks of `library.md` section 2. A refusal is shown under the buttons in `danger`, with the text of section 12, and the page stays as it was.
- `needs-confirmation` asks, in a message box: "This folder already has files. TacetOS adds its own folders next to them (To Add, Music, Podcasts, Audiobooks, Playlists) and never touches the files already there." with "Use this folder" and "Cancel".
- Once the folder is accepted, the page becomes the list (empty at first) and the scan runs (`library.md` section 2, reason `folder`).
- **Try again** checks the root again (the `request` trigger): when it is back, the library is `ready` and the list shows.
- **Changing the folder later** is in Rules (section 10.2).

**A broken `Library.json`** (`library.md` section 9) does not stop the list: the scan works. A banner (home section 4.1, 3 px `danger` edge) at the top of To sort and of Rules says "Library.json cannot be used: %1. Fix the file, then press Try again." with the reason of `SettingsProblem` (the key and the entry), and a Try again button that reads it again. Sort, the Sort of a line and every change of the rules are then off, with the same text as tooltip.

## 4. The status of the scan

At the bottom of the sidebar, in the secondary style, the last state of the worker:

| Worker | First line | Second line |
|---|---|---|
| `listing` | Looking for files | %1 found |
| `reading` | Reading | %1 of %2, and a progress bar 4 px high (`border` track, `accent` fill) |
| a rules job, a placing again, a write of several files | %1 (the name of the job of section 12) | %1 of %2 when known, and the bar |
| a scan `done` | Up to date | none |
| `stopped` | Scan stopped | none |
| `failed` | Scan failed | the text of the error (section 12), in `danger` |

During a scan, a **Stop** link button sits after the bar and calls `stopScan`. Numbers are written with the group separator of the locale (`1 204`). The accessible name of the status follows its text, so screen readers read each change.

## 5. The list

```
+-----------------------------------------------------------------------------+
| [Search title, artist, album...]  [All genres v] [All languages v] [All categories v] |
+-----------------------------------------------------------------------------+
|     Title          Artist     Album      #     Year  Time  Genre  Lang  Categories |
| [a] Song A         Nova       Blue       01    2019  3:12  Pop    US    Chill     |
| [a] Song B         Nova       Blue       02    2019  2:58  Pop    US              |
| ...                                                                         |
+-----------------------------------------------------------------------------+
| 6 310 tracks, 41.2 GB                                                       |
+-----------------------------------------------------------------------------+
```

### 5.1 What it holds

Every track of the cache in the areas `music`, `podcasts` and `audiobooks`. The inbox is in To sort (section 8). A row is one track.

The list reads the cache through a `TrackModel` (a `QAbstractTableModel`) with its own read only connection (`library.md` section 6.1). It reads all the rows at once, and again after each `scanFinished`, `sortFinished`, `tagsWritten` and end of a rules job. Reading again keeps the selection and the current row by path, and the scroll position when the current row is still there.

### 5.2 Columns

| Column | Content | Shown at first |
|---|---|---|
| (art) | the thumbnail, 32 x 32 px (section 6) | yes |
| Title | the title tag; when empty, the file name without its extension | yes |
| Artist | the artist tag | yes |
| Album | the album tag | yes |
| # | the track number of the rules (`library-rules.md` Q13) with at least two digits, `D-NN` when the disc is greater than 1, as in the file names (section 9 of the rules); empty when there is none | yes |
| Year | `year`, empty at 0 | yes |
| Time | `durationMs` as `m:ss`, or `h:mm:ss` from one hour; empty at 0 | yes |
| Genre | the genre of the place of the track | yes |
| Language | the language of the place | yes |
| Categories | the categories joined with `, `; a category that is not in the known list of the settings is in italics | yes |
| Album artist | the album artist tag | no |
| Composer | the composer tag | no |
| Format | the extension in upper case, then the bitrate (`MP3 320`, `FLAC`) | no |
| Path | the path relative to the root | no |

- A track whose `status` is not `ok` shows the file name in Title, "Cannot be read" in Artist in `text-secondary`, and nothing else.
- Rows are 40 px high, text in the body style, the selected rows with the `border` colour as background (the text stays `text`). No grid lines, a 1 px `border` line under the header of the columns.
- A right click on the header of the columns gives a menu with a check box per column (but Title, always shown). The columns shown and their widths are kept in the settings of the app (`QSettings`, group `library/list`), not in `Library.json`: they belong to the computer.

### 5.3 Order

- A click on the header of a column sorts by it, a second click reverses the order. The column and the direction are kept like the columns.
- **At first**, and to break every tie: the looked-up name (album artist, else artist), then the album, then the disc number, then the track number, then the path.
- Text is compared with a `QCollator` of the locale of the app, letter case ignored, numbers in numeric order (`Track 2` before `Track 10`). Numbers (`#`, Year, Time) as numbers. **Empty values are always last**, in both directions.
- This is the order of the screen only. The order of the files of a sort is `library-rules.md` Q5 and never depends on the locale.

### 5.4 Search

- One line edit, placeholder "Search title, artist, album...". The list follows the text `SEARCH_DELAY_MS` after the last key.
- The text is cut into words on white space. A row is shown when **every** word is found in one of title, artist, album artist, album, composer, or the file name. Both sides are compared after the normalisation of `library-rules.md` section 6.3 (`rules.h`): letter case and accents ignored, so `beyonce` finds `Beyoncé`.
- Escape in the search clears it. Ctrl+F puts the focus in it.

### 5.5 Filters

Three combo boxes, each one with "All ..." first. A row is shown when it passes all three and the search.

| Filter | Entries after "All" |
|---|---|
| Genre | the genres of the settings, in their order, then "No genre" (tracks without a place) |
| Language | the languages of the settings, in their order, then "No language" |
| Category | the known categories of the settings, in their order, then the categories found in tracks and not in the list (case folding, the first spelling met, in `QCollator` order, in italics), then "No category" |

- A filter on a genre that the settings no longer have (renamed in Rules) goes back to "All".
- When the filters and the search hide every row, the list shows in its middle, in the secondary style: "No track matches." and a "Clear the filters" link button that resets the four.

### 5.6 Footer

32 px high, a 1 px `border` line above, side margin 16 px, the secondary style: "%1 tracks, %2 GB" for the rows shown (sizes in GB of 10^9 bytes with one decimal, as home section 10). With a selection of two rows or more: "%1 of %2 tracks selected".

### 5.7 Actions on rows

- Selection of several rows with Ctrl and Shift, Ctrl+A for all the rows shown.
- **Double click** or **Enter**: the tag editor (section 7) on the selected rows.
- **Right click**: a menu with "Edit tags...", "Categories" (a sub menu: a check box per known category, checked when every selected track has it, partly checked when some have it; a click adds it to all or removes it from all, as a write of section 7.4), and "Show in the file manager" (the folder of the first selected track, `openFolderInFileManager`).
- "Add to playlist", "Make a playlist of a folder" and the drag of rows to a playlist: `playlists.md` section 9.4. The sidebar gets a Playlists section under Rules (`playlists.md` section 9.1).

## 6. Cover art

### 6.1 Where a picture comes from

For a track, the first that gives a picture:

1. The embedded art (`library.md` section 4.4), when the cache says `art` is `jpeg` or `png`: `readEmbeddedArt`.
2. A picture in the folder of the track: the first file whose name, letter case ignored, is `cover`, `folder`, `front` or `albumart` (in this order), with `jpg`, `jpeg` or `png` (in this order). The folder is listed once per thumbnail request, not per track.
3. None: a placeholder, a square of the `border` colour with a note sign in `text-secondary` in its middle (drawn by the app, not a file).

A picture that does not decode (`QImageReader` fails) is none. A file over `ART_MAX_BYTES` is none.

### 6.2 Thumbnails

- **Sizes**: `THUMB_LIST_PX` (64 px, for the 32 px of the list at a scale of 2) and `THUMB_EDITOR_PX` (192 px, for the 96 px of the editor). The picture is scaled to fill the square and cropped in its middle, with smooth scaling. On a screen of scale 3 or more, the same files are used.
- **Disk cache**: `library/thumbnails/` in the data folder, one JPEG (quality 85) per thumbnail, named by the hex SHA-1 of the source path (absolute), its size in bytes, its modification time in milliseconds and the size in pixels, joined with a TAB. A changed file gives another name, so a thumbnail is never stale. Written through `QSaveFile`.
- **Limit**: at start, when the folder holds more than `THUMB_CACHE_MAX` bytes, it is emptied (one info line); the thumbnails are made again when they are shown.
- **Memory**: a `QCache` of `THUMB_MEMORY_ITEMS` pixmaps, by name.
- **Threads**: thumbnails are made in a `QThreadPool` of `THUMB_THREADS` threads, never in the thread of the screens, and only for the rows that are shown (the model asks when the view asks for the decoration). A row shows the placeholder until its thumbnail is ready, then the model signals that row only. Requests for rows that left the screen before their turn are dropped.
- The thumbnails, like the cache, can be deleted at any time: nothing else depends on them. They never go in the library folder or to the iPod.

## 7. The tag editor

A dialog, modal to the main window, 560 px wide, for the selected tracks of the list or of To sort.

```
+---------------------------------------------------------------+
| Edit tags: 3 tracks                                           |
|                                                               |
| +--------+  Title         [ Several values     ] (disabled)   |
| |  art   |  Artist        [ Nova               ]              |
| | 96 px  |  Album artist  [ Several values     ]              |
| +--------+  Album         [ Blue (Deluxe)      ]              |
|             Track         [                    ] (disabled)   |
|             Disc          [ 1                  ]              |
|             Categories    [x] Chill  [-] Night  [ ] Party     |
|                           [ + New category ]                  |
|                                                               |
|  Moves to Music/Pop/US/Nova/Blue (Deluxe)/                    |
|                                      [ Cancel ]  [ Save ]     |
+---------------------------------------------------------------+
```

### 7.1 Fields

- Title, Artist, Album artist, Album, Track, Disc: line edits with the values of the cache. Categories: a check box per known category of the settings, then the categories of the tracks that are not in the list (in italics), then "+ New category".
- **One track**: each field shows its value.
- **Several tracks**: a field whose value is the same for all shows it; a field whose values differ is empty with the placeholder "Several values". **Title and Track are disabled** with several tracks (one title for several files is never wanted). A check box of a category is checked when every track has it, partly checked when some have it, empty when none has it; a click goes from partly to checked to empty.
- **Only what the user changed is written** (`TagChanges` of `library.md` section 5.1): a field left as it was, a "Several values" left empty, a partly checked category left so, are not in the changes. Emptying a field that had one value removes the tag (with a tooltip "Leave it empty to remove this tag").
- **Read only formats** (`format-not-written`, `library.md` section 5.1): with one such track, every field is disabled and the dialog says "TacetOS can read the tags of %1 files, but not write them." With several tracks, the ones of those formats are left out, and the dialog says "%1 of these tracks cannot be changed (%2 files)."; when none is left, every field is disabled.
- **Save** is off while nothing is changed.
- **Checks while typing**, the rules of `library.md` section 5.1 (one line, length, `N` or `N/M` for an `m4a` or `m4b`): a wrong field gets a 1 px `danger` edge and its message under it, and Save is off.
- **New category**: an inline line edit; Enter adds the category, checked, after the checks of `library.md` section 9 (a name that breaks a rule gives its message under it). The new name joins the known categories of the settings at Save, before the tags are written. When `Library.json` is broken, "+ New category" is off with the banner text as tooltip.
- **Art**: the thumbnail of the first track, 96 px. Art is not edited in v0.4.

### 7.2 Where the tracks will be

Under the fields, one line in the secondary style says where the tracks go when Save is pressed, computed while the user types, with the rules functions only (no disk read):

| Case | Line |
|---|---|
| A track of `Music/` (or an `m4b` of `Audiobooks/`) whose path changes | Moves to %1 (the new folder) |
| Several tracks with several new folders | %1 tracks move, %2 stay where they are |
| A track of the inbox with a place found | Will be sorted to %1 |
| Several tracks of the inbox with several places found | %1 tracks will be sorted |
| A track of the inbox with no place | Stays in To Add: %1 (the reasons of section 8.2, joined by ", ") |
| A track whose path does not change, or of `Podcasts/`, or a non `m4b` of `Audiobooks/` | nothing is shown |

The folder shown takes the letter case of the fields; the move itself may reuse the letter case of a folder that exists (`library-rules.md` Q8). Only the fields that make the path (artist, album artist, album, title, track, disc) can move a track. Categories never do.

### 7.3 Save

1. When a new category was added: the settings are saved (a rules job).
2. One tag write per track (`requestTagWrite`), in the order of the list.
3. Then, for the tracks written without error: the tracks of `Music/` and the `m4b` of `Audiobooks/` are placed again (section 9); the tracks of the inbox are sorted, those tracks only (`requestSort(paths)`, section 8.3).
4. A scan `own` follows (the sort and the placing again ask for it).

The dialog closes at once after Save; the status of the sidebar shows "Writing tags %1 of %2" for more than one track. At the end, when a write or a move failed, a message box lists them: "%1 tracks could not be changed." then one line per track: its path and the text of its refusal (section 12). A track that was written but not moved (its place was taken) is in that list as "Already in the library: %1". A track that was written but whose move failed for another reason is there as "The file could not be moved."

### 7.4 The categories from the menu

The Categories sub menu of the list (section 5.7) and the editor write the same `TagChanges` with `grouping` only: the new list of each track is its old list with the category added at its end, or removed. It never moves a track.

## 8. To sort

```
+------------------------------------------------------------------------+
| To Add holds 14 files.                                                 |
| 9 can be sorted now.                                [ Sort the inbox ] |
| 14 sorted, 2 left, 1 already in the library.  (after a sort)           |
|                                                                        |
| Not in the artist table                                                |
|   Nova              3 files  [Nova        ] [Pop    v] [US     v] [Sort] |
|   Zed Quartet       1 file   [Zed Quartet ] [       v] [       v] [Sort] |
|   Dup               2 files  [Dup         ] [Pop    v] [       v] [Sort] |
|     The line of the table names Pop/XX, which is not in your lists.    |
|                                                                        |
| No artist tag                                                          |
|   To Add/song.mp3                                      [ Edit tags ]   |
|                                                                        |
| Already in the library                                                 |
|   To Add/Nova/Blue/01.mp3                                              |
|   Music/Pop/US/Nova/Blue/01 - Song A.mp3        [ Show both ] [Remove] |
|                                                                        |
| Cannot be read                                                         |
|   To Add/Broken/not audio.flac                              [ Show ]   |
+------------------------------------------------------------------------+
```

### 8.1 The plan

The page shows `planSort` on the inbox (`library-rules.md` sections 6 to 8): which files would move, which would stay and why. The plan only reads, but it lists folders to find the letter case to reuse (Q8) and the names taken (Q9), so it runs **in the worker**, as a job that is not exclusive: `requestPlan()`, answered by `planReady(SortPlan)`. It is asked again after each `scanFinished`, `sortFinished`, end of a rules job and tag write of an inbox track, and when the page is shown. Until the first answer, the page shows "Reading the inbox..." in the secondary style.

The page is in sections, each one hidden when it is empty, in this order:

| Section | Holds |
|---|---|
| (top) | "To Add holds %1 files." then "%1 can be sorted now." and **Sort the inbox** (main button, off at 0) |
| Not in the artist table | the files left with `not-in-table` or `invalid-place`, one line per first name (8.2) |
| No artist tag | the files left with `no-artist` whose status is `ok`, one line per file, with **Edit tags** (the editor of section 7 on that file) |
| Already in the library | the duplicates (`SortDuplicate`), one line per file: its path, then the path that holds its place under it, with **Show both** and **Remove** (8.4) |
| Cannot be read | the inbox tracks whose status is not `ok`, one line per file, with **Show** |

Inbox with no track: the large line "Nothing to sort." and the second line "Put music in the To Add folder of your library, then come back here." with a "Show To Add" button that opens the folder.

### 8.2 One line per artist

- The files of the section are grouped by **first name** (after normalisation), in the order of the first file of each group (path order, Q5). The group shows the looked-up name of its first file, then "%1 files".
- **Name in the table**: a line edit, filled with the first name as written in the first file. The user can change it (`Tyler, The Creator` for a tag cut at the comma, D66 Q6). It must be one line, with no TAB, not empty and not starting with `#`.
- **Genre** and **Language**: combo boxes with the lists of the settings, empty at first. For `invalid-place`, the part of the place of the line found that is in the lists is filled in, and a line in the secondary style says "The line of the table names %1, which is not in your lists."
- **Sort** (main button of the line) is on when the name is valid and both combos are chosen. It runs, in this order: the artist table gets the line (8.3), then those files are sorted, those only (`requestSort(paths)`), then the plan is asked again. The line leaves the page when its files have moved.
- What Sort does to the table: for `not-in-table`, a new line `name<TAB>Genre/Language` at the end of `Artists.tsv`; for `invalid-place`, the place of the line that was found is replaced, unless the name was changed, in which case a new line is added. The file is written as in section 10.4.
- A file of the group may still stay: its destination is taken (it is then in "Already in the library"), or the name typed does not find it (a first name that the lookup does not give). The line then stays with the files left, and the summary of 8.3 says it.

### 8.3 The sort

- **Sort the inbox** sorts the whole inbox (`requestSort()`, `library-rules.md`). The sort of a line sorts its files only: `requestSort(paths)` makes the plan for the inbox tracks of `paths` only, then runs the moves, the cover art, the cleanup of the inbox and the skeleton as the whole sort does (`library-rules.md` section 10). `SortReport` is the same.
- While a sort runs, both kinds of Sort are off, and the status of the sidebar says "Sorting".
- At the end, a line at the top of the page, in the body style: "%1 sorted, %2 left, %3 already in the library." (the counters of `SortReport`, the parts at 0 left out, D35), and "%1 could not be moved." in `danger` when `failed` is more than 0. The line stays until the next sort or until the page is left.
- A sort refused (`SortReport::refusal`) shows the text of its refusal (section 12) in `danger` in the same place.

### 8.4 Duplicates

- **Show both** opens the two folders in the file manager (two calls of `openFolderInFileManager`; once when it is the same folder).
- **Remove** moves the inbox file to the trash of the system (`QFile::moveToTrash`), after a question: "Move To Add/%1 to the trash? The copy in your library stays." with "Move to the trash" and "Cancel". When the system refuses (no trash for that disk, a network folder), a message says "This file cannot go to the trash: %1. Remove it yourself if you do not want it." and nothing is deleted. The file is never deleted for good by the app. Then a scan `own`.
- Contents are never compared (`library-rules.md` section 8): the page says the names are the same, not that the music is.

## 9. Placing again

The tracks already sorted are moved when what decides their path changes: a tag edit (section 7.3), the place of an artist line (section 10.4), or the name of an artist line. It is a module function of its own (`placing.h`), not the sort: the sort only reads the inbox.

**Which tracks.** Tracks of `Music/`, and `m4b` tracks of `Audiobooks/`, with the status `ok`. `Podcasts/` and the other files of `Audiobooks/` are never moved (they are copied as they are, `library-rules.md` section 2).

**Where.** For a track of `Music/`:

1. The place: the lookup of the artist table on its tags (`library-rules.md` section 6.3, D66). When it gives no valid place, the place of the track today (section 1). When it has none, the track stays, with the reason `no-place`.
2. The artist folder, the album folder and the file name: `library-rules.md` sections 7 to 9, as the sort does, with the letter case of existing folders reused (Q8).

For an `m4b` of `Audiobooks/`: `Audiobooks/<author>/<book>/` and the file name, as the sort does (Q19).

**The move.** A track whose new path is its path stays, and is not counted. A track whose new path is taken (Q9, compared exactly) stays, counted as `duplicate`. The others move, in path order (Q5), with the same file operations as the sort (rename, and copy then delete across file systems). Then:

- the cover art of `library-rules.md` section 10: when the new album folder has no `cover.jpg`, the first of the seven names is copied from the old folder;
- a folder of `Music/` or `Audiobooks/` that the moves left **empty**, or holding only a `cover.jpg` and nothing else, is deleted, then its parents the same way, but never `Music/<Genre>/` nor the areas themselves (the skeleton);
- a scan `own`.

`planPlacing(root, tracks, settings, table)` gives the moves, the tracks that stay and why, without touching the disk but for listing folders; `requestPlacing(paths)` runs it as an exclusive job of the worker and sends `placingFinished(PlacingReport)` (moved, stayed, duplicates, failed, each with their paths). A broken `Library.json` refuses it, as the sort.

## 10. Rules

The editor of the rules, one page in sections, top to bottom, with a vertical scroll area: the library folder, genres, languages, categories, the artist table.

### 10.1 Every change is a job

Every change of this page is a **rules job** of the worker, exclusive (it waits for the end of a scan or a sort, and none starts during it). Its steps read the files again first (`Library.json`, `Artists.tsv`), check, then write. The page disables its buttons while a rules job runs and shows its name in the status of the sidebar. After it, the plan of To sort, the filters and the list are read again.

- **`Library.json`** is written by `LibrarySettings::save` (`library.md` section 9).
- **Broken settings**: the whole page is read only, with the banner of section 3.
- **A file changed outside the app**: before a change, the job compares the size and time of `Artists.tsv` and `Library.json` with what the page read. When they differ, the change is refused, the page reads them again, and a message says "%1 was changed outside TacetOS. It was read again: make your change again." (one warning line).

### 10.2 The library folder

The path (home folder as `~`), then **Show in the file manager** and **Change folder...**. Change folder runs the choice of section 3; once a new folder is accepted, a message says "TacetOS now uses %1. Nothing was moved: your old folder stays as it was." (`library.md` section 2).

### 10.3 Genres and languages

Two lists, each one of the names of the settings in their order, with **Add**, **Rename**, **Remove**, **Move up** and **Move down** under it; the order can also be changed by dragging. A name is checked with `LibrarySettings::validate` while it is typed (the rules of `library.md` section 9; the message under the field).

| Change | What happens |
|---|---|
| Add | The name joins the end of the list; the skeleton of `library.md` section 2 is made again (`To Add/<Genre>/<Language>/` for the new pairs, `Music/<Genre>/` for a genre) |
| Move | The order of `Library.json` only. Nothing on the disk |
| Rename | Section 10.3.1 |
| Remove | Section 10.3.2 |

#### 10.3.1 Rename

A question first, with the counts made by the job before anything is written: "Rename %1 to %2? %3 folders and %4 lines of the artist table follow." with "Rename" and "Cancel".

- **Folders**, for a genre: `Music/<old>/` and `To Add/<old>/`. For a language: every `Music/<Genre>/<old>/` and `To Add/<Genre>/<old>/`, for each genre of the list. Only folders named exactly as the old name are renamed.
- **Artist table**: every line whose place (the second field, before any third field) has the old name as its genre (for a genre) or its language (for a language), compared exactly, gets the new name in that part. The rest of the line is kept byte for byte.
- **Refused** when a folder with the new name already exists where a folder would go (compared without regard to case on every system, since a FAT32 iPod does not tell them apart), except the folder being renamed itself: "A folder %1 already exists. Move or rename it first." Nothing is written.
- **A change of letter case only** (`Ost` to `OST`) renames through a temporary name (`<name>.tacetos-rename`), so that it works on file systems that ignore case.
- **Order**: the folders, then `Artists.tsv`, then `Library.json`. A failure stops the job: what was done stays, a message says "The rename stopped: %1. Press Rename again to finish it." and a warning line is written. Done again, the job counts a folder already under its new name (and none under the old one) as done, so it finishes the rest.
- Then a scan `own`.

#### 10.3.2 Remove

Remove is on only when nothing uses the name, else off with a tooltip that says what uses it:

- no track of the cache under `Music/<Genre>/` (for a language, under any `Music/<Genre>/<Language>/`), nor under the same folders of `To Add/`;
- no line of the artist table names it in its place;
- it is not the last name of its list.

The tooltip: "%1 tracks and %2 artists use %3." (a part at 0 left out). Then a question, "Remove %1 from your genres?" (or languages), and the job removes the empty folders of the skeleton for that name (`To Add/<old>/` with its empty language folders, `Music/<old>/` when empty; for a language, the empty `<Genre>/<old>/` folders), keeps any folder that still holds a file and says so ("%1 still holds files and was kept."), then writes `Library.json`. Music is never moved or deleted by a Remove.

### 10.4 Categories

The known categories, in their order, with **Add**, **Rename**, **Remove**, **Move up**, **Move down** and dragging, the names checked as in `library.md` section 9. After the known ones, in italics, the categories found in tracks and not in the list, each with **Add to the list**.

| Change | What happens |
|---|---|
| Add, Move, Add to the list | `Library.json` only |
| Rename | A question: "Rename %1 to %2? The tags of %3 tracks are written again, and each one goes to the iPod again at the next sync." Then `Library.json`, then a tag write per track that has the category (its list with the new name at the same position, names compared with case folding). Tracks of a read only format keep the old name, counted: "%1 tracks of read only formats keep %2." |
| Remove | A question: "Remove %1 from your categories?" with "Remove from the list", "Also remove it from %2 tracks" and "Cancel". The first changes `Library.json` only (the tracks keep it, shown in italics); the second also writes the tracks, as Rename does |

A category that no known list holds and no track has any more simply disappears from the screens.

### 10.5 The artist table

```
Artist table                       [ Search artists ]
  Name               Genre     Language
  Nova               Pop       US
  1PLIKÉ140          Rap       FR
  Dup                Rock      UK
  Dup                Pop       US        Not used: an earlier line has this name
  Old Line           Pop       XX        XX is not in your lists
  [ Add ]  [ Remove ]  [ Import... ]
  3 lines of Artists.tsv are comments or not artists, and are kept as they are.
```

**What is shown.** One row per line of `Artists.tsv` that the rules read as an artist (`library-rules.md` section 6.2: not a comment, at least two TAB-separated fields), in the order of the file. Genre and Language are the two parts of the place; a place that is not `Genre/Language` shows its whole text in Genre and nothing in Language. A row gets a note in `text-secondary`:

| Note | When |
|---|---|
| %1 is not in your lists | a part of the place is not in the lists (or the place is not `Genre/Language`) |
| Not used: an earlier line has this name | an earlier line has the same name after normalisation (the rules take the first for a full name) |
| Starts or ends with a space | the name or the place has white space at an end (Q14: the rules do not trim, so the line finds nothing) |

The other lines (comments, empty lines, lines without a TAB) are not shown, and a line under the table counts them. The search filters the rows on the name, after normalisation.

**Changes.** Each change is a rules job that writes `Artists.tsv` by the rules of 10.6.

- **Edit**: a double click (or F2) on a cell makes it editable: a line edit for Name (one line, no TAB, not empty, not starting with `#`), a combo box of the lists for Genre and for Language. The change is written when the cell is left with Enter or the focus. When the name or the place of a line changes, the tracks of `Music/` whose current place is the old place and whose looked-up name gives this line (the old line, before the change) are counted; when there are some, a question: "Move %1 tracks to Music/%2/?" with "Move" and "Cancel". Move writes the line, then places those tracks again (section 9). Cancel changes nothing.
- **Add**: a new row at the end, its Name cell in edit mode; it is written once the three cells are filled. Adding never moves a sorted track (the inbox may then have files to sort, shown in To sort).
- **Remove**: the selected rows, after a question "Remove %1 artists from the table? Their sorted tracks stay where they are."
- **Import...**: section 10.7.

### 10.6 Writing `Artists.tsv`

`Artists.tsv` is the user's file and may be edited by hand: the app keeps it **byte for byte** except the lines it changes (`artistfile.h`).

- The file is read as bytes and cut into lines after each `\n`. Each line keeps its bytes, its line end (`\n`, `\r\n`, or none for a last line without one) and its position. Bytes that are not valid UTF-8 stay as they are.
- **Edit** of a line replaces its name and its place, and keeps the fields after the second (the rules ignore them) and its line end.
- **Add** writes `name<TAB>Genre/Language` and the line end of the file at the end. The line end of the file is the one of its first line that has one; a file with none uses `\n`. When the last line has no line end, one is added to it first.
- **Remove** takes out the whole line with its line end.
- A file read then written with no change gives the same bytes. The file is written whole through `QSaveFile`. An empty file stays empty until a line is added.

### 10.7 Import

**Import...** opens the file dialog of the system on `*.tsv` and `*.txt`. The chosen file is read with the rules of `library-rules.md` section 6.2, then a dialog shows what the import would do, before anything is written:

| Line of the file | Count shown | What import does |
|---|---|---|
| a name not in the table | %1 new artists | added at the end, in the order of the file |
| a name in the table with the same place | %1 already here | nothing |
| a name in the table with another place | %1 with another place | nothing, unless "Use the imported place for these %1" is checked (then the line of the table gets the new place, and its tracks are placed again after a question, as an edit of 10.5) |
| a place that is not in the lists | %1 name places that are not in your lists | skipped; the dialog lists the places ("Add Soul to your genres first") |
| a comment, an empty line, a line without a TAB | not counted | skipped |

Names are compared after normalisation, and a name repeated in the file counts once, its first line winning (as the rules do). The buttons are "Import" (main, off when there is nothing to add or change) and "Cancel". The file chosen is only read, never changed.

## 11. Keyboard and screen readers

| Key | Where | Action |
|---|---|---|
| Ctrl+1 to Ctrl+4 | the main window | the pages iPods, Library, To sort, Rules |
| Ctrl+F | Library, the artist table | the search |
| Escape | a search | clears it |
| F5 | the main window | Refresh on iPods, Rescan on Library and To sort |
| Enter | the list | the tag editor |
| Ctrl+A | the list | every row shown |
| F2 | the artist table | edits the current cell |
| Delete | the artist table | Remove, with its question |

- Tab goes: header button, sidebar, then the page from top to bottom. In the sidebar, the arrow keys move between the items and Enter shows the page. The focus ring of home section 9.
- Each sidebar item has the accessible name of its text and its count ("To sort, 14 files"). A line of To sort has the accessible name of the artist and its count; its controls name the artist ("Genre for Nova"). Each row of the list is read as its title, artist and album.
- Every text of these screens goes through the translation of the app, in the context `library`.

## 12. Texts

New texts of this spec (the others are in the sections above):

| Where | Text |
|---|---|
| Sidebar | iPods, Library, To sort, Rules |
| Header | Rescan |
| Status jobs | Sorting, Placing tracks again, Writing tags, Renaming, Importing artists, Saving the rules |
| Refusal `missing` | This folder cannot be found. |
| Refusal `read-only` | TacetOS cannot write in this folder. |
| Refusal `too-broad` | Choose a folder of its own for your music, not a whole disk or your home folder. |
| Refusal `app-data` | This folder belongs to TacetOS itself. Choose another one. |
| Refusal `on-ipod` | This folder is on an iPod. Choose a folder on this computer. |
| Scan error `folder-missing` | The music folder is gone. |
| Scan error `cache` | The list of tracks could not be saved. |
| Scan error `walk` | The music folder cannot be read. |
| Sort refusal `settings` | Library.json cannot be used: %1. |
| Sort refusal `root-missing` | The music folder is gone. |
| Sort refusal `skeleton` | The folders of the library could not be made. |
| Placing reason `no-place` | No place known for this artist. |
| Reason `not-in-table` | %1 is not in the artist table. |
| Reason `invalid-place` | The artist table names a place that is not in your lists. |
| Reason `no-artist` | No artist tag. |
| Write refusals | the texts of `library.md` section 5 refusals, written as sentences: `format-not-written` "TacetOS cannot write the tags of this format.", `invalid-value` "%1 is not valid.", any other "The file could not be written: %1." |
| Empty list | No track matches. / Clear the filters |
| Editor title | Edit tags: %1 (the file name without its extension) / Edit tags: %1 tracks |

## 13. Journal

The domain `library` of `library.md` section 10, with its rule: **no name of a track, an album, an artist, a genre, a language or a category**, only counts, kinds and errors. New lines:

| Level | Text |
|---|---|
| info | `rules: <genre or language> added`, `... moved`, `... removed` |
| info | `rules: <genre or language> renamed: <n> folders, <m> lines` |
| warning | `rules: rename stopped: <error>` |
| info | `rules: category <added, renamed, removed>: <n> tracks written, <m> read only` |
| info | `artists: <n> added, <m> changed, <k> removed` |
| info | `artists imported: <n> added, <m> changed, <k> skipped` |
| warning | `rules change refused: <reason>` (`settings`, `changed-outside`, `name-taken`, `in-use`) |
| info | `placing done: <moved> moved, <stayed> stayed, <duplicates> duplicates, <failed> failed, <ms> ms` |
| info | `duplicate moved to trash`, warning `duplicate not moved to trash: <error>` |
| info | `thumbnails cleared: <n> MB` |

## 14. The code

The logic without a screen is in `src/library/` (library `tacet_library`, tests in `tests/library/`); the screens in `app/library/` (in `tacetos_ui`, tests in `tests/app/`).

| File | What |
|---|---|
| `src/library/artistfile.h` | `ArtistFile`: `Artists.tsv` as bytes and lines (10.6), the rows of 10.5 with their notes, edit, add, remove, the import plan of 10.7 |
| `src/library/rulechanges.h` | pure: the uses of a name (10.3.2), the plan of a rename (folders, lines, refusals, 10.3.1), the changes of the lists |
| `src/library/placing.h` | `planPlacing`, `PlacingReport` (section 9) |
| `src/library/worker.h` | more jobs: `requestPlan`, `requestSort(paths)`, `requestPlacing`, and the rules jobs (`requestRulesChange`), with their signals |
| `app/library/librarycontroller.h` | `LibraryController` (section 2.1): location, worker, watcher, the state the pages show |
| `app/library/librarysidebar.h` | the sidebar and the status of the scan (sections 2, 4) |
| `app/library/libraryempty.h` | the page of section 3 and the choice of a folder |
| `app/library/trackmodel.h` | `TrackModel` and its filter (`QSortFilterProxyModel`): columns, order, search, filters (section 5) |
| `app/library/librarypage.h` | the list, its filters and footer (section 5) |
| `app/library/thumbnails.h` | `ThumbnailCache` (section 6) |
| `app/library/tageditor.h` | the dialog of section 7 |
| `app/library/tosortpage.h` | the page of section 8 |
| `app/library/rulespage.h` | the page of section 10, with `artisttablemodel.h` |

`MainWindow` gets the sidebar and a `QStackedWidget` of the four pages; the home screen is the first page and is unchanged.

## 15. What the tests need

All on fixtures made in a `QTemporaryDir` (`make_fake_library.py`, or files and caches written by the test), with the offscreen platform, never on `~/Music`. A test that needs ffmpeg returns 77 without it.

- **Artist file** (10.6): a file read and written unchanged gives the same bytes, with `\r\n`, without a last line end, with comments, empty lines, lines without a TAB, a third field, bytes that are not UTF-8; each change touches its line only; the line end of an added line; the rows and their three notes; the import plan, each row of the table of 10.7, a name twice in the file.
- **Rule changes** (10.3): the uses of a name in the cache and the table; the plan of a rename for a genre and a language, the lines found exactly, the refusal of a name taken (and a case change allowed); Remove off for each use.
- **Rules jobs** (10.1, 10.3, 10.4): add (skeleton made), move (only `Library.json`), rename (folders, lines, settings, in this order; a case change through the temporary name; a failure in the middle, then the job done again finishes it); remove (empty folders gone, a folder with a file kept); a file changed outside refused; a broken `Library.json` refuses every job; category rename and remove writing tags, read only formats counted.
- **Placing** (section 9): a tag change that moves a track; an artist line whose place changes; the place of today kept when the table says nothing; `no-place`; a taken name; the letter case reused (Q8); `m4b` in `Audiobooks/`; `Podcasts/` never moved; the cover copied; the empty folders removed, `Music/<Genre>/` kept; a scan `own` after.
- **Sort of some paths** (8.3): only those files move; the cleanup and the skeleton run; the plan job answers with the same plan as `planSort`.
- **Window** (2, 3, 4): the four items and their counts; the start on iPods; the pages disabled when `not-set` and `unavailable`; each refusal text; `needs-confirmation`; the status of each phase and Stop; Ctrl+1 to Ctrl+4; the header button of each page.
- **List** (5): each column on the extra set; a track that cannot be read; the order at first and by each column, empty values last; the search with accents and several words; each filter and its last entries; a filter on a renamed genre back to "All"; the selection kept after a scan; the footer counts.
- **Thumbnails** (6): embedded first, then the folder pictures in their order; the placeholder; the file name changes with the file; the limit empties the folder; no thumbnail made in the thread of the screens (a test hook counts the threads).
- **Tag editor** (7): one track and several; "Several values" not written; Title and Track off with several; the categories in three states; read only formats; the checks of `m4a` numbers; a new category saved before the writes; the line of 7.2 for each case; Save that moves a track of `Music/` and sorts a track of the inbox.
- **To sort** (8): each section on a made inbox; the grouping by first name; Sort of a line for `not-in-table` and for `invalid-place` (line added, or place replaced); a name changed by the user; the summary; a duplicate moved to the trash (`QSKIP` when the test system has no trash), and refused (a hook that fails); the empty inbox.
- **Journal** (13): no name of a fixture, a genre, a language or a category in any line written by these tests.

## 16. Constants and open points

| Name | Value | Section |
|---|---|---|
| `SIDEBAR_WIDTH` | 200 px | 2 |
| `ROW_HEIGHT` | 40 px | 5.2 |
| `SEARCH_DELAY_MS` | 150 ms | 5.4 |
| `THUMB_LIST_PX` | 64 px | 6.2 |
| `THUMB_EDITOR_PX` | 192 px | 6.2 |
| `THUMB_CACHE_MAX` | 200 MiB | 6.2 |
| `THUMB_MEMORY_ITEMS` | 500 | 6.2 |
| `THUMB_THREADS` | 2 | 6.2 |
| Thumbnails | `library/thumbnails/`, in the data folder | 6.2 |
| Temporary rename | `<name>.tacetos-rename`, next to the folder | 10.3.1 |

**Open points:**

- **Large libraries.** The list reads every row of the cache at once in the thread of the screens. It is fine for some tens of thousands of tracks; past that, reading in the background is to look at again.
- **Dropping files on the window** (D35) is the import: `import.md` section 17.
- **Editing the art** of a track, and choosing among several pictures of a folder, are not in v0.4.
- **Forgetting the library** (`library.md` section 2) has no button yet.
