# Library

How the app knows the music on the computer: the library folder and how it is chosen, which files are read, the tags read and written, the cache that keeps them between two starts, the scan that fills it in the background, the watch on the folder, the settings of the library and the journal lines. Sorting the inbox is in `library-rules.md`, the screens will be in `library-screens.md`.

Decisions: D30 and D35 (the inbox and the import), D66 (the quirks of the reference settled), D67 (the categories live in the Grouping tag), D73 (the settings in the library, the `;` between categories).

## 1. Words

- **Library**, **inbox**, **artist table**: as in `library-rules.md` section 1.
- **Root**: the library folder itself, chosen by the user (section 2).
- **Area**: one of the four folders of the root that hold audio: `To Add/` (the inbox), `Music/`, `Podcasts/`, `Audiobooks/`.
- **Track**: one audio file of an area, with what the app read from it (section 4).
- **Category**: a word of the user's own (mood, party, sport...) stored in the Grouping tag of a track (D67).
- **Cache**: the SQLite file where the app keeps the tracks it read (section 6).
- **Scan**: one pass over the areas that brings the cache up to date (section 7).
- **Data folder**: the folder of the app's own data on the computer, the one of the journal (`device-state.md` section 3.4). The code is always given it, it never looks for it.

## 2. The library folder

The app has at most one library at a time. Its root is kept on the computer in `library/location.json` of the data folder:

```json
{
  "format": 1,
  "folder": "/home/anna/Music/iPod"
}
```

The path is absolute, cleaned (`QDir::cleanPath`), with `/` on every system, and symbolic links are not resolved. The file is written whole through `QSaveFile`. A file that cannot be parsed, or has another `format`, counts as missing, with one warning line.

**States.** The library is in one of three states:

| State | When | What the app does |
|---|---|---|
| `not-set` | No `location.json` | Nothing is scanned or created. The screens offer to choose a folder |
| `unavailable` | The root does not exist or is not a folder (an external disk unplugged) | Nothing is scanned or created, the cache is kept. The path is shown. Checked again at each trigger of section 8 |
| `ready` | The root is a folder | Scans and the other jobs run |

The root is checked again before every job, so a disk unplugged while the app runs moves the library to `unavailable` at the next job. **The app never creates the root, and never creates anything in a root it cannot see**: a missing mount point would otherwise be filled on the system disk.

**Choosing a folder.** The same checks apply the first time and when the folder is changed later. They run in this order, and the first that fails gives the refusal:

| # | Check | Refusal |
|---|---|---|
| 1 | The path exists and is a folder | `missing` |
| 2 | The app can write in it (a test file created then removed) | `read-only` |
| 3 | It is not the root of a file system (`QDir::isRoot`) or the home folder itself | `too-broad` |
| 4 | It is not the data folder, inside it, or a parent of it | `app-data` |
| 5 | It is not on the music volume of an iPod: no mount point given by the caller is a parent of it or the folder itself | `on-ipod` |

Then, when the folder is not empty and holds none of the entries of `library-rules.md` section 2, the result is `needs-confirmation`: the screen says that TacetOS adds its folders next to the files already there and never touches them, and the user confirms or cancels. A folder that already holds one of those entries (an older library, the folder of the reference script) is taken as it is.

Once the folder is accepted:

1. The entries and the folder skeleton of `library-rules.md` section 2 are created when missing: `To Add/`, `Music/`, `Podcasts/`, `Audiobooks/`, `Playlists/`, an empty `Artists.tsv`, `To Add/<Genre>/<Language>/` for every pair and `Music/<Genre>/` for every genre, with the genres and languages of the settings of that folder (section 9) and `R&B` written as it is (Q4). Nothing that exists is changed. The same function creates the skeleton before and after a sort (`library-rules.md` sections 2 and 10).
2. `location.json` is written.
3. The cache of the old root, if any, is deleted (section 6.4).
4. A scan starts (reason `folder`).

**Changing the folder** never moves, copies or deletes music: the old folder stays as it was. **Forgetting the library** (a later screen) deletes `location.json` and the cache, and leaves the folder as it is.

## 3. Which files are read

**Areas.** A file is a track when its path relative to the root starts with one of `To Add/`, `Music/`, `Podcasts/`, `Audiobooks/`, written exactly so (letter case matters, as the skeleton creates them). Files directly in the root, in `Playlists/` or in any other folder of the root are not read.

**Extensions.** The text after the last `.` of the file name, compared without regard to case, is one of the 14 of `library-rules.md` section 4 (`mp3`, `flac`, `m4a`, `aac`, `ogg`, `oga`, `opus`, `wav`, `wma`, `ape`, `wv`, `mpc`, `aif`, `aiff`) or `m4b` (Q19). So `x.mp3.part` is not a track, a file named exactly `.mp3` is one, and a folder named `dir.mp3` is a folder whose content is read normally.

