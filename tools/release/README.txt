GT Racing: Motor Academy HD - PC port 1.0.3 (Windows, x86)
==========================================================

A static recompilation of the iPad game (free edition, version 1.3.4b) that runs on Windows.

No game files come with this folder: no art, sound, menus or data of the game.  You need your own copy of the
iPad game.


Setting up
----------
1. Copy the contents of the GTRacingFreemiumHD.app folder from your own copy of the iPad game into the empty
   GTRacingFreemiumHD.app folder here (its note, PUT THE GAME HERE.txt, says what goes in).
2. Start gtracing.exe.

Updating from 1.0.x: unpack this zip to a new folder, put the game in it as above, then copy home\, gtracing.ini
and add-on\ over from the old folder.  Saves and settings are unchanged.

The folder then looks like this:
    gtracing.exe
    SDL3.dll
    gtracing.ini
    GTRacingFreemiumHD.app\      (your copy of the game; empty in the zip)
    patch\                       (the PC menus, built at the first start)
    add-on\                      (optional: extra content, see below; empty in the zip)
    home\                        (made at the first start: your save)
    IMPORTANT.TXT                (the link to the notes and downloads)

Each empty folder holds a short note on what goes in it.  The game never reads the notes.


The folders patch\ and add-on\
-------------------------------
Two folders next to gtracing.exe add to the game.  The game runs without them.
    patch\       the PC menus: Options > Display, the keys page in Options > Controls, the Lobbies page and the
                 Exit and Name tiles.  The first start builds them from your copy of the game.  To see the
                 game's own menus, add GT_PC_CONTROLS=0 to gtracing.ini.
    add-on\      extra content, one folder per add-on: more cars (Dodge, Ferrari, Hyundai), the paid edition's
                 extra licence tests and its 44 kHz audio
    add-on\track the Tsukuba Circuit track, made for this port.  The first start downloads it
                 (GTRacing-Tracks-1.0.3.zip from the same release) and checks each file.  Without a connection,
                 unpack that zip into this folder by hand.  GT_ADDON_TRACKS=0 in gtracing.ini hides it.

More notes are at:
    http://tiny.cc/gtracingpc

An add-on is turned off by deleting (or moving out) its folder in add-on\.  A save that holds an add-on car still
loads without that add-on: the car is hidden until the folder is back.


Settings
--------
gtracing.ini holds the settings: the picture (size, screen shape, full screen, anti-aliasing and more) and the
mouse pointer's size.  The defaults: the iPad 3's art, drawn at your monitor's
resolution and shape, full screen, 4x anti-aliasing.  A value the game cannot read as a number takes its
default, and a number outside a setting's range takes the nearest allowed value.

Alt+Enter switches between full screen and a window.  A keyboard, a mouse and gamepads all work.

{PC_MENUS}


Files the game writes
---------------------
home\            your save.  Copy this folder to keep a backup.
gtracing.log     what happened in the last run, for bug reports.
gtracing.dmp     only after a crash, for bug reports.

What the log and the crash dump never hold: the names of your folders, your Windows user name, your PC's name
and your public internet address.  Each is written as a tag (%USERPROFILE%, %EXE%, %USER%, %PC%, %IP%, ...) or
blanked out, so both files are safe to send with a bug report.  To write no log at all, add GT_LOG=0 to
gtracing.ini.

At each start the game asks GitHub for the latest release of this port.  If it is newer, a window shows its
notes with Update Now and Later.  Update Now installs it and starts the game again; your save, settings,
patch\, add-on\ and game folder stay as they are.  Nothing but the port's version number is sent.

Otherwise the game connects to the internet for two things.  Multiplayer (Local, Bluetooth and Online) talks to the
other players' PCs and to your own router to open a port; Online also tells the room server your player name,
the room size and your PC's address and port, so that other players can reach you, and asks two public STUN
servers for your public address.  And the Red Bull leaderboard
asks its server for the best times when you open that page (at most once a minute) and sends it your best
lap: the time, the name you go by and a random player number the game made; never your Windows user name, your
PC's name or your folders.  To keep the leaderboard offline (this PC and the friends you race in multiplayer
only), add this line to gtracing.ini:
    GT_CLOUD_BOARD=0
