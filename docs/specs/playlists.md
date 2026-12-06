# Playlists

The playlists of the library: the file format the firmware reads, how a playlist file is read and written, the import of playlists made elsewhere, the playlists made by hand, the smart playlists and their rules, the playlist folders, a playlist that follows a folder, what the sync sends to the iPod, and the screens.

Decisions: D36 point 3 (smart playlists, playlist folders, a folder as a playlist), D67 (the categories in the Grouping tag), D73 (what belongs to the library follows its folder), D75 (the mirror), D76 (the choices of this spec).

**What is not here.** The "to find" list made from an exported playlist (`import.md` part 2): it reads other formats, and writes a plain playlist of its found tracks only when asked (`import.md` section 16). The playlists of the iPod in the file browser of the app (P7.12).

## 1. Words

- **Library**, **root**, **area**, **track**, **cache**, **scan**: as in `library.md` section 1.
- **Playlist folder**: the `Playlists/` folder of the root, and every folder below it.
- **Playlist**: a file of the playlist folder that the app reads as a list of tracks: a **plain playlist** (`.m3u` or `.m3u8`, made by hand) or a **smart playlist** (`.tacetos-smart`, a set of rules).
- **Entry**: one line of a plain playlist that names a file.
- **Found** and **missing**: an entry is found when it leads to a track of the cache (section 4), missing otherwise.
- **Folder playlist**: a smart playlist whose only rule is "in the folder" (section 6.6).
- **iPod playlist**: the file the sync writes in `Playlists/` on the iPod for one playlist of the library (section 7).

## 2. What the firmware reads

Facts read in the sources of the firmware base (v4.0): the playlist loader, the playlist catalog, the file types and the path functions. They hold for every model, since the code is shared.

| Fact | Value |
|---|---|
| Extensions | `.m3u` and `.m3u8`, any letter case. Both are shown with the playlist icon and played as playlists |
| Encoding | A file whose name ends with `.m3u` is read in the code page of the iPod's settings; **every other name, `.m3u8` included, is read as UTF-8**. A UTF-8 byte order mark at the start is skipped and forces UTF-8 for any name |
| Lines | A line ends at a line feed or a carriage return, so `\n`, `\r\n` and `\r` all work. A line whose first character is `#` is a comment and is skipped (`#EXTM3U`, `#EXTINF` included). Empty lines are skipped |
| Spaces | Spaces and tabs at the end of a line are removed. Spaces at the start are kept as part of the name |
| Separators | `\` is turned into `/` |
| Absolute path | A path that starts with `/` is taken from the root of the volume: `/Music/Rap/a.mp3` |
| Drive letter | `C:\Music\a.mp3` or `C:/Music/a.mp3`: the letter is dropped and the rest is taken from the root of the volume |
| Relative path | Any other path is taken from the folder of the playlist file, and `.` and `..` are worked out: `../Music/a.mp3` in `/Playlists/` gives `/Music/a.mp3` |
| Letter case | Names are found without regard to letter case on the FAT32 volume |
| Path length | A path is at most 259 bytes once made absolute (the firmware's `MAX_PATH` is 260 with the final zero). A longer entry cannot be played |
| Tracks loaded | A playlist loads at most the number of the setting "Max Playlist Size": **2 000** by default on the iPods with a PortalPlayer chip (1G to 5.5G, photo, mini, nano 1G), 10 000 on the others. Beyond it, the iPod shows "Playlist Buffer Full" and plays the tracks loaded |
| Catalog | The Playlists menu of the iPod shows the playlist files of `/Playlists` (a setting of the iPod, `/Playlists` by default). **It shows no subfolder**: a playlist in `/Playlists/Sport/` is reached only through the file browser |
| Saving on the iPod | A playlist saved on the iPod is written in UTF-8 (with a byte order mark when its name ends with `.m3u`), one absolute path per line, `\n` line ends, and **no comment line**. On the models with several volumes, each path may open with a volume prefix, `/<HDD0>/Music/...`: between the brackets, a text that is only there to be read, then the number of the volume |

A missing file in a playlist is skipped at play time. The firmware reads nothing else from a playlist: no title, no duration, no URL.

## 3. Plain playlist files

### 3.1 Reading

`readPlaylistFile(bytes)` gives the entries and the comment lines, in order. It never fails: a file of any content gives a list, maybe empty.

1. **Encoding.** A UTF-8 byte order mark is dropped, and the rest is UTF-8. Without one: when the bytes are valid UTF-8, UTF-8 (whatever the extension, since many programs write UTF-8 in `.m3u` files); else Windows-1252, the code page most `.m3u` files of Windows players use.
2. **Lines.** Split on `\r\n`, `\n` and `\r`. Spaces and tabs at the end of a line are removed (the firmware does the same); the start is kept.
3. **Skipped**: empty lines.
4. **Comments**: lines whose first character is `#`. They are kept in the result in their place, for section 3.3.
5. **Entries**: every other line, as text. Nothing is resolved here (section 4 does it).

