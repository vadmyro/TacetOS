# Music database

The database the firmware uses for its Artists, Albums, Genres and search menus, built by the app on the computer and written to the iPod at the end of a sync: its files and their bytes, the values of a track, the order, what the firmware checks when it starts, the statistics the iPod keeps in it, how the sync writes it, the reference tool that our bytes are tested against, and the tests.

Decisions: D69 (the database is built on the computer by our own code, tested against the reference tool), D78 (the choices of this spec).

The words of `library.md` (library, area, cache, track) and of `sync.md` (plan, run, iPod side, source, firmware folder) are used as they are.

**Why.** Without a database the firmware shows its files only in the file browser; its database menus stay empty until the user starts a scan on the iPod, which reads every file of the disk and takes a long time on a hard disk. The app already knows every tag: it writes the database in a few seconds, and the menus are ready when the iPod starts.

**What is not here.** The database menus themselves (they are those of the firmware). The changelog file the firmware can export and import. Any change to the firmware: the files below are what the firmware of the base (v4.0) already reads.

## 1. Words

- **Database**: the eleven files of section 2, as a whole.
- **Field**: one of the 23 values kept for each track (section 3.2), numbered from 0.
- **Text field**: a field whose value is text, kept in its own file. **Number field**: a field whose value is a number, kept in the master file.
- **Master file**: the file that holds one fixed-size entry per track.
- **Track index**: the position of a track's entry in the master file, from 0.
- **Statistics**: the seven number fields the firmware updates while it plays (section 9).

## 2. The files

