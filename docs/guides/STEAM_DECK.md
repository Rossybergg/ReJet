# ReJet on a Steam Deck

## Set it up

1. In **Desktop mode**, download the [ReJet ZIP](https://github.com/Rossybergg/ReJet/releases) and extract it somewhere with about 2.5 GB free for the game. An SD card is fine. Copy your game ISO there too.
2. In Steam, choose **Add a Game > Add a Non-Steam Game** and select `ReJet.exe`.
3. Right-click ReJet in your library and open **Properties > Compatibility**.
4. Tick **Force the use of a specific Steam Play compatibility tool** and choose a Proton version.
5. Go back to **Game mode**, start ReJet and choose your ISO.

ReJet spots the Deck and picks settings aimed at a steady 60 FPS on its own screen.

## Everyday use

- **ReJet menu:** the **View** button, the two overlapping squares to the left of the screen.
- **Quit:** ReJet menu > **Quit ReJet**.
- **On-screen keyboard:** **Steam + X**, for bug report notes.
- **Button pictures** show the Deck's own buttons.

## Performance

**Graphics > Draw distance** matters most:

| Setting | On a Steam Deck |
|---|---|
| **Original** (default) | The best choice for a steady 60 FPS |
| **Nearby** | Can dip to around 45 FPS on quick turns |
| **Far** | Has dropped to 20 to 30 FPS |

## Your own music and graffiti

The folders are easiest to reach with a [portable setup](SAVES_AND_PORTABLE.md#portable-setup): they're then inside the `data` folder next to `ReJet.exe`. Copy files in from Desktop mode.

[Your own music](CUSTOM_MUSIC.md) hasn't been tested on the Deck yet. Use WAV files if others are skipped.

## Library artwork

The repository includes `tools/art/make_steam_art.ps1`, which makes covers and banners on a Windows PC. Apply them with **Manage > Set custom artwork** in Steam.

## Known on the Deck

- A thumbnail on the Garage's Graffiti page may disappear while it's selected, with **Game > Menus** set to Classic.
- Compatibility is checked from time to time, not with every release. If something breaks, [let us know](https://github.com/Rossybergg/ReJet/issues/new/choose) and say which Proton version you use.
