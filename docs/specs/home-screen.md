# The home screen

The first screen of the app: the iPods that are plugged in, what state each one is in, and the few things the user can do with them in v0.1 (open, eject, refresh). It sits on top of `device-state.md`: the states, the messages and the operations come from there. This spec only says how they look.

Style: light and sober, in the spirit of a music player of the 2000s, nothing taken from Apple. A light and a dark look, which follow the system.

## 1. The window

```
+--------------------------------------------------------------+
| (mark) TacetOS                                    [ Refresh ] |  header, 56 px
+--------------------------------------------------------------+
|                                                              |
|   +------------------------------------------------------+   |
|   | card of the first iPod                               |   |
|   +------------------------------------------------------+   |
|   +------------------------------------------------------+   |
|   | card of the second iPod                              |   |
|   +------------------------------------------------------+   |
|                                                              |
+--------------------------------------------------------------+
```

- **Header**: 56 px high, the `window` colour, a 1 px `border` line under it. On the left, the mark of the logo (`docs/assets/logo/mark.svg` in light, `mark-white.svg` in dark) 24 px high, 10 px of space, then "TacetOS" in the title style. On the right, the Refresh button (secondary style). Side margins 24 px.
- **Body**: a vertical scroll area, no frame, the `window` colour. The cards are in one column, 12 px apart, with 24 px of margin around them. The column is at most 720 px wide and centred in the window, so the cards do not stretch on a wide screen. The scroll bar shows only when the cards do not fit.
- The window keeps its minimum size of 800 x 560 px. Since v0.4 this screen is the iPods page of the main window, next to the library, and the size of the window is in `library-screens.md` section 2.

## 2. How many iPods

| iPods | What the body shows |
|---|---|
| 0 | The empty state (section 3) |
| 1 | One card, at the top of the column (not centred vertically: the card must not jump when it grows or shrinks) |
| 2 or more | One card per iPod, in the order they were plugged in (the order of the state model), a new one at the bottom |

A card goes away when its entry leaves the state model (the iPod was unplugged and nothing keeps it, `device-state.md` section 1). A `released` iPod keeps its card until the model drops it. There is no animation in v0.1: cards appear and go at once.

## 3. The empty state

```
                         (mark, 64 px)

                      Connect your iPod.
     TacetOS finds it by itself. Nothing on it changes until you ask.
```

Centred in the body, horizontally and vertically: the mark of the logo 64 px high, 20 px of space, the message of `unplugged` (`device-state.md` section 1.4) in the large style, 8 px, then the second line in the secondary style.

On a system where the app does not detect iPods yet (everything but Linux in v0.1), the second line is replaced by "Detection on this system is coming." The Refresh button stays, and does nothing visible. No error is shown.

## 4. The card of an iPod

```
+----------------------------------------------------------+
| [banner: done or failed, only then]                      |
|                                                          |
|  +--------+   iPod Classic 120 GB (late 2008)            |
|  |        |   o Ready.                                   |
|  | drawing|   TacetOS 0.1                                |
|  |        |   119.2 GB, serial 8K8123XXXXX               |
|  +--------+   84.2 GB used of 119.2 GB                   |
|   o o o o     [#######|##|####..............]            |
|               Music 61.0 GB  Photos 1.2 GB               |
|               Other 22.0 GB  Free 35.0 GB                |
|                                                          |
| [Eject] [Health] [Show files] [Uninstall] [Sync]         |
+----------------------------------------------------------+
```

The row of small circles under the drawing is the colour choice, shown only when the colour is not known (section 4.2).

