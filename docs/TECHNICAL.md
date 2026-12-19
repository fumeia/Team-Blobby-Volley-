# Technical notes

How the changes in this fork work. The code is in `src/`; the main parts are listed in the README.
These notes were written along the builds, so they mention the build in which a feature came.

## Client changes (all platforms)
- Touch input reads fingers from every touch device (Android's first device is often not the screen, so touch did nothing)
- The accelerometer is no longer exposed as a joystick (`SDL_HINT_ACCELEROMETER_AS_JOYSTICK=0`). Otherwise holding the phone slightly tilted sent a stream of arrow-key presses, and lobby selections snapped back to "Open game". The double-tap flag is also reset every frame now.
- Main menu "Online game" opens the normal server browser (official servers, LAN, add server); prediction works on every server. Only the bot (`network_bot_script` set) connects straight to `additional_network_server`
- Defaults: you on the left with touch (online name "Player", so opponents never see "CPU"), CPU (`reduced`) on the right, FPS counter off
- Online names: a default name ("CPU", "Player", empty) is never sent. The other side's name is used, else a fixed per-device name like "Blob417" (`netname.xml`). Set your own in Options.
- Touch screens get a BACK button on every menu (top right; on the server browser next to HOST GAME). A tap on it is taken from the screen below and acts as Esc/Back. `BLOBBY_FORCE_BACK=1` shows it on desktop for testing.
- Nightly HUD: one small score panel at the top (yellow block = serving side, time below), names in small font.
- `BlobbyActivity` forces landscape (SDL would otherwise choose portrait)
- Bot mode (`BotMode.h`): with `network_bot_script` set in `config.xml`, the client plays online with that CPU script, keeps an open game in the lobby, starts when someone joins and returns afterwards. The script gets latency compensation (it sees its blob and the ball where they will be when its input reaches the server).


## Netcode: client-side prediction (classic 1 vs 1 online)
Stock Blobby shows only what the server sends back, so your own blob reacts a full round trip late.
The port predicts instead (`NetworkState.cpp`, `predictionStep`):
- every input is sent with a strictly increasing timestamp, and kept in a short history
- the stock server already echoes the newest timestamp it applied, so the client knows which inputs are confirmed
- each server state is applied, then the unconfirmed inputs are replayed on top, so your blob reacts immediately and the ball is shown where it will be
- corrections (mostly the opponent's moves and hits arriving late) fade in over a few frames instead of jumping (`displayState`)
- the opponent is never guessed: server states are put on an even clock and played back ~40 ms late (adapts to jitter), so bunched or late packets still move smoothly. Replaying their last key ahead made a bot or player twitch left and right several times a second at higher ping (measured at ~240 ms: 8.8 direction changes/s drawn vs 3.6 real)
- the ball follows the prediction on your side and the server on theirs (blended over the net), so it meets each blob where that blob is drawn. An incoming ball switches to the prediction only after the server's ball has crossed, so an opponent hit near the net no longer makes it jump on your side
- hit and whistle sounds from the server are kept across the replay steps (they were dropped before, so online games were silent)
- an on-screen pause button (II under the clock) opens Continue / Quit / Save replay, besides Esc / Back. It is a box with a large hit area (`IMGUI::doPauseButton`, also in local games). On mobile a tap is hit-tested where that finger landed (`InputManager` keeps the SDL_FINGERDOWN position): SDL moves the emulated mouse with the first finger only, so a second finger tapping II while the first steers the blob hit nothing before (build 21)
- mouse and touch targets are screen positions (0..800); `PlayerInputAbs::courtTarget()` scales them onto the court, so on a long court the blob follows the finger over the whole court (before build 21 it stopped at screen x, about half of a 1400 court)

It needs no server change and stays compatible with the official server and clients.
Turn it off with `<var name="network_prediction" value="false"/>` in `config.xml` (or `BLOBBY_NO_PREDICT=1`).

Lag test with bots (`tools/lagproxy.py`): the relay must use the server's port on another address, because this
RakNet switches to the port the server reports. On Linux, run the test server with an `LD_PRELOAD` `bind()` shim
that moves `0.0.0.0:1240` to `127.0.0.2:1240`, then run
`lagproxy.py --bind 127.0.0.1 --listen 1240 --server 127.0.0.2:1240 --delay 75 --jitter 25 --loss 2`.
Results with two bots (one hosting, one joining with `BLOBBY_BOT_JOIN=1`):

| Path | Without prediction | With prediction |
|---|---|---|
| ~90 ms ping, 15 ms jitter, 1% loss | serving bot never serves (ball stays on the serve spot for a minute) | normal rallies; own blob corrected by ~1 px on average |
| ~190 ms ping, 25 ms jitter, 2% loss | (not playable) | rallies and points both ways; own blob ~2.5 px avg, ball ~9 px avg before smoothing |

The rare 20 px corrections of your own blob, even at 0 ms, come from the stock server: it applies only the newest
input per tick, so a jump sometimes starts one frame earlier or later than predicted. Smoothing hides it; removing it
completely needs a server that queues inputs (a later step, which would mean shipping our own server build).

## Team modes: 1 vs 1, 2 vs 1 and 2 vs 2 with rollback (nightly, build 12)
2D like beach volleyball: teammates stand on the same side, each team may touch the ball a limited number of
times (3 by default), and in a team of two the same blob may not touch twice in a row (since protocol 15 a wall or net bounce in between clears `lastTouch`, so it may; a lone blob keeps the
classic own touches). Ball on the ground = point for the other team, which serves; the serve rotates between
the two blobs of a team. Teammates bump into each other; walking towards each other they swap places.
- Nightly main menu: ONLINE GAME (one menu since build 21, before that a separate TEAM GAME), pick a server, then the room list. LAN GAME does the same (`TeamOnlineState(host, port, lan)`, back goes to the LAN list). 1 vs 1 is a room like the other modes; CLASSIC 1 VS 1 in the room list opens the classic `LobbyState` (standard rules, shared with older versions, which do not see the rooms); a server that answers "no team games" opens it directly. The browser button "direct connect" is now "add server". Two screens: the room list (a row per room:
  mode, rules, seat markers from `RoomInfo::color`, state) and the room. NEW ROOM sends `TM_CREATE` with the last
  rules (`RulesEditor` config plus `online_mode`, `online_points`) and the room opens at once; PLAY AGAIN after a
  match does the same with that match's rules. The room draws its blobs in one full-screen `CourtView` with
  `stage` set (the menu picture under a dark veil, a soft light, a shadow and light pool under each blob instead of
  the beach, the net and the court shadows); `blobScale` makes the back row smaller, `blobSquash` is the idle breath
  (drawn with `SDL_RenderCopyF` and linear filtering, so it moves smoothly), free seats are `ghosts`. The show: `TeamOnlineState::mShow` notes per seat who sits
  there since when and with which power, and turns changes into entrances (a drop, `blobReveal` for a bot booting),
  bursts and `CourtView::events` (`SE_LAND`, `SE_BOOT`, `SE_BURST`, `SE_SLAM`, `SE_COUNT`, `SE_FIGHT`), which
  `spawnStageFx` makes into rings, sparks, dust, shake and flash. Events carry rising ids and are given again for
  a second (a step whose frame is not drawn loses its IMGUI queue), the renderer handles each id once
  (`FxChannel::lastEvent`). Character entrances: `RenderManager::blobIntro(channel)` (a match starting: online
  `game()`, `LocalGameState`) or `SE_BURST` start `FxChannel::introAge` per blob, shaped and set off in the blob
  loop and `introStep`. Koloss floor cracks: `FxChannel::net`, a crack tree grown ahead of time, one generation
  per heavy breath (`CourtView::blobCrack`), kept while the koloss stands there; `drawStageBack`/`drawStageFront` draw the split
  team light, the seam, plates (`SDL_RenderGeometry`), koloss cracks, the clash between the front blobs (two streams in their
  colours meeting in a white-hot point that shifts with a slow push, sparks of both), blitz sparks,
  embers and fog. Big text (`IMGUI::doBigText`) uses a white copy of the font made at load time, tinted. TM_BEGIN
  starts a countdown on the server (`Room::countdown`, 4 s, called off when a seat comes free, `RoomInfo::countdown`
  3 2 1 0 in the room list), then the match; TM_BEGIN again during it starts at once. `TM_BOTPOWER`: the host
  picks a bot's character. The stage sounds (`data/sounds/stage_*.wav`, one per
  character: `stage_power_N.wav`) are made by `tools/stagesounds.py`. The host (`Room::host`, the creator, passed to
  the next player in `leave()`) sends `TM_SETTINGS` for every change (a new mode moves the players to seats of their
  side, then any free seat, then the bots; refused if it has fewer seats than players) and `TM_BEGIN` to start; since
  protocol 16 a full room never starts by itself. `TM_INROOM` carries the own seat (names are not unique), and is
  sent again with every room list before the start. A player who leaves a running game is replaced by a bot.
- `src/team/TeamMatch.*`: the team engine, separate from `PhysicWorld`/`DuelMatch`, so classic 1 vs 1 online play
  and replays stay unchanged. Same constants, so blobs move and hit exactly like in 1 vs 1.
- `src/team/TeamBot.*`: the CPU player for team games (server bots, local team matches and the headless tests).
- `src/team/BotHandicap.h`: what makes a CPU level weak (reacts late, misjudges the ball and its own place), shared by
  the 1 vs 1 scripts (`ScriptedInputSource`) and the team bots. Before, the team bots had no such limits: every level
  played back nearly every ball. `botbench returns` plays the same random balls at each level of both and counts how
  many come back (BEGINNER on the 800 court: script 60 %, team of two 99 % before, 70 % now).
  Teammates decide alike from the same state: the one nearer the ball plays it (a tie: the lower slot), the other
  waits in the other half; with nothing to play (the ball over there, the other team serving) the one further from
  the net takes the back, the other the front, so they never push into each other (the sims count it).
- `src/team/TeamProtocol.h` (protocol 2): one message id `ID_TEAM` with rooms, seats, bots, frame-tagged inputs
  and states. Old clients never send it, so they share the server; old servers drop it.
- `src/server/TeamLobby.*`: rooms with seats, 75 fps simulation, holds the last input of a player whose input is
  late, reports how early inputs arrive.
- `src/team/TeamClient.*`, rollback: the client runs a few frames ahead of the server (it keeps its inputs
  arriving 2-6 frames early, more when a slow device sends frames in bursts). Since build 14 it advances by the
  clock (75 game frames a second) instead of once per drawn frame, so a phone that draws 30-60 frames a second
  keeps up; `TEAMTEST_TICK_US=33000 team-test ...` tests that. Every server state is taken as the truth and the frames after it are simulated again
  with the own inputs; other players' last inputs are held. Jumps from that are eased in over a few frames. The own
  blob never jumps unless a teammate bumps it (tested: 0.00 px in 1 vs 1).
- `src/state/TeamStates.*`: rules screen, room list, room, game screen.
- The release asset `blobby-server-teams.tar.gz` is this server for Ubuntu 24.04 x86_64. `tools/blobby-setup.sh teams-install` points the
  existing service at it (same port, config and lock-down); `teams-uninstall` goes back to Ubuntu's package.
  Build 12 changed the protocol: run `teams-install` again.
- Test: `ninja team-test`, then `team-test` (rule checks and simulated matches) and
  `team-test HOST PORT 1v1|2v1|2v2 [SEC] [leave]` (headless players plus bots play against a running server).

## Game rules: court length and touches (nightly, build 12)
Options, GAME RULES (and, since build 21, before each local match: START opens `RulesState(true)` with a 1 vs 1 preview): court length 600-1400 (standard 800, the view zooms out) and touches per side 1-10 or no
limit (slider rightmost, or type INF). Both with a live preview. Used for local games and new team rooms.
Long courts get a continuous background: `tools/widebg.py` builds a 1400 x 1050 version of each beach picture and
the game cuts out the part for the court length (`RenderManagerSDL::drawCourt`; a standard 800 court draws the
original picture itself, so it looks exactly like the classic game, with or without dash). The original sits
unchanged at the bottom middle of the wide picture (the stadium's without its painted court lines: the game draws the
lines of the court in use), so a court just over 800 looks the same in the middle. Around it: sky, sea, sand and
crowd from patches of the original's own textures; at its edges a short mirrored strip of the original (only where
the edge is plain sky, sea or sand, never across palms, trunks, rocks or people) and a smooth colour correction fade
into them. Palm beach: the bay closes on the left with the cliff carried on as a headland (same land as the beach:
the shore rises to its foot), palms drawn whole in the original's style (`draw_palm`: a dark ringed trunk lit from the
left, arching fronds with thin leaflets in a V, pure greens; cutting palms out of the original's group always left
them cut where they overlap), one big one in front of the left seam whose dense crown sits on the original's palm
that runs off its left edge, the leaning trunk continued from its own pixels, a sailboat, gulls, a hazy island
(behind the palms). Stadium: the crowd from hard-joined, randomly
mirrored patches (soft joins gave double exposures, mirrored strips symmetric figures), new boards and flags
continuing the rows, floodlight masts. High above - only long courts show that much - the sky darkens steadily from
the original's top colour into the black of space (brightness falling off exponentially, red and green faster than
blue, no colour steps), stars only where it is nearly black. The seams were checked by measuring the colour step
across them per band of rows against the steps between neighbouring columns nearby (only palms, trunks and boards
crossing the edge still step).
The originals are 256-colour pictures with dithering, and that grain is part of their look: smooth new parts beside
them showed exactly where the original ends. `same_grain` brings the whole wide picture down to the original's own
palette with Floyd-Steinberg dithering wherever that palette can show the colours (the scene and the day sky); the
night sky, which the palette cannot show without bands, stays full colour with a grain of the same strength, the
change spread over many rows. Only the original's untouched pixels are left out (a palm laid over its edge gets the
grain on both sides). New boards, flags and floodlights go through a lower resolution and get grain, like
the original's photographed ones; enlarged palms are sharpened like the original's. Needs numpy, Pillow and scipy; `tools/widebg.py data/backgrounds data/backgrounds` makes them again.
Classic online 1 vs 1 always uses the standard court and 3 touches (old clients and servers), and replays are
only saved for standard rules.