The database is eleven files in the firmware folder of the iPod (`detection.md` section 7.3: the model's own folder from `models.toml`, else the default one of the constants file). The firmware has a setting for another folder; TacetOS never changes it, so the firmware folder is the only place the app writes to.

| File | Content |
|---|---|
| `database_idx.tcd` | The master file (section 6) |
| `database_N.tcd`, for N in 0, 1, 2, 3, 4, 5, 6, 7, 8, 12 | One file per text field, N being the number of the field (sections 4 and 5) |

Two more names matter:

- `database_tmp.tcd`: the firmware's own unfinished update. When it is there at start, the firmware offers to merge it into the database (section 10). The app removes it whenever it writes the database (section 11.4).
- `database_changelog.txt`, `database_commit.ignore` and any other file of the folder: never read, written or removed.

The names are in the constants file of the database (section 12).

## 3. Bytes

### 3.1 General

Every number is a signed 32-bit integer, **little endian**. The firmware reads both byte orders (it looks at the magic number of the master file and swaps when needed), but every iPod model is little endian and the reference tool writes little endian on the computers we build on: the app writes little endian only.

The **magic number** `0x54434810` opens every file. A file with another number makes the whole database unusable for the firmware (section 10).

There is no checksum and no alignment beyond what sections 4 to 6 say.

### 3.2 The 23 fields

| No. | Field | Kind | Its file |
|---|---|---|---|
| 0 | artist | text, merged, sorted | `database_0.tcd` |
| 1 | album | text, merged, sorted | `database_1.tcd` |
| 2 | genre | text, merged, sorted | `database_2.tcd` |
| 3 | title | text, sorted, one entry per track | `database_3.tcd` |
| 4 | file name (full path) | text, one entry per track, in track order | `database_4.tcd` |
| 5 | composer | text, merged, sorted | `database_5.tcd` |
| 6 | comment | text, merged, sorted | `database_6.tcd` |
| 7 | album artist | text, merged, sorted | `database_7.tcd` |
| 8 | grouping | text, merged, sorted | `database_8.tcd` |
| 9 | year | number | master |
| 10 | disc number | number | master |
| 11 | track number | number | master |
| 12 | canonical artist | text, merged, sorted | `database_12.tcd` |
| 13 | bitrate (kbit/s) | number | master |
| 14 | length (ms) | number | master |
| 15 | play count | statistic | master |
| 16 | rating | statistic | master |
| 17 | play time (ms) | statistic | master |
| 18 | last played | statistic | master |
| 19 | commit id | statistic | master |
| 20 | modification time | number | master |
| 21 | last elapsed (ms) | statistic | master |
| 22 | last offset (bytes) | statistic | master |

- **Merged**: two tracks whose texts are equal under the comparison of section 4.3 share one entry.
- **Sorted**: the entries of the file are in the order of section 4.3.

## 4. The text files except the file name

### 4.1 Header

Twelve bytes:

| Offset | Value |
|---|---|
| 0 | the magic number |
| 4 | the size of the data: the size of the file minus 12 |
| 8 | the number of entries in the file |

### 4.2 Entry

| Offset in the entry | Value |
|---|---|
| 0 | the length L: the bytes of the text, plus its zero byte, plus the padding |
| 4 | the track index, or -1 |
| 8 | the text in UTF-8, a zero byte, then padding |

**Padding**: the byte `X` (0x58), as many as needed for `8 + L` to be a multiple of 8. A text of 4 bytes takes 5 with its zero, 8 + 5 = 13, so 3 bytes of padding and L = 8. A text whose `8 + length + 1` is already a multiple of 8 has no padding.

**Track index**: -1 in the merged files (an entry belongs to every track that has its text). In the title file (field 3), the track index of the track the title belongs to.

The **position** of an entry is its offset from the start of the file, header included: the first entry is at 12. The master file points to entries by their position (section 6.2).

### 4.3 Order and merging

**Comparison** of two texts:

1. The text `<Untagged>` (section 7.1) comes before every other text, and is equal to itself.
2. Any other two texts are compared byte by byte, as unsigned bytes, after turning the 26 ASCII capitals `A` to `Z` into their small letters. No other byte is changed: `É` is two bytes above 0x7F and sorts after `z`; `é` and `É` are different.
3. When one text is the start of the other, the shorter comes first.

**Merging**: in a merged file, texts equal under this comparison are one entry. Its spelling is the one of the **first track in track order** that has it (`Beta` on track 1 and `beta` on track 2 give one entry `Beta`).

**Order**: the entries are sorted by the comparison. In the title file, where equal titles stay separate entries, equal titles keep the order of their track indexes.

### 4.4 Example

Three tracks, in track order: title `Mid` (no artist), title `alpha` by `Beta`, title `Zeta` by `beta`. The artist file is 52 bytes:

```
header      10 48 43 54 | 28 00 00 00 | 02 00 00 00     magic, data 40, 2 entries
entry 12    10 00 00 00 | ff ff ff ff | <Untagged> 00 X X X X X
entry 36    08 00 00 00 | ff ff ff ff | Beta 00 X X X
```

The title file holds `alpha` (track 1), `Mid` (track 0), `Zeta` (track 2), in that order.

## 5. The file-name file

Field 4, `database_4.tcd`. Same header as section 4.1. Then one entry per track, **in track order**, each with:

- the length L = the bytes of the path plus its zero byte, **with no padding** (the firmware finds a file by comparing L with the length of the path it looks for, so a padded entry would never be found);
- the track index;
- the path (section 7.2) and its zero byte.

## 6. The master file

### 6.1 Header

Twenty-four bytes:

| Offset | Value |
|---|---|
| 0 | the magic number |
| 4 | the size of the data: 24, plus 96 per track, plus the sizes of the data (section 4.1) of the nine text files other than the file-name file |
| 8 | the number of tracks |
| 12 | the serial: a counter the firmware increases each time it notes a track as played |
| 16 | the commit id: how many times the database was built or updated |
| 20 | dirty: 0. Any other value tells the firmware the database is broken (section 10) |

A new database (no statistics kept, section 9) has serial 0 and commit id 1.

The size of the data is what the firmware reserves when it loads the database in memory: a smaller value makes that load fail.

### 6.2 Entry

96 bytes per track, in track order, right after the header:

| Offset | Value |
|---|---|
| 0 to 91 | the 23 fields, four bytes each, in the order of section 3.2 |
| 92 | the flags |

For a text field, the value is the **position** of the track's entry in that field's file (section 4.2). For a number field, the number itself.

**Flags** the app knows: `0x1` deleted (an entry the firmware removed and keeps for its statistics), `0x4` statistics changed since the last export of the firmware's changelog, `0x10` statistics already moved to a newer entry. The app writes `0` for a new track, and section 9 says when it writes `0x4`. It never writes `0x1` or `0x10`: its entries are all live tracks.

## 7. The values of a track

The generator takes a list of **database tracks**: for each, the path and the values of section 3.2. This section says how a database track is made from a track of the library (`library.md` section 4.2: the record of `readTrack` or a row of the cache, which hold the same fields).

### 7.1 Texts

| Field | Value |
|---|---|
| title, artist, album, genre, composer, album artist | the field of the same name |
| comment | always `<Untagged>` (D78: the cache does not read comments; on the iPod the field only serves the search by comment) |
| grouping | the grouping (the categories joined with `; `, `library.md` section 6.2); when empty, the title; when both are empty, `<Untagged>` |
| canonical artist | the artist; when empty, the album artist; when both are empty, `<Untagged>` |

**Empty**: a text of length 0 becomes `<Untagged>` (10 bytes, the firmware's own word, never translated). A text equal to `<Untagged>` without regard to letter case is treated as empty.

**Length**: a text longer than 520 bytes in UTF-8 is cut to at most 520 bytes, at the end of a whole character (the firmware cuts at the byte; a tag that long never happens in practice, and a broken character would show as garbage).

### 7.2 The path

The path is the place of the file on the iPod as the firmware names it when it scans the disk itself:

- `/`, then the relative path of the file on the iPod (`Music/Jazz/EN/Artist/Album/01 Title.mp3`), with `/` between folders and the letter case of the iPod;
- on every model whose storage interface is `ata` in `models.toml` (all but the Nano 2G), the path starts with the **volume prefix** `/<HDD0>`: `/<HDD0>/Music/Jazz/...`. Fact read in the firmware base: on those models the disk can hold several volumes, and the firmware's own scan starts from each visible volume, which it names `<HDD` + number `>` (`playlists.md` section 2 saw the same prefix in a playlist saved on a Classic, P7.5h). The Nano 2G has one volume and no prefix.

Same prefix as the firmware's own scan means that "Update now" on the iPod finds every track at the path it expects and changes nothing (section 15). The generator takes the prefix as a parameter, so the reference test (section 14.2) uses none, like the reference tool.

A path longer than 520 bytes in UTF-8 is left out of the database (the firmware leaves such a file out of its own scan), counted as `long-path`.

### 7.3 Numbers

| Field | Value |
|---|---|
| year | the `year` of the track. For `flac`, `ogg`, `oga`, `opus`, `ape`, `wv` and `mpc`, a year below 1900 is 0 (what the firmware reads from those tags) |
| disc number | the leading number of `disc` (below) |
| track number | the leading number of `track`; when it is 0 or less, -1 |
| length | `durationMs` |
| bitrate | for `flac`: the size of the file in bytes, times 8, divided by the length in ms, rounded down (0 when the length is 0), as the firmware computes it. For every other format: `bitrateKbps` |
| modification time | section 7.4 |
| the seven statistics | 0, or kept (section 9) |

**Leading number** of a text: skip spaces and tabs at the start, take an optional `+` or `-`, then the ASCII digits that follow, as a decimal number; no digit gives 0. `3/12` gives 3, ` 07` gives 7, `A1` gives 0, `-2` gives -2. This is how the firmware reads those tags, which is why the numbers of `library-rules.md` section 5 are not used here.

### 7.4 Modification time

The firmware keeps the time of the file as it reads it from the FAT directory entry: the date and time written there (local time of the computer that wrote the file, two-second steps) counted as seconds since 1970 **as if they were UTC**. When it scans the disk again, a file whose time differs from the one in the database is read again and its entry replaced.

So the app takes the modification time of the file **on the iPod**, as the system reports it after the copy, turns it into the local date and time of the computer, rounds the seconds down to even, and counts that date and time as UTC seconds since 1970. With the computer in UTC this is the plain time of the file, which is what the reference tool stores (it reads its files with the time of the system, not from FAT): the reference test runs with `TZ=UTC` and even times.

## 8. Which tracks, in which order

**Which files.** Every file under `Music/`, `Podcasts/` and `Audiobooks/` on the iPod **after the run**, whose extension is one the firmware reads (`sync.md` section 17.1, a row that says yes, any letter case), except:

- names that start with `.` (hidden files, part files of the sync);
- the files of a folder that holds a file `database.ignore` (any letter case), and of every folder below it, unless that folder or a folder between holds `database.unignore`: the firmware's own scan obeys these two marker files, so the app does too;
- the paths of section 7.2 that are too long.

Files outside those three folders are not in the database, although the firmware's own scan would see them: the sync never reads them (`sync.md` section 3). `Playlists/` holds no music.

**Where the values come from**, for each file:

1. **Sent from the library as it is** (a `copies`, `replaces` or `same` entry of the plan whose source is a library file): the row of the cache for that library file, when its `size` and `modified` are those of the source the plan used; else `readTrack` on the library file.
2. **Converted** (`sync.md` section 17): `readTrack` on the converted copy in the cache of converted files; when it is no longer there, `readTrack` on the file on the iPod.
3. **Any other file** (on the iPod but not in the library, kept because the mirror is off): the entry of the old database (section 9.1) with the same path and the same modification time, when there is one, all its values taken as they are; else `readTrack` on the file on the iPod.

A file that `readTrack` cannot read (status `unreadable`) is left out and counted as `unreadable`. A file with no tags at all is kept: all its texts are `<Untagged>` except the path.

**Order.** The tracks are in the order of their relative paths on the iPod, compared as the plan compares paths (`sync.md` section 4.7). The firmware itself uses the order of the directory entries on the disk; the order only changes how fast it finds a file by its path, never what it shows.

## 9. Statistics

The firmware keeps seven values per track in the master file while it plays: play count, rating, play time, last played, commit id, last elapsed and last offset (the last two are where an audiobook or a podcast resumes). **The app keeps them (D78)**: when it writes a new database, it reads the old one first and moves the statistics of every track it finds again, as the firmware does when it updates its own database.

### 9.1 Reading the old database

The old database is read from the iPod at the start of the step (section 11.3). It is **usable** when the master file and the file-name file exist, both start with the magic number (either byte order, swapped when needed), the master header says dirty 0, the master file is at least 24 + 96 × the number of tracks bytes long, and every track's file-name position points inside the file-name file at an entry whose track index is that track. The texts of artist, album and title are read through their positions too; a position outside its file makes the database unusable.

An unusable old database is ignored: the new one is written with no statistics, and the journal says why (`old database: <reason>`, section 13).

### 9.2 Matching

Each new track looks for **one** old entry, in this order:

1. an old entry with the **same path**, compared after taking away a volume prefix from both (`/<HDD0>/Music/a.mp3` and `/Music/a.mp3` are the same, so a database the firmware built with or without the prefix still matches);
2. else an old entry with the **same artist, album and title** (bytes equal, after the rules of section 7.1) and a **length within 1 second** of the new one (`DB_MATCH_LENGTH_MS`). The firmware asks for an equal length; the app allows one second because the length it reads with TagLib can differ by a few milliseconds from the one the firmware read.

Old entries that are not deleted are tried before deleted ones (flag `0x1`), and in their order in the old file. An old entry gives its statistics to one new track at most. An old entry whose seven statistics are all 0 is skipped (it has nothing to give).

### 9.3 What is written

- A matched track gets the seven statistics of its old entry, and the flag `0x4` when the old entry had it.
- A track with no match gets 0 for its statistics, except its commit id, which is the commit id of the old header (the firmware's way to say "added by the latest update": its menus of recent tracks count the age of a track from it). With no usable old database, the commit id stays 0.
- Header: serial = the serial of the old header, or one more than the largest "last played" kept when that is larger; commit id = the old commit id plus 1. With no usable old database: serial 0, commit id 1 (section 6.1).

The statistics of old entries that match nothing are lost: the file is gone from the iPod.

## 10. What the firmware does with it

Facts read in the firmware base (v4.0).

**At start**, in this order:

1. When `database_tmp.tcd` is in the database folder, the firmware asks whether to merge the unfinished update (it says yes by itself after 5 seconds) and merges it into the database. Merged into ours, it would add its tracks a second time: the app removes that file (section 11.4).
2. The database is **ready** when the master file can be read with the magic number in either byte order, its dirty value is 0, and the ten text files open with the magic number. Nothing else is checked: not the counts, not the sizes, not the positions.
3. A database that is not ready is never rebuilt by itself: the Database menu of the iPod offers to build it, which scans the whole disk. A missing master file gives the same: no database, nothing broken.

**Settings of the firmware** that touch the database, all left as they are by TacetOS:

| Setting | Default | What it does with our database |
|---|---|---|
| Load to RAM | off | When on, the whole database is read into memory. That load checks, for every entry of the title and file-name files, that its track index exists and that the master points back at it, and gives up on a mismatch (the database is then read from the disk as when off) |
| Auto update | off | When on, the firmware scans the disk at each start: a file whose path is not in the database, or whose modification time differs, is read and added (its old entry is marked deleted); an entry whose file is gone is marked deleted. With our paths and times (sections 7.2 and 7.4) it finds nothing to do |
| Gather runtime data | off | When on, the firmware writes the statistics of section 9 into the master file as tracks play |
| Database path, scan paths | the firmware folder, the whole disk | Never changed by TacetOS |

What makes the firmware rebuild everything is only the user, from its Database menu ("Initialize now"): it removes the files and scans the disk.

## 11. Writing it during the sync

### 11.1 When

- **After the copies** of a run that ended `done` or `done-with-errors` (`sync.md` section 6.1 step 9). Not after `stopped`, `device-gone`, `full` or `too-many-errors`: the iPod is not in a known state.
- **When the plan has nothing else to do**: the plan of an iPod that is up to date also builds the database in memory (every time is known, nothing is copied) and compares it with the files on the iPod. When they differ, the plan is not up to date: it holds one item **database**, the preview shows the line "Music database: to update", and Sync runs only step 9. This is how an iPod synced before P7.8, or whose database the firmware changed, gets the new database without any file to copy.
- When the iPod has no firmware folder (`detection.md` section 7.3), or its model is not known, the step is skipped and the journal says why. A model is known when detection gave the card one.

### 11.2 Nothing to write

The step builds the eleven files in memory, then reads the same eleven files on the iPod. When all eleven exist with the same bytes, nothing is written ("unchanged"). This is the usual case of a sync that changed nothing the database holds, and it keeps the files of the iPod untouched.

### 11.3 Steps

1. **Read** the old database (section 9.1), and the bytes of the eleven files for section 11.2.
2. **Build**: the database tracks (section 8), the statistics (section 9), the eleven files.
3. **Space**: the new files, rounded up to clusters (`sync.md` section 5), minus the old ones, plus `SYNC_SPACE_MARGIN`, must fit in the free space. Else the step fails with `no-space`, and nothing is written.
4. **Write** (section 11.4).

The step reads and writes the iPod from the `SyncWorker` thread, as the rest of the run. Stop (`sync.md` section 6.4) is checked before step 4; once step 4 started, the step goes to its end (it writes a few megabytes at most).

### 11.4 The order of the writes

The firmware must never see half an old and half a new database:

1. **Remove the master file** (`database_idx.tcd`). From here until the last write, the firmware sees no database at all (section 10 point 3), never a broken one.
2. **Remove `database_tmp.tcd`** when it is there.
3. **Write the ten text files**, each as `.<name>.tacetos-part` in the firmware folder, renamed to its name when complete (the old file removed first), as one file of `sync.md` section 6.2 steps 2 to 5 (no time is set: the firmware never looks at the time of its own files).
4. **Write the master file** the same way, last.

A failure at any point removes the part file being written and ends the step with `write-failed`: the iPod then has no master file, which the firmware treats as no database, and the next sync writes the whole database again. The iPod unplugged in the middle is the same, with `device-gone` for the run (`sync.md` section 6.5). The part files left by a cut are leftovers of the firmware folder: section 11.3 step 1 removes any `.database_*.tacetos-part` it finds there first.

### 11.5 Outcome

A failed step does not undo the copies. The run ends `done-with-errors`, and the window says, in place of the line of failed files: "The music database could not be written. The iPod will show your music in its file browser." (with the reason in the details). A skipped step (section 11.1) is not an error.

`SyncResult` gets `database`: `written`, `unchanged`, `skipped` or `failed`, with the counts of section 13.

### 11.6 Window

| Where | Text |
|---|---|
| Preview, a line when the database is the only thing to do | Music database: to update |
| Run, phase `database` | Writing the music database (already in `sync.md` section 12) |
| End, the step failed | The music database could not be written. The iPod will show your music in its file browser. |

The progress of the phase `database` has no bytes: the bar is busy (no value) during the step.

## 12. The code

| Where | What |
|---|---|
| `src/musicdb/` | A library `tacet_musicdb` (Qt6::Core, and `tacet_library` for its track record). No file access: pure functions on bytes |
| `musicdb.h`, `musicdb.cpp` | `DbTrack` (path, the 23 values of section 3.2, flags), `DbFiles` (file name > bytes, the eleven files), `buildDatabase(tracks, stats header) -> DbFiles` (sections 3 to 6), `readDatabase(DbFiles) -> OldDatabase or error` (section 9.1) |
| `dbtracks.h`, `dbtracks.cpp` | `dbTrackFrom(track record, relative path, volume prefix, format, size, iPod time)` (section 7), the leading number, the time of section 7.4 |
| `dbstats.h`, `dbstats.cpp` | `keepStatistics(new tracks, old database) -> tracks and header` (section 9) |
| `musicdbconstants.h` | The constants of section 17 and the file names of section 2 |
| `src/sync/database.h`, `database.cpp` | The step of section 11, in `tacet_sync`: the list of section 8, the reads, the compare, the writes, the counts |
| `tests/musicdb/` | The unit tests (section 14.1) |
| `tests/reference/tst_musicdb_reference.cpp` | The same-bytes test (section 14.2) |
| `tests/sync/` | The tests of the step (section 14.3) |

## 13. Journal

Domain `sync`, same rule as `sync.md` section 13: no name of a file, a folder, a track, an album or an artist.

| Level | Text |
|---|---|
| info | `database: <n> tracks, <n> from the library, <n> read on the iPod, <n> from the old database, <n> left out, statistics kept for <n>, <bytes> bytes, written` (or `unchanged`) |
| warning | `database left out: <n> unreadable, <n> long-path, <n> ignored` (only the reasons that are not 0; `ignored` counts the files of section 8 under a `database.ignore`) |
| warning | `old database: <reason>` (`missing`, `bad-magic`, `dirty`, `too-short`, `bad-position`): read but not usable, so no statistics kept. `missing` is info, not warning |
| warning | `database failed: <reason>` (`no-space <missing> bytes`, `write-failed <step>, <error text>`, `read-failed <error text>`) |
| info | `database skipped: <reason>` (`no-firmware-folder`, `model-unknown`) |

## 14. What the tests need

### 14.1 Unit tests (P7.8c)

On `buildDatabase`, `readDatabase`, `dbTrackFrom` and `keepStatistics`, with tracks written in the test, no file:

- **Headers**: magic, data size and count of each of the eleven files; the master data size (section 6.1) on a set where it is easy to add by hand.
- **Entries**: the example of section 4.4 byte for byte; padding for texts of lengths 1 to 9 (8 + L always a multiple of 8, `X` bytes); the file-name file without padding; track indexes (-1 in merged files, the track in the title file and the file-name file).
- **Order**: `<Untagged>` first; capitals of ASCII only (`É` after `z`, `é` and `É` apart); a text that starts another; equal titles in track order.
- **Merging**: `Beta` then `beta` gives one `Beta`; the master of both tracks points at the same position.
- **Values**: empty texts; `<untagged>` typed by hand; grouping falls back on the title, then on `<Untagged>`; canonical artist falls back on the album artist; the 520-byte cut at a whole character (a title of 600 bytes of `é`); a path over 520 bytes left out; leading numbers (`3/12`, ` 07`, `A1`, `-2`, empty); track number 0 > -1; year below 1900 for `flac` and kept for `mp3`; the `flac` bitrate; the time of section 7.4 (a time zone set in the test, an odd second rounded down).
- **Reading**: what `buildDatabase` wrote reads back as the same tracks; big-endian files (bytes swapped by the test) read the same; each reason of section 9.1.
- **Statistics**: match by path, by path with and without the volume prefix, by artist + album + title + length within 1 s, not beyond; live before deleted; one old entry for one track only; an entry with no statistics skipped; flag `0x4` kept; commit id of new tracks; serial and commit id of the header.

### 14.2 Same bytes as the reference tool (P7.8d)

`tst_musicdb_reference`, in `tests/reference/` with the other reference tests: skipped (77) when the reference tool (section 15) or `ffmpeg` is missing, so it only runs on Linux, where the CI builds the tool.

1. **The fixture set**, made by the test in a `QTemporaryDir` with `ffmpeg`: FLAC files, mono, 44 100 Hz, whole seconds long (so the length is the same in TagLib and in the firmware's reader), with tags chosen to cover: a file with no tags at all; artist empty and album artist set (canonical artist); grouping set, and grouping empty (falls back on the title); `Beta` and `beta` as artists of two files (merging); a title with `É` and one with `z`; track `3/9`, track missing, disc `2/3`; date `2021-05-01` and date missing; genre and composer on some files; folders with capitals and small letters, two levels deep. No comment (D78), no two titles equal without regard to letter case (the reference tool sorts with the C library of the system, which may not keep their order), no text over 520 bytes. Each file gets an even modification time.
2. **Their database**: the tool runs in the fixture folder (section 15.3) with `TZ=UTC`.
3. **Our database**: the order of the tracks is read from **their** file-name file (the tool walks the folders in the order of the system, section 8 does not apply); each file is read with `readTrack`; `dbTrackFrom` with no volume prefix and the time of the file (the test process runs with `TZ=UTC` too); then `buildDatabase` with no old database.
4. **Compare** the eleven files byte for byte. On a difference the test names the file and the first offset that differs, with 16 bytes of each side.
5. **Read theirs**: `readDatabase` on their eleven files gives the same tracks as step 3.

### 14.3 The step in the sync (P7.8e)

With the fake iPod folder of `sync.md` section 15 and a model given by the test:

- after a run, the eleven files are in the firmware folder, and `readDatabase` gives the tracks of the iPod in path order, with the volume prefix on an `ata` model and none on the Nano 2G;
- a second run with nothing changed: the plan is up to date, and the eleven files keep their bytes and their times (nothing rewritten);
- a database removed by hand: the plan shows the item **database**, the run writes only it;
- statistics written by the test into the old master are found after a run that renamed a file (matched by artist, album, title and length), and after a run that changed nothing;
- `database_tmp.tcd` is removed; `database_changelog.txt` is left as it is;
- a file of the iPod that is not in the library (mirror off) is in the database, read on the iPod; the second time, taken from the old database (same path, same time);
- a folder with `database.ignore` is left out, with `database.unignore` below it brought back;
- a failure during the writes (a hook of the test, as for the copies) leaves no master file and no part file, and the run ends `done-with-errors`; the next run writes the whole database;
- not enough space for the database: `no-space`, nothing written;
- no firmware folder: `skipped`, no file created.

## 15. The reference tool

### 15.1 What it is

The firmware base has a build type that makes a program for the computer: it walks a folder as if it were the disk of the iPod, reads the tags with the firmware's own readers and writes the database exactly as the firmware does. It is the reference of section 14.2. Like the partition tool, it is built from the sources at the commit of `firmware/base.lock`, outside the repository, and never shipped (D69).

### 15.2 Building it

`tests/reference/build-reference-tools.sh` builds it next to the partition tool, into `<out>/database-tool`. New keys in `firmware/base.lock` (the only file where the names of the base may appear):

| Key | Value |
|---|---|
| `REF_DATABASE_FETCH_DIRS` | `apps firmware lib tools uisimulator`: the five folders of the sources its build needs (checked: the build works with these five alone) |
| `REF_DATABASE_TARGET` | `ipod6g` |
| `REF_DATABASE_BUILD_TYPE` | `D` |
| `REF_DATABASE_OUTPUT` | `database.ipod6g`: the program the build makes |
| `REF_DATABASE_FOLDER` | the name of the folder the tool writes into, relative to the folder it runs in (the default firmware folder of the base) |

Steps:

1. The sources: `--sources DIR`, else a sparse checkout of the five folders at `BASE_COMMIT` (the same way as the two folders of the partition tool, which stay in the same checkout).
2. A build folder `<out>/database-build`, emptied first.
3. The configure script of the base (`CONFIGURE_SCRIPT`) asks for `sdl2-config` for this build type, though the tool never uses SDL. The script writes a stub `sdl2-config` into `<out>/database-build/bin` (it prints `2.0.0` for `--version` and nothing for anything else) and puts that folder first in `PATH`, so no SDL package is needed.
4. In the build folder: `"$sources/$CONFIGURE_SCRIPT" --target="$REF_DATABASE_TARGET" --type="$REF_DATABASE_BUILD_TYPE"`, then `make -j"$(nproc)"`. About 10 seconds.
5. Copy `$REF_DATABASE_OUTPUT` to `<out>/database-tool`, and check that it runs (section 15.3 on an empty folder: exit 0).

Only Linux builds it, as the partition tool. In the CI, the cache step of the reference tools keeps `database-tool` too (same key: it already depends on `base.lock` and the script).

### 15.3 Running it

1. A folder holding the music to scan (the fixture set, `Music/...` at its top) and an empty folder `REF_DATABASE_FOLDER` (the tool refuses to run without it).
2. Run `database-tool` with that folder as the working folder, no argument, `TZ=UTC`. It prints its progress on standard error and ends with 0.
3. The eleven files are in `REF_DATABASE_FOLDER`. Its paths start at `/` with no volume prefix (`/Music/a/two.flac`), and its times are the plain times of the files.

The test reads the name of the folder from `base.lock` at configure time, as the other reference tests do with their keys, so the name of the base appears in no test file.

## 16. Checks on the iPod (P7.10)

What the real-device test of P7.10 looks at, since the fake iPod cannot show it:

1. The Database menu of the iPod shows the artists, albums and genres of the library at the first start after a sync, with no "Initialize now".
2. **Paths and times are those of the firmware**: note the size of the master file after a sync; on the iPod, Database > Update now; back on the computer, the size of the master file is the same (any file the firmware found changed would have added an entry).
3. A track played from the Database menu plays; with "Gather runtime data" on, its play count is kept by the next sync that changes the library.
4. After the eject, the iPod goes back to the firmware without a restart: the Database menu shows the new database. If it shows the old one until a restart, this is written here and the end of the window asks for a restart.
5. A database built by the firmware itself before the first sync (Initialize now): the first sync keeps its statistics (section 9.2 point 1, path without prefix or with).

## 17. Constants and open points

| Name | Value | Section |
|---|---|---|
| `DB_MAGIC` | `0x54434810` | 3.1 |
| `DB_TEXT_MAX_BYTES` | 520 | 7.1, 7.2 |
| `DB_UNTAGGED` | `<Untagged>` | 7.1 |
| `DB_VOLUME_PREFIX` | `/<HDD0>` | 7.2 |
| `DB_MATCH_LENGTH_MS` | 1000 | 9.2 |
| `DB_FLAG_DELETED`, `DB_FLAG_STATS_CHANGED`, `DB_FLAG_STATS_MOVED` | `0x1`, `0x4`, `0x10` | 6.2 |

**Open points**, to settle in P7.10:

- Point 4 of section 16 (the database seen without a restart).
- The time of section 7.4 on Windows and macOS: both write local time in FAT like Linux; point 2 of section 16 checks it on the system the test uses.