`#EXTINF` and the other extended lines are only comments: the app reads no title or duration from them.

### 3.2 Writing a plain playlist of the library

The app writes a plain playlist only when the user changes it (section 5) or imports it (section 8). The file:

- is named `<name>.m3u8`, UTF-8 **without** a byte order mark (the firmware reads `.m3u8` as UTF-8 and a mark is useless);
- starts with the line `#EXTM3U`, then one line per entry, each line ending with `\n`, the last one too;
- writes each **found** entry as the path of its track **relative to the folder of the playlist file**, with `/`: in `Playlists/Sport/Run.m3u8`, a track `Music/Rap/FR/Nova/Blue/01 Song A.mp3` is `../../Music/Rap/FR/Nova/Blue/01 Song A.mp3`. Such a file plays in the players of the computer, still works when the root is moved or copied as a whole, and works as it is on the iPod (same folders);
- writes each **missing** entry as its text exactly as it was read, so that it can be found again later (section 4);
- keeps no comment line but `#EXTM3U` (the firmware reads none, section 2).

It is written whole through `QSaveFile`. A plain playlist read as `.m3u` and changed in the app is written as `<name>.m3u8` and the `.m3u` file is removed after the write succeeded (one playlist, one file): the name shown does not change.

### 3.3 A file the app did not write

A plain playlist is read as it is and never rewritten unless the user changes it: an imported or hand-made file keeps its bytes, its comment lines and its paths (absolute, relative, Windows) until then. Section 4 finds its entries wherever they point.

## 4. Finding the track of an entry

`resolveEntry(text, playlistFolder, root, index)` gives the track of an entry, or `missing`. `playlistFolder` is the folder of the playlist relative to the root (`Playlists/Sport`) for a playlist of the library, or the absolute folder of the file for an import (section 8). `index` is built once from the cache: the paths of the tracks of the areas `music`, `podcasts` and `audiobooks` with the status `ok`. The inbox is never a target: its files move at the next sort.

The steps, in order; the first that gives one track wins:

1. **Clean.** `\` becomes `/`. A `file://` address is turned into a path (percent escapes decoded, `file:///C:/x` gives `C:/x`). A first part between `<` and `>` that ends with digits is the volume prefix of the iPod (section 2): it is removed and the path starts again from the root (`/<HDD0>/Music/a.mp3` gives `/Music/a.mp3`). A folder such as `<x>`, without digits, is kept as it is. Spaces at the start are kept.
2. **Exact path.** The path is made absolute as the firmware does (section 2): from the folder of the playlist when relative, `.` and `..` worked out, a drive letter dropped. Then it is made relative to the root in the first way that works: (a) it is inside the root (compared without regard to letter case); (b) its first folder is `Music`, `Podcasts` or `Audiobooks` in any letter case, as in a playlist written for an iPod (`/Music/...`): the path is taken from the root as it is. The result is looked up in `index` without regard to letter case (the simple case folding of the sync, `sync.md` section 4.1).
3. **Same end.** The path is cut into its folders and file name. The tracks whose path ends with the same last `k` parts (compared without regard to letter case, whole parts only) are looked up, from the most parts down to `k = 2` (a folder and the file name). The first `k` that gives **exactly one** track wins. When a `k` gives two tracks or more, the search stops there and the entry is missing: a wrong track is worse than none. This finds the tracks of a playlist written on another computer, or on the iPod, or before a genre was renamed or an artist moved (`library-screens.md` sections 9 and 10).
4. **Other extension.** Steps 2 and 3 again, the extension of the file name (the text after its last dot) left out on both sides, and only when exactly one track matches. This finds a track that the iPod holds converted (P7.7: `a.flac` in the library, `a.mp3` on the iPod).
5. Else **missing**.

The step that found the track is kept (`exact`, `end`, `extension`): the screens do not show it, the tests check it. Building `index` and resolving the entries of every playlist of a library of 10 000 tracks takes less than a second; the code may keep a map of the last two parts for step 3.

## 5. Plain playlists in the app

### 5.1 The playlist folder

`PlaylistStore` reads the playlist folder of the root: every folder below `Playlists/` (recursively), every `.m3u` and `.m3u8` file, and every `.tacetos-smart` file, any letter case. Names that start with `.` are left out, so are symbolic links (not followed, as in `library.md` section 3). Any other file is left as it is and never shown.

It is read again when the library becomes `ready`, after each change made by the app, and when the main window is activated (as the library, `library.md` section 8). The cache does not hold playlists: they are few and small.

A playlist is known by its path relative to the root. Its **name** is its file name without the extension. Two playlists of one folder with the same name without regard to letter case (`Run.m3u8` and `run.tacetos-smart`, or `Run.m3u` and `Run.m3u8`) are both shown, the second with its extension in grey; the sync handles the clash (section 7.2).

### 5.2 Names