- **Box**: the `card` colour, 1 px `border`, corner radius 12 px, inner margin 20 px. The height follows the content.
- **Drawing** (left): `:/models/<id>.svg` from the model of the iPod, or `generic.svg` when the model is not known for sure (no model, or several candidates). Drawn 112 px high, the width from its own proportions, sharp on high density screens (rendered at the device pixel ratio). 20 px between the drawing and the text. The face and the wheel are drawn in the colour of this iPod (section 4.2); the rest keeps its own colours in both looks: if one does not stand out on the dark card, the fix goes in the drawing. Under the drawing, the colour choice when the colour is not known (section 4.2).
- **Text** (right, top aligned with the drawing), one line each, in this order:
  1. **Name**: the name of detection (`ipodName`, `detection.md` section 8.4: the variant with its release period, "iPod Classic 120 GB (late 2008)", the same name as the `added` line of `tacet-watch`), or the name of the model when there is no variant, or "iPod" when the model is not known. Title style.
  2. **State**: a dot of 8 px, 8 px of space, then the message of the state. Body style. The colour of the dot is in section 5. A long message wraps on several lines; it is never cut. For `ready` the message is only "Ready.": the name is already above, and the format of the disk tells the user nothing. The same line is kept under the banner of `done` and `failed`.
  3. **Firmware**: the firmware line (`detection.md` section 10, `firmwareMessage`). Secondary style. Hidden when there is no line (`unknown`, `detection.md` section 7.6), and hidden while the state is `released`.
  4. **Details**: one line in the secondary style, made of the capacity and the serial number, in that order, separated by ", ": "119.2 GB, serial 8K8123XXXXX". The capacity is the size of the music volume, written as the sizes of the next item, and only when the volume is mounted and its size is known. The serial number is the one of the state model (`install-wizard.md` section 1, the name the app gives the iPod, D45), shown as it is and only when there is one. The text can be selected with the mouse, so the user can copy it. Nothing at all when both are missing (the line is not shown). While the state is `released` only the serial number is shown. The name, the capacity, the firmware line and the serial number are the summary of the iPod.
  5. **Space**: only when the music volume is mounted and its size is known (section 4.3). A label "84.2 GB used of 119.2 GB" in the secondary style, then a bar 6 px high, as wide as the text column, radius 3 px, in several parts, then the legend. Sizes in decimal gigabytes (1 GB = 1 000 000 000 bytes, as on the box of the iPod), one digit after the point, written with the separators of the locale. Hidden while the state is `released`.
- **Released**: after an Eject the volume and the disk are gone, so what detection still reads is poorer than before (the exact variant and the firmware line come from files of the volume). The card keeps the name it showed before the eject, and shows no firmware line and no space (the serial number stays, the capacity goes). The state model keeps for that the last complete (`ready`) iPod of the port while `released` lasts (`device-state.md` section 2.7).
- **Busy**: while the state is `busy`, the space bar and its legend are replaced by a thin indeterminate progress bar (same size, `accent`), and every button of the card is disabled.
- **Buttons**: at the bottom right, 8 px apart, 16 px under the text. Which buttons, in section 6.

### 4.1 The banner

A strip at the very top of the card, inside its box, for `done` and `failed` only: 3 px of colour on the left edge, then the message, on the `window` colour, inner margin 10 px 20 px.

| State | Left edge | Text |
|---|---|---|
| `done` | `accent` | The `done` message of `device-state.md` section 1.4, body style |
| `failed` | `danger` | The message of the error (`device-state.md` section 1.4), body style in `danger` |

`done` goes away on its own (the state model removes it after its delay). `failed` stays until the next action on that iPod (a button of the card, or Refresh). There is no close button in v0.1.

### 4.2 The colour of the drawing

Every drawing of `app/resources/models/` (the ten models and `generic.svg`) has two **named zones**, the elements with the ids `face` (the front of the body) and `wheel` (the wheel and its centre button). The drawing as stored is the neutral one: both zones in a light grey. The app does not draw the file as it is: it reads the text of the SVG, replaces the `fill` of the elements with these two ids, and renders the result. The colours come from the colour entry of the model in `models.toml` (`face` and `wheel`, `#rrggbb`, P7.11a). A zone missing from a drawing is not an error: that part keeps its colour. `generic.svg` is never recoloured.

**Which colour.** The first of these that gives a colour of the model of the iPod:

1. **The user's choice**, kept for this iPod (below), when it is still a colour of the model.
2. **The serial number**: the last three characters of the serial number (`colourFromSerial` of the models library, limited to the model of the iPod). An ending found in one source only (`confirmed` false) is accepted: the colour is only for the eye.
3. **The model has a single colour**: that one.
4. **None**: the neutral drawing, and the choice below.

An iPod with an unknown or ambiguous model has the generic drawing, no colour and no choice.

**The choice.** A row of circles under the drawing, one per colour of the model, in the order of `models.toml`, shown while the colour comes from rule 4 or from rule 1, so a wrong guess can be changed, and hidden when it comes from rule 2 or 3. Each circle is 16 px wide, filled with the `face` colour of the colour, with a 1 px `border` edge, 8 px apart, 8 px under the drawing, in rows that wrap at the width of the drawing (at least 112 px). The circle of the colour in use has a 2 px `accent` ring. A click chooses the colour; a click on the circle of the colour in use gives it up (back to the neutral drawing). Each circle has the name of its colour (`name` in `models.toml`) as tooltip and as accessible name, and can be reached with Tab and pressed with Space.

