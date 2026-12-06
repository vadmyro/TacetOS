# Import and to find

Two ways music meets the library from outside. **Import**: files, folders and `.zip` archives dropped on the window or put in a watched folder are copied (or moved) into the inbox, then sorted by the rules. **To find**: a list of tracks exported from a streaming service, or written by hand, is compared with the library, and each track is shown found, to check or missing. Nothing is ever downloaded (D30), and no shop is linked (D79).

Decisions: D30 and D35 (the import), D41 (our zip reader), D68 (to find from a dropped list), D70 (the conversion), D74 (the screens of the library), D76 (playlists), D79 (copy or move, no shop links, a playlist from a list).

## 1. Words

- **Library**, **root**, **inbox**, **area**, **track**, **cache**, **scan**, **data folder**: as in `library.md` section 1.
- **Sort**, **place**, **duplicate of the sort**: as in `library-rules.md` sections 6 to 8 and `library-screens.md` section 8.
- **Audio file**: a file whose extension is one of the 15 of `library.md` section 3 (the 14 of `library-rules.md` section 4, and `m4b`), compared without regard to letter case.
- **Picture**: a file whose extension is `jpg`, `jpeg` or `png`, in any letter case.
- **Source**: one item given to an import: a file, a folder or a `.zip`, dropped on the window, chosen in a dialog, or found in the watched folder.
- **Import run**: one pass over the sources of one drop, one dialog or one look at the watched folder (section 7).
- **Watched folder**: a folder of the computer, outside the library, that the app empties into the library (section 10).
- **List**: a file of tracks to find (sections 12 to 16), and what the app keeps of it.
- **Entry**: one track of a list: a title, artists, maybe an album and a duration.

# Part 1: Import

## 2. Where the sources come from

| Way | Sources | Copy or move |
|---|---|---|
| Drop on the main window (section 17.1) | the files and folders dropped | the setting `mode` (section 11), copy by default |
| **Import music...** (To sort page, section 17.3) | the files or the folder chosen in the dialog of the system | the setting `mode` |
| The watched folder (section 10) | what it holds | always move (D79) |

An import needs a library `ready` (`library.md` section 2). Otherwise the drop is refused (section 17.1), the button is off, and the watched folder is not looked at.

## 3. What is taken

