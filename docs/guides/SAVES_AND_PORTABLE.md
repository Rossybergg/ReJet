# Updating, saves and portable setup

## Updating ReJet

Download the latest release and copy its files over your old ones. Your saves, achievements and settings are kept.

ReJet doesn't change settings you already have. To get the newest recommended ones, choose **Display > Use recommended settings** after updating.

## Where everything is

| What | Normal setup | Portable setup |
|---|---|---|
| Saves and in-game graffiti designs | `%LOCALAPPDATA%\rejet\hdd` | `data\hdd` |
| Game files (copied from your ISO) | `%LOCALAPPDATA%\rejet\Game` | `Game` |
| Pictures for [custom graffiti](CUSTOM_GRAFFITI.md) | `%LOCALAPPDATA%\rejet\graffiti` | `data\graffiti` |
| [Your own music](CUSTOM_MUSIC.md) | `%LOCALAPPDATA%\rejet\music` | `data\music` |
| Settings and achievements | Next to `ReJet.exe` | Next to `ReJet.exe` |
| [Photos](PHOTO_MODE.md) | `Pictures\ReJet` | `Pictures\ReJet` |

To open a `%LOCALAPPDATA%` folder, paste its path into File Explorer's address bar.

PAL and NTSC-U discs keep separate saves and designs. Achievements are shared.

## Portable setup

Keeps everything in one folder, to put on another drive or move to another PC.

1. Close ReJet.
2. Create an empty file called **`portable.txt`** next to `ReJet.exe`.
3. Start ReJet.

Your existing saves and graffiti are copied in the first time, and the originals stay where they were. Your own music isn't: copy the `music` folder into `data` yourself.

- **To move ReJet,** close it and move the whole folder.
- **Already set up?** Move the `Game` folder from `%LOCALAPPDATA%\rejet` next to `ReJet.exe` too, or leave it where it is if you're staying on this PC.
- **To go back,** delete `portable.txt`. ReJet uses the saves in `%LOCALAPPDATA%\rejet` again. Anything saved while portable stays in the `data` folder.
