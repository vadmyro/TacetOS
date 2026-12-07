# Specifications

Precise rules the code must follow (library sorting, install flow...), written before the code.

- [detection.md](detection.md): how an iPod is found, which model it is, which volume is its music
- [device-state.md](device-state.md): what the app shows for an iPod, the operations on it, the log
- [home-screen.md](home-screen.md): the first screen of the app, its look in light and dark
- [helper.md](helper.md): the program that does every disk write, its messages, commands and refusals
- [bootloader-legacy.md](bootloader-legacy.md): the bootloader of the older iPods
- [bootloader-classic.md](bootloader-classic.md): the bootloader of the iPod Classic
- [install-wizard.md](install-wizard.md): the steps of an install and an uninstall, the backups, the resume after a cut, the report
- [install-screens.md](install-screens.md): the screens of the wizard: the window, the paths, the checks, the erase, the DFU guide, the report
- [library-rules.md](library-rules.md): how music is sorted and copied
- [library.md](library.md): the library folder, the files and tags read and written, the cache, the scan in the background, the watch on the folder, the settings of the library
- [library-screens.md](library-screens.md): the library in the main window: the sidebar, the list with its search and filters, the cover art, the tag editor, the files left to sort and their place in one click, the editor of the rules
- [sync.md](sync.md): the copy of the library to an iPod: which iPod, the differences, the free space, the copy, the mirror and its preview, the eject, the window and the button of the card, the conversion of what the firmware cannot read and the "save space" option
- [playlists.md](playlists.md): the playlists of the library: the format the firmware reads, reading and writing them, finding their tracks, the import, the smart playlists and their rules, the playlist folders, a playlist that follows a folder, what the sync sends, the screens
- [music-database.md](music-database.md): the database of the firmware's Artists, Albums and Genres menus, built by the app: its files and bytes, the values of a track, the statistics kept from the iPod, how the sync writes it, the reference tool and the same-bytes test
- [import.md](import.md): music from outside: files, folders and zips dropped on the window or put in a watched folder, copied or moved into the library and sorted, the duplicates, the summary; and the lists of tracks to find (Exportify, CSV, text), compared with the library, with a playlist of what is found
- [ipod-files.md](ipod-files.md): the files of an iPod in a window of the app: the tree, the hidden entries and the firmware folder never shown, the names FAT32 refuses, new folder, rename, move, delete, copy from the computer and to it, the space, and the same change offered in the library
- [theme-format.md](theme-format.md): how a theme is written
- [firmware-branding.md](firmware-branding.md): where the firmware base shows its name or logo and how each place is fixed, the plugins kept, the firmware folder of the Classic
- [update-channel.md](update-channel.md): the releases, the index of the packages, the address of the channel, the versions, the download and the update of the firmware from the home screen
- [boot-screen.md](boot-screen.md): the boot logo and how to replace it from the app, the quiet bootloader of the Classic, the language screen of the first start, the install progress on the iPod and in the app
- [health.md](health.md): the health and charge files the firmware writes, the disk and battery verdicts, the history on the computer, the Health window and the line of the card