The sources are walked as the scan walks the library (`library.md` section 3): one folder at a time, symbolic links never followed and never taken, only regular files, a folder that cannot be opened skipped and counted. **Hidden files and folders are skipped** (unlike the scan of the library: a dropped folder may hold `.DS_Store`, `._song.mp3` or an app's hidden data, none of it music).

Each file found is one of:

| Kind | Which files | What the run does |
|---|---|---|
| audio | an audio file | taken |
| zip | extension `zip`, any letter case | opened (section 4) |
| picture | a picture **in a folder that holds at least one audio file taken** (directly, not in a subfolder) | taken with that audio, so the sort finds the cover (`library-rules.md` section 10) |
| list | `csv`, `tsv`, `txt` **given as a source itself** (not found inside a folder) | handed to To find (section 12), not imported |
| playlist | `m3u`, `m3u8` given as a source itself | handed to the import of playlists (`playlists.md` section 8), not imported here |
| other | anything else (a picture with no audio next to it, `cue`, `log`, `pdf`, `mp4`, `mka`, `webm`...) | **skipped**, counted, never touched (even when moving) |

The watched folder takes audio, zips and pictures only: a `csv` or an `m3u` there is skipped (section 10).

A source that is a file directly is classified the same way, so a dropped `song.flac` is audio, and a dropped `cover.jpg` alone is skipped.

**The library itself is never a source.** A source that is the root, inside it or a parent of it (a drop of `Music/` from a file manager, or of the folder that holds the library) is refused whole with `inside-library` (section 7.1). A source on the music volume of an iPod (the mount points of the state model, as `library.md` section 2 check 5) is taken: it is a common way to get music back from an iPod. In move mode, a source on an iPod is copied, never moved: the app never deletes on an iPod outside the sync and the file browser (D72).

## 4. Zip archives

A zip is read by our reader (`src/archive/`, D41) with the limits `ALBUM_ZIP_MAX_ENTRIES` and `ALBUM_ZIP_MAX_BYTES`. An archive the reader refuses (encrypted, another method, a dangerous name, over the limits, broken) is skipped whole and listed with the reason of the reader (section 9). Nothing of it is written.

**Entries taken.** The entries are classified as the files of section 3, by their name: audio taken, pictures taken when their folder in the archive holds an audio entry, the rest skipped. An entry that is itself a `.zip` is not opened (skipped). Hidden entries (a part of the name starting with `.`) and everything under `__MACOSX/` are skipped.

**An archive of lists.** A zip with no audio entry but with `.csv` entries (the "Export All" of Exportify gives one CSV per playlist in one zip) is handed to To find: each `.csv` entry becomes a list (section 12), read from memory (`ZipReader::read`, each entry at most `LIST_MAX_BYTES`). It is not imported and not moved. A zip with neither audio nor `.csv` is skipped, counted in `skipped`.

**Where its files go.** Into one new folder of the inbox (section 6.2) named after the archive without `.zip`. When every entry taken lies under one same first folder (`Album/01.flac`, `Album/cover.jpg`), that folder is left out, so the result is `To Add/Album/01.flac`, not `To Add/Album/Album/01.flac`. The other folders of the entries are kept.

**Unpacking.** Each entry is written through `ZipReader::extractTo` into the temporary name of section 7.3, its size and CRC-32 checked by the reader, then renamed. Its modification time is the time of the entry in the archive when it has one, else the time of the archive. An entry that fails (CRC, disk full, stopped) leaves no file: its temporary file is deleted, the entry is counted in `failed`, and the other entries go on (but for a full disk, section 7.4).

**After.** In copy mode the archive stays where it was. In move mode, once **every** audio entry was written or found a duplicate (section 5), the archive goes to the trash of the system (`QFile::moveToTrash`), never deleted for good; when the system refuses, the archive stays and the summary says so (section 9). An archive with a failed entry stays where it was.

## 5. Duplicates

A file already in the library is not imported twice. Two checks, in this order:

**5.1 Same content.** Before it is copied, each audio file (or zip entry) is compared with the tracks of the cache **of every area, the inbox included**, whose `size` is the same: content compared byte by byte, by blocks of `COMPARE_BLOCK` bytes, stopping at the first difference. When a track has the same bytes, the file is **not copied**: it is counted in `duplicates` and listed with the path of that track (section 9). In move mode the source file **stays where it was** (it is not deleted, even though the library holds it: the user deletes it, or not). Picture files are not compared: they go with their audio, and the sort never replaces a `cover.jpg`.

A track whose file is gone or cannot be read since the last scan is not a duplicate (it is skipped as a candidate, with no error). The files of one run are also compared with each other: the second of two same files met in one run is a duplicate of the first.

**5.2 Same place.** Files copied into the inbox are then sorted (section 7, step 6): a file whose destination in `Music/` is already taken stays in the inbox as a **duplicate of the sort** (`library-rules.md` section 8, Q9). It is counted in `duplicates` too, and shown in the section "Already in the library" of the To sort page with **Show both** and **Remove** (`library-screens.md` section 8.4). Its source is never deleted, even in move mode (section 6.3).

Contents are compared only for the same size, so a track in another format, another rip or another tag version is not a duplicate of 5.1. It is one of 5.2 when the rules give it the same file name and folder (same tags, same extension).

## 6. Copy or move

### 6.1 The two modes

| Mode | Each audio file and picture taken | The source afterwards |
|---|---|---|
| `copy` | copied into the inbox | unchanged |
| `move` | moved into the inbox | the files moved are gone; folders of the source left empty are removed (6.3); a zip goes to the trash (section 4) |

A **move** is a rename when the source and the inbox are on the same file system; otherwise (or when the rename fails) a copy, then a check that the copy has the size of the source, then the deletion of the source. A source that cannot be deleted stays, the copy is kept, and the file counts as imported with one line in the summary ("%n files could not be removed from where they were.").

A **copy** goes through the temporary name of section 7.3. The copy keeps the modification time of the source (`QFileDevice::setFileTime`), so the sync and the cache see the time the file had. Nothing else is kept (permissions, owner, extended attributes).

### 6.2 Names in the inbox

Each source gets one new entry directly in `To Add/`:

| Source | Entry in the inbox |
|---|---|
| a folder `Album` | `To Add/Album/`, the subfolders and files of the source kept below it (only those taken) |
| a zip `Album.zip` | `To Add/Album/`, as section 4 |
| an audio file `song.flac` given alone | `To Add/song.flac` |
| a file found loose in the watched folder | the same as a file given alone |

**A name already taken** in `To Add/` (without regard to letter case, so that it works the same on every file system) gets ` (2)`, ` (3)`... before its extension for a file, at the end for a folder: `To Add/Album (2)/`, `To Add/song (2).flac`. The skeleton folders of the genres are names like any other: a dropped folder `Rap` becomes `To Add/Rap (2)/`. So an import never writes into a folder that existed before it, and never replaces a file.

A name is kept as the file system gave it. A name the inbox's file system refuses (a `:` from macOS onto a FAT disk...) makes that file fail (`failed`, with the error of the system).

### 6.3 What move never does

- It never deletes a file that was not copied (a duplicate of 5.1, a skipped file, a failed file): those stay in the source.
- A file moved into the inbox that the sort leaves there (to sort, or a duplicate of 5.2) has left its source: it is in the inbox, where the To sort page shows it.
- **Folders**: after the run, each folder of a source that is now empty (no entry at all, hidden ones included) is removed, deepest first, and the folder of the source itself too. A folder that still holds something stays, with all its parents. The watched folder itself is never removed.
- It never follows a link, and never writes or deletes outside the sources and the inbox.

## 7. The run

### 7.1 Before anything is written

1. The library is `ready` and its root is checked (`library.md` section 2). Else refused, `root-missing`.
2. Each source is checked: it exists (else listed `gone`, the others go on), it is not in the library (`inside-library`, refused whole: nothing of the run is done).
3. The walk (section 3), the zips listed (section 4). The run knows the files to take and their sizes.
4. Nothing to take: the run ends with the summary "Nothing to import here." (with the skipped count when there is one).
5. **Space**: the bytes to write (the files to copy, the entries to unpack, and the files to move that are on another file system) must fit in the free space of the root's volume (`QStorageInfo::bytesAvailable`) with `IMPORT_FREE_MARGIN` left. Else refused, `no-space`, with both sizes. The duplicates of 5.1 are not known yet and still count: the check is safe, not exact.

### 7.2 Steps

1. The skeleton of the library is made when missing (`library-rules.md` section 2), as the sort does.
2. The cache is opened read only (`LibraryCache::openReader`) for the duplicates of 5.1.
3. Each source, in the order given (the order of the drop, the order of the dialog, the path order Q5 in the watched folder), each file of it in path order: duplicate check (5.1), then copy, move or unpack (sections 4 and 6). The progress counts the files taken (section 17.2).
4. In move mode, the empty folders of section 6.3.
5. The lists and playlists found (section 3) are handed on, once the files are done.
6. **The sort of the files written**: `requestSort(paths)` of the worker (`library-screens.md` section 8.3) with the paths of every audio file the run wrote in the inbox. Only those files move: the rest of the inbox waits for a click, as before (D74). The sort brings the cache up to date for them, places what it can, copies the covers and cleans the inbox.
7. The summary (section 9) adds the counts of the run and of that `SortReport`. A scan with the reason `own` follows, as after every sort.

The run (steps 1 to 5) is a job of its own thread, `ImportJob`, one run at a time: a run asked while one runs is queued and starts after it (a drop during an import is not lost). The sort of step 6 is a job of the worker like the others: it waits for a scan, and a scan or a sort waits for it.

### 7.3 Temporary names

Every file the run writes is first written as `.<name>.tacetos-tmp` in its destination folder (the name of `library.md` section 5.3, never a track), then renamed to its name. A run that stops or fails leaves no temporary file: each one is deleted when its file fails. A temporary file left by a crash is hidden, never a track, and removed by the next run that writes into that folder.

### 7.4 Stop and errors

- **Stop** (the status of the sidebar, section 17.2) sets a flag checked between two files and between two blocks of a copy: the file being written is deleted (its temporary file), the run does steps 4 to 7 for what it already wrote, and the summary says "Import stopped." before its counts. Files moved are never put back.
- **A file that fails** (it cannot be read, cannot be written, its zip entry is broken) is counted in `failed`, listed with its error (section 9), and the run goes on.
- **A full disk** (a write that fails with no space left) stops the run as Stop does, with "The disk of your library is full." in the summary.
- **The root disappears** (a disk unplugged): the run stops as Stop does, with `root-missing`, and does no sort.
- Quitting the app during a run stops it as Stop does and waits for the thread (at most one block of a copy).

## 8. Formats the iPod cannot read

The import keeps every audio file as it is: the library holds the originals (D70). A file the firmware cannot read is converted only when it is sent to the iPod (`sync.md` section 17).

For the summary, each audio file the run wrote is given `convertReason(extension, probe, false)` (`sync.md` section 17.2, the probe only when `needsProbe` says so): those with `NotRead` are counted in `toConvert`. Nothing is marked in the files or the cache; the sync finds them again on its own. When ffmpeg is missing (`sync.md` section 17.7), the line of the summary says so too (section 9).

Files that are not audio for the library (`mka`, `mp4`, `webm`, `dsf`...) are skipped (section 3), not converted at import: the library never holds a file it cannot read.

## 9. The summary

`ImportReport`, at the end of a run:

| Field | Content |
|---|---|
| `refusal` | empty, or `root-missing`, `inside-library`, `no-space` (with `needed` and `available` in bytes) |
| `stopped` | true when Stop, a full disk or the root gone ended it (`stopReason`: `stop`, `disk-full`, `root-missing`) |
| `imported` | audio files the sort placed in `Music/` or `Audiobooks/` |
| `toSort` | audio files left in the inbox by the sort for a reason of `library-rules.md` section 6.3 (or because the sort was refused) |
| `duplicates` | the duplicates of 5.1 plus those of 5.2 |
| `toConvert` | audio files written with the reason `NotRead` (section 8) |
| `skipped` | files and zip entries skipped (section 3), and zips with nothing to take |
| `failed` | files and entries that could not be copied, moved or unpacked, and the moves of the sort that failed |
| `notRemoved` | sources moved by copy whose deletion failed, and zips the trash refused (section 6.1) |
| `lists`, `playlists` | the number of files handed to To find and to the import of playlists |
| `elapsedMs` | the time of the whole run, sort included |
| `duplicateFiles` | for 5.1: the source path and the path of the track in the library; for 5.2: the `SortDuplicate` |
| `failedFiles`, `skippedArchives` | each with its path and its error, or the refusal of the zip reader |

**The line shown** (D35), the parts at 0 left out, with the plural rules of `tr()`:

"12 imported, 2 to sort, 1 duplicate."

then, each on its own line when not 0: "3 will be converted when sent to the iPod." (and when ffmpeg is missing: "Install ffmpeg before the next sync: see the sync window."), "4 files skipped: not music." , "1 could not be imported.", "1 could not be removed from where it was.", "1 list added to To find." Where the summary is shown: section 17.2.

## 10. The watched folder

**Off by default.** The user chooses a folder in the Import section of Rules (section 17.4). From then on, the app looks at it and imports what it holds, **always moving** (D79): the folder empties itself into the library, so nothing is imported twice and nothing needs to be remembered.

**The checks of a folder chosen**, in this order, the first that fails refusing it:

| # | Check | Refusal |
|---|---|---|
| 1 | It exists and is a folder | `missing` |
| 2 | The app can write in it (a file created then removed): moving needs it | `read-only` |
| 3 | It is not the root of a file system or the home folder itself | `too-broad` |
| 4 | It is not the data folder, inside it or a parent of it | `app-data` |
| 5 | It is not the root of the library, inside it or a parent of it | `inside-library` |
| 6 | It is not on the music volume of an iPod | `on-ipod` |

Checks 1, 3, 4 and 6 are those of `library.md` section 2 with the same texts. Each look checks 1 again: a folder gone (a disk unplugged) is not an error, the app waits for it to come back, and the Import section shows "This folder cannot be found." under its path.

**What is taken**: section 3 for the watched folder: audio, zips with audio, pictures next to audio. A zip of lists, a `csv`, an `m3u` and every other file stay where they are: the watched folder is often a downloads folder that holds many other things.

**A file being written is left alone.** A file is taken only when its size and modification time did not change between two looks `IMPORT_SETTLE_MS` apart, and its modification time is at least `IMPORT_SETTLE_MS` old. A browser writes its downloads under another name (`.part`, `.crdownload`) and renames them at the end: those names are not audio or zip, so they are skipped until then. A file that is still changing is looked at again `IMPORT_SETTLE_MS` later.

**When the app looks** (only with a library `ready`, and never during a run):

| Reason | When |
|---|---|
| `start` | the app starts, after the first scan of the library |
| `watch` | a change in the folder or a subfolder (`QFileSystemWatcher`, at most `WATCH_MAX_FOLDERS` folders as in `library.md` section 8), `WATCH_DEBOUNCE_MS` after the last change |
| `window` | the main window becomes active, the last look more than `RESCAN_AFTER_S` ago |
| `set` | the folder was just chosen |
| `request` | **Check now** in the Import section |

A look that finds nothing to take writes nothing, shows nothing and writes no journal line. A look that finds files runs an import as a drop does, with the progress and the summary of section 17.2.

**Hidden folders** of the watched folder are not walked (section 3), and the subfolders are walked to any depth: a folder of an album saved there is taken as a folder (section 6.2: `To Add/<its name>/`), a file loose at its top as a file alone.

## 11. Settings of the import

The settings of the import belong to **this computer** (the watched folder is a path of it), not to the library: `import/settings.json` in the data folder.

```json
{
  "format": 1,
  "mode": "copy",
  "watched": ""
}
```

- `mode`: `copy` (default) or `move`, for drops and the dialog. The watched folder always moves.
- `watched`: the absolute path of the watched folder, cleaned, with `/`, or empty for none.
- Written whole through `QSaveFile` when the user changes a setting. A file that cannot be used (not JSON, another `format`, a value of the wrong type) counts as missing, with one warning line, and is replaced at the next change.

# Part 2: To find

## 12. The list files

A list is given by a drop on the window (section 17.1), by **Add a list...** on the To find page, or from a zip of lists (section 4). The file is read once, then kept by the app (section 14): the file given is never changed, and can be deleted afterwards.

### 12.1 Reading the bytes

- A file larger than `LIST_MAX_BYTES` is refused, `too-big`.
- A `.tsv` is read as a CSV with the separator TAB (12.2 tries it first for that extension); `"` quoting is accepted there too.
- **Text encoding**: a UTF-8 BOM is dropped; a UTF-16 BOM (either order) gives UTF-16; else the bytes are decoded as UTF-8 and, when that fails, as Windows-1252 (the encoding of a CSV saved by a spreadsheet on Windows; the 27 code points of 0x80 to 0x9F are mapped as the code page does, and the 5 holes kept as they are).
- Line ends `\n`, `\r\n` and `\r` are all accepted.
- More than `LIST_MAX_ENTRIES` entries: the first ones are kept, and the list says "Only the first %1 tracks were read."

### 12.2 Which format

Tried in this order, the first that fits wins:

1. **CSV with a header**: the first line that is not empty, split as CSV (12.3), holds a title column **and** an artist column of the names of 12.4 or 12.5. The separator is the one of `,`, `;` and TAB that gives such a header (a spreadsheet in French saves with `;`).
2. **Text**: section 12.7.

A file that fits no format, or gives no entry, is refused, `no-tracks`: "No track found in %1." A CSV with a header but no title column (the albums export of Exportify, one line per album) fits only 12.7, whose lines would be nonsense; so a first line that splits into 3 cells or more with the separator `,` or `;` and that is not a header of 12.4 or 12.5 is refused, `unknown-columns`: "TacetOS cannot find the title and artist columns in %1."

### 12.3 CSV

As RFC 4180: cells separated by the separator, a cell in `"` may hold the separator, line ends and `""` (one `"`); spaces around a cell are kept and trimmed only when the cell is read as a value. A line with fewer cells than the header gives empty cells for the missing ones; more cells are ignored. Empty lines are skipped.

### 12.4 Exportify

Exportify (a site the user connects to Spotify by themselves) writes one CSV per playlist, every cell in `"`, the separator `,`, UTF-8 without BOM, one header line. Its column names are written in the language of the site; these are the names in its 15 languages (its translation files of 2026-12):

| Language | Track name | Artist names | Album name | Duration |
|---|---|---|---|---|
| en | Track Name | Artist Name(s) | Album Name | Track Duration (ms) |
| fr | Nom du titre | Nom(s) de l'artiste | Nom de l'album | Durée du titre (ms) |
| de | Track-Name | Künstlername(n) | Album-Name | Track-Dauer (ms) |
| es | Nombre de la canción | Nombre(s) del artista | Nombre del álbum | Duración de la canción (ms) |
| it | Nome della traccia | Nome dell'artista | Nome dell'album | Durata della traccia (ms) |
| pt | Nome da faixa | Nome(s) do artista | Nome do álbum | Duração da faixa (ms) |
| nl | Nummernaam | Naam van artiest | Naam van album | Nummerduur (ms) |
| sv | Låtens namn | Artistens namn | Albumets namn | Låtlängd (ms) |
| tr | Parça Adı | Sanatçı Adı | Albüm Adı | Parça Süresi (ms) |
| el | Όνομα κομματιού | Όνομα/τα καλλιτέχνη | Όνομα άλμπουμ | Διάρκεια κομματιού (ms) |
| ar | اسم الأغنية | أسماء الفنانين | اسم الألبوم | مدة الأغنية (بالمللي ثانية) |
| ja | トラック名 | アーティスト名 | アルバム名 | トラックの長さ（ミリ秒） |
| zh-Hans | 曲目名称 | 艺人名称 | 专辑名称 | 曲目时长（毫秒） |
| zh-Hant | 曲目名稱 | 藝人名稱 | 專輯名稱 | 曲目長度（毫秒） |
| yue-Hant-HK | 歌名 | Artist 名 | 專輯名 | 曲目時長（毫秒） |

Older exports used `Artist Name` for the artists. A header cell is compared with these names after trimming, without regard to letter case. The column "Album Artist Name(s)" (and its translations) contains the artist name too: it is a different column, matched only by its full name, never taken as the artist column.

**Values.**

- **Artists**: the names are joined with `, `, and a comma inside one name is written `\,`. So the cell is split at each `, ` not preceded by `\`, then each `\,` becomes `,`: `Tyler\, The Creator, Kali Uchis` gives `Tyler, The Creator` and `Kali Uchis`.
- **Duration**: an integer of milliseconds; anything else gives "not known".
- A line whose title is empty is skipped (a track removed from Spotify keeps its line with empty cells in some exports).

The name of the list is the file name without its extension (Exportify writes the playlist name in lower case with `_` for spaces, the app shows it as it is; the user can rename the list).

### 12.5 Other CSV

A CSV from another tool fits 12.2 point 1 when its header has these names (trimmed, without regard to letter case):

| Column | Names |
|---|---|
| title | `title`, `track`, `track name`, `track title`, `song`, `name`, `titre` |
| artist | `artist`, `artists`, `artist name`, `artist name(s)`, `artist names`, `artiste`, `artistes` |
| album | `album`, `album name`, `album title` |
| duration | `duration (ms)`, `duration_ms` (milliseconds) |
| playlist | `playlist`, `playlist name` (section 12.6) |

The artist cell is split as a text artist (section 13.3), since other tools have no `\,` rule. A column of 12.4 and one of this table can mix: each column is the first header cell whose name is in either table.

### 12.6 Several playlists in one file

A list kept by hand in a spreadsheet often holds the tracks of several playlists, with a column that names the playlist of each line. For example, saved as TSV (TAB between the cells, a header, UTF-8):

```
Destination (To Add/)	Artiste	Titre	Album	Liste	Playlist	URL
?	Nova	Song A	Blue	liked	Favorites	https://open.spotify.com/track/...
Rock/US	Mira	Song B	Mira	chill	Chill	https://open.spotify.com/track/...
```

It is a CSV of 12.5 with the separator TAB: `Titre`, `Artiste` and `Album` are its title, artist and album columns, the other columns are not read (`Destination`, `Liste`, `URL`).

**A playlist column** (12.5) splits the file: **one list per value** of that column, in the order each value first appears, named after the value (`Favorites`, `Chill`), each with its lines in the order of the file. Lines with an empty value go to one list named after the file. The question of section 14 ("already in To find") is asked once for the file, about all its lists. So the file of the example gives two lists, and **Make a playlist** (section 16) then gives one playlist of the library per playlist of the file. The `kind` of each list is `tsv` when the separator is TAB, else `csv`.

### 12.7 Text

One track per line, `Artist - Title`:

- the line is trimmed; empty lines and lines starting with `#` are skipped;
- the separator is the **first** ` - ` (space, hyphen, space), or the first en dash (U+2013) or em dash (U+2014) with a space on each side when there is no ` - `: an artist rarely holds one, a title often does (`Song - Remastered 2011`);
- a line with no separator is a title with no artist (section 13.4);
- a numbered line (`12. Artist - Title`, `12) Artist - Title`, `12 Artist - Title` is not one) loses its number: digits, then `.` or `)`, then spaces, at the start;
- the artists are split as in section 13.3.

The name of the list is the file name without its extension.

## 13. Finding a track

`findTracks(entries, tracks, decisions)` is pure: it gives each entry a state, from the tracks of the cache and the choices of the user (section 15.2). It never reads a file.

### 13.1 The tracks looked at

The tracks of the cache with the status `ok`, of every area: the inbox included (a file not sorted yet is still a file the user has; its row says it is in To Add). Podcasts and audiobooks are looked at too, as any track.

### 13.2 The title key

A title and its versions, from the text of a title, in this order:

1. `normalizeName` of the rules (lower case, accents removed, `library-rules.md` section 6.3 with Q2 and Q3).
2. **Guests out**: a part `(feat. ...)`, `(ft. ...)`, `(featuring ...)`, `(with ...)` and the same in `[` `]` is removed, and the text from ` feat. `, ` ft. ` or ` featuring ` to the end (the same words as the rules, D66 Q7).
3. **Version parts**: each part in `( )` or `[ ]` at the end, and the text after the last ` - `, is a version part. It is removed from the title. When, once cleaned (step 4), it holds only words of the **neutral list**, or a year (4 digits) with them, it is dropped; else it is kept as a version.
   - Neutral list: `remaster`, `remastered`, `version`, `single`, `album`, `edit` only with `single` or `album` before it, `explicit`, `clean`, `mono`, `stereo`, `original`, `mix` only with `original` before it, `bonus`, `track`, `deluxe`, `edition`. So `Song - Remastered 2011`, `Song (2009 Remaster)`, `Song - Single Version` and `Song - Original Mix` are `song` with no version; `Song - Live`, `Song (Acoustic)`, `Song - Radio Edit` and `Song (Remix)` keep a version.
   - The version is the set of its words after step 4 (so `Radio Edit` and `radio edit` are the same, and the order of words does not count).
4. **Signs out**: `&` becomes ` and `; every character that is not a letter or a digit (any script) becomes a space; spaces are folded into one; the text is trimmed. `Don't Stop` gives `don t stop`, as `Don’t Stop` does.

The **title key** is the title left after steps 1 to 4. A title key that is empty (a title of signs only) never matches.

### 13.3 The artist keys

The names of an entry (from 12.4, or a text cell) and the names of a track (its artist and its album artist tags, and the guest parts of its title) give a set of **artist keys**:

1. **Guests**: a name is cut as the first cut of `mainArtist` (`library-rules.md` section 7, D66 Q7): the main artist is one name, the text after `feat.`, `ft.`, `featuring` is another. The guest parts of a title (13.2 step 2, without the word `feat.`, `ft.`, `featuring` or `with`) are names too.
2. **Several artists in one name**: each name is also cut at `,`, `;`, `/`, ` & `, ` + `, ` x `, ` X `, ` and `, ` with `, ` vs `, ` vs. `, giving its parts. A whole name that is a line of the artist table is not cut at `,` (D66 Q6: `Tyler, The Creator`). For 12.4, the names are already single artists (the `\,` rule): step 2 is skipped.
3. **The keys**: each name of step 1 **and** each of its parts of step 2 goes through steps 1 and 4 of 13.2, and loses a first word `the`. So `Simon & Garfunkel` gives `simon and garfunkel`, `simon` and `garfunkel`; `The Weeknd` and `Weeknd` both give `weeknd`. An empty key is dropped.

An entry and a track **share an artist** when one artist key of the entry is one of the track.

### 13.4 The state of an entry

The tracks whose title key is the title key of the entry are its **candidates**. Then:

| # | Case | State | Reason shown |
|---|---|---|---|
| 1 | The user chose a track for this entry (15.2) and it is still in the cache | found | none |
| 2 | A candidate shares an artist, has the same version, and its duration is within `FIND_DURATION_TOLERANCE_S` of the entry (or one of the two durations is not known) | found | none |
| 3 | A candidate shares an artist and has the same version, but its duration differs by more | to check | `other-duration` ("Another length: %1 instead of %2") |
| 4 | A candidate shares an artist, with another version | to check | `other-version` ("Another version: %1", the title of the track) |
| 5 | The entry has no artist, and 1 to `FIND_MAX_CANDIDATES` candidates | to check | `no-artist` ("Same title, no artist in the list") |
| 6 | Else | missing | none |

The candidates the user said are not this track (15.2) are left out before the cases. When several candidates fit the first case that fits, the one with the same album key (13.2 steps 1 and 4 on the album) wins, then the one whose duration is the closest, then the first in path order (Q5). The entry keeps the path of that track.

Speed: the tracks are put once in a hash by title key. 10 000 tracks and 1 000 entries take less than one second (section 21).

## 14. The lists kept

Each list is one file `find/<id>.json` in the data folder, `<id>` being 16 random hex digits made when the list is added. Lists belong to the computer, as the import settings (they say what this user looks for, not what the library holds).

```json
{
  "format": 1,
  "name": "summer_2026",
  "source": "summer_2026.csv",
  "kind": "exportify",
  "added": 1796000000000,
  "playlist": "",
  "playlistSha256": "",
  "entries": [
    {
      "title": "Song A",
      "artists": ["Nova"],
      "album": "Blue",
      "durationMs": 201000,
      "chosen": "",
      "notThis": []
    }
  ]
}
```

- `kind`: `exportify`, `csv`, `tsv` or `text`. `source`: the file name only, never its folder.
- `chosen`, `notThis`: paths of tracks relative to the root (15.2).
- `playlist`, `playlistSha256`: the playlist made from the list (section 16), relative to the root, and the SHA-256 of the bytes last written.
- Written whole through `QSaveFile` when the list is added or changed. A file that cannot be used is shown in the list of lists as "This list cannot be read." with **Delete** only, never rewritten.
- **One file, several lists**: a file with a playlist column (12.6) gives one file `find/<id>.json` per list, all with the same `source`.
- The **states are never kept**: they are worked out again (section 13) when the page is shown and after each `scanFinished` and `sortFinished` while it is shown, so a track imported later is found by itself.
- **Adding the same file twice** (same name and same entries) asks: "This list is already in To find. Add it again?" with "Add again" and "Cancel".

## 15. Checking the lists

### 15.1 The progress

Working out the states runs in a thread of its own, never in the thread of the screens: the cache read (a read-only connection), the hash of 13.4, then the entries one by one. The page shows a progress bar "Checking %1 of %2" (S2, D68), updated at most every `PROGRESS_INTERVAL_MS`, while it runs. A check asked while one runs restarts it. A run under `FIND_QUIET_MS` shows no bar (the states just appear).

### 15.2 The user's choice

On an entry **to check**, two buttons: **It's this one** (`chosen` = the path of the candidate shown: the entry is found) and **Not this one** (the path is added to `notThis`: the entry is worked out again without it). On a **found** entry, the menu of the row has **Not this one** too. On an entry with a `chosen` track, **Undo my choice** clears it. Each is saved in the file of the list at once.

A `chosen` path no longer in the cache (the track was renamed or deleted) is ignored, as if empty; it is kept in the file, so a track back at that path is found again.

## 16. A playlist from a list

**Make a playlist** (D79) writes a plain playlist of the library (`playlists.md` section 3.2) with the **found** entries, in the order of the list: `Playlists/<name of the list>.m3u8`, a name taken getting ` (2)`, a name refused by `playlists.md` section 5.2 having its refused characters turned into `_` (as its import does). The missing entries and those to check are not written: their text is not a path, and nothing would ever find it. The list keeps the path and the SHA-256 of the bytes written.

Once made, the button is **Update the playlist**: the same playlist is written again with the found entries of now (those found since are added at their place in the order of the list).

- When the playlist file is gone, Update makes it again (same name if free).
- When its bytes are not those last written (the user edited it), a question first: "The playlist %1 was changed since it was made. Replace it with the %2 tracks found?" with "Replace" and "Cancel".
- Writing goes through the store of the playlists (`PlaylistStore`), so the Playlists section of the sidebar shows it at once.

# Part 3: Screens, journal, code

## 17. Screens

### 17.1 Dropping on the window

The main window accepts a drop of **local files and folders from outside the app** (`QMimeData::hasUrls`, every URL `isLocalFile`, `QDropEvent::source()` null). The drags inside the app (tracks onto a playlist, rows of a playlist) are handled by their views as before and never reach this.

- While the drag is over the window, a frame covers the page: 2 px `accent` border with 8 px radius, the `card` colour at 90 %, and in its middle, in the large style, "Drop to import" (only audio, folders and zips), "Drop to add to To find" (only `csv`, `tsv`, `txt`), or "Drop to import and add the lists" (both).
- **Refused** (the cursor says no, and on drop nothing happens) when the library is not `ready`, or when no URL is local. With a library `not-set`, the frame says "Choose your music folder first." and the drop does nothing.
- On drop, the sources are classified (section 3): the lists go to To find (section 17.5), the playlists to the import of playlists, the rest to an import run. Playlists and lists only: no import run.

### 17.2 Progress and summary

**Progress**, in the status of the sidebar (`library-screens.md` section 4), as the other jobs:

| State | First line | Second line |
|---|---|---|
| walking the sources | Looking at what you dropped | %1 found |
| copying, moving, unpacking | Importing | %1 of %2, the bar, and Stop |
| the sort of step 6 | Sorting | as the sort |

For the watched folder, the first line is "Importing from %1" (the name of the folder).

**Summary**: a bar at the top of the page shown, under the header, across the page: the `card` colour, 1 px `border` line under it, 12 px of margin. It holds the lines of section 9, then the buttons that apply:

- **Show To sort** when `toSort` or the duplicates of 5.2 are more than 0 (goes to the To sort page);
- **Show details** when there are duplicates of 5.1, failed files or skipped archives: a dialog with a list per kind (path, then the path in the library or the error), and **Copy** that copies the list as text;
- a close button (×, accessible name "Close").

It stays until closed, until the next import ends (replaced), or until the app quits. A refused run shows its refusal there in `danger`: `root-missing` "The music folder is gone.", `inside-library` "This is already in your library.", `no-space` "Not enough space: %1 needed, %2 free on the disk of your library."

### 17.3 Import music... on the To sort page

The top of the To sort page (`library-screens.md` section 8) gets **Import music...** next to Sort the inbox (not a main button). It opens a small menu: "Choose files..." and "Choose a folder..." (the dialogs of the system, files filtered on audio, zips, lists and playlists, as a drop of them). The empty page of To sort says, under its lines: "Or drop music on this window."

### 17.4 The Import section of Rules

A new section of the Rules page (`library-screens.md` section 10), after the library folder:

```
Import
  When you drop music on the window:  (o) Copy it   ( ) Move it
  Watched folder:  ~/Downloads                [Change...] [Stop watching]
                   Music put there is moved into your library.  [Check now]
```

- **Copy it / Move it**: the setting `mode`, saved at once (no job: it is not a rule of the library).
- **Watched folder**: "None" and **Choose...** when empty; else the path (home as `~`), **Change...**, **Stop watching** and **Check now**. A refusal of section 10 shows its text under it in `danger`. A folder gone shows "This folder cannot be found." in the secondary style.
- The line "Music put there is moved into your library." stays under the path, so that moving is never a surprise.

### 17.5 To find

**Sidebar**: an item **To find** after **To sort**, with the number of entries missing or to check in every list, hidden at 0. Ctrl+5 shows it (Ctrl+1 to Ctrl+4 are those of `library-screens.md`).

```
+------------------------------------------------------------------------+
| [ summer_2026         v ]   45 tracks: 38 found, 3 to check, 4 missing |
| [Make a playlist]  [Copy the missing]                [Rename] [Delete]  |
| (All 45) (To check 3) (Missing 4) (Found 38)                           |
|  #  Title             Artist          Album       State                 |
|  1  Song A            Nova            Blue        Found                 |
|  2  Song B            Zed Quartet     Red         Another version: Song B (Live)  [It's this one] [Not this one] |
|  3  Song C            Mira            Mira        Missing               |
| [Checking 120 of 450 ==========                ]                      |
+------------------------------------------------------------------------+
```

- **The list of lists**: a combo with the names, in the order they were added, the last added shown after an add. **Add a list...** at its end opens the dialog of the system on `*.csv *.tsv *.txt`.
- **Counts** of the list shown, then the buttons: **Make a playlist** / **Update the playlist** (section 16, off when nothing is found), **Copy the missing** (copies `Artist - Title`, one line per missing entry, in the order of the list, artists joined with `, `), **Rename** (the name of the list only: 1 to 100 characters, one line), **Delete** (after "Delete the list %1? Your music and the playlists stay." with "Delete" and "Cancel").
- **Filters**: four toggle buttons, one on at a time, with their counts: All, To check, Missing, Found. The page opens on To check when it is not 0, else on Missing when not 0, else All.
- **Table**: #, Title, Artist (the artists joined with `, `), Album, State. Rows 32 px high, the order of the list. **Found**: "Found" and, in the secondary style, "in To Add" for a track of the inbox; a double click shows the track in the Library page (selected). **To check**: the reason of 13.4 and the two buttons of 15.2. **Missing**: "Missing", the row in `text-secondary`. The right click menu: "Copy" (`Artist - Title`), and for a found row "Show in the file manager" and "Not this one".
- **Empty To find** (no list): the large line "Find what you miss." and under it "Drop a playlist exported with Exportify (CSV), or a text file with one "Artist - Title" per line." and **Add a list...**.
- **A list refused** (`too-big`, `no-tracks`, `unknown-columns`): a message with its text and OK; nothing is kept.

### 17.6 Keyboard and screen readers

As `library-screens.md` section 11: every button reachable with Tab, the frame of the drop has the accessible description of its text, the summary bar is read when it appears (`QAccessible` event of an alert), and each state of the table has its text as accessible name (not a colour only).

## 18. Texts

Every text goes through `tr()`, with its own text for 1 ("1 duplicate", "1 track").

| Where | Text |
|---|---|
| Drop | Drop to import / Drop to add to To find / Drop to import and add the lists / Choose your music folder first. |
| Progress | Looking at what you dropped / %1 found / Importing / Importing from %1 / %1 of %2 / Stop |
| Summary | %n imported / %n to sort / %n duplicate(s) / %n will be converted when sent to the iPod. / Install ffmpeg before the next sync: see the sync window. / %n files skipped: not music. / %n could not be imported. / %n could not be removed from where it was. / %n list(s) added to To find. / Import stopped. / The disk of your library is full. / Nothing to import here. / Show To sort / Show details / Copy / Close |
| Refusals | The music folder is gone. / This is already in your library. / Not enough space: %1 needed, %2 free on the disk of your library. |
| Details | Already in your library / Could not be imported / Archives skipped |
| To sort | Import music... / Choose files... / Choose a folder... / Or drop music on this window. |
| Rules | Import / When you drop music on the window: / Copy it / Move it / Watched folder: / None / Choose... / Change... / Stop watching / Check now / Music put there is moved into your library. / This folder cannot be found. |
| Watched refusals | the texts of `library-screens.md` section 12 for `missing`, `read-only`, `too-broad`, `app-data`, `on-ipod`; `inside-library`: "This folder is in your library. Choose a folder outside it." |
| To find | To find / Add a list... / %1 tracks: %2 found, %3 to check, %4 missing / Make a playlist / Update the playlist / Copy the missing / Rename / Delete / All / To check / Missing / Found / in To Add / It's this one / Not this one / Undo my choice / Checking %1 of %2 / Find what you miss. / Drop a playlist exported with Exportify (CSV), or a text file with one "Artist - Title" per line. / Only the first %1 tracks were read. / This list cannot be read. |
| Reasons | Another length: %1 instead of %2 / Another version: %1 / Same title, no artist in the list |
| Questions | Delete the list %1? Your music and the playlists stay. / This list is already in To find. Add it again? / Add again / The playlist %1 was changed since it was made. Replace it with the %2 tracks found? / Replace / Cancel |
| List refusals | This file is too big for a list. / No track found in %1. / TacetOS cannot find the title and artist columns in %1. |

## 19. Journal

The domain `library` (`library.md` section 10) and its rule: **no name of a track, an album, an artist, a list or a file**, only counts, kinds and errors. The watched folder and a source folder are never written (they may name an artist or an album); the root may be, as before.

| Level | Text |
|---|---|
| info | `import start: <files> files, <zips> zips, mode <copy or move>, from <drop, dialog or watched>` |
| info | `import done: <imported> imported, <toSort> to sort, <duplicates> duplicates, <toConvert> to convert, <skipped> skipped, <failed> failed, <ms> ms` |
| info | `import stopped: <stop, disk-full or root-missing>` and the same counts |
| warning | `import refused: <root-missing, inside-library or no-space>` |
| warning | `import: <n> files failed` (one line per run, the errors in the details only) |
| warning | `import: zip refused: <reason of the reader>` |
| info | `watched folder set`, `watched folder cleared`, warning `watched folder refused: <reason>` |
| warning | `import settings cannot be used: <reason>` |
| info | `find list added: <entries> entries, <kind>`; warning `find list refused: <reason>` |
| info | `find checked: <found> found, <check> to check, <missing> missing, <ms> ms` (only for a check that showed the bar, 15.1) |
| info | `find playlist written: <tracks> tracks` |
| warning | `find list cannot be read: <reason>` |

## 20. The code

The logic without a screen is in a new library `src/import/` (`tacet_import`: Qt Core, `tacet_library`, `tacet_archive`, `tacet_sync` for `convertReason`, `tacet_playlists` for the playlist of section 16), tests in `tests/import/`. The screens in `app/import/` (in `tacetos_ui`), tests in `tests/app/`.

| File | What |
|---|---|
| `src/import/importconstants.h` | the constants of section 22 |
| `src/import/importsources.h` | the walk and the classification of sections 3 and 4 (pure but for listing folders and reading zip directories), `planImport` |
| `src/import/importjob.h` | `ImportJob`: the run of section 7 in its thread, the queue, Stop, `ImportReport`, `importProgress`, `importFinished` |
| `src/import/duplicates.h` | section 5.1: the candidates by size, the compare by blocks |
| `src/import/importsettings.h` | `import/settings.json` (section 11), the checks of a watched folder (section 10) |
| `src/import/watchedfolder.h` | `WatchedFolder`: the triggers and the settle rule of section 10 (in the thread of the screens, as `LibraryWatcher`) |
| `src/import/listreader.h` | section 12: bytes to entries, the format found, the refusals |
| `src/import/findmatch.h` | section 13: `titleKey`, `artistKeys`, `findTracks` (pure) |
| `src/import/findstore.h` | section 14: the files of the lists, add, rename, delete, the choices of 15.2 |
| `src/import/findjob.h` | section 15.1: the check in its thread, progress, restart |
| `src/import/findplaylist.h` | section 16: the entries of the playlist, the hash, the question |
| `app/import/dropframe.h` | the drop on the window (17.1) |
| `app/import/importsummary.h` | the summary bar and the details dialog (17.2) |
| `app/import/importsettingsview.h` | the Import section of Rules (17.4) |
| `app/import/findpage.h` | the To find page (17.5) |

`MainWindow` gets the drop, the summary bar, the To find item and page; `LibraryController` owns the `ImportJob`, the `WatchedFolder` and the lists, and links step 6 to `requestSort(paths)`.

## 21. What the tests need

All on fixtures made in a `QTemporaryDir` (audio made by `make_fake_library.py` or by ffmpeg, zips written by the test with stored and deflate entries, lists written by the test, never the author's own list), never on `~/Music`, with the offscreen platform for the screens. A test that needs ffmpeg returns 77 without it.

- **Sources** (3, 4): each kind of section 3; hidden files and folders skipped; a link never followed; a picture without audio skipped; a source inside the library refused whole; a source on a fake mount point of an iPod taken and copied even in move mode.
- **Zip** (4): the single first folder left out, and kept when there are two; `__MACOSX/` and hidden entries skipped; an entry `.zip` skipped; a refused archive (an encrypted flag, `..` in a name) listed with its reason and nothing written; a zip of CSVs handed as lists; a CRC error leaves no file; the time of the entry kept; in move mode the archive in the trash (`QSKIP` when the test system has no trash) and kept when an entry failed.
- **Duplicates** (5): same bytes in `Music/` and in the inbox (not copied, source kept in move mode); same size and other bytes (copied); two same files in one run; a candidate gone since the scan; a duplicate of the sort counted and shown.
- **Copy and move** (6): the times kept; names taken get ` (2)` for a file and a folder, and a skeleton name; move on the same file system (a rename) and through the copy path (a test hook forces it); a source that cannot be deleted (`notRemoved`); empty folders removed, a folder with a `cue` kept, the watched folder never removed.
- **Run** (7): no space (a test hook gives the free space); Stop in the middle of a file (no temporary file left, what was written sorted); a full disk (a hook makes a write fail with no space); a second run queued; `requestSort` asked with exactly the paths written, the rest of the inbox untouched.
- **Summary** (8, 9): each counter; `toConvert` for a `wma` or an `ape` made by the test (77 without ffmpeg); the line with the parts at 0 left out.
- **Watched folder** (10): each refusal; a file that grows between two looks is left, then taken; a `.part` file left; a `csv` and an `m3u` left; the folder gone then back; nothing written in the journal for a look with nothing to take.
- **Lists** (12): Exportify in English and in French; a cell with `\,`; a CSV saved with `;`, with a BOM, in Windows-1252 (`é` and `’`), with `\r\n`; a line with fewer cells; the albums export refused (`unknown-columns`); other CSV names; text with ` - `, an en dash, numbers, comments, a line with no separator; over `LIST_MAX_ENTRIES`; an empty file (`no-tracks`); a TSV with the French names and a playlist column (two lists, their order, a line with no playlist value).
- **Finding** (13): each line of the table of 13.4; each example of 13.2 (neutral parts, `Live`, `Remix`, `Radio Edit`, a year, a guest in the title); `The Weeknd` and `Weeknd`; `Tyler, The Creator` kept whole by the table; the album first, then the duration, then the path; a `chosen` track gone; `notThis`; 10 000 tracks and 1 000 entries under one second (a `QElapsedTimer`, generous on the CI).
- **Lists kept** (14, 15, 16): add, rename, delete; the same list twice; a file that cannot be read; states worked out again after a scan; the playlist made, updated, made again when gone, the question when changed, the name taken.
- **Screens** (17): the drop frame for each kind and the refusals; the sidebar item and its count; the filters and the page opened on To check; It's this one and Not this one saved; Copy the missing; the Import section saves `mode` and the folder; the summary bar and its buttons.
- **Journal** (19): no name of a fixture, a list or a folder of a source in any line written by these tests.

## 22. Constants and open points

| Name | Value | Section |
|---|---|---|
| `ALBUM_ZIP_MAX_ENTRIES` | 10 000 | 4 |
| `ALBUM_ZIP_MAX_BYTES` | 32 GiB | 4 |
| `COMPARE_BLOCK` | 1 MiB | 5.1 |
| `IMPORT_FREE_MARGIN` | 256 MiB | 7.1 |
| `IMPORT_SETTLE_MS` | 5000 ms | 10 |
| `LIST_MAX_BYTES` | 20 MiB | 12.1 |
| `LIST_MAX_ENTRIES` | 20 000 | 12.1 |
| `FIND_DURATION_TOLERANCE_S` | 5 s | 13.4 |
| `FIND_MAX_CANDIDATES` | 3 | 13.4 |
| `FIND_QUIET_MS` | 300 ms | 15.1 |
| Settings | `import/settings.json`, in the data folder | 11 |
| Lists | `find/<id>.json`, in the data folder | 14 |

`WATCH_MAX_FOLDERS`, `WATCH_DEBOUNCE_MS`, `RESCAN_AFTER_S` and `PROGRESS_INTERVAL_MS` are those of `library.md` section 13.

**Open points:**

- **Same song, other file**: a track in FLAC when the library has it in MP3, or another rip, is not a duplicate (section 5). The To find matching could tell it (same title key, same artist) in a later version.
- **A planned place** (the `Destination` column of a hand-made list, `Genre/Language` per line) could fill the artist table when the track arrives. Not read in v0.4.
- **Formats the library cannot read** (`mka`, `mp4`, `webm`, `dsf`) are skipped. Converting them at import (to FLAC) is for later, if asked.
- **Tags from the internet** (MusicBrainz) to fill what a file lacks: not in v0.4; the To sort page and the tag editor are the way.