Serve toss (nightly, build 17): the first touch only throws the ball up, whichever blob of the serving team makes it
(team protocol 26; before, only the one whose turn it was, and the other's second hit was a double touch; in a
team of a player and a bot its label says SERVE while the ball hangs, as the bot serves only on its turn); it does not count as a
touch and the same blob may hit again (a third touch in a row is still a double touch in a team of two). In team
games and local games; classic online games keep the server's rules (`IGameLogic::serveToss`).
Dash (build 17, 18): the lone blob of a 2 vs 1 gets input bit 8: 10 frames at 2.6 times walking speed scaled by
court length / 800 (at least 0.75), no gravity while it lasts (air dash keeps the height), then 75 frames cooldown.
Own key (config.xml `dash_key`, empty = Space or Shift, set in GAME RULES), or a touch far from the blob. The
client draws a trail of see-through blob copies (`CourtView::ghosts`).
Dash in 1 vs 1 (build 20): a room flag (`Settings::dash1v1`, a flags byte after scoreToWin in TM_CREATE, the room
list and TM_START; team protocol 6) lets both blobs of a 1 vs 1 room dash. The classic engine has the same dash for
local 1 vs 1 games (`PhysicWorld::handleBlob`, same constants, `MatchSettings::dash()` from config.xml `dash_1v1`,
default on): `PlayerInput::dash` / `PlayerInputAbs` flag 16, set by `LocalInputSource` (left: own key or Down,
Space, Right Shift; right: S or Left Shift; touch: a new touch far from the blob). Classic online games never send it,
and replays are not saved with the dash on (the replay format has no room for it).
Build 22: `LuaGameLogic::handleInput` rebuilt the input from the rule script's left/right/up and dropped the dash,
so the dash never worked in local games (every rule file defines `HandleInput`); it now keeps `ip.dash`. The dash
keys follow the movement keys (the side whose left key is `a` gets S / Left Shift, the other Down / Right Shift; the
left blob also Space). MOVE on the rules screen swaps the keyboard keys of player 1 and 2 in inputconfig.xml.
Team games take Down, S, Space and both Shifts by default.
After build 23: the dash key is an input option like the jump key: `left/right_blobby_keyboard_dash` and
`left/right_blobby_joystick_dash` in inputconfig.xml, read by the keyboard and joystick devices into
`PlayerInputAbs` flag 16 (`InputManager::dashBinding`: when unset, S for the side moving on A, D, W, else Down;
the left side first takes the old config.xml `dash_key` from GAME RULES; joystick buttons 4 / 3).
`LocalInputSource` passes it on only in a local 1 vs 1 with the dash on and keeps it for team games
(`dashPressed`), which take either player's binding. Space and Shift are no longer dash keys by default.
MOVE left the rules screen: SWAP KEYS in the input options (both players on the keyboard) swaps all keyboard
keys of the two players. The rule script (config.xml `rules`) moved from the misc options to the rules screen
(RULE SET, arrows or a click on the name; RESET picks default). The rules screen uses the normal font only;
the preview has one size (150 high) on both screens.
Bot serve on long and short courts: the serve ball waits at a quarter of the court, but the bot scripts
serve from fixed spots made for 800 (ball at 200), so on any other length a bot's serve hung (it jumped in
place far from the ball). `ScriptedInputSource` shifts the bot's view during its own serve: the ball by exactly
(800 - width) / 4 (Union waits for x == 200), the blobs by that rounded to whole steps from the net (hyp014
lines up on the 4.5 step grid at the net). `botbench LEFT RIGHT [WIDTH] [toss]` counts serves, serves over
the net and hung serves; every bot serves on 600, 1000 and 1400, except hyp014 on 600 (it never reaches the
net there). On 1400 some serves fall short of the net.
Dash hit (team protocol 7): a hit while dashing or up to `DASH_HIT_GRACE` (6) frames after the dash sends the
ball `DASH_HIT_BOOST` (1.25) times `BALL_COLLISION_VELOCITY`, in both engines (`team::dashHit` from the dash
and cooldown counters, so no new state; `Match::hitBall`, `PhysicWorld::handleBlobbyBallCollision`). Not while
the rally is not running, so the serve toss stays the same. The team server must run the same build.
Dash per side (team protocol 8): the room flags byte is now 1 = left side dashes, 2 = right side dashes, 4 = fast
dash hits (`Settings::dash[2]`, `Settings::dashBoost`), and the dash no longer depends on the mode (before: the lone
blob of a 2 vs 1 always, both blobs of a 1 vs 1 with the flag). Locally `MatchSettings::dash(side)` /
`dashBoost()` from config.xml `dash_left`, `dash_right` (default: the old `dash_1v1`, else on) and `dash_boost`
(default on). GAME RULES: DASH cycles BOTH, LEFT, RIGHT, OFF; FAST DASH HITS ON/OFF. The test bots of the
simulation dash to every ball, so the 2 vs 2 run without a touch limit has the dash off (its rallies would not end).
Dash modes (team protocol 9): the dash logic is shared by both engines in `team/Dash.h` (`team::Dash` state per
blob: frames left, frames since the last start, direction, last direction pressed, armed; `dashStep`, `dashMove`,
`dashHit`). A dash starts on a press of the key (`armed`: the key was up since the last dash), in the last
direction pressed (before any: towards the net), once the delay since the last start is over (`dashDelayFrames`:
NORMAL 75, SHORT 25, NONE 10 = right after the dash). `DashMode` per side: OFF, SIDEWAYS, ALL (up = the jump
input, down = a new input: `team::Input` bit 16, `PlayerInput::down`, `PlayerInputAbs` flag 32, keys
`*_keyboard_down` / `*_joystick_down`, only sent locally with ALL). A dash moves without gravity; sideways it
holds the height. Up goes at `DASH_SPEED_Y` (20 px per frame, faster than a jump starts at 15.1) and ends rising at
`DASH_UP_EXIT` (13.5: keeping 20 would throw the blob far off the screen), so jump + up dash peaks about 150 px
above a jump. Down goes at `DASH_SPEED_DOWN` (35: a falling blob already reaches 15 to 20 near the ground) and
keeps its speed. Room flags byte: bits 0-1 left mode, 2-3 right mode, 4 fast
hits, 5-6 delay; the network state sends the dash in 3 bytes per blob. config.xml: `dash_mode_left`,
`dash_mode_right` (default 0 = OFF), `dash_boost`, `dash_delay`. Default dash keys are now Left Shift (next to
A, D, W) and Right Shift (arrows), the down keys S and Down; a down key equal to the dash key is ignored.
GAME RULES: OPPONENT is one list, PLAYER 2 and CPU of each strength (the strength slider is gone), so the
dash rows fit.
The rule list (`drawRuleList`, the ?: the font's own, a text button, next to RULE SET in NEXT
MATCH and GAME RULES and next to the rules button of the classic lobby; in NEXT MATCH and GAME RULES a click on the
rule set's name opens it too, the arrows step, `uiStepper`'s `valueHelp`): the rule sets' names on the left (a click picks
one, the current one marked), on the right a panel with what the one under the mouse or selected does (`IMGUI::isActive`),
else the current one's: its name, author, IN USE, and its `__DESCRIPTION__` (a rule script's global next to
`__TITLE__`, `IGameLogic::getDescription`), wrapped in full. The lobby gets only titles from the server, so it looks the
description up in the local script of the same title (`ruleAboutByTitle`); while the list is open the lobby substate
draws the whole screen (`takesScreen`).
Cogs (`gfx/zahnrad.bmp`, drawn by `tools/coggen.py` like the font's letters: one slanted brush stroke in green and pink; black = see-through like the arrows; an image button, so mouse or touch only): main menu
START now starts `LocalGameState` directly with the saved settings and the cog next to it opens `RulesState(true)`
(NEXT MATCH); the same for PLAY AGAIN after a local match. The rules screens and the new-room panel show one DASH
row (`RulesEditor::dashSides`: OFF, BOTH, LEFT, RIGHT) and a cog to the DASH view (`RulesEditor::drawDash`, drawn
inside the same state so unsaved changes stay): DIRECTIONS (`dashWays`, kept in config.xml `dash_ways` while the
dash is off), DASH DELAY, FAST DASH HITS. Saved as before in `dash_mode_left` / `dash_mode_right`.
Dash cooldown (team protocol 10): DASH DELAY became DASH COOLDOWN: LONG 75 frames (1 s), SHORT 25, ONCE PER BALL
(`DELAY_BALL`, value 2, which was NONE): `dashStep` gets whether the ball is on the blob's side; the ball coming
over recharges `Dash::charged`, a dash takes the charge, and there is no dash while the ball is on the other side.
The network state sends the dash in 4 bytes per blob (charged, ballWasHere).
Dash hits (team protocol 11): the boost now applies to the serve too (it was left out while the rally was not
running, which made every first touch plain), and every dash hit goes halfway between the hit's own direction
(contact point to ball centre) and the dash direction (`dashHitDirection`), so a diagonal dash serve flies
diagonally. The tilt comes with every dash hit; FAST DASH HITS only switches the speed.
The default dash cooldown is SHORT (`Settings::dashDelay`, `MatchSettings`, config.xml `dash_delay` 1).
The default dash key next to the arrow keys is Right Ctrl (was Right Shift); next to A, D, W it stays Left Shift.
Team netcode latency: the client's RakNet thread slept 10 ms per cycle (`Connect(..., 10)`), and it sends and
receives in that cycle, so every input and state could wait up to 10 ms more; now `RAKNET_THREAD_SLEEP_TIME` (1, as
classic online): localhost ping 20 -> 3 ms. The input lead is now steered by its smallest value over the last second
(`LEAD_WINDOW`, kept at 1..2 frames, a full fresh window before a frame is taken away) instead of the latest value
kept at 2..6. Measured with `BLOBBY_NET_SIM` (the client delays, jitters and drops its team messages; 2 vs 2, 80 ms
RTT, 10 ms jitter, 2 % loss): 12.5 -> 11.1 frames ahead of the server, 110 -> 93 ms ping; the own blob in 1 vs 1 is
still (nearly) never corrected. A determinism check in team-test replays from states sent through the network
encoding: client and server compute the same. team-test prints the average frames ahead.
Input delay (`Client::setInputDelay`, config.xml `network_input_delay`, default 1 frame, room list button): the own input of now is
for frame `mPredFrame + delay`; inputs are sent up to that frame, so the server's lead includes the delay and the lead
control keeps the client that many frames less ahead. Measured in team-test (2 vs 2, 80 ms RTT, 10 ms jitter, 2 %
loss, players holding an input 8 frames, `TEAMTEST_HOLD`, 3 runs each): ball drawn 8.0 / 5.6 / 3.8 / 1.7 px off its
true place with 0-3 frames, extra ball jerk 1.27 / 1.11 / 0.60 / 0.29, other blobs 32.9 / 32.1 / 31.1 / 21.0 px.
Display smoothing (`DECAY_BLOB` 0.85, `DECAY_BALL` 0.80) left as it is: team-test redoes other values on the same
corrections (`TEAMTEST_SMOOTH`, 6 matches of 4 minutes); every other value is worse in error or in jerk (blobs 0.70:
32.8 px but jerk 3.57 against 33.5 px / 0.30; 0.95: 43.3 px; ball 0.60: 4.3 px but jerk 1.04 against 5.7 / 0.85;
0.90 worse in both). team-test measures what client 0 draws against the server's state for the same frame, only while
a rally runs; `TEAMTEST_POINTS` sets the points to win, `TEAMTEST_DELAY` the input delay of every player.
Power stacking (team protocol 19): a power hit's factor (`powerHit`: smash, koloss air hit, swift hit) times what
the ball carries from a teammate's last hit (`State::boost` in hundredths, `boostSlot` the blob that hit it; not from
the opponents, not from the same blob again, cleared at the serve; since protocol 25 only for a power hit: a plain
touch hits as any and clears it, so a smash's speed does not pass round the team) is the hit's factor and the new carried value
(`powerCarry`, at most `BOOST_MAX` 180 since the orbs, 160 before). The dash hit boost is not carried. Both are sent with the state.
One touch lasts while the same blob stays in contact within `TOUCH_FRAMES` (11, the debounce) of its hit: both engines
then call `powerRecontact` instead of hitting afresh (before, the next contact frame of a jump into the ball redid the hit
plain, losing a smash, a team's boost or a heavy receive). It keeps the touch's speed factor; after a heavy receive
(`heavyTouch`: the receiver's `FX_HEAVY` this touch) the ball is held on the blob's surface and takes `HEAVY_OWN` of the
blob's push into it, whatever the push. The stomp's lift makes the ball heavy (`powerStomp`), and a koloss's own hit keeps
its heavy ball heavy. A stomp that starts during a dash ends the dash (both engines, right after `powerStep`): the dash set the
blob's speed every frame, so a stomp in a dash up was lost and the blob floated down; the dive takes the faster of the two.

Blob characters (team protocol 12): `src/team/Power.h`, shared by the team engine (`team::Match`) and the classic
engine (`PhysicWorld`, local nightly games). SPRINGER (`powerJump` 1.072, speed 1.1 since protocol 17, air jump `AIR_JUMP` 0.85 of a
jump's speed since protocol 21 (0.72 of its height; 0.7 before; it also ends a running dash and gives it back,
`dashRecharge`: cooldown over, `charged` again; the bots ignore it; with jump held up to `HOVER_UNTIL` 75 frames after it
the fall is held to `HOVER_FALL` 1.5, a hover; `botJump` lets go of jump falling then, so the bots fall as planned; the renderer shows it by `powerHover`, from the
power state's `upHeld`, the air jump's age and the fall: a glow and flat rings under the feet, gusts out to the sides, thinner as it runs out), on a new press of jump in the air (rising: added in energy, `vel = -sqrt(vel² + air²)`, so it peaks as high
as an air jump from the top whenever it comes on the way up; falling: set to it) (protocol 17; the power key does nothing, the bots let go of jump for a
frame and press it again, `botJump`); a hit in the air `onTheRun` towards the opponents is `SWIFT_HIT` 1.08 times
as fast and shows `FX_SMASH`, drawn for a springer as a gust of wind), KOLOSS (`powerSize` 1.25, both collision spheres scaled with the feet on
the ground, speed 0.9, net clamp by its radius; since protocol 13 its hits in the air are `HEAVY_HIT` 1.1 times as fast; `powerHeavy`
sets `PowerState::heavy` only for an attack (protocol 14, again since 22 after 17 to 21 had any hit in the air
`onTheRun`): from the front zone (`HEAVY_FRONT` 0.4 of the half next to the net) a ball rising at most
`HEAVY_FRONT_ANGLE` (about 30 degrees), further back at most `HEAVY_BACK_ANGLE` (about 15 degrees); the stomp's
lift and the koloss's own next touch are normal balls; the team bot spikes as a koloss from `KOLOSS_SPIKE_BEHIND` behind the ball at
`KOLOSS_SPIKE_Y`. The next touch by an opponent is `heavyReceive` (a teammate's touch keeps it heavy, protocol 19 to 21 and again since 23; 22 and before 19 it only cleared it) (since protocol 15 the result keeps at least `HEAVY_KEEP` 0.55 of the normal receive's rise and forward speed and never falls steeper than it, so a touched heavy ball is never dead); 0.85 of its normal hit plus `HEAVY_CARRY` 0.55
of the incoming ball speed; the power key in the air is the stomp, `STOMP_SPEED` down, and its landing (`FX_STOMP`)
lifts a ball within `STOMP_REACH` and `STOMP_LOW` on its side to `STOMP_LIFT`, once per rally, `powerStomp`;
since protocol 17 both scale with `stompReach`, since protocol 20 from the impact speed (`PowerState::stompSpeed`, the
dive's speed each frame in quarter px, counted as the fall from `STOMP_SPEED` it takes to reach it; before, the height the
dive started): 1 as from `STOMP_HEIGHT` 130 (about a jump's top), up to 2.2, e.g. out of a down dash; the effect with it), BLITZ (a press arms it for `SMASH_WINDOW` 16 frames; a
hit while armed is 1.4 times as fast; a missed window fizzles; recharged while no rally runs, and since protocol 17 also `SMASH_COOLDOWN` 15 s after a
use or a fizzle, `PowerState::recharge`; its passive: each touch in a rally takes `TOUCH_CHARGE` 2.5 s off, in `powerHit`; since protocol 21 it may be armed while the ball waits for the serve, and the serve hit
uses it; a miss then only fizzles, the smash stays; its orbs, `PowerState::orbs` (the seventh packed byte): 1 when the
smash is there (back after the cooldown or at the serve), each own touch in a rally while it is there adds one
(`powerHit`), up to `SMASH_ORBS` 3, the smash goes at `SMASH_BOOST_ORB` 1.4 / 1.55 / 1.7 by them (`smashBoost`, also for
the bots' dash planner); after a smash `orbs` keeps the ones it used until the smash is back with 1 (the renderer scales
the smash's effect by them, `smashLevel`: more sparks, bigger shock waves, a longer impact frame, a wider and longer
trail, with all three an electric ring, sparks and lightning round the flying ball); the renderer draws them circling, a new one popping in (`orbsShown`,
`orbSpread`, `orbPop`), and with all three the electricity inside (`blitzInside` intense)). Speed and jump
changes apply only while a rally runs, so the Lua bots line up for the serve as before.
Hit-stop (protocol 25): a power hit asks for frames in which the whole game stands still (`powerHitstop`, after
`powerHit`, `powerHeavy`, `heavyReceive`: `HITSTOP_SMASH` 4 / 8 / 13 by the orbs, `HITSTOP_SWIFT` 2, `HITSTOP_SPIKE` 4,
`HITSTOP_RECEIVE` 5, `HITSTOP_LIFT` 3 for a stomp lifting the ball); the team engine keeps it in `State::hitstop` (sent
with the state) and `Match::step` only counts the frame down while it lasts; a press of jump, dash or power in it
(new against `State::input`) is kept in `State::buffered` (sent too) and added to the first frame after it, so no one
loses an input to someone else's power hit; held keys simply act on that frame. The classic engine keeps it in
`PhysicWorld` (`PhysicState::hitstop`) and `DuelMatch::step` holds the rules too (their touch timers), with the same
buffer (`mUsedInput`, `mBufferedInput`). It is part of the simulation, so it is the same for prediction, the server and
replays. The renderer gets it as `CourtView::hitstop`: the ball (and a hitter shown in the effect,
`FxChannel::impactBlob`) shakes along the hit's direction (`hitDir`: the effect's, or the ball's new way when the
freeze starts). A blitz smash's hit-stop has phases by the game's frames (`FxChannel::hitTotal` against
`CourtView::hitstop`, so the same at any screen rate): the impact frame in negative (white, the smasher and the ball
black in a jagged hit spark; one frame, two from two orbs), then the court dark while the charge gathers (sparks drawn
in, more and more bolts, the glow growing; with three orbs lightning from the sky); its burst (`smashBurst`: shock
waves, sparks along the shot, smoke, speed lines) waits for the release (`pendingBurst`), and all else on the court
(particles, rings, lines) holds still in a hit-stop. The heavy shake (held through the hit-stop), the flash, the zoom
punch and the push all start at the contact and are spent in the freeze; when it ends everyone has to read the ball, so they are cut down (`trauma` at most 0.3, `flash` 0.25, a
small nudge along the shot), and only a ring and the speed lines behind the ball let it go; a stomp's shake in play
is at most 0.5. The power sounds (`state/PowerSounds.h`, `data/sounds/power_*.wav` made by `tools/powersounds.py`,
numpy and scipy) come from the states as drawn (`GameState::presentGame`, `LocalTeamState`,
`TeamOnlineState::playSounds`): a new effect (`fx`, `fxAge` as for the renderer) or a flag turning on (`stomping`,
`heavy`, an orb more, `charged` again). What hits the ball or the ground is heard by all; a blob's own moves and
what only tells a player about their own power (a springer's air jump and hover, an orb more, the smash back) only
by that player on their own device (`mine`: a local seat with a player, the online seat `mySeat`, the classic sides
`ownSide`; never in a replay). The hover's sound lasts as long as the hover (`powerHover`, as the renderer's air
cushion): started with `SoundManager::startSound` (an id) and ended early with `fadeOut` (0.15 s, mixed in small
pieces each quieter, no click). A smash's sound is timed to its
hit-stop (`FPS` 75 in the script). The style is epic, not arcade and not a wash of noise: each hit a punch heard on
any speaker (`thump`, a sine falling to ~50 Hz), a crack, for the koloss stone (`knock`) and its `growl`; the
blitz's power energy charging (`roar`, a deep rising doubled saw) and going off (`blast`), with a `rumble`;
whooshes only where air moves; crackle only where it means something (`settle`: the rubble after a stomp, the
static after a smash); a small room; the files peak at 0.6 after a smooth limiter (`limit`), because the sounds
playing are summed and clipped. Stereo (config `stereo_sound`, "stereo" in the options, `SoundManager::setStereo`):
`playSound` and `startSound` take a pan (-1 left .. 1 right); `SoundManager::panOf(x, width)` gives it for a place on
the court, `PAN_WIDTH` 0.3 at the edges (the other ear about 4.5 dB quieter there: clear, never one-sided). The power sounds are at their blob (`PowerSounds::step`'s
pan, its own player's sounds too: they are still where the blob is), the ball hits where the ball is (team states)
or hit (`GameState`); the rest (whistle, menus, stage, finale) in the middle. For 16 bit stereo (asked for, and what
SDL gives here) `handleCallback` mixes itself: each sound with an equal power gain per ear (the middle as loud as
before, the same loudness anywhere), a fade per sample, all summed in floats and clipped once; another format falls
back to `SDL_MixAudioFormat` without placing. A hidden run takes `HIDDEN_AUDIO` as its SDL audio driver (default
dummy; `disk` with `SDL_DISKAUDIOFILE` writes the mix to a file, to check it). The ambience (`Ambience`, owned by
`BlobbyApp` and stepped after each state step, so it goes on across the states; files from `tools/ambiencesounds.py`,
which downloads its recordings into `build/ambience-src` and cuts them, and makes the stage's: credits in AUTHORS)
plays what the picture shows. `setBackground` (at the start, from the options) tells it the background chosen:
strand1 is the stadium, any other the palm beach. At the beach: the beach loop (30 s, seamless: recorded waves in
three distances, darkened, overlapping, over a surf, in the open air) and gulls at random times and pans, no crowd
(`point` and `win` cheer only at the stadium). At the stadium: the murmur (in the menus at 0.3). The main menu's
own pictures (nightly: a camera over both, fading from one to the other) are heard as they are seen: its states
pass `RenderManager::menuStadium()` (how much of the stadium is in view, in the fade too) to `menu()` each frame,
the beach and the murmur crossfading with it. The lineup (`MatchStage::draw`'s states) calls `lineup()` each frame:
its stage alone (`amb_stage.wav`, made: a breathing drone, a heartbeat at 90 bpm, risers, electric buzz and
sparks). `lineup(count)` takes `MatchStage::countSeconds()` (seconds since START): with START `stage_charge.wav`
plays once (3 s, into the FIGHT; faded if START is taken back) and `amb_stage_hot.wav` (the heartbeat at 180 bpm, the
drone open wider, crackling) crossfades in over the countdown; at 3.15 s both stage loops fade out in 0.35 s (the
rush). A state showing a match or its finale calls `inMatch()` each frame; at the stadium two crowd loops play
then, the murmur and the caught up one, their mix by `max(rally, surge)`: the rally's touches (`touch`, from 3 to 14), a big moment's surge
(`moment`: `PowerSounds`' `Audio::moment` at a two or three orb smash, a big stomp, a heavy receive; a ball faster
than 17 received by the other side), dying away in 3.5 s. A point (`point`: team `Event::POINT`, a classic score
going up) cheers, big after 8 touches or within 2.5 s of a big moment; `win` roars. The team states pass their events
and the state before them to `crowdOf`; online the predicted ones, as for the sounds. The loops are `startLoop`
sounds (wrapping in the mixer, their gain gliding to `setLoopVolume`'s at 1 a second, restarted by `Ambience` when not
`playing`, as after unmuting); all of it is `ambient`, under `setAmbience` (config `ambience_volume`, the options'
"ambience" button: 100, 75, 50, 25 %, off). `PowerState` (4 bytes in
the team state since protocol 17; in `PhysicState` for the classic engine) carries the visual event (`fx`, `fxAge`) for the effects
in `RenderManagerSDL::drawCourt`. Each character's look: `blobTexture(set, frame, colour, shadow, power)` bakes it into the coloured
blob (`decorateBlob`: SPRINGER's headband, KOLOSS's cracks, painted on the blob's own pixels so they squash, lean
and breathe with it, the colour kept); BLITZ's electricity is `blitzInside`, a streaming texture of bolts inside
the blob's shape (`mBlobDepth`), in random bursts (slots of 9 ticks, about a third of them crackling, new bolts
every 2 or 3 ticks), half see-through and tinted by the blob's colour, drawn added over the body the same way as
the body. Input bit 32 (`PlayerInput::power`, `PlayerInputAbs::F_POWER`) is the power key,
an action of its own in `InputManager` (`power` in inputconfig.xml); the local input source only sets it in team
games, so the classic server never sees it. `powerBot` decides the press for `team::Bot` and the Lua bots
(`ScriptedInputSource`); a hard or expert blitz judges its smash with `team::botSmash` instead (below).

CPU dashes (`src/team/BotDash.h`, shared by `team::Bot` and `ScriptedInputSource`, which adds them to the Lua
scripts, that know no dash): `botDash` tries every dash that may start now (left, right; ALL WAYS also up, down and
the diagonals, no down from the ground) and not dashing. `botdash::simulate` runs the blob (the dash by `dashMove`,
then the bot's own run and jump) and the ball (walls, net, the net's round top) ahead with the engines' hit rule
(spheres, `dashHitDirection`, dash boost, smash), and follows the blob on after the hit (it may catch the ball
again). A hit is scored by `hitValue`: where the ball comes down and whether the nearest opponent (it starts
`BOT_OPP_REACT` frames late, with a dash if its side may) gets there, a block of the opponent at the net included;
a fault with no touch left. Not dashing is worth `BOT_OWN_PLAY` whenever running (to the ball at head height, jump
height or low) or a jump gets it there: the planner trusts the script, it cannot foresee a script's aim. A dash
that only gets the blob there is worth the same, so it is taken only to save a ball; a dash hit must beat that by
the level's `BOT_DASH_MARGIN` (vertical dashes `BOT_VERTICAL_MARGIN` more), and also when the bot moves either way
once the dash is over. A dash hit on purpose only on balls rolled for it (`BOT_DASH_ATTACK` by level, once per visit
of the ball). An expert also looks one touch further on those balls (`DashView::setUp`, `setUpValue`): a dash hit
that keeps the ball on its side with a touch left (a set, the ball going up) is worth the best dash hit the bot
could follow it with as the ball flies on (the blob going under it), if that one is close to out of reach
(`BOT_SET_UP_MIN`), so the pop-up-then-smash-down combo comes out of the scoring when the ball allows it; without
the vertical margin for the setting dash, since the follow-up is planned from where it leaves the blob. Against
gintonic it is about even (it rarely pays off against a bot that reacts at once). Blitz: each dash is tried with the smash pressed too (`BOT_SMASH_COST`), only for flat attacks
(`botFlat`: towards the opponents, at most about 35 degrees up); `botSmash` presses it without a dash when the hit
in 2 to 6 frames goes flat, jumping or not (the Lua bots also only if it makes the ball harder to take; the team
bot, which aims by standing behind the ball, also attacks with the flat spike of the koloss when its smash is
ready). The Lua bots plan from the script's own view (mirrored, with its level's errors). `botbench` measures it:
`dashL`/`dashR` (`allL`/`allR` all ways), `boost`, `blitzL`/`blitzR` and counts of dashes, dash hits and smashes. Protocol: `TM_HELLO` has the power byte, `TM_POWER` changes it (also the seat's in a room
that has not started), `TM_ROOMS` and `TM_START` give each seat's power, server bots get one by turn. config.xml
`power_left`, `power_right`. Old servers reject the hello, and the client opens the classic lobby: the server
needs `teams-install` again. Replays do not record powers.
Joining a running game (team protocol 13): `TM_TAKE` (room, seat) replaces a bot in a running room with the sender;
the seat keeps its power (`Settings::power` is part of the simulation), the server sends `TM_START` with the seat to
the newcomer and `TM_SEATS` (now with colors) to everyone. The client starts its prediction at frame 0 and jumps to
the first server state (the path of a client that fell behind). A player who leaves is replaced by a bot named
"NAME (BOT)"; the lobby shows REJOIN for a room that has the own name's bot, and after a lost connection RECONNECT
reconnects and takes that seat for up to 30 s. When the last human of a running room loses the connection (not when
they leave), the room is not ended: it stops stepping (`Room::orphanFrames`) until someone takes a seat, at most 2
minutes. `team-test HOST PORT rejoin` checks this; `team-test HOST PORT 2v2 SEC leave` leaves and takes the seat back.
Build 23: CPU strength levels (`state/BotLevels.h`): BEGINNER 40, EASY 24, MEDIUM 15, HARD 7, EXPERT 0, stored as
the reaction delay in `left/right_script_strength` (the original slider went to 25). The options screen labels its
columns (you / opponent, name, played by, CPU strength only for a CPU); the rules screen before a local match sets
`right_player_human` and the right CPU's strength. `ScriptedInputSource`: the blob position error of weak bots now
applies on both sides (it was limited to a left bot, although the state is swapped for a right bot).
Spectators (build 18): `TM_WATCH` joins a running room as a viewer (start packet with seat 255, server states
as they come, no prediction); `TM_CHAT` (60 characters) goes to everyone in the room and is shown on the sand strip
under the court; writing only on desktop (Enter). Team protocol 4, so the server needs `teams-install` again.
Chat and play again (build 19): players write too (Enter; Tab switches ALL / TEAM; the own input is held while
the line is open). `TM_CHAT` carries a team flag byte both ways; the server sends a team message to the players
of the sender's side only (a spectator's team message to the spectators only). Team protocol 5. The ended
screen of a team game has PLAY AGAIN (new-room screen with the match's mode, width, touches); the nightly local
winner screen opens `RulesState(true)` (START begins the next local game). Saved servers: a direct-connect address
that answers is stored in config.xml `saved_servers` (newest first, max 8) and queried on every server list scan.

## Updates and channels (from build 10 / 2.2.1)
- `BLOBBY_BUILD`, `STABLE_VERSION`, `NIGHTLY_VERSION` in `src/Global.h`. One binary serves both channels: a package is nightly when its data has `channel.txt` containing `nightly` (Android: separate app `eu.blobbyport.nightly`, built with `CHANNEL=nightly platforms/android/build-android.sh`; Mac: `Blobby Nightly.app`, bundle id `eu.blobbyport.nightly`).
- Nightly-only so far: one selection in menus (mouse moves it, no second highlight) drawn with a bar and marker.
- `src/Updater.cpp`: the main menu reads the update manifest set at build time with `-DBLOBBY_UPDATE_MANIFEST=URL` (lines `channel platform build version url`; only package URLs on the manifest's own site are used). Without it, there is no update check. A higher build for its channel and platform shows UPDATE.
  - Linux / macOS / Windows: download with the system curl (wget on Linux as fallback), unpack with tar / ditto / tar.exe, write a small script that waits for the game to quit, copies the new files over the install folder (macOS: replaces the .app) and starts the game again. Needs write access to the game folder.
  - Android: DownloadManager fetches the APK, then the system installer opens (permission REQUEST_INSTALL_PACKAGES). Updates must be signed with the same key as the installed app.
  - Testing: `BLOBBY_UPDATE_URL` points to another update file (its host is then allowed), `BLOBBY_UPDATE_AUTO=1` installs an offered update without a click, `BLOBBY_NO_UPDATE=1` skips the check. CI runs a full self-update on macOS and Windows.
The main menu's title (nightly; `IMGUI::doTitle`, `RenderManagerSDL::drawTitle`; other renderers keep
`gfx/titel.bmp`): three pieces, Blobby, Volley and the 3, from `data/gfx/title3d.bmp` (per piece its lit front,
its silhouette and a quarter-size glow; `src/TitleGlyphs.h`; both made by `tools/titlegen.py`, which cuts the
words out of the original logo `gfx/titel.bmp` and sets TEAM in a heavy sans, slanted, burning; it was a 3 in the PR's first version). Each piece is a
block: its silhouette stacked 18 times behind the front (the first in the edge colours, blue left and red right
by vertex colour, the rest dark steel), turned (the slow drift) and projected in perspective with
`SDL_RenderGeometry`. Volley's o is a socket in the block (`ballX/Y/R`) with the game's ball sprite in it. A
timeline from the title's first frame: TEAM's slam (`T_SLAM`: shockwave, glow, shake, embers), the words'
arrival (`T_WORD`, streaks, sparks); then TEAM's heartbeat, embers (`mEmbers`), the glint (additive strips)
and lightning. Behind it a band across the screen (fading out above and below) from `data/gfx/titlebg.bmp`
(`tools/titlebg.py`: smoke, storm, magma, wind, gold, each seamless from left to right): each layer scrolls
sideways (strips split where its picture wraps round), strongest in its part of the band by vertex alpha (the wind scrolls fast and gusty, with blasts and debris flying,
its speed added up frame by frame so it never jumps, its mesh shuddering; lightning is its own layer, flashed
in strikes); one after the other surges, reaching further. Its entrance has a sound, `data/sounds/title.wav` (`tools/stagesounds.py`,
timed to TEAM's fall and slam), played once by the main menu, when the title starts. Behind the main menu and the credits (nightly) `drawMenuBackground` moves
over the two wide beaches (`backgrounds/strand*-wide.bmp`, either first): shots of 16 s, each from a random spot
to another nearby (sideways the other way than the last, up or down a little; random each launch), the view
760 x 570 of the 1400 x 1050 picture pushing in to 720 x 540, its top never above 280 (higher the sky turns into
space); the next shot fades in over the last for 3 s.
NEXT MATCH (`MatchSetupState`, the cog next to START or PLAY AGAIN) is the only screen before a local match. It is
the online room's stage (`MatchStage`, also behind `TeamOnlineState::room`): the screen says what is on it (`Setup`:
seats, rules, buttons, the countdown) and acts on what `draw` returns (`Result`). PLAYER 1 against the opponent, one
list on its tag (PLAYER 2, CPU - BEGINNER .. EXPERT), each with its character (a click on its name: the next one); in the sky court length (steps of 100),
touches per side (1-10, no limit), rule set, dash (OFF/BOTH/LEFT/RIGHT, the cog: the DASH view). MODE (config.xml
`local_mode`) picks 1 VS 1, the classic `LocalGameState`, or 2 VS 1 / 1 VS 2 / 2 VS 2: `LocalTeamState`, a `team::Match`
stepped here, the human seats from their own controls (`teamInput`, shared with the online game), the others by `team::Bot`
(strength 0..4 is bot level 4..0), drawn by `drawTeamMatch` (also the online game's court and score). POINTS TO WIN
(`local_points`, 1, 2, 5 .. 25, also written to `scoretowin` for the 1 vs 1's `DuelMatch`; a rule set may change it, as
firewall does) in every mode; the win needs a lead of `min(2, points)`, so 1 point is the first point (team protocol 24,
`FallbackGameLogic`, default.lua and classic.lua); the blitz rule set (2 points) is gone, 2 points plays like it. Seats by role: player 1 and the opponent in front, the teammate (`local_mate`) and
the second opponent (`local_opponent2`) behind, each PLAYER 2 or a CPU strength (PLAYER 2 on one seat at most), each with a
character (`power_left/right/mate/opponent2`). `MatchSetupState::savedMatch` makes the saved match, for START in the main menu.
START counts 3, 2, 1,
BLOB like a room (START again: at once); counting down, the lineup is filmed (`cam` in `MatchStage::draw`:
zoom of the stage's rectangle, the labels, VS and numbers moved with it, the controls sliding away); zoom and the
front pair's approach follow one ease-out over the three seconds (`slow`), the contact at BLOB; the back row steps up behind
(forward, bigger, its label with it) and leaps on 1 (the same ease-out: hanging in the air at BLOB, its label hidden). After the contact
`rush`: the camera into the clash, white over all; `Result::whiteOut` makes the state call
`RenderManager::whiteIn`, which keeps the screen white over whatever comes next (the match) and fades it out. PREVIEW swaps the lineup for the match as set up, full screen: two bots
play it with the chosen blobs, court length, touches and dash (rebuilt when one changes), the controls over it
(`Setup::preview`); LINEUP goes back. A room has PREVIEW too: its match with a bot on every seat, on this client
only (`DemoMatch`, shared by both). START and CANCEL both keep the choice; START in the main menu plays with it
directly. Options, GAME RULES (`RulesState`) keeps the sliders for the exact length.

The end of a match (`Finale`, `state/Finale.cpp`; the classic game's states in nightly only: `GameState::stepFinale`,
`LocalGameState`, `NetworkGameState`'s PLAYER_WON; the team states `LocalTeamState` and `TeamOnlineState`, where the
chat stays under it): `start` takes the court as last drawn (a `CourtView`: `viewOf`, `Finale::classicView`), the
ball's speed at the landing, the players and the headline; from then on the finale draws, not the game. It plays the
rest itself (engine-free, the same online): the ball bounces out (gravity, a damped bounce, off the blobs' two spheres),
the blobs finish their jumps, all at a rate that is 0 for the hit, then 0.11 until 2.1 s and back to 1 by 2.6 s
(`CourtView::timeScale` slows the particles too). The camera is `CourtView::camZoom` and `camFocus`
(`RenderManagerSDL::drawCourt` copies the world texture so that the focus is in the middle): onto the ball, over to
the winners at 2 s, at 3.05 s the rush (zoom times 1 + 4.5 rush^2.2) with white over all, the stage at 3.55 s
(`RenderManager::whiteIn`); a click or Escape after 0.3 s jumps to the rush. Events are stage events with their own
ids, sent again for a second: `SE_TOUCHDOWN` (the hit's crater, rings, sand and sparks), on the stage `SE_LAND`,
`SE_BURST`, `SE_SLAM`. The stage is the lineup's (a `CourtView` with `stage` set, drawn by `IMGUI::doCourtPreview`, fx
channel 150, the rectangle zoomed slowly in, kicked at the slam), lit in the winners' colours, `embers` 1.6 times as
many: the winners in front stand in the lineup's idles (`stageIdle`, `neckCrack`, shared with `MatchStage::draw`), from
the headline's slam powered up (`blobCharge` beating with it, trembling); the beaten
ones lie behind (tilted 86 degrees about the feet, dark, twitching now and then). `step` returns the button pressed
(`Finale::COG`: the cog); no buttons: drawn only, for a prompt over it. Its sounds: `finale_rush.wav` is made by
`tools/finalesounds.py` (with `stagesounds.py`'s helpers); `finale_touchdown.wav` (a slam, the energy draining, a long rumble; its own seed),
`finale_game.wav` (GAME!, at 0.7 under the boom),
`finale_land.wav` (a winner landing), `finale_victory.wav` and `finale_defeat.wav` (the headline) by
`tools/pointsounds.py`. `start`'s `mySide` (the device's side, -1 none of its own) picks them: won (or watching) the
victory, else the defeat. On the stage the states call `Ambience::afterMatch(Finale::won())`, not `inMatch()`:
`amb_after_win.wav` (a warm major pad breathing, embers) or `amb_after_lose.wav` (a low minor pad, a cold wind, a
far rumble), made by `tools/ambiencesounds.py`; not the beach, the crowd or the lineup's tension. The court's events share
one rising id (`nextCourtEventId`), the renderer handling each once.

A point (team matches: `PointShow`, the state's `mPoints`; its sounds mixed from CC0 recordings by
`tools/pointsounds.py`, which downloads them into `build/ambience-src`): `PointShow::sound` plays `point_win.wav` (1.0) for this
device's side, `point_lose.wav` (0.9) for the other (none of its own: `point_win` at 0.75), at the ball; `point` adds
`SE_POINT` or `SE_POINT_LOST` where the ball came down (won: a flash, a shake, a ring in the scorers' colour, sparks;
lost: a dull shake, a dark ring, dull sand, no flash), given again for half a second, and the score's flash (0.7 s, in
the scorers' colour, `drawTeamMatch`). Online it follows the confirmed score, as the whistle does (a jump of more
than a point, joining late, plays nothing). The classic matches too (`GameState`, by `ownSide`, the scorer's colour): their
hits go to `RenderManager::setCourtEvents`. `PointShow` is in `state/PointShow.h`. A point by a
mistake with the ball in the air (a double touch, too many touches) sets `StageEvent::air`: the hit is a burst at the
ball (`airHit`), nothing on the sand; the touchdown the same. (The SDL renderer draws every
classic match as a `CourtView` with `drawCourt`, as the team games: `drawGame` builds the view, and on the normal
800 court adds the mouse marker and, without a back button, the flag. Its old sprite path, the original game's, is
gone; the OpenGL renderer, not used in nightly, still has its own.) The winning point is the finale's.
