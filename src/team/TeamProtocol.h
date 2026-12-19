/*=============================================================================
Team / rollback game protocol (nightly). Version 2.

Every packet starts with the byte ID_TEAM and one sub type byte. Old 1 vs 1
clients never send ID_TEAM and the server never sends it to them, so they share
one server. Old servers drop ID_TEAM; the client then sees no TM_ROOMS answer.

Rooms: a player creates a room (mode + court length + touch limit), others join
free seats, anyone in the room can put a bot on a free seat. The game starts
when every seat is taken. If a player leaves during the game a bot takes over.

Inputs are tagged with the server frame they are meant for. The client runs a
few frames ahead of the server (rollback): it predicts with its own inputs and
the other players' last known inputs, and when a server state arrives it goes
back to it and replays its own inputs on top. The server tells every client how
early its inputs arrive (lead) so the client can keep just ahead.

client -> server
  TM_HELLO   u8 protocol, str name, u32 color, u8 power (team::Power)  reliable
  TM_POWER   u8 power                  change the own blob (in the lobby or a room before the start)
  TM_CREATE  u8 mode, u16 width, u8 maxTouches (0 = no limit), u8 scoreToWin, u8 flags (bits 0-1 left dash mode, 2-3 right dash mode, 4 fast dash hits, 5-6 dash delay)
  TM_JOIN    u16 room
  TM_SEAT    u8 seat                   move to a free seat of the own room
  TM_ADDBOT  u8 seat (255 = first free)
  TM_BEGIN   -                         start the own room (its host, every seat taken; a room never starts by itself):
                                        a countdown of 4 seconds (3, 2, 1, FIGHT) in the room list, then the match;
                                        again during the countdown: the match at once
  TM_BOTPOWER u8 seat, u8 power       a bot's blob in the own room (its host, before the start)
  TM_SETTINGS u8 mode, u16 width, u8 maxTouches, u8 scoreToWin, u8 flags   the own room's rules (its host, before
                                        the start; a new mode keeps the players' seats where it can, bots go first)
  TM_LEAVE   -
  TM_INPUT   u32 frame of the newest input, u8 n, n x u8 bits (oldest first)   unreliable

server -> client
  TM_ROOMS   u8 count, count x room                                     reliable
             room = u16 id, u8 mode, u16 width, u8 maxTouches, u8 scoreToWin, u8 flags, u8 running, u8 hostSeat (255: none), u8 countdown (3 2 1 0, 255: none),
                    u8 seats, seats x (u8 kind 0 free 1 player 2 bot, str name, u8 power, u32 color (0: a bot))
  TM_INROOM  u16 room (0 = none), u8 own seat (255 = none)              reliable
  TM_START   u16 room, u8 mode, u16 width, u8 maxTouches, u8 scoreToWin, u8 flags,
             u8 seats, u8 yourSeat, seats x (u8 side, u8 kind, str name, u32 color, u8 power)  reliable
  TM_STATE   i8 lead, State (contains the frame and every blob's input)   unreliable sequenced
  TM_SEATS   u8 seats, seats x (u8 kind, str name)   (a player was replaced by a bot) reliable
  TM_END     i8 winner side (-1 = aborted)                               reliable

str = u8 length + bytes (at most 32)
=============================================================================*/

#pragma once

#include <algorithm>
#include <string>
#include <vector>

#include "NetworkMessage.h"
#include "raknet/BitStream.h"
#include "TeamMatch.h"

