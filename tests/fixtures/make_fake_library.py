#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 vadmyro
"""Generate the fake music library used by the sync and library tests.

Usage: make_fake_library.py [--set reference|extra] OUTPUT_DIR

The reference set (the default) writes 30 tiny audio files (half a second of silence or a quiet beep, never
real music) with invented artists and fake tags, then a `manifest.tsv` that
lists every file with the tags it was given. The names, folders and tags are
fixed, so two runs give the same tree. The audio bytes depend on the encoder
version, so tests must compare names and tags, not file hashes.

It covers what the sync code has to survive: "feat." in the title or in the
artist, accents and other non-ASCII letters, mp3 / flac / m4a / ogg, several
discs, a compilation, and files with no artist (or no tags at all).

The extra set writes the files the tests of the library module need: ogg,
opus and oga tags, an m4b audiobook, Grouping in each format, embedded cover
art (32 by 32 squares of one colour), values on two lines, track and disc
numbers with a total, and for the walk a broken file, a hidden file, a folder
named like a track and two files that are not tracks. Its manifest has two
more columns, `grouping` and `art` (`jpeg`, `png` or `none`), lists the files
that are not audio with the format `none`, and writes a line break inside a
value as `\n`.

Needs ffmpeg with libmp3lame, flac, aac and libvorbis, plus libopus, mjpeg and
png for the extra set. Nothing else.
"""

import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

DURATION = "0.5"
SAMPLE_RATE = "22050"

# Tag names understood by ffmpeg's -metadata, in the order of the manifest.
TAG_ORDER = ("title", "artist", "album_artist", "album", "track", "disc",
             "date", "genre", "compilation")

# Per format: file extension and the encoder options.
FORMATS = {
    "mp3": (".mp3", ["-c:a", "libmp3lame", "-b:a", "48k",
                     "-id3v2_version", "3", "-write_id3v1", "0"]),
    "flac": (".flac", ["-c:a", "flac"]),
    "m4a": (".m4a", ["-c:a", "aac", "-b:a", "48k"]),
    "ogg": (".ogg", ["-c:a", "libvorbis", "-q:a", "0"]),
    # Only in the extra set. Opus has no 22050 Hz mode.
    "oga": (".oga", ["-c:a", "libvorbis", "-q:a", "0"]),
    "opus": (".opus", ["-c:a", "libopus", "-b:a", "32k", "-ar", "48000"]),
    "m4b": (".m4b", ["-c:a", "aac", "-b:a", "48k"]),
}


def t(path, fmt, sound, **tags):
    return {"path": path, "fmt": fmt, "sound": sound, "tags": tags}