**What is kept.** The choice is kept per iPod in the settings of the app (`QSettings`), group `card/<serial>` (the serial made safe for a file name, as in `sync.md` section 9.4), key `colour`, the key of the colour in `models.toml`. A choice given up removes the key. An iPod with no serial keeps nothing: the choice lasts until the card goes away. The choice is read again each time the card is built, and when it is written, the drawing changes at once.

### 4.3 The space by type

The bar has four parts, from left to right, with a 1 px gap in the `card` colour between two parts: **Music**, **Photos**, **Other**, then the free part in `border` (the track).

| Part | What it counts | Colour |
|---|---|---|
| Music | Every file inside `Music/`, `Podcasts/`, `Audiobooks/` and `Playlists/` at the root of the volume, whatever the extension (a cover picture in an album folder is music) | `accent` |
| Photos | A file with the extension `jpg`, `jpeg`, `png`, `bmp` or `gif` (without regard to case) anywhere else on the volume, except in the firmware folder and in `iPod_Control/` | `space-photos` |
| Other | The rest of the used space: the firmware folder, `iPod_Control/`, every other file, and what the file system itself uses | `space-other` |
| Free | The free space the volume reports | `border` |

- **Folder names** are found without regard to letter case, as for the areas of `sync.md` section 2.3. The firmware folder is the one of detection (`models.toml`, then the default one).
- **Used and free** come from the volume (`QStorageInfo`: total, and available as the system tells it). **Music** and **Photos** are sums of file sizes. **Other** is what is left of the used space: `max(0, used - music - photos)`. It therefore also holds the space lost to the size of the clusters, and the four parts always add up to the capacity. If music and photos together are bigger than the used space (a file system that counts clusters in a way that makes it so), Photos is reduced first, then Music, to fit.
- **Walking the volume** is done in the background, never on the thread of the screen. A symbolic link is not followed. A folder that cannot be read counts as nothing and is not an error. The walk stops when the iPod goes away, and its result is thrown away.
- **While the walk runs**, the bar has two parts, used in `accent` and free in `border`, and the legend shows only "Free" and "Used". When the walk ends, the parts take their place at once, without animation.
- **When it runs**: when the card first reaches `ready` with its volume mounted, on Refresh, and when an operation that writes on the volume ends (a sync, a file operation of the file browser). The last result is kept while a new walk runs. The result is kept in memory only.
- **The legend** is under the bar, in the secondary style, one entry per part, each with a 8 px dot in the colour of the part, then the name and the size: "Music 61.0 GB", "Photos 1.2 GB", "Other 22.0 GB", "Free 35.0 GB". The entries wrap on several lines, 16 px apart. An entry of 0 bytes is still shown ("Photos 0.0 GB"), so the legend always has four entries. The colours are never the only clue: the name is always written.
- **Accessibility**: the label and the legend are text, so a screen reader reads them. The bar itself is hidden from it.

## 5. The dot of the state

| Displayed state | Dot |
|---|---|
| `ready`, `done` | `accent` |
| `reading`, `not-mounted`, `dfu`, `rebooting`, `busy`, `released` | `text-secondary` |
| `attention`, `failed` | `danger` |

## 6. Buttons

What a state offers comes from `device-state.md` section 2.3. On the card, it becomes:

| Displayed state | Buttons, from left to right (the last one is the main one) |
|---|---|
| `ready` | Eject (secondary), Show files (main), plus the buttons of the specs below |
| `not-mounted`, on Linux | Eject (secondary), Open (main) |
| `attention` with `mac-format` | Eject (secondary), Open read only (main) |
| `failed` | The buttons of the state underneath, as if there were no failure |
| any other | none |

- **The order of every button of the card** (D80). The specs that add buttons (`health.md`, `install-screens.md`, `update-channel.md`, `sync.md`) fix which ones are shown and when; the place of each in the row is this one, from left to right, and the last one shown is the main one:

| Place | Button | Added by |
|---|---|---|
| 1 | Eject | this spec |
| 2 | Health | `health.md` section 9 |
| 3 | Show files (see below) | this spec |
| 4 | Uninstall | `install-screens.md` section 1.1 |
| 5 | Sync | `sync.md` section 10 |
| 6 | Install TacetOS, Update or Resume (one of them at most) | `install-screens.md` section 1.1, `update-channel.md` section 8 |

  Open and Open read only (a volume that is not mounted) take place 3. The main button is the last one shown: Resume, Update or Install TacetOS when there is one, else Sync, else Show files (or Open, or Open read only).
