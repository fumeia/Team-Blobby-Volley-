# Team Blobby Volley

A fork of Blobby Volley 2 1.1 with team games. This repository holds the nightly channel
("Blobby Nightly", version 2.3): the game clients for Linux, Windows, macOS and Android, and the
team server.

Blobby Volley 2 is made by the Blobby Volley 2 developers: http://blobbyvolley.de,
https://github.com/danielknobe/blobbyvolley2, https://sourceforge.net/projects/blobby/.
The original authors are listed in `AUTHORS`, the original README is `README.original.md`.
This fork is not made by them and is not supported by them.

## What the fork adds

- Team games: 1 vs 1, 2 vs 1 and 2 vs 2 online on the team server (main menu, ONLINE GAME), with
  bots for any free seat. Teammates stand on the same side; each team has a limited number of touches
  and in a team of two the same blob may not touch twice in a row, unless the ball came off a wall or the net in between. The serve rotates between
  the blobs of a team. A player who leaves a running game is replaced by a bot.
- Rollback netcode for team games: the client runs a few frames ahead of the server and
  simulates again from every server state, so the own blob reacts at once. Classic 1 vs 1
  online games use client-side prediction instead; both work on the official servers.
- Game rules: court length 600 to 1400 (standard 800, the view zooms out, long courts get a wide
  beach background) and touches per side 1 to 10 or no limit. START in the main menu (and PLAY
  AGAIN after a match) plays with the saved settings and blobs; the cog next to it opens NEXT
  MATCH first, the one screen before a match: a live preview of the match as set up, both
  players with their blobs (and the opponent: PLAYER 2 or a CPU strength), court length,
  touches, points to win (1, 2, 5 to 25; ahead by two, so 1 is the first point and 2 is 2:0 or two ahead after), rule set and dash.
  The ? next to a rule set chooser (here, in GAME RULES and in the classic online lobby), or a click on the rule set's
  name (the arrows step), lists the rule sets: a click on one picks it, and the one under the mouse or selected shows what it does. The exact court length: Options, GAME RULES; also for each new
  room on the team server.
- One room list for every game: ONLINE GAME or LAN GAME, pick a server, then its rooms
  (1 vs 1, 2 vs 1, 2 vs 2). Whoever makes a room sets its court length, touches and dash.
  CLASSIC 1 VS 1 opens the server's classic lobby (standard rules), where older versions play;
  a server without team games opens it directly.
  ADD SERVER enters an address, which is remembered.
- Serve toss: the serving team's first touch only throws the ball up and does not count.
- Dash: a short fast move (also in the air) in the last direction pressed, with a trail, in every
  mode, in local games and rooms on the team server. GAME RULES, NEXT MATCH and the new-room
  screen: DASH OFF (default), BOTH, LEFT or RIGHT side; the cog next to it opens the DASH view:
  DIRECTIONS SIDEWAYS or ALL WAYS (also up with jump, down and diagonally), DASH COOLDOWN SHORT
  (1/3 s, default), LONG (1 s) or ONCE PER BALL (one dash while the ball is on your side, again after it
  has been over the net; none while it is on the other side), and FAST DASH HITS (on by default: a hit during a dash,
  or right after it, sends the ball 1.25 times as fast, the serve too). A dash hit also sends the
  ball halfway towards the dash direction.
- The main menu's title: Team Blobby Volley, in 3D: the original logo's letters as green chrome,
  lit blue from the left and red from the right like the stage, the volleyball as the o of Volley, and
  a burning TEAM over the top of Blobby. TEAM slams in (flash, shockwave, embers), the words shoot in from both sides and
  brake hard, the ball rolling in with its word; then it drifts slowly in space, TEAM beats like the
  VS with embers rising off it, a glint runs over the chrome and lightning crackles over TEAM. Behind it a band of the
  characters' elements, fading out above and below: Blitz's storm, Springer's wind, Normal's gold and
  Koloss's glowing magma seams, each in its own part and surging in turn. Behind the menu the two beaches take turns, the camera
  panning slowly over each, one fading into the other.