**The walk.** Our own recursive walk, one folder at a time (`QDir::entryInfoList` with hidden entries), not `QDirIterator`, so that a folder that cannot be read is known:

- Hidden files and folders are read (`library-rules.md` section 4).
- Symbolic links, to files or to folders, are skipped: never followed, never tracks. A Windows shortcut is a `.lnk` file, not audio.
- Only regular files count. Device files, sockets and pipes are skipped.
- A folder that cannot be opened is skipped and counted (`skipped_folders`). The cache rows under it are kept as they are (section 6.3), since nothing is known about them.
- The files of the app's own temporary writes (`.<name>.tacetos-tmp`, section 5.3) have another extension and are never tracks.

**Order.** The tracks of a scan are handled in the order of their relative path, compared as Qt strings (`QString` `<`, the order of UTF-16 code units), with no locale and with letter case (Q5). The sort of `library-rules.md` meets the inbox files in this order too, which makes the duplicate kept predictable.

**Paths in the cache** are relative to the root, with `/`, in the form the file system gave (macOS may give letters in decomposed form: they are kept so, never normalised, so that the path still opens the file).

## 4. Tags read

One pure function, `readTrack(absolutePath)`, opens the file with TagLib and returns a `TrackInfo`. It reads, never writes, and gives the same result with TagLib 1.13 (the CI, Ubuntu 24.04) and TagLib 2.x (Fedora): only API present in both is used, and nothing goes through the "complex properties" of TagLib 2.

### 4.1 Opening

The TagLib class is chosen by our extension, not guessed by TagLib:

| Extension | TagLib class |
|---|---|
| `mp3` | `MPEG::File` |
| `flac` | `FLAC::File` |
| `m4a`, `m4b` | `MP4::File` |
| `ogg`, `oga` | `Ogg::Vorbis::File`, then `Ogg::FLAC::File` when the stream is not Vorbis |
| `opus` | `Ogg::Opus::File` |
| `wav` | `RIFF::WAV::File` |
| `aif`, `aiff` | `RIFF::AIFF::File` |
| `wma` | `ASF::File` |
| `ape` | `APE::File` |
| `wv` | `WavPack::File` |
| `mpc` | `MPC::File` |
| `aac` | none: TagLib has no reader for raw AAC streams |

The file name is given to TagLib as `QFile::encodeName(path)` on Linux and macOS, and as the UTF-16 text (`wchar_t`) on Windows, so that names with any letters open on all three systems.

`TrackInfo::status` says what happened:

| Status | When | Tags |
|---|---|---|
| `ok` | TagLib opened the file and it is valid | as read, possibly all empty |
| `no-reader` | `aac` | all empty |
| `unreadable` | TagLib could not open it, or says it is not valid (a text file named `x.flac`, a cut download) | all empty |

A track with empty tags behaves for sorting as a file with no tags (`library-rules.md` section 5): it is not an error, and it is still listed. Tags in `ogg`, `oga` and `opus` files are read like any other: TagLib reads the comments of the stream, which fixes Q1.

### 4.2 Fields

| Field | Read from | Kept as |
|---|---|---|
| `title`, `artist`, `albumArtist`, `album` | The property map: `TITLE`, `ARTIST`, `ALBUMARTIST`, `ALBUM` | text |
| `track`, `disc` | `TRACKNUMBER`, `DISCNUMBER` | the text as it is (`3/12`, `A1`): the numbers are worked out by the rules (`library-rules.md` section 5, Q13), never here |
| `year` | `DATE` | the number of its first 4 characters when they are ASCII digits, else 0 |
| `genre` | `GENRE` | text. This is the genre tag of the file, not the genre folder of the library |
| `composer` | `COMPOSER` | text |
| `grouping` | section 4.3 | a list of categories |
| `durationMs`, `bitrateKbps`, `sampleRate`, `channels` | the audio properties of TagLib (`lengthInMilliseconds`, `bitrate`, `sampleRate`, `channels`), average style | numbers, 0 when unknown |
| `art` | section 4.4 | `none`, `jpeg` or `png` |
| `size`, `modified` | the file system | bytes, and milliseconds since 1970 UTC |

The property map is the one TagLib builds for the format (ID3v2 `TPE2` gives `ALBUMARTIST`, MP4 `aART` too...). When `ALBUMARTIST` is empty, `ALBUM ARTIST` is used (some programs write that name in Xiph and APE tags).

**Every text field**, Grouping included, goes through the same steps:

1. The property map gives a list of values for a name. Only the first one is used, except for Grouping (section 4.3).
2. Only the first line is kept: the text before the first line feed or carriage return (`library-rules.md` section 5).
3. It is cut to `TAG_VALUE_MAX` characters.
4. Nothing is trimmed: the rules trim where they need to (`library-rules.md` section 9).

### 4.3 Grouping

The firmware reads the Grouping of an mp3 from its `TIT1` frame only, while TagLib names `TIT1` "WORK" and `GRP1` (the frame newer versions of iTunes write) "GROUPING". So Grouping is read from the native names, not from the property map:

| Format | Read from, in this order |
|---|---|
| mp3, and the ID3v2 tag of `wav` and `aiff` | every string of every `TIT1` frame, then of every `GRP1` frame |
| `m4a`, `m4b` | every string of the `©grp` item |
| `flac`, `ogg`, `oga`, `opus` | every `GROUPING` field, then `CONTENTGROUP` and `CONTENT GROUP` (the names the firmware also accepts) |
| `wma` | `WM/ContentGroupDescription` |
| `ape`, `wv`, `mpc` | the property map, `GROUPING` |

Every value found goes through steps 2 and 3 of section 4.2, is split on `;`, and each piece is trimmed of white space (`QString::trimmed`). Empty pieces are dropped. Two pieces that are the same after case folding (`QString::toCaseFolded`, which does not depend on the locale) count once, and the first spelling and the first position win. So `Chill; Night ;  ; chill` gives `Chill`, `Night`.

The list is empty when the file has no Grouping. A value found in a file is a category even when it is not in the list of known categories of the settings (section 9): the screens show it as unknown.

### 4.4 Embedded cover art

`art` says whether the file holds a picture and of which kind. The picture itself is not kept in the cache: `readEmbeddedArt(absolutePath)` returns its bytes and kind when a screen asks for it (the thumbnails are in `library-screens.md`).

| Format | Pictures |
|---|---|
| mp3, and the ID3v2 tag of `wav` and `aiff` | `APIC` frames |
| `flac` | the picture blocks of the file, then the `METADATA_BLOCK_PICTURE` fields of its Xiph comment |
| `ogg`, `oga`, `opus` | the pictures of the Xiph comment (`pictureList`) |
| `m4a`, `m4b` | the `covr` item |
| `wma` | `WM/Picture` |
| `ape`, `wv`, `mpc` | the `Cover Art (Front)` item of the APE tag |

The picture of type "front cover" is taken when there is one, else the first. Its kind comes from its first bytes, not from the type the tag claims: `FF D8 FF` is `jpeg`, `89 50 4E 47 0D 0A 1A 0A` is `png`. Any other kind, an empty picture, or one over `ART_MAX_BYTES` counts as `none`. Embedded art is read, never written, and never extracted by the sort (`library-rules.md` section 10).

## 5. Tags written

`writeTags(root, absolutePath, changes)` writes the fields the user changed in one track. It is used by the tag editor and the categories (`library-screens.md`) and by nothing else: the scan and the sort never write tags.

### 5.1 What can be written

**Formats**: `mp3`, `flac`, `m4a`, `m4b`, `ogg`, `oga`, `opus` (D67). Any other format is refused with `format-not-written`, and the screens say the tags of that format are read only.

**Fields**: `title`, `artist`, `albumArtist`, `album`, `track`, `disc` and `grouping`. `TagChanges` holds a value for each field to change and nothing for the others: **a field that is not in the changes is not touched**, so a tag of two lines keeps its second line, and a field the app does not know is never lost. An empty value removes the field from the file.

**Values** are checked before anything is opened, and the first wrong one refuses the whole write with `invalid-value` and the field name:

- one line, no control character, at most `TAG_VALUE_MAX` characters;
- for `m4a` and `m4b`, `track` and `disc` are `N` or `N/M`, with ASCII digits, each between 0 and 65535 (the format stores two numbers, not text);
- each category is a valid category name (section 9). The list is written as one value, the categories joined with `GROUPING_SEPARATOR` (`; `), in the order given. An empty list removes Grouping.

### 5.2 Where each field goes

The fields are written to the native names of the format, never through the property map, so that nothing else in the tag changes:

| Field | mp3 (ID3v2 frame) | `m4a`, `m4b` (MP4 item) | `flac`, `ogg`, `oga`, `opus` (Xiph field) |
|---|---|---|---|
| `title` | `TIT2` | `©nam` | `TITLE` |
| `artist` | `TPE1` | `©ART` | `ARTIST` |
| `albumArtist` | `TPE2` | `aART` | `ALBUMARTIST`, and `ALBUM ARTIST` removed |
| `album` | `TALB` | `©alb` | `ALBUM` |
| `track` | `TRCK` | `trkn` | `TRACKNUMBER` |
| `disc` | `TPOS` | `disk` | `DISCNUMBER` |
| `grouping` | `TIT1`, and `GRP1` too when the file has one | `©grp` | `GROUPING`, and `CONTENTGROUP` and `CONTENT GROUP` removed |