namespace team
{

const unsigned char PROTOCOL = 26;   // 26: the serve toss is free for either blob of the serving team; 25: hit-stop: the game stands still for a few frames after a power hit (State hitstop: a blitz smash by its orbs, 4 to 13 frames; the presses in it kept for the frame after it, State buffered); a plain touch no longer carries a teammate's power hit (only a power hit stacks); 24: points to win 1 (the first point wins: a lead of one) and 2; 23: a teammate's touch keeps the ball heavy again (heavy and the team stack go over together, as in 19 to 21); 22: koloss heavy only from spikes again (as in 14), a teammate's touch takes the weight off, the stomp's lift and the koloss's own next touch are normal balls; 21: springer's air jump is stronger (AIR_JUMP 0.85, was 0.7), gives the dash back and ends a running one, jump held after it hovers; blitz may smash the serve (armed before it), its smash builds up to three orbs by its touches (PowerState 7 bytes, team boost up to 1.8); 20: a stomp ends a running dash (it dives at once), its reach goes by the impact speed (PowerState stompSpeed); 19: a teammate's touch keeps the ball heavy, and power hits stack for the team (State boost, boostSlot); a touch goes on while the blob stays in contact (powerRecontact: a jump into the ball keeps a smash or a heavy receive); the stomp's lift is heavy, the koloss's own touch keeps a heavy ball; 18 (not used any more): no second touch off a wall; 17: rebalance: springer runs faster, air jump by jump again, swift hits; koloss heavy from any air hit on the run, the stomp reaches further from higher, blitz's smash back after 15 s or at the serve (PowerState 6 bytes); 16: each seat's colour in the room list (the room shows the blobs); 15: a ball off a wall or the net may be played again by the same blob (no double touch), a heavy receive is never a dead ball (HEAVY_KEEP); 14: koloss heavy only from spikes (flat or down, Power.h powerHeavy), and only for opponents; 13: koloss heavy hits and stomp, take a bot's seat in a running room (TM_TAKE), seat colors in TM_SEATS; 12: blob characters with powers (Power.h); 3: serve toss, dash; 4: dash scales with the court, spectators, chat; 5: team chat; 6: dash in 1 vs 1 (room flag); 7: dash hits are faster; 8: dash per side in every mode, fast dash hits a room flag; 9: dash modes (sideways, all ways), delay, last direction, down input; 10: dash cooldown once per ball; 11: dash hits go towards the dash, the serve too
const int CHAT_MAX = 60;           // characters in a chat message
const int INPUT_REDUNDANCY = 12;   // inputs repeated in every TM_INPUT, so lost packets don't matter

enum SubType : unsigned char
{
	TM_HELLO = 1,
	TM_CREATE,
	TM_JOIN,
	TM_SEAT,
	TM_ADDBOT,
	TM_LEAVE,
	TM_INPUT,
	TM_WATCH,       // watch a running room
	TM_CHAT,        // message (client -> server: text, team flag; server -> clients: name, text, team flag)
	TM_POWER,       // the own blob character
	TM_TAKE,        // take a bot's seat in a running room (room, seat): join a game, or come back to it
	TM_BEGIN,       // start the own room's match (its host, once every seat is taken)
	TM_SETTINGS,    // change the own room's mode and rules (its host, before the start)
	TM_BOTPOWER,    // a bot's blob character in the own room (its host, before the start)
	TM_ROOMS = 32,
	TM_INROOM,
	TM_START,
	TM_STATE,
	TM_SEATS,
	TM_END
};

enum SeatKind : unsigned char { SEAT_FREE = 0, SEAT_PLAYER = 1, SEAT_BOT = 2 };

/// sides of the seats of a mode, in seat order
inline std::vector<int> seatSides(Mode m)
{
	switch (m)
	{
		case Mode::ONE_VS_ONE: return {SIDE_LEFT, SIDE_RIGHT};
		case Mode::TWO_VS_ONE: return {SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT};
		default: return {SIDE_LEFT, SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT};
	}
}

inline void writeStr(RakNet::BitStream& s, const std::string& str, size_t max = 32)
{
	unsigned char n = (unsigned char)std::min<size_t>(str.size(), max);
	s.Write(n);
	if (n) s.Write(str.data(), n);
}

inline bool readStr(RakNet::BitStream& s, std::string& out, unsigned char max = 32)
{
	unsigned char n = 0;
	if (!s.Read(n) || n > max) return false;
	out.resize(n);
	return n == 0 || s.Read(&out[0], n);
}

inline void header(RakNet::BitStream& s, SubType t)
{
	s.Write((unsigned char)ID_TEAM);
	s.Write((unsigned char)t);
}

inline void writeVec(RakNet::BitStream& s, const Vector2& v) { s.Write(v.x); s.Write(v.y); }
inline bool readVec(RakNet::BitStream& s, Vector2& v) { return s.Read(v.x) && s.Read(v.y); }

inline void writeState(RakNet::BitStream& s, const State& st)
{
	s.Write(st.frame);
	s.Write((unsigned char)st.slots);
	for (int i = 0; i < st.slots; ++i)
	{
		writeVec(s, st.blob[i].pos);
		writeVec(s, st.blob[i].vel);
		s.Write(st.blob[i].anim);
		s.Write(st.blob[i].animSpeed);
		s.Write((unsigned char)st.blob[i].squish);
		s.Write((unsigned char)st.input[i]);
		uint8_t dash[4];
		st.blob[i].dash.pack(dash);
		for (uint8_t d : dash) s.Write(d);
		uint8_t power[PowerState::PACKED];
		st.blob[i].power.pack(power);
		for (uint8_t d : power) s.Write(d);
	}
	writeVec(s, st.ballPos);
	writeVec(s, st.ballVel);
	s.Write(st.ballRot);
	s.Write(st.ballAngVel);
	unsigned char flags = (st.ballValid ? 1 : 0) | (st.running ? 2 : 0) | (st.servingSide == SIDE_RIGHT ? 4 : 0);
	s.Write(flags);
	s.Write((unsigned short)st.score[0]);
	s.Write((unsigned short)st.score[1]);
	s.Write((unsigned char)std::min(st.touches[0], 255));
	s.Write((unsigned char)std::min(st.touches[1], 255));
	s.Write((char)st.lastTouch);
	s.Write((unsigned char)st.server[0]);
	s.Write((unsigned char)st.server[1]);
	s.Write((char)st.winner);
	s.Write((unsigned char)st.squishGround);
	s.Write((unsigned char)std::max(0, std::min(255, st.boost - 100)));
	s.Write((char)st.boostSlot);
	s.Write((unsigned char)std::max(0, std::min(255, st.hitstop)));
	for (int i = 0; i < st.slots; ++i)
		s.Write((unsigned char)st.buffered[i]);
}

/// sides are not sent (they never change); keep them from `st`
inline bool readState(RakNet::BitStream& s, State& st)
{
	unsigned char n, sq, in, flags, t0, t1, s0, s1, sg;
	unsigned short a, b;
	unsigned char last, win;   // -1 = none, sent as a byte; read unsigned and cast back (plain char is unsigned on ARM phones)
	if (!s.Read(st.frame) || !s.Read(n) || n > MAX_SLOTS) return false;
	st.slots = n;
	for (int i = 0; i < n; ++i)
	{
		if (!readVec(s, st.blob[i].pos) || !readVec(s, st.blob[i].vel) || !s.Read(st.blob[i].anim)
			|| !s.Read(st.blob[i].animSpeed) || !s.Read(sq) || !s.Read(in))
			return false;
		uint8_t dash[4];
		for (uint8_t& d : dash)
			if (!s.Read(d)) return false;
		st.blob[i].dash.unpack(dash);
		uint8_t power[PowerState::PACKED];
		for (uint8_t& d : power)
			if (!s.Read(d)) return false;
		st.blob[i].power.unpack(power);
		st.blob[i].squish = sq;
		st.input[i] = in;
	}
	if (!readVec(s, st.ballPos) || !readVec(s, st.ballVel) || !s.Read(st.ballRot) || !s.Read(st.ballAngVel)
		|| !s.Read(flags) || !s.Read(a) || !s.Read(b) || !s.Read(t0) || !s.Read(t1) || !s.Read(last)
		|| !s.Read(s0) || !s.Read(s1) || !s.Read(win) || !s.Read(sg))
		return false;
	st.ballValid = flags & 1;
	st.running = flags & 2;
	st.servingSide = (flags & 4) ? SIDE_RIGHT : SIDE_LEFT;
	st.score[0] = a; st.score[1] = b;
	st.touches[0] = t0; st.touches[1] = t1;
	st.lastTouch = (signed char)last;
	st.server[0] = s0; st.server[1] = s1;
	st.winner = (signed char)win;
	st.squishGround = sg;
	unsigned char boost, boostSlot, hitstop;
	if (!s.Read(boost) || !s.Read(boostSlot) || !s.Read(hitstop))
		return false;
	st.hitstop = hitstop;
	for (int i = 0; i < n; ++i)
		if (!s.Read(st.buffered[i]))
			return false;
	st.boost = 100 + boost;
	st.boostSlot = (signed char)boostSlot;
	if (st.boostSlot >= n) st.boostSlot = -1;
	return true;
}

struct RoomInfo
{
	unsigned short id = 0;
	Mode mode = Mode::TWO_VS_TWO;
	Settings settings;
	bool running = false;
	std::vector<unsigned char> kind;
	std::vector<std::string> name;
	std::vector<unsigned char> power;   // team::Power of each seat
	std::vector<uint32_t> color;        // each seat's blob colour (0: a bot, which plays in its team's colour)
	int hostSeat = -1;                  // the seat of the player who decides the rules and starts (-1: none)
	int countdown = -1;                 // starting: 3, 2, 1, then 0 (FIGHT) for a second each; -1: not starting
	int freeSeats() const { return (int)std::count(kind.begin(), kind.end(), (unsigned char)SEAT_FREE); }
};

inline void writeRoom(RakNet::BitStream& s, const RoomInfo& r)
{
	s.Write(r.id);
	s.Write((unsigned char)r.mode);
	s.Write((unsigned short)r.settings.width);
	s.Write((unsigned char)r.settings.maxTouches);
	s.Write((unsigned char)r.settings.scoreToWin);
	s.Write(r.settings.flags());
	s.Write((unsigned char)r.running);
	s.Write((unsigned char)(r.hostSeat < 0 ? 255 : r.hostSeat));
	s.Write((unsigned char)(r.countdown < 0 ? 255 : r.countdown));
	s.Write((unsigned char)r.kind.size());
	for (size_t i = 0; i < r.kind.size(); ++i)
	{
		s.Write(r.kind[i]);
		writeStr(s, r.name[i]);
		s.Write(i < r.power.size() ? r.power[i] : (unsigned char)0);
		s.Write(i < r.color.size() ? r.color[i] : (uint32_t)0);
	}
}

inline bool readRoom(RakNet::BitStream& s, RoomInfo& r)
{
	unsigned char mode, touches, stw, flags, running, host, count, n;
	unsigned short width;
	if (!s.Read(r.id) || !s.Read(mode) || !s.Read(width) || !s.Read(touches) || !s.Read(stw) || !s.Read(flags) || !s.Read(running)
		|| !s.Read(host) || !s.Read(count) || !s.Read(n) || n > MAX_SLOTS)
		return false;
	r.hostSeat = host < n ? host : -1;
	r.countdown = count == 255 ? -1 : count;
	r.settings.setFlags(flags);
	r.mode = (Mode)mode;
	r.settings.width = width;
	r.settings.maxTouches = touches;
	r.settings.scoreToWin = stw;
	r.running = running;
	r.kind.resize(n);
	r.name.resize(n);
	r.power.resize(n);
	r.color.resize(n);
	for (int i = 0; i < n; ++i)
		if (!s.Read(r.kind[i]) || !readStr(s, r.name[i]) || !s.Read(r.power[i]) || !s.Read(r.color[i]))
			return false;
	return true;
}

}