- NEXT MATCH (the cog next to START) is the same stage as an online room: you against the opponent
  (PLAYER 2 or a CPU of a strength, on its tag), the characters, the rules in the sky, the countdown.
  PREVIEW shows the match as set up instead, played by CPUs, with all the controls over it
  (in an online room too: every seat played by a bot, only on your screen).
  MODE: 1 VS 1 (the classic game, by its rule set), or a team match on this device, 2 VS 1, 1 VS 2 or 2 VS 2,
  each to its POINTS TO WIN: player 1 and at most PLAYER 2 on one of the other seats, each with its own controls,
  the rest CPUs. START in the main menu and PLAY AGAIN play the mode last chosen.
- Blob characters: for local matches on NEXT MATCH, online on your own seat card in the room (the host: the bots' too); a click on its name picks the next one. NORMAL: no power. SPRINGER: jumps 15 % higher
  and once more in the air by pressing jump again, about three quarters of a jump (on the way up it adds to the jump, up to as high
  as a jump from the top); the air jump gives the dash back (no cooldown left, the ball's dash again once per ball; little use with
  the short cooldown) and ends a running dash, and holding jump after it hovers for a moment, sinking slowly on a cushion of air (rings spreading under its feet, gusts blowing out); runs 10 % faster; a hit in the air while running
  towards the other side is 8 % faster, with a gust of wind (its power key does nothing for now).
  KOLOSS: a quarter bigger (blocks and reaches more), runs 10 % slower; its hits in the air are 10 %
  faster, and a real attack makes the ball heavy: a spike near the net that goes flat or down (at most about 30
  degrees up), or from further back a hard flat drive (at most about 15 degrees up). The next opponent to touch a heavy
  ball keeps part of its speed, so a spike received from above goes out low and a drive pushes the
  receive on, but a receive that touches the ball still goes up and forward. Other hits are normal, and a teammate's touch keeps the ball heavy for the opponents; the faster the heavy ball comes, the harder it pushes. Jumping, running or dashing into a heavy ball still feels the weight: the push into it counts only in part.
  A team's power hits stack: a teammate's power hit (a smash, a koloss's hit in the air, a swift hit) right after one
  hits with both (a koloss's hit in the air then a smash: 1.54 times as fast, and heavy if the koloss's hit was), up to
  1.8 times the normal speed; a plain touch hits as any, and the ball's extra speed is gone. The power key in the air stomps: it dives down, and its landing
  bounces a low ball next to it back up (once per rally); the faster it hits the ground (from higher, or out of a down dash),
  the further the stomp reaches. BLITZ: the power key just before a hit
  sends the ball 1.4 times as fast with one orb circling it; each of its own touches while the smash is there adds an orb,
  up to three (1.55 and 1.7 times as fast; with three the lightning inside it crackles hard), each arriving in a flash; the
  more orbs, the bigger the smash's blast and fire trail, and with three, lightning crackles round the flying ball; a try (used or wasted) is back after 15 seconds or at the next
  serve, whichever comes first, and every touch of the ball takes 2.5 seconds off that wait. It works for the serve too:
  press it just before hitting the hanging ball (too early before the serve costs nothing, try again). The speed and jump
  changes only apply during a rally. CPU players use the powers too. A power hit lands with weight: the game stands
  still for a moment at the contact (hit-stop, as in fighting games), the hit ball shaking in it, then lets go with a
  burst: a smash for 4, 8 or 13 frames by its orbs (the impact frame in negative, the smasher and the ball black in a
  white flash, then the court dark and rattling while the charge gathers in the ball, with three lightning striking it
  from the sky, and the shock waves only bursting out as the ball flies), a swift hit, a spike that makes the ball heavy, a heavy receive and a stomp's lift
  for a few. It is fair to everyone: all players stand still alike, a jump, dash or power pressed in it is not lost but
  done on the first frame after it, and the shaking and flashing all happen in it, so when the ball flies again the
  screen is calm and the ball easy to read. Every power moment has its own sound, heavy rather than arcade: the air
  jump's blast and the hover's air beating under the feet (both only for the springer's own player), the swift hit's
  thwack, the koloss's dive, the stomp's slam with the gravel settling after
  it, a spike's hammer blow and the crush of a heavy receive, the smash armed, fizzling and, for its own player only,
  gaining an orb and coming back; and the smash itself, an energy blast: a snap at the contact, the energy charging
  through the hit-stop in a deep rising roar, the explosion at its release, the ball ripping away and the crackle
  dying off. The sounds are heard where they happen (stereo): a blob's powers at the blob, a hit where the ball is,
  left to right across the court (gently: never only in one ear); "stereo" in the options turns it off. Around it
  what you see: at the palm beach the sea out behind the palms and a gull now and then; at the stadium its crowd,
  murmuring in the menus (the main menu's sound following its camera from one to the other), in a match caught up
  by a long rally or a big moment (a two or three orb smash, a big stomp, a crushing receive, a hard ball
  saved), cheering every point (a long rally's or a big moment's with a roar) and roaring the match won; on the
  lineup's dark stage a deep pulsing drone with electric crackle before the fight, flaring up with START (the
  heartbeat doubling, the energy charging through the countdown into the FIGHT, cut in the rush); "ambience"
  in the options sets its volume (a click steps it down to off and back). Recorded sounds (credits in AUTHORS). Each
  power has its own effects,
  and each character its own look, in any colour, everywhere: SPRINGER wears an athletic headband,
  KOLOSS is cracked at the bottom like stone, BLITZ has electricity flickering inside it.
  Not in the classic 1 vs 1 lobby.
- Online games: the room list shows each room's mode, rules and seats (players in their colours,
  bots dim, free seats empty). NEW ROOM opens a room with your last rules at once; whoever opened it
  is the host. The room is the one setup screen: the teams stand facing each other on a dark stage,
  the first seat of each side in front near the middle, the second further back and further out,
  each blob as it plays (colour, power and its effects), breathing while it waits, with its name and
  power beside it. Free seats are faint blobs with JOIN and ADD BOT; you change your own power by your blob. Players drop in
  with a thud, bots boot up. Each character has its own entrance, when it is picked and when a
  match starts (local matches too), and its own sound: NORMAL pops in with a starburst, SPRINGER
  crouches and shoots up on a jet of air, KOLOSS rises and slams down (shockwave, rubble, the floor
  cracks), BLITZ is struck by lightning; the power's name stamps in. Under a Koloss the floor cracks
  further with every heavy breath, Blitz crackles, Springer bounces on its toes like a boxer, and the two in front crack their
  necks, each in its own time. Each half of the stage
  glows in its team's colour; once the room is full the VS slams in and burns, and the front blobs'
  energies clash between them, each in its own colour, pushing at the other. The host changes mode, court length, touches, points to win and dash right there (a
  new mode keeps the players' seats where it can, bots go first) and starts once every seat is
  taken: 3, 2, 1, BLOB for everyone in the room, the blobs charging up (START again skips it). The lineup turns into a
  scene: black bars slide in, the controls slide out, the camera moves in and the two in front close in
  on each other like a fist, fast at first, then slower and slower until they all but touch, the back
  ones stepping up right behind them; on 1 the back ones leap, slower and slower,
  hanging in the air when BLOB hits: the contact. Then the camera rushes into the clash, the screen
  burns out to white and the match comes out of it. The
  host also picks the bots' characters. FILL WITH BOTS fills the
  rest. If the host leaves, the next player is the host.
- The end of a match (every mode, nightly): the moment the winning point lands, time stops for a hit (a crater of
  sand, rings in the winners' colour, a deep boom), black bars slide in and the camera pushes in on the ball, which
  bounces out in slow motion under a slammed GAME!, burning like the VS. Then time runs again, the camera swings over
  to the winners leaping up while the others sag, and rushes into them, burning out to white. Out of it comes the
  lineup's stage after the fight, lit only in the winners' colours: each winner slams down with its character's burst
  and stands as in the lineup (the Koloss breathing heavily, the floor cracking, the Blitz twitching, the Springer
  hopping like a boxer, necks cracking now and then); the headline (YOU WIN, YOUR TEAM WINS, <NAME> WINS) slams in and
  burns like the VS, the winners power up with it, their auras beating to it, and
  the beaten ones lie knocked flat in the dark behind. A click or Escape cuts the slow motion short;
  OK, PLAY AGAIN, the cog (NEXT MATCH first) and SAVE REPLAY (1 vs 1) come up under them. Its sounds are your
  side's: the touchdown a heavy slam, the energy draining away into a long rumble, GAME! a gong strike under it, each winner slamming
  down, and with the headline a victory or a defeat; under the stage a warm glow when you won (or watched), dark
  and quiet when you lost.
- Points are felt: won for your side, a punchy hit over a heavy thud and a metal ring sounding out deep and bright, a flash and a ring in your colour where the ball
  came down, sparks; lost, the same hit with the ring far lower and dull, a dark ring on the sand, no flash (watching, or
  players on both sides: the scorers' version, softer). The score flashes in the scorers' colour.
- INPUT DELAY in Options (0 to 3 frames, default 1, online team games): your own blob reacts that many
  frames (13 ms each) later, and the other players and the ball need that much less prediction,
  so they are drawn more accurately (80 ms ping, 2 vs 2: the ball 30 % closer to its true place
  with 1 frame, half as far off with 2).
- Spectators: join a running team game as a viewer.
- Join a running game: PLAY on a running room that has bots lets you take a bot's place (with that
  seat's score and blob). A player who leaves or loses the connection is replaced by a bot named
  after them; REJOIN (or RECONNECT after a lost connection) takes the seat back. A game whose
  last player lost the connection waits up to 2 minutes for someone to take a seat.
- Chat in team games: Enter opens the line, Tab switches between all and team.
- Play again: the end screen of a team game opens a new room with the same rules.
- Saved servers: a direct-connect address that answers is remembered and shown in the server list.

Also from the stable channel: touch controls and a back button on Android, an optional in-game
update check, a bot mode for the server, and fixes listed in `docs/TECHNICAL.md`.

## Installing a build

The build scripts below make one package per platform:

- Windows: unzip, start `Blobby Volley 2.exe`. It is not code-signed: More info, Run anyway.
- macOS 11 or newer (Apple Silicon and Intel): unzip, move the app to Applications, right-click
  it and choose Open on the first start (the app is not notarised).
- Linux: unpack, run `./blobby-volley-2`; `./install.sh` adds a menu entry.
- Android 5 or newer: install the APK (allow installing from this source).

Options: the left column is you (your name is also your online name), the right column the
opponent of a local game. Each is played by a human or a CPU script; a CPU has a strength from
BEGINNER to EXPERT. Before each local match, OPPONENT switches between a CPU (with its strength)
and a second player on the same device. Where the rules let a side dash, its CPU dashes too, around
the script's own play: it foresees what each dash it may start now would do (a ball reached in
time, or a hit and whether the other side can still get it) and dashes when that is clearly better,
in any direction the rules allow. The stronger the CPU, the more it dares: easy ones dash rarely and
almost never hit on purpose from a dash, beginners never dash. An expert now and then pops the ball
up with a dash to smash it down with the next one, where the ball allows it. A strong blitz CPU smashes
for flat attacks, not on balls it would only send up high, and sometimes with a dash at once.

Controls on desktop: you (left) arrow keys, second local player (right) A, D, W. SWAP KEYS in
Options, INPUT switches you to A, D, W and the second player to the arrow keys.
The rule set of local games (the rule scripts in `data/rules`) is chosen in GAME RULES, with
the court length, touches and the dash.
Dash (one per press, in the last direction pressed; before any, towards the net): each player's
dash key or joystick button, set in Options, INPUT next to the move, jump and down keys (default
Right Ctrl with the arrow keys, Left Shift with A, D, W; down: Down or S, only used by ALL WAYS;
a down key that is also the dash key only dashes). With the mouse or on a touch screen, a new
click or touch far from the blob. In team games either player's keys work.
Power key (the blob's special power): its own key or joystick button in Options, INPUT (default
Right Shift with the arrow keys, Space with A, D, W). On a touch screen, a second finger on the
jump side. Replays are only saved without the dash and the powers.

In-game updates are off by default. To turn them on, build with
`-DBLOBBY_UPDATE_MANIFEST=https://your.host/update.txt` (format in `docs/TECHNICAL.md`); the game
then offers UPDATE in the main menu when the manifest lists a higher build for its channel.

## Repository layout

| Path | Contents |
|---|---|
| `src/`, `data/` | Game source and data (Blobby Volley 2 1.1 with the fork's changes) |
| `src/team/` | Team engine (`TeamMatch`), protocol, rollback client, bots, `teamtest.cpp` |
| `src/server/TeamLobby.*` | Team rooms, seats, bots, spectators and chat inside `blobby-server` |
| `src/state/TeamStates.*` | Rules screen, team lobby, room and game screens |
| `platforms/linux/` | Linux build with the system libraries; packages the game and the team server |
| `platforms/windows/` | Windows cross build with MinGW-w64 on Linux |
| `platforms/macos/` | macOS universal app build |
| `platforms/android/` | Android build and APK packaging without Gradle |
| `platforms/desktop/` | CMake superbuild used for Windows and macOS (static libraries) |
| `platforms/fetch-deps.sh` | Downloads SDL2, PhysFS, Lua and TinyXML2, pinned by SHA-256 |
| `tools/` | Server setup script, server check, network lag proxy, wide background generator |
| `docs/TECHNICAL.md` | How the netcode, team protocol, rules and updates work |

The top-level `CMakeLists.txt` is the original one and is not used by these builds: the
Ubuntu source this fork is based on leaves out the bundled Lua and TinyXML2.

The build number and versions are in `src/Global.h` (`BLOBBY_BUILD`, `STABLE_VERSION`,
`NIGHTLY_VERSION`). A package is the nightly channel when its data folder has `channel.txt`
containing `nightly`; all build scripts make the nightly package unless `CHANNEL=stable` is set.

## Building

Each script writes its output to `build/<platform>/`.

### Development build and run (any Linux)

    ./run.sh                 # build and start the game
    ./run.sh --server        # build and start the team server (foreground, UDP 1234)
    ./run.sh --test          # build and run team-test
    ./run.sh --build-only
    ./run.sh --profile test  # own settings in build/dev/profiles/test, not ~/.local/share/blobby
    ./run.sh --hidden        # on a virtual display (Xvfb), no window and no sound
    BLOBBY_DEBUG_DASH=1 ./run.sh   # log the dash key and why a dash does not start
    BLOBBY_TEAM_DEBUG=1 ./run.sh   # team games: frames ahead, input lead and ping at the bottom
    BLOBBY_NET_SIM=40,10,2 ./run.sh   # team games over a bad link: 40 ms each way, up to 10 ms jitter, 2 % loss

Needs only g++, cmake, ninja, curl and the SDL2 runtime library: Lua, PhysFS and TinyXML2 are
built from the pinned sources (`platforms/fetch-deps.sh`, `platforms/dev/CMakeLists.txt`), and
on Fedora without `boost-devel` the Boost headers are unpacked from its package without root.
Output in `build/dev/`; the game runs from `build/dev/run/` with a fresh copy of `data/`.

### Linux (game, server, tests)

Ubuntu or Debian:

    sudo apt install g++ cmake ninja-build libsdl2-dev libphysfs-dev liblua5.3-dev libtinyxml2-dev libboost-dev
    platforms/linux/build-linux.sh

Results: `build/linux/blobby-volley-2-nightly-linux.tar.gz` (game with its libraries in `lib/`),
`build/linux/blobby-server-teams.tar.gz` and the binaries `blobby`, `blobby-server` and
`team-test` in `build/linux/blobby/`.

### Windows

Cross-built on Linux:

    sudo apt install mingw-w64 cmake ninja-build zip curl libboost-dev
    platforms/windows/build-windows.sh

Result: `build/windows/blobby-volley-2-nightly-windows.zip` (one exe without DLLs, and `data/`).

### macOS

    brew install cmake ninja boost
    platforms/macos/build-mac.sh

Results: `build/macos/blobby-volley-2-nightly-mac.zip` and `build/macos/blobby-volley-2-mac.zip`
(stable), universal apps, ad-hoc signed.

### Android

Needs the Android SDK (build-tools 35.0.0, platform android-34, NDK 26.3.11579264), a JDK,
cmake, ninja, zip and the Boost headers:

    ANDROID_HOME=/path/to/sdk platforms/android/build-android.sh

Result: `build/android/blobby-volley-2-nightly.apk` (arm64-v8a and x86_64).

Without `KEYSTORE` the APK is signed with a debug key made in `build/android/`. To sign with
your own key, set `KEYSTORE`, `KEYSTORE_PASS` and optionally `KEY_ALIAS`. Android installs an
update only if it is signed with the same key as the installed app; to replace an APK signed
with another key, uninstall it first.

### Tests

    build/linux/blobby/team-test                                # engine checks and simulated matches
    build/linux/blobby/team-test 127.0.0.1 1234 2v2 30          # headless players against a running server

`tools/lagproxy.py` adds delay, jitter and loss between a client and a server.

## Running the team server

`blobby-server` is the original dedicated server with the team lobby added. Classic 1 vs 1
clients and team clients use the same server and port. Default port: 1234 (UDP).

From a build (`platforms/linux/build-linux.sh` makes `build/linux/blobby-server-teams.tar.gz`):

    mkdir server && cd server
    tar -xzf blobby-server-teams.tar.gz        # or copy build/linux/blobby/blobby-server
    ln -s /path/to/Team-Blobby-Volley-/data data
    ./blobby-teams/blobby-server -n

`-n` keeps the server in the foreground. The server reads its settings (name, port, speed,
rules) from `data/server.xml`; `-c FILE` uses another config file, `-p` prints messages. While
it runs it takes the commands `players`, `games`, `status` and `exit` on standard input.
Open UDP port 1234 in the firewall.

### As a service on Ubuntu

`tools/blobby-setup.sh` sets up the Ubuntu `blobby-server` package as a locked-down systemd
service. `teams-install` then replaces the server binary with the team server from a
`blobby-server-teams.tar.gz` (Ubuntu 24.04 x86_64 build) given with `--file`, or downloaded with
`--url URL --sha256 HASH`:

    sudo bash tools/blobby-setup.sh install --name "My server" [--port 1234] [--max 20] [--domain game.example.org]
    sudo bash tools/blobby-setup.sh teams-install --file build/linux/blobby-server-teams.tar.gz
    sudo bash tools/blobby-setup.sh status

`teams-uninstall` goes back to the Ubuntu server. Run `teams-install` again whenever the team
protocol changes (`PROTOCOL` in `src/team/TeamProtocol.h`): clients and server must match.
`tools/blobby-check.sh` is a read-only check of a machine before hosting.

## License

GPL-2.0-or-later, like Blobby Volley 2. See `LICENSE` (the same text as the original `COPYING`).
The game graphics, sounds and bot scripts are from Blobby Volley 2. The wide beach backgrounds
are generated from the original pictures by `tools/widebg.py`.