# (relative path without extension, format, "silence" or "beep", tags)
LIBRARY = [
    # Plain album, mp3, accents in artist, album and titles.
    t("Clara Vendôme/Éclats d'hiver/01 Neige", "mp3", "beep",
      title="Neige", artist="Clara Vendôme", album_artist="Clara Vendôme",
      album="Éclats d'hiver", track="1/4", date="2019", genre="Folk"),
    t("Clara Vendôme/Éclats d'hiver/02 Été indien", "mp3", "silence",
      title="Été indien", artist="Clara Vendôme", album_artist="Clara Vendôme",
      album="Éclats d'hiver", track="2/4", date="2019", genre="Folk"),
    t("Clara Vendôme/Éclats d'hiver/03 Où va le vent", "mp3", "beep",
      title="Où va le vent", artist="Clara Vendôme",
      album_artist="Clara Vendôme", album="Éclats d'hiver", track="3/4",
      date="2019", genre="Folk"),
    t("Clara Vendôme/Éclats d'hiver/04 Cœur de glace", "mp3", "silence",
      title="Cœur de glace", artist="Clara Vendôme",
      album_artist="Clara Vendôme", album="Éclats d'hiver", track="4/4",
      date="2019", genre="Folk"),

    # flac, tilde and cedilla.
    t("Los Hermanos Ñandú/Bailongo/01 Mañana", "flac", "beep",
      title="Mañana", artist="Los Hermanos Ñandú",
      album_artist="Los Hermanos Ñandú", album="Bailongo", track="1",
      date="2021", genre="Latin"),
    t("Los Hermanos Ñandú/Bailongo/02 Corazón", "flac", "silence",
      title="Corazón", artist="Los Hermanos Ñandú",
      album_artist="Los Hermanos Ñandú", album="Bailongo", track="2",
      date="2021", genre="Latin"),
    t("Los Hermanos Ñandú/Bailongo/03 Façade", "flac", "beep",
      title="Façade", artist="Los Hermanos Ñandú",
      album_artist="Los Hermanos Ñandú", album="Bailongo", track="3",
      date="2021", genre="Latin"),

    # ogg, Nordic letters.
    t("Björn Åkesson/Skymning/01 Älvdans", "ogg", "silence",
      title="Älvdans", artist="Björn Åkesson", album_artist="Björn Åkesson",
      album="Skymning", track="1", date="2017", genre="Ambient"),
    t("Björn Åkesson/Skymning/02 Höstljus", "ogg", "beep",
      title="Höstljus", artist="Björn Åkesson", album_artist="Björn Åkesson",
      album="Skymning", track="2", date="2017", genre="Ambient"),
    t("Björn Åkesson/Skymning/03 Ørsted", "ogg", "silence",
      title="Ørsted", artist="Björn Åkesson", album_artist="Björn Åkesson",
      album="Skymning", track="3", date="2017", genre="Ambient"),

    # m4a, Turkish letters.
    t("Mina Çelik/Işık/01 Gözyaşı", "m4a", "beep",
      title="Gözyaşı", artist="Mina Çelik", album_artist="Mina Çelik",
      album="Işık", track="1", date="2022", genre="Pop"),
    t("Mina Çelik/Işık/02 Şafak", "m4a", "silence",
      title="Şafak", artist="Mina Çelik", album_artist="Mina Çelik",
      album="Işık", track="2", date="2022", genre="Pop"),
    t("Mina Çelik/Işık/03 İstanbul", "m4a", "beep",
      title="İstanbul", artist="Mina Çelik", album_artist="Mina Çelik",
      album="Işık", track="3", date="2022", genre="Pop"),

    # Guests, written five different ways. The album artist stays "Nova Kell".
    t("Nova Kell/Orbits/01 Launch (feat. Ida Rowe)", "mp3", "beep",
      title="Launch (feat. Ida Rowe)", artist="Nova Kell",
      album_artist="Nova Kell", album="Orbits", track="1", date="2023",
      genre="Electronic"),
    t("Nova Kell/Orbits/02 Drift", "flac", "silence",
      title="Drift", artist="Nova Kell feat. Ida Rowe",
      album_artist="Nova Kell", album="Orbits", track="2", date="2023",
      genre="Electronic"),
    t("Nova Kell/Orbits/03 Perigee [ft. Tomás Ibarra]", "m4a", "beep",
      title="Perigee [ft. Tomás Ibarra]", artist="Nova Kell",
      album_artist="Nova Kell", album="Orbits", track="3", date="2023",
      genre="Electronic"),
    t("Nova Kell/Orbits/04 Apogee", "ogg", "silence",
      title="Apogee", artist="Nova Kell featuring Ida Rowe & Tomás Ibarra",
      album_artist="Nova Kell", album="Orbits", track="4", date="2023",
      genre="Electronic"),
    t("Nova Kell/Orbits/05 Re-entry", "mp3", "beep",
      title="Re-entry", artist="Nova Kell & Ida Rowe",
      album_artist="Nova Kell", album="Orbits", track="5", date="2023",
      genre="Electronic"),

    # Two discs, plus a name that differs only by case from "Nova Kell". The case
    # difference is in the tags only: two folders that differ only by case would
    # be one folder on Windows and macOS.
    t("nova kell remixes/Orbits Remixed/1-01 Launch (Ida Rowe Remix)", "flac", "beep",
      title="Launch (Ida Rowe Remix)", artist="nova kell",
      album_artist="nova kell", album="Orbits Remixed", track="1", disc="1/2",
      date="2024", genre="Electronic"),
    t("nova kell remixes/Orbits Remixed/2-01 Drift (Night Version)", "flac", "silence",
      title="Drift (Night Version)", artist="nova kell",
      album_artist="nova kell", album="Orbits Remixed", track="1", disc="2/2",
      date="2024", genre="Electronic"),

    # Compilation: one album, four artists, four formats.
    t("Various Artists/Test Card Vol. 1/01 Opening", "mp3", "beep",
      title="Opening", artist="The Quiet Rooms",
      album_artist="Various Artists", album="Test Card Vol. 1", track="1",
      date="2020", genre="Indie", compilation="1"),
    t("Various Artists/Test Card Vol. 1/02 Interlude", "flac", "silence",
      title="Interlude", artist="Zoë & Les Pianos",
      album_artist="Various Artists", album="Test Card Vol. 1", track="2",
      date="2020", genre="Indie", compilation="1"),
    t("Various Artists/Test Card Vol. 1/03 Gold Hour", "m4a", "beep",
      title="Gold Hour", artist="Dario Fontaine feat. Mirela",
      album_artist="Various Artists", album="Test Card Vol. 1", track="3",
      date="2020", genre="Indie", compilation="1"),
    t("Various Artists/Test Card Vol. 1/04 Closing", "ogg", "silence",
      title="Closing", artist="Ünal Demir", album_artist="Various Artists",
      album="Test Card Vol. 1", track="4", date="2020", genre="Indie",
      compilation="1"),

    # Awkward characters: a slash in the artist, a very long title.
    t("Pilot-Copilot/Black Box/01 Mayday", "mp3", "beep",
      title="Mayday", artist="Pilot/Copilot", album_artist="Pilot/Copilot",
      album="Black Box", track="1", date="2018", genre="Rock"),
    t("Pilot-Copilot/Black Box/02 " + "A very long title " * 5 + "end", "ogg",
      "silence",
      title="A very long title " * 5 + "end", artist="Pilot/Copilot",
      album_artist="Pilot/Copilot", album="Black Box", track="2",
      date="2018", genre="Rock"),

    # Unknown artist: no artist tag at all, in each format.
    t("_unknown/Field Recording 1", "mp3", "silence",
      title="Field Recording 1", album="Loose Files", track="1"),
    t("_unknown/Field Recording 2", "flac", "beep",
      title="Field Recording 2", album="Loose Files", track="2"),
    t("_unknown/Field Recording 3", "m4a", "silence",
      title="Field Recording 3", album="Loose Files", track="3"),

    # No tags whatsoever: the file name is all there is.
    t("_unknown/untagged", "ogg", "beep"),
]