The name of a playlist and of a playlist folder is a file name on the computer and, flattened, on the iPod (section 7.2). The app refuses, in the screens, a name that breaks the rules of a genre (`library.md` section 9: 1 to `NAME_MAX` characters, none of `/ \ : * ? " < >` and the vertical bar, no control character, no space or dot at the start or the end), or that another playlist or folder of the same folder already has without regard to letter case (`taken`). Files made outside the app may break these rules: they are read and shown as they are, and the sync fixes their iPod name (section 7.2).

### 5.3 Changes

All of them are written at once through section 3.2 (a whole file each time), from the thread of the screens: a playlist is small. Each change of the user is one write.

| Change | What happens |
|---|---|
| New playlist | `<name>.m3u8` with `#EXTM3U` only, in the folder chosen (the folder of the item selected in the sidebar, or `Playlists/`) |
| Add tracks | the tracks are added as entries, at the place of the drop or at the end. **A track already in the playlist is added again**: a playlist may hold a track twice, as on the iPod |
| Move entries | the entries selected keep their order among themselves and go to the place of the drop |
| Remove entries | the entries selected are removed. The tracks stay in the library |
| Remove the missing | every missing entry is removed, after a question with their number |
| Rename | the file is renamed; a name only differing by letter case goes through a temporary name, as `library-screens.md` section 10.3.1 |
| Move to a folder | the file is moved (a drag in the sidebar) |
| Delete | after a question, the file goes to the trash of the system (`QFile::moveToTrash`), as a duplicate (D74 point 8): when the system refuses, a message and nothing is removed |
| New folder, rename a folder, delete a folder | a folder of `Playlists/`. Deleting a folder that holds playlists asks with their number and moves the folder to the trash |

A write that fails (`QSaveFile` error, the file changed on the disk since it was read: other size or time) changes nothing, shows a message with the error, and the store is read again.

## 6. Smart playlists

### 6.1 The file

A smart playlist is a file `<name>.tacetos-smart` in the playlist folder, in JSON, UTF-8, written whole through `QSaveFile`, indented by 2 spaces, `\n` line ends (D76: the definitions follow the library, next to the other playlists, and move with their folder). The sync never sends it: it sends what it gives (section 7).

```json
{
  "format": 1,
  "match": "all",
  "rules": [
    { "field": "genre", "op": "is", "value": "Rap" },
    { "field": "added", "op": "in-last-days", "value": 30 }
  ],
  "limit": 50,
  "order": "added-newest",
  "seed": 0
}
```

| Key | Values | Default when missing |
|---|---|---|
| `format` | 1 | required |
| `match` | `all` (every rule) or `any` (at least one) | `all` |
| `rules` | the list of section 6.2, maybe empty (then every track of section 6.3) | empty |
| `limit` | 0 (no limit) or 1 to `SMART_LIMIT_MAX` tracks | 0 |
| `order` | section 6.4 | `library` |
| `seed` | an integer, used by `random` only | 0 |

The keys the app does not know are kept when the file is written again, after the known ones. A file that cannot be used (not JSON, `format` other than 1, a key of the wrong type, an unknown field or operator, a value of the wrong type) is shown in the sidebar with a warning sign and "This smart playlist cannot be read: %1" on its page, gives no track, is never rewritten unless the user saves new rules over it, and the sync leaves it out (counted, section 7.4).

### 6.2 Rules

Each rule is a field, an operator and a value. Text is compared after the normalisation of `library-rules.md` section 6.3 (`normalizeName`: letter case and accents ignored).

| Field | What it reads | Operators | Value |
|---|---|---|---|
| `genre` | the genre of the place of the track (`library-screens.md` section 5.2: from its folder in `Music/`, not the genre tag) | `is`, `is-not` | a genre of the settings |
| `language` | the language of the place | `is`, `is-not` | a language of the settings |
| `category` | the categories of the track (D67), compared as the `key` of the cache | `has`, `has-not` | a category |
| `artist` | the artist tag **and** the album artist tag: the rule holds when one of the two does | `is`, `is-not`, `contains` | text |
| `year` | `year` of the cache | `is`, `before`, `after`, `between` | a number, or two numbers for `between` (both included) |
| `added` | `added` of the cache (section 6.5) | `in-last-days`, `not-in-last-days` | a number of days, 1 to 36 500 |
| `folder` | the path of the track | `in` | a folder of the root, relative, with `/`, inside `Music/`, `Podcasts/` or `Audiobooks/` (or one of them): the tracks of that folder and of its subfolders |

- `is-not` and `has-not` hold for a track with no value (no place, no category). Every other operator does not hold for a track with no value: a track with no year (0) matches no `year` rule; a track with no place matches no `genre is`.
- `before 2000` is `year < 2000`; `after 2000` is `year > 2000`.
- A `genre` or `language` value that the settings no longer have (renamed in Rules) is kept, matches no track, and the editor shows it in red with "Not in your rules". A rename in Rules does not change the smart playlists (open point).
- `contains` with an empty value is refused by the editor.