- **Show files** on `ready` opens the mount point in the file manager of the system. It is not an operation: nothing changes on the card. When the file browser of the app exists (`ipod-files.md`), the button becomes **Files** and opens it, and "Show in your file manager" goes to a small menu button "More", right after Eject, which holds that one item. Until then the button is Show files and there is no menu.
- **Open** on `not-mounted` starts the `mount` operation. When it ends in `done`, the app opens the mount point, as if the user had pressed Show files on `ready`. When it fails, nothing is opened.
- **Open read only** starts `mount-ro`, then opens the mount point the same way.
- **Eject** starts the `eject` operation.
- **Refresh** (header) asks the state model to read everything again (`detection.md` section 9.5). It is always enabled.
- `unmount` has no button in v0.1: Eject covers what a user needs. It stays in the library for later screens.

A button that starts an operation passes through the state model, which refuses a second operation on the same iPod (`device-state.md` section 2.4); the screen does not need to check it again, but disables the buttons as soon as the card is `busy`.

## 7. Colours

Two palettes, light and dark, built from the colours of the logo. They are the only colours of the app: no colour is written anywhere else in the code.

| Role | Light | Dark | Used for |
|---|---|---|---|
| `window` | `#F6F5F2` | `#1C1F24` | Background of the window, the header, the banner |
| `card` | `#FFFFFF` | `#262A31` | Background of a card |
| `text` | `#1C1F24` | `#F6F5F2` | Main text |
| `text-secondary` | `#5C6068` | `#A9ADB4` | Second lines, firmware, space label, grey dot |
| `border` | `#E3E1DC` | `#353A42` | Lines, card edges, track of the space bar |
| `accent` | `#FF5A4E` | `#FF5A4E` | The dot of `ready` and `done`, the used space, the progress bar, the focus ring. **Never for text** (3.1:1 on white) |
| `danger` | `#C2362B` | `#FF7A70` | Text and dot of a failure or an attention state |
| `space-photos` | `#2F7D8C` | `#4FA3B3` | The Photos part of the space bar and its legend dot |
| `space-other` | `#8A8E96` | `#7A7F88` | The Other part of the space bar and its legend dot |
| `button` | `#1C1F24` | `#F6F5F2` | Background of the main button |
| `button-text` | `#F6F5F2` | `#1C1F24` | Text of the main button |
| `button-hover` | `#33373E` | `#E3E1DC` | Background of the main button under the mouse |

The secondary button has no fill: a 1 px `border` edge, `text` for its text, and the `window` colour as fill under the mouse.

Every pair of text and background below must have a contrast ratio of at least 4.5:1 (WCAG 2.1 formula). The values above give:

| Text | Background | Light | Dark |
|---|---|---|---|
| `text` | `window` | 15.2 | 15.2 |
| `text` | `card` | 16.5 | 13.2 |
| `text-secondary` | `window` | 5.8 | 7.3 |
| `text-secondary` | `card` | 6.3 | 6.4 |
| `danger` | `window` | 5.0 | 6.5 |
| `danger` | `card` | 5.5 | 5.7 |
| `button-text` | `button` | 15.2 | 15.2 |
| `button-text` | `button-hover` | 11.0 | 12.6 |

The three coloured parts of the space bar (`accent`, `space-photos`, `space-other`) must reach 3:1 against `card` (WCAG 2.1, non-text contrast): `accent` gives 3.1 in light and 4.7 in dark, `space-photos` 4.7 and 5.0, `space-other` 3.3 and 3.6. The parts are told apart by the 1 px gap and by the names in the legend, never by colour alone, so the free part (the `border` track) has no ratio to reach.

A disabled button keeps its shape, with its text in `text-secondary` and no fill (WCAG does not ask a contrast for disabled controls).

### 7.1 Following the system

The app reads the colour scheme of the system (`QStyleHints::colorScheme`) at start and follows its changes while it runs (`colorSchemeChanged`), without a restart. When the system says nothing (unknown), the light palette is used. There is no setting in the app in v0.1.

## 8. Type

- **Font**: Adwaita Sans, the font of the logo (SIL Open Font License 1.1). It is not stored in the repository: the build takes the file from the system when it is installed (`AdwaitaSans-Regular.ttf`), or downloads a fixed version with a checked hash when asked to (the CI does). When the file is not there, the app uses the font of the system, with no error and no warning to the user.
- **Sizes** (pixels, so that they do not depend on the point size of the system):

| Style | Size | Weight | Colour |
|---|---|---|---|
| Large (empty state) | 22 px | 600 | `text` |
| Title (name of the iPod, "TacetOS" in the header) | 17 px | 600 | `text` |
| Body (state, banner, buttons) | 14 px | 400 (buttons 500) | `text` |
| Secondary | 13 px | 400 | `text-secondary` |

