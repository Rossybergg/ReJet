# Play your own music

Skate to your own songs, like the original Xbox's custom soundtracks. The DJ still talks over them.

![The Audio page with Music set to Custom](../images/audio-settings.png)

## Step by step

1. Open the ReJet menu (**F1**, or **Back / View** on a controller) and choose **Audio > Open the music folder**.
2. Copy your songs in. Whole album folders are fine.
3. Back in ReJet, set **Audio > Music** to **Custom**.

Your songs now play in place of the game's. Set **Music** back to **Original** whenever you like.

## Settings

| Setting | What it does |
|---|---|
| **Music volume** | How loud the music is, your songs or the game's. Everything else stays as it is |
| **Shuffle** | On: any order. Off: in order of folder and file name |
| **Next song** | Skips to the next one |
| **Now playing pop-up** | Shows the song and artist when a song starts. Works for the game's own songs too |

![The now playing pop-up on 132 FM](../images/now-playing.png)

## Which files work

- **WAV** always works. **MP3, FLAC, M4A and WMA** use the decoders that come with Windows.
- Names in the pop-up come from the file's title and artist tags. Without tags, name the file `Artist - Title`.
- To play an album in order, turn Shuffle off and start file names with the track number (`01 - ...`). The number isn't shown.
- ReJet looks through folders up to four deep and plays up to 4,000 songs.

## Good to know

- ReJet matches your songs to the game's loudness, so quiet and loud files sit at about the same level.
- The title music, stage-clear jingles, game over and the endings stay the game's own.
- Your files are only read, never changed.

## If a song doesn't play

- Try it in Windows Media Player. If it doesn't play there, ReJet can't play it either.
- `loader.log`, next to `ReJet.exe`, lists each song that was `skipped`.
- On Windows "N" editions, install Microsoft's free Media Feature Pack, or use WAV files.
- **On a Steam Deck** your own music hasn't been tested yet. WAV files are the safest choice.

## Where the songs live

`%LOCALAPPDATA%\rejet\music`, or `data\music` beside `ReJet.exe` in a [portable setup](SAVES_AND_PORTABLE.md#portable-setup).