- A Xiph field is written by removing every field of that name, then adding one.
- **mp3**: only the ID3v2 tag is written. It is created when missing, in version 2.3. When present, its version is kept when it is 2.4, and 2.2 or 2.3 are written as 2.3 (TagLib cannot write 2.2). An ID3v1 or APE tag in the file is left as it is, never stripped, never created.
- **flac**: the Xiph comment of the file is written, created when missing. An ID3v2 tag in a FLAC file is left as it is.

### 5.3 The safe write

The original file is never opened for writing. Every write goes through a copy:

1. The file must be inside the root and in an area (section 3), else `outside-library`.
2. The file is copied next to itself as `.<name>.tacetos-tmp` (an older file of that name, left by a crash, is removed first). A failed copy, a full disk included, gives `copy-failed`.
3. The copy is opened with the TagLib class of section 4.1, the changes are applied, and it is saved. A failure gives `save-failed`.
4. The copy is read again with `readTrack`. Every field written must read back as written (Grouping as the list given), else `check-failed`.
5. The copy replaces the original in one rename (`std::filesystem::rename`, which replaces the target on all three systems). A failure gives `replace-failed`.
6. On any failure the copy is removed, the original is left as it was, and one error line goes to the journal (section 10).

The copy keeps the permissions of the original. Its modification time is the time of the write, on purpose: the next sync sends the file again (D67). After a write, the row of the track in the cache is read again by the same job (section 7.1).

`WriteResult` holds the outcome (`ok` or the refusal), the field for `invalid-value`, and the text of the error from TagLib or Qt.

## 6. The cache

### 6.1 Where

One SQLite file, `library/cache.sqlite` in the data folder, through Qt SQL and its SQLite driver. It is only a copy of what the files say: it can be deleted at any time, and the next scan rebuilds it. It never goes in the library folder, and never to the iPod.

It is opened in WAL mode (`PRAGMA journal_mode=WAL`, `synchronous=NORMAL`), so that the screens can read while the scan writes. Each thread opens its own connection: the worker of section 7 one that writes, the screens one that only reads (`QSQLITE_OPEN_READONLY`).

### 6.2 Schema, version 2

```sql
CREATE TABLE meta (
  key   TEXT PRIMARY KEY,
  value TEXT NOT NULL
);
-- schema: LIBRARY_SCHEMA, reader: READER_VERSION, root: the root as in location.json

CREATE TABLE tracks (
  path          TEXT PRIMARY KEY,  -- relative to the root, with '/'
  area          TEXT NOT NULL,     -- inbox, music, podcasts, audiobooks
  format        TEXT NOT NULL,     -- the extension in lower case
  size          INTEGER NOT NULL,
  modified      INTEGER NOT NULL,  -- milliseconds since 1970 UTC
  status        TEXT NOT NULL,     -- ok, no-reader, unreadable
  title         TEXT NOT NULL,
  artist        TEXT NOT NULL,
  album_artist  TEXT NOT NULL,
  album         TEXT NOT NULL,
  track         TEXT NOT NULL,
  disc          TEXT NOT NULL,
  year          INTEGER NOT NULL,
  genre         TEXT NOT NULL,
  composer      TEXT NOT NULL,
  grouping      TEXT NOT NULL,     -- the categories joined with '; '
  duration_ms   INTEGER NOT NULL,
  bitrate_kbps  INTEGER NOT NULL,
  sample_rate   INTEGER NOT NULL,
  channels      INTEGER NOT NULL,
  art           TEXT NOT NULL,     -- none, jpeg, png
  added         INTEGER NOT NULL   -- milliseconds since 1970 UTC, playlists.md section 6.5
);
CREATE INDEX tracks_area ON tracks(area);

CREATE TABLE categories (
  path TEXT NOT NULL,  -- the track
  name TEXT NOT NULL,  -- as read
  key  TEXT NOT NULL,  -- name after case folding
  PRIMARY KEY (path, key)
);
CREATE INDEX categories_key ON categories(key);
```

A row of `categories` exists for each category of a track. The rows of a track in `categories` are replaced or deleted in the same transaction as its row in `tracks`.

### 6.3 Bringing it up to date

The scan compares the files listed (section 3) with the rows:

| Case | Action | Counted as |
|---|---|---|
| A file with no row | read, row added, with its `added` time (`playlists.md` section 6.5) | `added` |
| A row whose file has another size or another modification time | read again, row replaced, its `added` kept | `updated` |
| A row whose file has the same size and modification time (to the millisecond) | nothing | `unchanged` |
| A row whose file is no longer listed, and whose folder was read | row deleted | `removed` |
| A row under a folder that could not be read | nothing | not counted |

When `meta.reader` is not `READER_VERSION` (the app reads more, or reads better, than when the row was written), every file counts as changed, and `reader` is updated at the end of a complete scan. A file whose content changed but kept its size and time is not seen, as in the sync (`library-rules.md` Q20).

The tracks read with `status` `unreadable` count once more in `unreadable`. A scan does its work in this order: the walk, the deletions in one transaction, then the reads, in path order, committed every `SCAN_BATCH` files read, so that a stopped scan keeps what it read.

### 6.4 When it is rebuilt

When the cache is opened, at the start of the worker:

| Case | Action | Journal |
|---|---|---|
| No file | a new cache | none |
| `meta.root` is not the root | the file is deleted, a new cache | info `cache rebuilt: other root` |
| `meta.schema` is a number other than `LIBRARY_SCHEMA` | the file is deleted, a new cache (a cache is never migrated) | info `cache rebuilt: schema <n>` |
| The file cannot be opened, `PRAGMA quick_check` does not give `ok`, there is no `meta` table, or `schema` is missing or not a number | the file is set aside as `cache.sqlite.bad` (replacing an older one), a new cache | warning `cache set aside: <reason>` |

Deleting or setting aside the cache takes its `-wal` and `-shm` files with it. A SQL error during a scan ends it with `failed` (section 7.3); the file is checked again at the next open, and a disk that is full is not a reason to set it aside.

## 7. The scan in the background

### 7.1 The worker

A `LibraryWorker` object lives in its own thread, started with the library and stopped with it. It runs **jobs**, one at a time, in the order they were asked: a scan, a tag write (section 5), and later the sort (`library-rules.md`) and the reads of the sync. All the work on the files and on the cache happens there, never in the thread of the screens.

- A tag write asked during a scan runs **between two files** of the scan, which then goes on: an edit never waits for a long first scan.
- A scan asked while one is queued or running does not start a second one: the worker notes it, and runs one more scan after the current one, with the reason of the last request.
- Before each job the worker checks the root (section 2). A missing root ends the job with `folder-missing` and moves the library to `unavailable`.
- **The scan only reads**: it never creates, writes, moves or deletes anything in the library folder.

### 7.2 Progress

The worker sends `scanProgress(phase, done, total)`:

- `listing`: `done` is the number of tracks found so far, `total` is 0 (not known yet);
- `reading`: `done` is the number of files read, `total` the number to read (added and updated).

It is sent at most once every `PROGRESS_INTERVAL_MS`, and always once at the end of each phase, so that a screen can show "Reading 1 204 of 6 310". A scan with nothing to read goes from `listing` to its end with no `reading` phase.

### 7.3 Stop and end

`stopScan()` can be called from any thread. It sets a flag that the worker checks between two files, and every 100 entries during the walk: the scan stops after the file it is reading, commits what it read, and ends with `stopped`. When the app quits, the scan is stopped and the thread is waited for, which takes at most the read of one file. A thread is never killed.

At the end the worker sends `scanFinished(ScanResult)`:

| Field | Content |
|---|---|
| `outcome` | `done`, `stopped` or `failed` |
| `error` | for `failed`: `folder-missing`, `cache` (a SQL error) or `walk` (the root itself could not be read) |
| `listed`, `added`, `updated`, `removed`, `unchanged`, `unreadable`, `skippedFolders` | the counts of sections 3 and 6.3 |
| `elapsedMs` | the time of the scan |

A stopped scan never deletes rows it has not checked: the deletions happen only after a complete walk. If the root disappears during the walk (a disk unplugged), the scan ends with `failed` and `folder-missing` before deleting anything, so an unplugged disk never empties the cache.

## 8. Watching the folder

A `LibraryWatcher`, in the thread of the screens, asks for a scan when something may have changed. A scan with nothing to read is cheap (only sizes and times are compared), so any doubt gives a scan.

**What is watched** (`QFileSystemWatcher`, which watches one folder level each): the root, `To Add/` and every folder below it, and `Music/`, `Podcasts/`, `Audiobooks/` themselves. The folders of the inbox are where new music arrives, and they are few. The folders below `Music/` are not watched: they change through the app (the sort, the import), which asks for its own scan. The list of watched folders is rebuilt after each scan, since the inbox may have new folders.

- At most `WATCH_MAX_FOLDERS` folders are watched, the first ones in path order. Above that, one warning line, and the other triggers still work.
- A folder the system refuses to watch (the limit of inotify, a network folder) is counted, with one warning line per scan at most.