### 6.3 Which tracks

The tracks of the cache in the areas `music`, `podcasts` and `audiobooks` with the status `ok`, never the inbox. `evaluate(definition, tracks, now)` is a pure function: it keeps the tracks that pass the rules, puts them in the order of section 6.4, then keeps the first `limit` when `limit` is not 0. It reads no file.

### 6.4 Order

| `order` | Order |
|---|---|
| `library` | the order of the list at first (`library-screens.md` section 5.3): looked-up name (album artist, else artist), album, disc, track number, path |
| `path` | the path relative to the root (the order of a folder) |
| `title` | the title (the file name when empty) |
| `added-newest`, `added-oldest` | `added` |
| `year-newest`, `year-oldest` | `year`, the tracks with no year last |
| `random` | a shuffle by `seed` |

Text is compared after `normalizeName`, numbers as numbers (`Track 2` before `Track 10`), and every tie is broken by the path. This order does not depend on the locale, so that the same library gives the same iPod file on every computer (section 7.3). `random` uses a `QRandomGenerator` seeded with `seed` over the tracks first put in `path` order: the same tracks and seed give the same order, so the playlist is not sent again at each sync. "Shuffle again" on the page writes a new `seed`.

### 6.5 Date added

The cache gets a column `added` (`library.md` section 6.2, schema 2): the time the scan first saw the file, in milliseconds since 1970 UTC.

- A row added by a scan gets the time of the start of that scan, with two exceptions: in a scan that starts on a cache with no track row (a new or rebuilt cache), it gets the modification time of the file, the best guess for a library that exists already; and when the same scan deleted a row with the same size and modification time, and only one such row, the new row takes its `added`: the file was moved (a sort, a placing, a move in the file manager).
- A row read again (same path, other size or time, a tag write included) keeps its `added`.

### 6.6 A playlist that follows a folder

"Make a playlist of a folder" (section 9.4) creates a smart playlist with one rule `folder in <the folder>`, `order` `path`, no limit, named after the last part of the folder (`Blue` for `Music/Pop/US/Nova/Blue`). It is a smart playlist like the others: it is always up to date and its rules can be edited.

## 7. What the sync sends

### 7.1 The rule

The sync no longer sends the files of the playlist folder as they are (this replaces `sync.md` section 3.3 and the row of `Playlists/` in `library-rules.md` section 2). For each sync, the app builds **one iPod playlist per playlist of the library**, from the tracks the sync sends: it uses the iPod paths of the list of sources of the sync (`sync.md` section 3.3), so that a track converted by P7.7 is named with its iPod name. Nothing else of the playlist folder is sent: not the `.tacetos-smart` files, not the other files, not the subfolders.

### 7.2 Names on the iPod

All the iPod playlists are written **directly in `Playlists/`** on the iPod, since the Playlists menu shows no subfolder (section 2, D76): the folders of the library are flattened into the name, joined with ` - `. `Playlists/Run.m3u8` gives `Run.m3u8`; `Playlists/Sport/Cardio/Run.tacetos-smart` gives `Sport - Cardio - Run.m3u8`. The extension on the iPod is always `.m3u8`.

Then, in this order:

1. **Characters.** Each character that FAT32 refuses (`sync.md` section 4.5: `" * / : < > ? \`, the vertical bar, a control character) becomes `_`; spaces and dots at the end of the name are dropped; an empty name becomes `Playlist`. The name is cut to `IPOD_PLAYLIST_NAME_MAX` UTF-16 units before the extension.
2. **Taken by the iPod.** When the iPod holds, directly in its `Playlists/`, a playlist of the same name (without regard to letter case) **that the app did not write** (no mark, section 7.3), that file is never replaced: the app playlist gets ` (2)`, ` (3)`... before the extension, the first free number.
3. **Clashes.** Two playlists of the library that give the same name: the first in the order of their library paths (`pathLess` of the sync) keeps it, the next ones get ` (2)`, ` (3)`... in the same way.

### 7.3 Content

An iPod playlist is written in UTF-8 without a byte order mark, `\n` line ends, the last line too:

```
#EXTM3U
#TACETOS
/Music/Rap/FR/Nova/Blue/01 Song A.mp3
/Music/Rap/FR/Nova/Blue/02 Song B.mp3
```

- Line 1 is `#EXTM3U`, line 2 is the **mark** `#TACETOS`: a comment for the firmware, it tells the sync that the app wrote this file. A playlist saved on the iPod over it has no comment line (section 2): it then counts as the user's.
- Then one line per track, in the order of the playlist: the iPod path of the track, absolute, with `/`. An absolute path works wherever the file is and is the form the firmware itself writes.
- **Left out**, and counted for section 7.4: a missing entry (`missing`); a track the sync does not send (`not-sent`: a file of section 4.5 of the sync, too big or with a bad name); a track whose absolute iPod path is longer than `IPOD_PATH_MAX` bytes in UTF-8 (`too-long`).
- A playlist with no line left is still written (an empty playlist is shown on the iPod, as in the app).

### 7.4 How it plugs into the sync

1. The iPod side is listed first (`sync.md` section 3.2). For each file directly in `Playlists/` of the iPod whose name ends with `.m3u8` (any letter case), the listing reads its first `PLAYLIST_MARK_BYTES` bytes and marks the entry **app-made** when its first or second line is exactly `#TACETOS` (a `\r` at the end allowed). A file that cannot be read is not app-made.
2. The iPod playlists are built (sections 7.2, 7.3) and **staged** in `sync/playlists/<serial>/` of the data folder: a file is written only when its bytes differ from the staged file of the same name, and staged files no longer built are removed. A staged file thus keeps its time while its content does not change, and the rule of `sync.md` section 4.2 works on it: the playlist is sent again only when it changed.
3. The library side of the sync gets, instead of the entries of its `Playlists/`, the folder `Playlists` and one source per staged file (`Playlists/<name>.m3u8`, its size and time, the staged file to read).
4. **Mirror** (D76, changes D75 point 2): with the mirror on, an **app-made** file of the iPod `Playlists/` that is not one of this run's playlists is removed, listed in the preview with the other removals. Everything else of `Playlists/` is still never removed: the playlists made on the iPod, the files in its subfolders, the other files. With the mirror off, nothing is removed.
5. A staging that fails (disk full on the computer) stops the plan with the refusal `playlists-failed` and its error, before anything is written on the iPod.

The preview of the sync gets one line when some tracks are left out (section 9.6). The counts of section 7.3 are returned with the plan.

## 8. Import

"Import playlists..." (section 9.1) takes **files or a folder** chosen by the user: every `.m3u` and `.m3u8` of the files given, or of the folder and its subfolders. Typical sources: the `Playlists/` folder of a backup of the iPod (`install-wizard.md`), the `Playlists/` of an iPod plugged in, the playlists of another player.

`importPlaylists(sources, root, index)`:

1. Each file is read (section 3.1). Its entries are resolved with section 4, `playlistFolder` being the absolute folder of the source file: an entry relative to a backup of the iPod (`../Music/...`) is found by step 2 (b) or 3.
2. It is written in the library as a plain playlist (section 3.2), **found entries rewritten** relative to their new place, **missing entries kept** as their text (D76): they stay in the file, are shown greyed, are never sent to the iPod, and are found again by section 4 when the track arrives later (a sort, an import, P7.9).
3. **Where**: a file given alone goes to the folder selected in the sidebar (or `Playlists/`); the files of a folder keep their subfolders below that folder, so a folder `Sport/` with `Run.m3u` gives `Playlists/Sport/Run.m3u8` (the subfolders are created). The name is the file name without its extension; a name taken in its folder (without regard to letter case) gets ` (2)`, ` (3)`... A name that breaks section 5.2 has its refused characters turned into `_`.
4. **The source files are never changed**: an import only reads them.
5. A source with no entry at all (empty, or not a playlist) is not imported and is counted as `empty`.

The import runs in a worker thread (a folder may hold hundreds of playlists), with progress "Importing playlists... %1 of %2" and Cancel; the playlists already written stay. Its report (section 9.5): the number of playlists imported, of entries found and missing, and the missing entries per playlist.

## 9. Screens

### 9.1 In the sidebar

The sidebar of `library-screens.md` section 2 gets, under Rules, a **Playlists** section:

```
|  iPods         1 |
| >Library    6310 |
|  To sort      14 |
|  Rules           |
|                  |
|  PLAYLISTS    [+]|
|  v Sport         |
|      Run      42 |
|      Gym   *  18 |
|    Chill      27 |
|    Old    ! 103  |
|                  |
| Reading          |
```

- A title line "Playlists" in the secondary style, 28 px high, with a `+` tool button on the right (tooltip "New playlist") whose menu has: New playlist, New smart playlist..., New folder, Import playlists....
- Under it, a tree (`QTreeView`, no header, 16 px of indent): the folders of the playlist folder, then the playlists, each level in `QCollator` order of the names, folders first. Rows are 32 px high. A plain playlist shows its name and its number of tracks (found entries) on the right in the secondary style; a smart playlist has a small gear icon before its count; a playlist with missing entries has a warning sign; a smart file that cannot be read shows a warning sign and no count.
- A count above `PLAYLIST_LOAD_DEFAULT_OLD` has the tooltip "Some iPods load only the first 2,000 tracks of a playlist. It is a setting of the iPod."
- The tree takes the room between Rules and the status of the scan, and scrolls. With no playlist: one line "No playlist yet" in the secondary style, and the `+` button.
- Selecting a playlist shows its page (section 9.2) on the right; the item of the four pages loses its mark. Selecting a folder only opens or closes it and keeps the page.
- **Drops on the tree**: tracks dropped on a plain playlist are added at its end (section 5.3); a playlist or folder dragged onto a folder moves it, onto the title line moves it to `Playlists/`. Smart playlists, missing entries and a folder dropped into itself are refused (the cursor shows it).
- **Right click** on a playlist: Rename, Delete, Show in the file manager, and for a smart one Edit rules...; on a folder: New playlist here, New smart playlist here..., New folder here, Rename, Delete. F2 renames in place, Delete deletes (after the question).
- When the library is not `ready`, the section is disabled like To sort and Rules.

### 9.2 The page of a playlist

```
+------------------------------------------------------------------------+
| Run                                                    [Edit rules...]  |
| 42 tracks, 2 h 31 min        Genre is Rap, added in the last 30 days    |
+------------------------------------------------------------------------+
|   #  Title        Artist     Album      Time                           |
|   1  Song A       Nova       Blue       3:12                           |
|   2  Song B       Nova       Blue       2:58                           |
|   3  old/Song C.mp3          Not in your library         (grey)        |
+------------------------------------------------------------------------+
| 3 missing                                           [Remove missing]   |
+------------------------------------------------------------------------+
```

- **Head**: the name in the title style, then "%1 tracks, %2" (the found entries and their total time, `m:ss` style of `library-screens.md` section 5.2 with hours: "2 h 31 min"). For a smart playlist, the rules in one line in the secondary style ("Genre is Rap, added in the last 30 days", joined with ", " for `all` and " or " for `any`, then ", 50 newest" for a limit with its order) and an "Edit rules..." button, plus "Shuffle again" when the order is `random`.
- **List**: columns #, (art), Title, Artist, Album, Time, as the list of the library, and the same right click menu on rows (Edit tags..., Categories, Show in the file manager) for found tracks. The order is the order of the playlist: the headers do not sort. A **missing** entry shows its text in Title and "Not in your library" in Artist, the whole row in `text-secondary`, nothing else.
- **Plain playlist**: rows move with a drag inside the list, or Alt+Up and Alt+Down; tracks dragged from the Library page are inserted where they are dropped; Delete removes the entries selected. Each of these is one write (section 5.3).
- **Smart playlist**: no drag, no drop, no removal; the list is read again after each scan and each change of tags.
- **Footer**: "%n missing" and "Remove missing" when there are missing entries (plain playlists only).
- The page reads the cache like the list (a read only connection) and is read again after each `scanFinished`, `sortFinished`, `tagsWritten`, end of a rules job, and change of its file.

### 9.3 The rules editor

A dialog, "New smart playlist" or "Edit rules", 560 px wide:

```
Name     [Fresh rap                    ]
Match    [all v] of these rules:
  [Genre    v] [is       v] [Rap         v]            [-]
  [Added    v] [in the last v] [30] days                [-]
  [+ Add a rule]
[x] Limit to [ 50 ] tracks
Order    [Newest added first v]
42 tracks match
                                          [Cancel] [Save]
```

- **Fields** in this order, with their texts: Genre, Language, Category, Artist, Year, Added, Folder. **Operators**: is, is not; has, has not; is, is not, contains; is, before, after, between; in the last ... days, not in the last ... days; in.
- **Values**: a combo box of the genres, languages or known categories of the settings (categories: the known ones then those found in tracks, as the filter of `library-screens.md` section 5.5); a line edit for Artist; spin boxes for Year (1 to 9999) and Added; for Folder, a read only line with the path and "Choose..." that opens a folder dialog at the root and refuses a folder outside the three areas ("Choose a folder inside Music, Podcasts or Audiobooks.").
- **Match**: "all" and "any". **Order** texts: Library order, File order, Title, Newest added first, Oldest added first, Newest year first, Oldest year first, Random.
- The count "%n tracks match" (`evaluate` on the cache) is updated `SMART_COUNT_DELAY_MS` after the last change.
- **Save** is off while the name is empty, breaks section 5.2 or is `taken` (the reason under the field), or a rule is incomplete. A new smart playlist goes to the folder of the item selected in the sidebar.

### 9.4 From the Library page

- **Drag** rows of the list to a plain playlist in the sidebar or to the page of an open plain playlist. The drag carries the paths of the tracks (MIME type `application/x-tacetos-tracks`, one path relative to the root per line, UTF-8).
- **Right click** gets two entries (this replaces the last line of `library-screens.md` section 5.7): "Add to playlist" (a sub menu: the plain playlists, folders as sub menus, then "New playlist..." that asks a name and adds the rows to it), and "Make a playlist of a folder" (a sub menu: the folders of the first selected track, from its own folder up to its area, each shown by its path relative to the root; the choice creates the playlist of section 6.6 and selects it).

### 9.5 The import

Files or a folder are chosen with the dialog of the system (one entry "Import playlists..." that offers both: "Choose files" and "Choose a folder"). During the import, a progress dialog with Cancel. At the end, a dialog: "%1 playlists imported. %2 tracks found, %3 not in your library." with "Show the missing" when %3 is not 0 (a list: the playlist, then its missing entries as text), and OK. Nothing found to import: "No playlist found there."

### 9.6 In the sync window

The preview (`sync.md` section 9.2) gets one line after the others when some tracks are left out of the iPod playlists: "Playlists: %n tracks are not sent" with Show, which lists each playlist (its iPod name) with its counts per reason ("3 not in your library, 1 not sent, 1 path too long"). The removals of section 7.4 are listed with the others, under their iPod path.

### 9.7 Texts

Every text goes through `tr()`, with its own text for 1 as in `sync.md` section 12 ("1 track", "1 missing").

| Place | Texts |
|---|---|
| Sidebar | Playlists, New playlist, New smart playlist..., New folder, Import playlists..., No playlist yet, Some iPods load only the first 2,000 tracks of a playlist. It is a setting of the iPod., Rename, Delete, Show in the file manager, Edit rules..., New playlist here, New smart playlist here..., New folder here |
| Questions | Delete the playlist "%1"? The tracks stay in your library. / Delete the folder "%1" and its %n playlists? The tracks stay in your library. / Remove %n missing tracks from this playlist? / Delete, Remove, Cancel |
| Page | %1 tracks, %2 / Not in your library / %n missing / Remove missing / Edit rules... / Shuffle again / This smart playlist cannot be read: %1 |
| Editor | New smart playlist, Edit rules, Name, Match, all, any, of these rules:, Add a rule, Limit to, tracks, Order, %n tracks match, Not in your rules, Choose..., Choose a folder inside Music, Podcasts or Audiobooks., Save, Cancel, and the fields, operators and orders of section 9.3 |
| Errors | This name is empty. / This name has a character that is not allowed. / This name starts or ends with a space or a dot. / Another playlist here has this name. / The playlist could not be saved: %1 / The playlist changed on the disk. It was read again. / The system could not move it to the trash. Nothing was deleted. |
| Library | Add to playlist, New playlist..., Make a playlist of a folder |
| Import | Choose files, Choose a folder, Importing playlists... %1 of %2, %1 playlists imported. %2 tracks found, %3 not in your library., Show the missing, No playlist found there. |
| Sync | Playlists: %n tracks are not sent, not in your library, not sent, path too long |

## 10. Journal

Domain `library` (`library.md` section 10), the same rule: no name of a playlist, a folder or a track, only counts and errors.

| Level | Text |
|---|---|
| info | `playlists read: <n> plain, <n> smart, <n> folders, <n> broken` (when the store is read and the counts changed) |
| info | `playlist written: <entries> entries, <missing> missing` |
| error | `playlist write failed: <error text>` |
| warning | `smart playlist broken: <reason>` (the key and the position, never the name) |
| info | `playlists imported: <n> playlists, <found> found, <missing> missing, <empty> empty` |

The sync (domain `sync`) gets one line after its plan: `playlists: <n> sent, <n> unchanged, <n> removed, <missing> missing, <not-sent> not sent, <too-long> too long`, and the refusal `plan refused: playlists-failed`.

## 11. The code

The logic without a screen is a new module `src/playlists/` (library `tacet_playlists`: Qt Core only, linked with `tacet_library` for the cache, the settings and `normalizeName`), namespace `tacetos::playlists`, tests in `tests/playlists/`. The sync links it. The screens are in `app/playlists/` (in `tacetos_ui`), tests in `tests/app/`.

| File | What |
|---|---|
| `src/playlists/playlistconstants.h` | the constants of section 13 |
| `src/playlists/m3u.h` | `readPlaylistFile` (3.1), `writeLibraryPlaylist` (3.2), `writeIpodPlaylist` and `hasAppMark` (7.3) |
| `src/playlists/resolve.h` | `TrackIndex` (built from the cache), `resolveEntry` (section 4) |
| `src/playlists/store.h` | `PlaylistStore`: the tree (5.1), the name checks (5.2), the changes (5.3) |
| `src/playlists/smart.h` | `SmartDefinition`, `parseSmart`, `writeSmart` (6.1), `evaluate` (6.2 to 6.4, pure) |
| `src/playlists/import.h` | `importPlaylists` and `ImportReport` (section 8) |
| `src/playlists/forsync.h` | `ipodPlaylistNames` (7.2), `buildIpodPlaylists` (7.3, pure: the playlists, the tracks, the iPod paths of the sources, the names taken on the iPod), `stagePlaylists` (7.4 step 2) |
| `app/playlists/playlistsection.h` | the section of the sidebar (9.1) |
| `app/playlists/playlistpage.h` | the page (9.2) and its model |
| `app/playlists/ruleseditor.h` | the dialog of 9.3 |
| `app/playlists/importdialog.h` | the import and its report (9.5) |

Changes elsewhere: the column `added` and schema 2 of the cache (`src/library/cache.*`, section 6.5); `placeOfTrack` moves from `app/library/trackmodel.h` to `src/library/` (the rules need it without a screen); the listing of the sync marks app-made playlists and leaves out the library `Playlists/` (`src/sync/listing.*`), the plan removes app-made playlists with the mirror (`src/sync/plan.*`), the sync manager stages the playlists before the plan (`app/sync/syncmanager.*`), the window shows the line of 9.6; the menu of the list (`app/library/librarypage.*`) and the drag (`trackmodel`).

## 12. What the tests need

All on fixtures made in a `QTemporaryDir` (a fake library from `make_fake_library.py`, or a cache written by the test, playlist files written by the test in several forms), the offscreen platform, never `~/Music`, no real iPod (the iPod is a folder).

- **Reading** (3.1): `\n`, `\r\n`, `\r`, a file without a last line end; a byte order mark; valid UTF-8 in `.m3u`; Windows-1252 bytes (`é` as one byte) in `.m3u` and `.m3u8`; comments, `#EXTINF`, empty lines, spaces at the end and at the start.
- **Writing** (3.2, 7.3): the exact bytes of a library playlist (relative paths from `Playlists/` and from a subfolder, a missing entry kept as its text, `#EXTM3U`, last `\n`) and of an iPod playlist (mark, absolute paths); a `.m3u` changed becomes one `.m3u8`.
- **Resolving** (section 4): each step on its own (relative, `..`, absolute inside the root, `/Music/...` of an iPod, a drive letter, `\`, `file://`, a volume prefix and a `<x>` folder that is not one, letter case), the end match at each `k`, two tracks for one end (missing), the other extension (unique and not), an inbox track never found, a track `unreadable` never found; 10 000 tracks resolved under one second (a `QElapsedTimer`, generous on the CI).
- **Store** (5): the tree, hidden files and links left out, the name rules and `taken`, each change of 5.3, a case only rename, a file changed on the disk refused, delete to the trash (`QSKIP` when the test system has no trash).
- **Smart** (6): parse and write (unknown keys kept, each kind of broken file), each field and operator with tracks that have and have not the value, `all` and `any`, no rule, the limit, each order with its ties, `random` stable for one seed and different for another, the folder playlist; `added` in the cache: a new cache gets the modification times, a later file gets the time of the scan, a moved file keeps its `added`, a tag write keeps it.
- **Import** (8): a folder with subfolders, iPod style paths, Windows paths, a name taken, a source left unchanged (same bytes and time), an empty source, Cancel in the middle.
- **Sync** (7): the flat names, the refused characters, a name taken by an iPod playlist without mark, two library playlists with one name; a staged file not rewritten when unchanged (same time) and rewritten when changed; the library side without the library `Playlists/` entries; app-made removed with the mirror and kept without it, an iPod playlist without mark never removed, a file of a subfolder of the iPod `Playlists/` never removed; a track not sent and a path too long left out and counted; a converted name taken from the sources.
- **Screens** (9): the section with folders and counts, the drop of tracks on a playlist and on the page (position), the move of rows, Delete, the refused drops, the right click entries, the editor (Save off for each reason, the count after the delay), the folder sub menu of the list, the import report, the line of the sync preview.
- **Journal** (10): no name of a playlist, a folder, a fixture or a track in any line written by these tests.

## 13. Constants and open points

| Name | Value | Section |
|---|---|---|
| `IPOD_PATH_MAX` | 259 bytes of UTF-8 (the firmware's `MAX_PATH` minus the final zero) | 2, 7.3 |
| `IPOD_PLAYLIST_NAME_MAX` | 200 UTF-16 units, before ` (n)` and `.m3u8` | 7.2 |
| `PLAYLIST_MARK` | `#TACETOS` | 7.3 |
| `PLAYLIST_MARK_BYTES` | 512 | 7.4 |
| `PLAYLIST_LOAD_DEFAULT_OLD` | 2 000 (the default of the older iPods, shown in a tooltip of the count when a playlist has more) | 2 |
| `SMART_LIMIT_MAX` | 32 000 (the largest value of the firmware setting) | 6.1 |
| `SMART_COUNT_DELAY_MS` | 300 | 9.3 |
| Staging folder | `sync/playlists/<serial>/` in the data folder | 7.4 |
| Smart playlist file | `<name>.tacetos-smart` | 6.1 |
| Track drag | MIME type `application/x-tacetos-tracks` | 9.4 |

**Open points:**

- **Changes made on the iPod.** A playlist saved on the iPod over an app playlist loses its mark, is kept, and the app playlist goes to `<name> (2)` at the next sync. Bringing such changes back into the library is for P7.12 (D72) or later.
- **Renames in Rules.** A smart rule on a renamed genre, language or category stops matching (shown in red). Following the rename is for later, if asked.
- **Nested rules.** One level of rules, all or any. Groups of rules ("(A or B) and C") are for later, if asked.
- **Choosing which playlists go.** Every playlist of the library goes to every iPod (`sync.md` section 16).