assert len(LIBRARY) == 30, len(LIBRARY)
assert len({e["path"] + FORMATS[e["fmt"]][0] for e in LIBRARY}) == 30


def x(path, fmt, sound, grouping="", art="none", **tags):
    entry = t(path, fmt, sound, **tags)
    entry.update(grouping=grouping, art=art)
    return entry


def text(path, content):
    """A file of the extra set that is not a track."""
    return {"path": path, "fmt": "none", "sound": "none", "tags": {},
            "grouping": "", "art": "", "content": content}


# The extra set: one entry per line of the table of the library spec,
# section 12. Paths here keep their extension.
EXTRA = [
    x("Ogg Tags/Streams/01 Vorbis", "ogg", "beep", grouping="Chill; Night",
      title="Vorbis Stream", artist="Lior Venn", album_artist="Lior Venn",
      album="Ogg Tags", track="1/3", disc="1/1"),
    x("Ogg Tags/Streams/02 Opus", "opus", "silence", grouping="Chill; Night",
      title="Opus Stream", artist="Lior Venn", album_artist="Lior Venn",
      album="Ogg Tags", track="2/3", disc="1/1"),
    x("Ogg Tags/Streams/03 Oga", "oga", "beep", grouping="Chill; Night",
      title="Oga Stream", artist="Lior Venn", album_artist="Lior Venn",
      album="Ogg Tags", track="3/3", disc="1/1"),
    x("Book/Ada Quill - Quiet Hours", "m4b", "silence",
      title="Quiet Hours", artist="Ada Quill", album_artist="Ada Quill",
      album="Quiet Hours", track="1"),
    x("Grouping/one", "mp3", "beep", grouping="Workout",
      title="One", artist="Pell Marsh", album="Grouping"),
    x("Grouping/two", "m4a", "silence", grouping="Party; Summer",
      title="Two", artist="Pell Marsh", album="Grouping"),
    x("Grouping/three", "flac", "beep", grouping="Chill; Night ;  ; chill",
      title="Three", artist="Pell Marsh", album="Grouping"),
    x("Art/front", "mp3", "silence", art="jpeg",
      title="Front Mp3", artist="Ines Calder", album="Covers"),
    x("Art/front", "flac", "beep", art="png",
      title="Front Flac", artist="Ines Calder", album="Covers"),
    x("Art/front", "m4a", "silence", art="jpeg",
      title="Front M4a", artist="Ines Calder", album="Covers"),
    x("Lines/two lines", "flac", "beep",
      title="First Line\nSecond Line", artist="Odo Fenn\nAnd Friends",
      album="Lines"),
    x("Numbers/numbers", "mp3", "silence",
      title="Numbers", artist="Pell Marsh", album="Numbers",
      track="3/12", disc="2/2"),
    text("Broken/not audio.flac",
         ("This is a text file with an audio name. " * 13)[:511] + "\n"),
    x("Walk/.hidden", "mp3", "beep", title="Hidden", artist="Pell Marsh"),
    x("Walk/dir.mp3/inside", "mp3", "silence",
      title="Inside", artist="Pell Marsh"),
    text("Walk/x.mp3.part", "Half of a download.\n"),
    text("Walk/notes.txt", "Notes that are not a track.\n"),
]

assert len(EXTRA) == 17, len(EXTRA)  # 16 lines, the last one has two files

# One colour per picture, so that two covers are never the same bytes.
ART_COLOURS = {"Art/front.mp3": "0xC0392B", "Art/front.flac": "0x2E86C1",
               "Art/front.m4a": "0x28B463"}