**Triggers**, each with the reason given to the scan (section 10):

| Reason | When |
|---|---|
| `start` | the app starts with a library `ready` |
| `folder` | a folder was just chosen (section 2) |
| `watch` | a watched folder changed: the scan starts `WATCH_DEBOUNCE_MS` after the last change, the timer restarting at each change, so that a copy of 500 files gives one scan |
| `window` | the window of the app becomes active, and the last scan ended more than `RESCAN_AFTER_S` ago |
| `own` | the app changed files itself (a sort, an import, a tag write of several tracks) |
| `request` | the user asked for it (a Rescan button in the screens) |

For a library `unavailable`, the `window` and `request` triggers check the root again: when it is back, the library is `ready` again (one info line) and a scan starts.

## 9. Settings of the library

The genres, the languages and the known categories are settings **of the library**, not of the computer (D73): they are kept in `Library.json` in the root, next to `Artists.tsv` that uses them. They follow the folder to a backup, another computer or an external disk. The sync never copies it (`library-rules.md` section 12).

```json
{
  "format": 1,
  "genres": ["Rap", "R&B", "Afro", "Latin", "Pop", "Electro", "Rock", "Reggae", "OST", "Other"],
  "languages": ["FR", "US", "UK", "DE", "ES", "IT", "Other"],
  "categories": []
}
```

- **Missing file**: the defaults above, the two lists of `library-rules.md` section 2 and no category. The file is written **only when the user changes a setting** (in the screens), never by a scan or a sort.
- **A missing key**: its default.
- **Order**: as written. It is the order of the screens and of the folder skeleton.
- **Writing**: the whole file through `QSaveFile`, UTF-8, `\n` line ends, indented by 2 spaces, the keys `format`, `genres`, `languages`, `categories` first in this order, then the keys the app does not know, kept as they were read.

**Names.** A genre or a language becomes a folder name, a category goes into the tags:

| Rule | Genre, language | Category |
|---|---|---|
| Length | 1 to `NAME_MAX` characters | 1 to `NAME_MAX` characters |
| Characters refused | `/` `\` `:` `*` `?` `"` `<` `>`, the vertical bar, control characters (0 to 31 and 127) | `;`, control characters |
| Ends | no space or dot at the start or the end | no white space at the start or the end |
| Unique | without regard to case (case folding) | without regard to case |
| At least one | yes | no |

**A file that cannot be used** (not JSON, not an object, `format` other than 1, a key of the wrong type, a name that breaks a rule) is never rewritten, renamed or set aside: it is the user's file, maybe edited by hand. The settings are then `broken`, with the reason (the key and the position of the entry). The scan works as usual, since it does not need them. The sort is refused, and the editor of the rules is read only, both with the reason, until the file is fixed. One warning line each time the file is read.

`LibrarySettings::load(root)` gives the settings or the reason they are broken, `save(root, settings)` writes them, and `validate(settings)` gives the first broken rule. The editor of the rules (`library-screens.md`) checks the names with `validate` before saving.

## 10. Journal

