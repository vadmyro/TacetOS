# fixtures

Generated test data only: tiny audio files with fake tags. No real music, ever.

**make_fake_library.py**

Writes a fake library of 30 files (half a second of silence or a quiet beep) to an empty folder, plus a `manifest.tsv` with the tags of each file.

```
python3 tests/fixtures/make_fake_library.py /path/to/empty/folder
```

It needs `ffmpeg` with the mp3, flac, aac and vorbis encoders, and nothing else. Artists and albums are invented.

**What it covers**

- mp3, flac, m4a and ogg;
- guests written in five ways ("(feat. X)", "[ft. X]", "feat." and "featuring" in the artist, "&");
- accents and other non-ASCII letters (French, Spanish, Nordic, Turkish);
- two discs, a compilation, a name that differs only by case, a slash in an artist, a very long title;
- no artist tag, and no tags at all.

The names and tags are fixed, so every run gives the same tree. The audio bytes depend on the encoder version: compare names and tags, never hashes.

**The extra set**

`--set extra` writes the 17 files the library tests need (`docs/specs/library.md` section 12) instead of the 30 above, which stay the default:

```
python3 tests/fixtures/make_fake_library.py --set extra /path/to/empty/folder
```

It adds ogg, opus and oga tags, an m4b audiobook, Grouping in mp3 (`TIT1`), m4a and flac, embedded cover art (JPEG and PNG squares of one colour), a title and an artist on two lines, track and disc numbers with a total, and for the walk a broken `.flac` made of text, a hidden file, a folder named `dir.mp3`, `x.mp3.part` and `notes.txt`. Its manifest has two more columns, `grouping` and `art` (`jpeg`, `png` or `none`). The files that are not audio have the format `none`, and a line break inside a value is written `\n`. It also needs the libopus, mjpeg and png encoders of ffmpeg.

**check_extra.py**

The CTest `fixtures_extra`. It writes the extra set twice in a temporary folder and checks that both runs give the same 17 files, listed in the manifest, and the same manifest. It is reported as skipped when ffmpeg is missing.

**record_reference.sh**

Runs the reference script on the fake library and records the result.

```
tests/fixtures/record_reference.sh /path/to/reference-script tests/fixtures
```

It works in a private `HOME` under `$TMPDIR`, so the real music folder is never read. The generated files are dropped in the inbox, `artists.tsv` becomes the artist table, and a plain folder stands in for the device (a fake `findmnt` points to it). It writes two files, compared by name only:

- `reference-device-tree.txt`: every path on the fake device, sorted, folders end with `/`;
- `reference-left-in-inbox.txt`: the files the reference could not place. The ogg files are all here, because the reference never reads their tags, and so are the files with no artist tag.

`artists.tsv` lists the invented artists with a genre and a language. Run the script again only when the generator, the artist table or the library rules change, then review the diff.

**check_reference.py**

The CTest `fixtures_reference`. It replays the generator twice in a temporary folder and checks that both runs write the same 30 files and the same manifest, then that the recorded reference fits the generated library: every file left in the inbox exists in the library, and every other file is on the reference device with the same format. It does not run the reference script, so it needs only python3 and ffmpeg. It is reported as skipped when ffmpeg is missing.

```
python3 tests/fixtures/check_reference.py
```

To compare the result of a sync run with the reference, give it the two files the run produced (same format as the reference files, one path per line):

```
python3 tests/fixtures/check_reference.py --device-tree device-tree.txt --left-in-inbox left-in-inbox.txt
```

It prints the differing lines and exits with 1 when they do not match.

**reference-fixes.tsv**

The differences between the reference and the sort of the library, read by the CTest `library_reference` (`tests/library/tst_library_reference.cpp`). The test sorts the 30 files in a temporary library and compares the tree it gets, and the files left in the inbox, with the two reference files above, after the lines of this file are applied. One difference per line, four fields separated by tabs:

- the list: `device` (the tree of the device) or `inbox` (the files left in the inbox);
- the reference line, empty when TacetOS adds a line;
- the TacetOS line, empty when TacetOS no longer writes the line;
- the quirk of `docs/specs/library-rules.md` section 13 that explains it. The test refuses a quirk that is not marked Fix there.

Today there are two: Q1 (the tags of the ogg files are read, so those files are sorted) and Q8 (a folder that exists with other letter case is reused, so `nova kell` becomes `Nova Kell`). A line that does not fit the reference fails the test, so the file cannot drift. The test is reported as skipped when python3 or ffmpeg is missing.

**health/make_health_fixtures.py**

Writes the health and charge files of the health tests (`docs/specs/health.md` section 10): a Classic with a clean disk, with reallocated sectors, with pending sectors over the limit, an older model with `smart: unsupported`, a flash disk, and two charge files at 100 % and 80 %. The identify and SMART blocks are built from the public layout of section 5.1 with their checksums, and every value in them is invented.

```
python3 tests/fixtures/health/make_health_fixtures.py tests/fixtures/health
```

The CTest `health_fixtures` runs it with `--check` and fails when the files in the tree differ from what it writes.