## 9. Keyboard and screen readers

- Tab goes through the buttons: Refresh, then each card from top to bottom, and in a card from left to right. The focus is shown by a 2 px `accent` ring around the button.
- Each card has an accessible name: the name of the iPod, then the message of the state. Each button has an accessible name that includes the iPod when several are plugged in ("Eject iPod Classic 120 GB").

## 10. Texts

Every text of this screen goes through the translation of the app, in the context `home`. New texts of this spec (the others come from `detection.md` section 10 and `device-state.md` section 1.4):

| Where | Text |
|---|---|
| Empty state, second line | TacetOS finds it by itself. Nothing on it changes until you ask. |
| Empty state, other systems | Detection on this system is coming. |
| Buttons | Refresh, Show files, Open, Open read only, Eject |
| Details line | %1, serial %2 (the capacity and the serial number, or one of them alone) |
| Space label | %1 GB used of %2 GB |
| Space legend | Music %1 GB, Photos %1 GB, Other %1 GB, Free %1 GB; while the walk runs: Used %1 GB, Free %1 GB |
| Colour choice | The name of each colour as in `models.toml` (tooltip and accessible name) |
| Unknown model | iPod |
| State line of `ready` | Ready. |

## 11. What the tests need

All without a real iPod, with the offscreen platform, and with states written by hand.

### 11.1 Style
- Both palettes apply, and switching the scheme while the app runs changes the colours of the window.
- Every pair of section 7 reaches 4.5:1, computed in the test from the values of the palette, not copied from this spec.
- Without the font file, the app starts and uses another font.

### 11.2 Card and screen
- One case per displayed state: the message, the dot colour, which buttons are visible and enabled (section 6), the banner for `done` and `failed` only.
- `busy`: every button disabled, the progress bar shown, the space bar hidden.
- Space: shown only with a mounted volume of known size; the label for a known size (for example 84 200 000 000 of 119 200 000 000 bytes).
- Details line: capacity and serial together, each alone, none (the line is not shown), and `released` (the serial only).
- Space by type (section 4.3), on a folder made by the test: one file in each of `Music/`, `Podcasts/`, `Audiobooks/`, `Playlists/`; images in the root, in a folder of the root, in an album folder of `Music/` (counted as music) and in the firmware folder and in `iPod_Control/` (counted as other); `music/` in lower case; mixed case extensions (`.JPG`); a folder that cannot be read (`QSKIP` on Windows); a symbolic link not followed (`QSKIP` on Windows); `Other` is the rest, never negative; music and photos bigger than the used space are cut to fit, Photos first; the four parts add up to the capacity; a walk that is stopped gives nothing. The bar is two parts while the walk runs, then four; the legend has four entries even at 0 bytes.
- Colour (section 4.2), with a model of `models.toml` and a fake serial: the colour from the ending of the serial; the choice beats the serial; a choice for a colour the model does not have is ignored; a model with a single colour has no choice; no serial and no choice gives the neutral drawing and the row of circles; the row is hidden when the colour comes from the serial; a click on the circle in use gives it up; the choice is kept per serial (a second card with another serial is not changed) and an iPod with no serial keeps nothing; `generic.svg` is never recoloured and has no circles.
- Drawings: every drawing has the ids `face` and `wheel` (a check in `tst_drawings`); recolouring changes the pixels of the zones and no others; the same text in gives the same image out.
- Buttons (section 6): the order of the six places on a card that shows all of them; the main one is the last shown.
- The name is the full name of the variant with its release period; `ready` says "Ready." (also under the banner of `done`); `released` keeps the name from before the eject and shows no firmware line and no space.
- Another model gives another drawing; an unknown or ambiguous model gives `generic.svg`.
- 0, 1 and 3 iPods: the empty state, one card, three cards in the order of the model.

### 11.3 Wiring
- With a fake source and a fake clock, an iPod that appears is on the screen within the same simulated second, and its card goes away when it is unplugged.
- Eject on a fake iPod: `busy`, then `released`, then the card goes away.

## 12. Later

- Choosing the model when several share a connection (`ambiguous`): v0.1 shows the message and the generic drawing, no choice.
- Progress of the write operations (backup, install), with their own steps.
- A setting to force light or dark.
- Screenshots of both looks for the README.
- Counting the photos of the firmware itself, a separate part for the firmware folder, and a part for the files the app wrote (sync journal, cache): not in v0.4.
- The file browser button (Files) and the menu More: `ipod-files.md`.