The library writes to the journal (`device-state.md` section 3) under a new domain, `library`. The rules of the journal hold: one line of English, **no name of a track, an album, an artist or a category**, only counts, states, reasons and errors. The root may be written (it is the user's folder, the home folder becomes `~`).

| Level | Text |
|---|---|
| info | `folder set: <root>` |
| info | `folder unavailable: <root>`, then `folder back: <root>` |
| warning | `location.json cannot be used: <reason>` |
| info | `scan start: reason <reason>` |
| info | `scan done: <listed> files, <added> added, <updated> updated, <removed> removed, <unreadable> unreadable, <ms> ms` |
| info | `scan stopped:` and the same counts |
| error | `scan failed: <error>` |
| warning | `scan: <n> folders could not be read` |
| info | `cache rebuilt: other root` or `cache rebuilt: schema <n>` |
| warning | `cache set aside: <reason>` |
| warning | `watch: limit of <n> folders reached` or `watch: <n> folders could not be watched` |
| info | `tags written: <format>, <fields>` (the field names, not their values) |
| error | `tag write failed: <format>, <refusal>, <error text>` |
| warning | `Library.json cannot be used: <reason>` |
| info | `sort start` |
| info | `sort done: <sorted> sorted, <unsorted> unsorted, <duplicates> duplicates, <failed> failed, <ms> ms` |
| warning | `sort refused: <reason>` (`settings`, `root-missing`, `skeleton` or `cache`) |
| warning | `sort: folder skeleton not made again` |

No line is written for each file read, and none for each unreadable file: they are in the counts.

## 11. The code

The module is `src/library/` (library `tacet_library`: Qt Core, Qt SQL and TagLib, no user interface), the tests are in `tests/library/`, and everything is in the namespace `tacetos::library`. TagLib is found through `pkg-config` (`taglib`) and the code builds with 1.13 and 2.x.

| File | What |
|---|---|
| `libraryconstants.h` | the constants of section 13 |
| `location.h` | `location.json` (section 2): load, save, the checks of a chosen folder, the states |
| `skeleton.h` | the entries and the folder skeleton (section 2, `library-rules.md` section 2) |
| `settings.h` | `Library.json` (section 9): `LibrarySettings`, `load`, `save`, `validate` |
| `walk.h` | the walk (section 3): the tracks of the areas in path order, the folders that could not be read |
| `tags.h` | `TrackInfo`, `readTrack`, `readEmbeddedArt`, the Grouping list (section 4) |
| `tagwriter.h` | `TagChanges`, `WriteResult`, `writeTags` (section 5) |
| `cache.h` | `LibraryCache`: open with the checks of 6.4, the schema, the update of 6.3, the reads the screens need |
| `worker.h` | `LibraryWorker` and its jobs, `ScanResult`, progress and stop (section 7) |
| `watcher.h` | `LibraryWatcher` (section 8) |
| `sorting.h` | the sort of the inbox (`library-rules.md` sections 6.1, 8, 10, 11): `planSort` (a plan that only reads), `runSort` (moves, cover art, cleanup, skeleton), `SortReport`; run by `LibraryWorker::requestSort` |

The rules of `library-rules.md` (normalisation, main artist, the artist table, names, the sort) come in their own files of the same module (`rules.h`, `artisttable.h`, `sorting.h`). The journal gets the `library` domain (section 10) in `src/journal/`.

## 12. What the tests need

All on files made by the tests in a `QTemporaryDir`, never on `~/Music` or a real library. A test that needs ffmpeg returns 77 when it is missing, which CTest reports as skipped.

**The second set of fixtures.** `tests/fixtures/make_fake_library.py` gets an option `--set NAME`: `reference` (the default) writes the 30 files and the manifest of today **without any change**, so the recorded reference of P2.4 stays true; `extra` writes the files below in an empty folder, with a `manifest.tsv` that has two more columns, `grouping` and `art`. They are written by ffmpeg like the others (half a second, invented names), plus the encoders `libopus`, `mjpeg` and `png`. For mp3, ffmpeg writes `-metadata grouping` as a `TXXX` frame, so the script writes `-metadata TIT1=...` instead. The pictures are 32 by 32 squares of one colour made by ffmpeg.

| Path | Format | What it covers |
|---|---|---|
| `Ogg Tags/Streams/01 Vorbis.ogg` | Vorbis | the six tags read in an ogg (Q1), Grouping `Chill; Night` |
| `Ogg Tags/Streams/02 Opus.opus` | Opus | the same in an opus |
| `Ogg Tags/Streams/03 Oga.oga` | Vorbis | the `oga` extension |
| `Book/Ada Quill - Quiet Hours.m4b` | AAC | an audiobook (Q19): artist, album artist, album, title, track |
| `Grouping/one.mp3` | mp3 | Grouping `Workout` in `TIT1` |
| `Grouping/two.m4a` | AAC | Grouping `Party; Summer` in `©grp` |
| `Grouping/three.flac` | FLAC | Grouping `Chill; Night ;  ; chill` (trim, empty piece, same name twice) |
| `Art/front.mp3` | mp3 | an embedded JPEG |
| `Art/front.flac` | FLAC | an embedded PNG |
| `Art/front.m4a` | AAC | an embedded JPEG |
| `Lines/two lines.flac` | FLAC | title and artist on two lines |
| `Numbers/numbers.mp3` | mp3 | track `3/12`, disc `2/2` |
| `Broken/not audio.flac` | none | 512 bytes of text named `.flac` (`unreadable`) |
| `Walk/.hidden.mp3` | mp3 | a hidden file |
| `Walk/dir.mp3/inside.mp3` | mp3 | a folder named like an audio file |
| `Walk/x.mp3.part`, `Walk/notes.txt` | none | files that are not tracks |

Several values of one Grouping in separate fields (two `GROUPING` fields of a FLAC, two strings of a `TIT1` frame in ID3v2.4) cannot be written by ffmpeg: the tests of section 4.3 make them with TagLib on a copy of a fixture.

**Tests, by section:**

- **Folder** (section 2): each refusal of the table, in order; `needs-confirmation` for a folder with other files and not for one with `Music/`; the skeleton with `R&B`; nothing created in a root that does not exist; `location.json` missing, broken and of another `format`; a change of folder that leaves the old one as it was and deletes the cache.
- **Walk** (section 3): the four areas and nothing else; the 15 extensions in mixed case; `x.mp3.part`, `.mp3`, `dir.mp3/`; hidden files; a symbolic link to a file and to a folder skipped (`QSKIP` on Windows); the path order of Q5 on names that differ by case and by accents; a folder that cannot be read (`QSKIP` on Windows) counted, its rows kept.
- **Tags read** (section 4): each file of the extra set against its manifest; each status; first line only; the cut at `TAG_VALUE_MAX`; `year`; Grouping from each place of the table of 4.3, split, trimmed, without doubles; art `jpeg`, `png` and `none`, front cover first, the bytes of `readEmbeddedArt`; a name with non-ASCII letters.
- **Tags written** (section 5): each field in each writable format, read back; a field not in the changes left as it was (the second line kept); an empty value that removes; Grouping written to `TIT1` and to `GRP1` when present; the ID3v2 version kept or 2.3; ID3v1 kept; each refusal; a failure at each step of 5.3 (the original unchanged, no temporary file left); the time of the file changed.
- **Cache** (section 6): the schema created; each case of 6.3; `reader` changed; each case of 6.4, with the `.bad` file; a stopped scan that kept its batches.
- **Worker** (section 7): the progress of both phases, at most one signal per interval; a stop in the middle; two requests that give two scans and not three; a write between two files of a scan; the root removed during the walk deletes nothing; a missing root.
- **Watcher** (section 8): a file added to the inbox is seen by one scan after the delay; a burst of changes gives one scan; the limit of folders; `window` after `RESCAN_AFTER_S` (a clock given by the test).
- **Settings** (section 9): defaults when missing; each rule of the names; each kind of broken file, never rewritten; unknown keys kept on save; the order of the keys.
- **Sorting** (`library-rules.md` sections 6.1, 8, 10, 11): each row of the tables of 6.1 and 6.3; the reasons a file is left (Q15); `m4b` to `Audiobooks/` with no table (Q19); the letter case of an existing folder, and of the first file of a run, reused (Q8); a name taken with another letter case is a duplicate (Q9); the file met first in the order of the paths wins (Q5); defaults applied after cleaning (Q10); cover art (first of the seven names, never replaced); the cleanup (Q18, empty folders, the skeleton made again with `R&B`); a broken `Library.json` or a missing root refuses the sort and changes nothing; the worker job is exclusive (it waits for the end of a scan) and is followed by a scan with the reason `own`.
- **Journal** (section 10): no file, album or artist name of the fixtures in any line written during a scan and a write.

The tests that use time (debounce, `RESCAN_AFTER_S`, progress interval) take a clock and short values from the test, so the whole suite stays fast.

## 13. Constants and open points

| Name | Value | Section |
|---|---|---|
| `LIBRARY_SCHEMA` | 2 (2 adds `added`, P7.5) | 6.2 |
| `READER_VERSION` | 1 | 6.3 |
| Location file | `library/location.json`, in the data folder | 2 |
| Cache file | `library/cache.sqlite`, in the data folder | 6.1 |
| Settings file | `Library.json`, in the root | 9 |
| Temporary write | `.<name>.tacetos-tmp`, next to the file | 5.3 |
| `TAG_VALUE_MAX` | 1024 characters | 4.2, 5.1 |
| `ART_MAX_BYTES` | 16 MiB | 4.4 |
| `GROUPING_SEPARATOR` | `; ` | 4.3, 5.1 |
| `NAME_MAX` | 50 characters | 9 |
| `SCAN_BATCH` | 200 files | 6.3 |
| `PROGRESS_INTERVAL_MS` | 100 ms | 7.2 |
| `WATCH_MAX_FOLDERS` | 1000 | 8 |
| `WATCH_DEBOUNCE_MS` | 2000 ms | 8 |
| `RESCAN_AFTER_S` | 60 s | 8 |

**Open points:**

- **`TIT1` in files tagged by iTunes.** Newer versions of iTunes keep Grouping in `GRP1` and a classical "Work" in `TIT1`. Such a work is read as a category, and writing the categories replaces it. The firmware reads `TIT1` only, so the app writes there. To look at again if users of iTunes libraries see it.
- **Several values of one tag** (two artists in an ID3v2.4 frame, two `ARTIST` fields): only the first value is used, as for the lines. The reference may read them otherwise; the reference test of `library-rules.md` has none.
- **TagLib on Windows and macOS**: the CI builds on Linux only until v0.8. The packages of TagLib for the other two systems (vcpkg, Homebrew) are chosen then.
- **The folders below `Music/`** are not watched. A file put there by hand, outside the app, is seen at the next trigger of section 8 (`window`, `start`, `request`).
