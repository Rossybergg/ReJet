ReJet {version}
Jet Set Radio Future on Windows, from your own disc.

Not affiliated with Sega, Smilebit or Microsoft. No game data is included: you need your own
disc image of the European (PAL) or North American (NTSC-U) Xbox release of Jet Set Radio Future.

ReJet's code is free software under the GNU General Public License v3.0 (see LICENSE.txt), with the additional
terms in ADDITIONAL-TERMS.txt. ReJet's original artwork and designs (HUD art, icons, logo, the HUD and menu
designs) are not open source: see ASSETS-LICENSE.txt. It reads controllers other than Xbox ones with SDL 3
(SDL3.dll, zlib licence: see SDL-LICENSE.txt). Its menu and HUD use the Barlow font, under the SIL Open
Font License 1.1 (see FONT-LICENSE.txt).


FIRST START

1. Unzip this folder anywhere you can write to (for example Documents\ReJet).
2. Run ReJet.exe.
3. Choose your disc image (.iso) or a folder you already extracted it to. ReJet checks it is
   a supported release (PAL or NTSC-U) and copies the game files (about 2.5 GB) into
   %LOCALAPPDATA%\rejet\Game, next to your saves. Newer versions of ReJet find them there.
4. The game starts, full screen at your screen's resolution with ReJet's improvements on.
   Next time, ReJet.exe starts the game straight away.

Want everything in one folder, to move to another drive or PC? Create an empty file called
portable.txt next to ReJet.exe. Saves, graffiti and game files are then kept in this folder.
Your existing saves and graffiti are copied in the first time; the originals stay.

Updating from an older ReJet? Your settings are kept. To get the new recommended ones, open
the ReJet menu and choose Display > Use recommended settings. (Display > Use original
settings gives you the Xbox's look.)


STEAM DECK

1. In Desktop mode, unzip ReJet somewhere with room for the game (the SD card is fine) and
   copy your disc image there too.
2. In Steam: Add a Game > Add a Non-Steam Game > ReJet.exe.
3. Right-click ReJet in your library: Properties > Compatibility > Force the use of a
   specific Steam Play compatibility tool, and pick a Proton version.
4. Start it in Game mode. ReJet spots the Deck and uses settings made for its screen.
   Quit with "Quit ReJet" in the ReJet menu (the two buttons either side of the screen,
   together). Steam + X opens the keyboard for bug report notes.


PLAYING

  ReJet menu (pause, settings, bug reports)   F1, or Back on a controller
  Full screen on or off                        Alt + Enter
  Move                                         left stick / W A S D
  Jump                                         A / Space or Z
  Boost, spray                                 B / X
  X / Y                                        X / Y / C / V
  Triggers                                     LT / RT / Q / E
  Start / Back                                 Start / Back / Enter / Backspace

PlayStation, Nintendo and D-Input controllers work too. Change any button or key under
Controls > Change buttons and keys in the ReJet menu.

Your own music: Audio > Open the music folder, put your songs in, then set Music to Custom.
Your own graffiti: Game > Custom graffiti.

Step-by-step guides: https://github.com/Rossybergg/ReJet#guides

Settings (resolution, widescreen, full screen, filtering, volume) are in the ReJet menu and are
remembered between sessions (rejet.ini, next to ReJet.exe). Saves are kept in
%LOCALAPPDATA%\rejet, or in the data folder here with portable.txt.


REPORTING BUGS

This is an alpha: please report what you find.

1. When something goes wrong, open the ReJet menu right there and choose "Report a bug": pick
   what went wrong and type a short note. ReJet saves a capture of that moment in the
   "captures" folder here. (F11 makes a capture without the menu; F12 takes a screenshot;
   F10 writes a marker in the log.)
2. Send the capture folder (zipped) and loader.log from this folder. If the game crashed,
   loader.log is enough. Older logs are in the "logs" folder.

Every log and capture says which ReJet version made it; the version is also shown in the
ReJet menu (bottom right).