def entry_path(entry):
    if entry["fmt"] == "none":
        return Path(entry["path"])
    return Path(entry["path"] + FORMATS[entry["fmt"]][0])


def make_picture(path, colour):
    subprocess.run(
        ["ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error", "-y",
         "-f", "lavfi", "-i", f"color=c={colour}:s=32x32", "-frames:v", "1",
         "-fflags", "+bitexact", "-flags:v", "+bitexact", str(path)],
        check=True)


def extra_options(entry, rel, pictures):
    """Return (inputs, options) that add the Grouping and the cover art."""
    inputs, options = [], []
    if entry["grouping"]:
        # ffmpeg writes "grouping" to a TXXX frame in mp3: TIT1 is the frame
        # the firmware and the other players read.
        key = "TIT1" if entry["fmt"] == "mp3" else "grouping"
        options += ["-metadata", f"{key}={entry['grouping']}"]
    if entry["art"] != "none":
        picture = pictures / (rel.as_posix().replace("/", "_") + "." + {
            "jpeg": "jpg", "png": "png"}[entry["art"]])
        make_picture(picture, ART_COLOURS[rel.as_posix()])
        inputs += ["-i", str(picture)]
        options += ["-map", "0:a", "-map", "1:v", "-c:v", "copy",
                    "-disposition:v:0", "attached_pic",
                    "-metadata:s:v", "comment=Cover (front)"]
    return inputs, options


def encode(entry, target, inputs=(), options=()):
    ext, codec_args = FORMATS[entry["fmt"]]
    if entry["sound"] == "beep":
        # A different pitch per file, so a wrong match is easy to hear.
        pitch = 330 + 20 * (hash_index(entry["path"]) % 20)
        source = f"sine=frequency={pitch}:sample_rate={SAMPLE_RATE}"
        gain = ["-af", "volume=0.2"]
    else:
        source = f"anullsrc=r={SAMPLE_RATE}:cl=mono"
        gain = []
    cmd = ["ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error", "-y",
           "-f", "lavfi", "-i", source, *inputs, "-t", DURATION, *gain,
           "-ac", "1",
           "-map_metadata", "-1", "-fflags", "+bitexact",
           "-flags:a", "+bitexact", *codec_args]
    for key in TAG_ORDER:
        if key in entry["tags"]:
            cmd += ["-metadata", f"{key}={entry['tags'][key]}"]
    cmd += [*options, str(target)]
    subprocess.run(cmd, check=True)


def hash_index(text):
    # Not hash(): that changes between runs.
    return sum(ord(c) * (i + 1) for i, c in enumerate(text))


def write_extra(out):
    rows = []
    with tempfile.TemporaryDirectory() as pictures:
        for entry in EXTRA:
            rel = entry_path(entry)
            target = out / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            if entry["fmt"] == "none":
                target.write_bytes(entry["content"].encode("ascii"))
            else:
                inputs, options = extra_options(entry, rel, Path(pictures))
                encode(entry, target, inputs, options)
            values = [entry["tags"].get(k, "") for k in TAG_ORDER]
            rows.append([rel.as_posix(), entry["fmt"], entry["sound"]]
                        + [v.replace("\n", "\\n") for v in values]
                        + [entry["grouping"], entry["art"]])
    return rows, ["grouping", "art"]


def write_reference(out):
    rows = []
    for entry in LIBRARY:
        rel = Path(entry["path"] + FORMATS[entry["fmt"]][0])
        target = out / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        encode(entry, target)
        rows.append([rel.as_posix(), entry["fmt"], entry["sound"]]
                    + [entry["tags"].get(k, "") for k in TAG_ORDER])
    return rows, []


SETS = {"reference": write_reference, "extra": write_extra}


def main(argv):
    args = argv[1:]
    name = "reference"
    if len(args) == 3 and args[0] == "--set":
        name, args = args[1], args[2:]
    if len(args) != 1 or args[0] in ("-h", "--help") or name not in SETS:
        print(__doc__.split("\n\n")[0], file=sys.stderr)
        print("Usage: make_fake_library.py [--set reference|extra] OUTPUT_DIR",
              file=sys.stderr)
        return 2
    if shutil.which("ffmpeg") is None:
        print("make_fake_library.py: ffmpeg not found", file=sys.stderr)
        return 1
    out = Path(args[0])
    if out.exists() and any(out.iterdir()):
        print(f"make_fake_library.py: {out} is not empty", file=sys.stderr)
        return 1
    out.mkdir(parents=True, exist_ok=True)

    rows, more_columns = SETS[name](out)
    rows.sort()
    header = ["path", "format", "sound", *TAG_ORDER, *more_columns]
    with open(out / "manifest.tsv", "w", encoding="utf-8", newline="\n") as f:
        for row in [header, *rows]:
            f.write("\t".join(row) + "\n")
    print(f"{len(rows)} files written to {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
