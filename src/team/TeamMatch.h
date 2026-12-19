/*=============================================================================
Blobby Volley 2 - team modes (2 vs 1, 2 vs 2)

A separate match engine for more than one blob per side. The classic 1 vs 1
code (PhysicWorld, DuelMatch, GameLogic) is left untouched so old clients and
replays keep working bit for bit; this file reuses the same constants, so a
blob jumps, runs and hits exactly like in 1 vs 1.

Rules (2D volleyball):
 - every team may touch the ball at most 3 times before it goes over
 - in a team of two, the same blob may not touch the ball twice in a row
   (a lone blob in 2 vs 1 keeps the classic rule: up to 3 own touches)
 - ball on the ground = point for the other team (rally point), that team serves
 - the serve rotates between the blobs of a team
 - teammates bump into each other instead of overlapping
=============================================================================*/

#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "Vector.h"
#include "Dash.h"
#include "Power.h"

namespace team
{

const int MAX_SLOTS = 4;
const int SIDE_LEFT = 0;
const int SIDE_RIGHT = 1;

enum class Mode : uint8_t { TWO_VS_ONE = 1, TWO_VS_TWO = 2, ONE_VS_ONE = 3 };
const char* modeName(Mode m);

int playersFor(Mode m);

struct Input
{
	bool left = false, right = false, up = false;
	bool dash = false;   // a short burst, if the blob's side may dash (Settings::dashMode)
	bool down = false;   // only for a dash in all directions
	bool power = false;  // the power key of the blob character (Power.h)
	uint8_t bits() const { return (left ? 1 : 0) | (right ? 2 : 0) | (up ? 4 : 0) | (dash ? 8 : 0) | (down ? 16 : 0) | (power ? 32 : 0); }
	static Input fromBits(uint8_t b) { Input i; i.left = b & 1; i.right = b & 2; i.up = b & 4; i.dash = b & 8; i.down = b & 16; i.power = b & 32; return i; }
};

struct Settings
{
	float width = 800;      // court length, net in the middle
	int maxTouches = 3;     // per team before the ball must go over; 0 = no limit
	int scoreToWin = 15;
	uint8_t dashMode[2] = {DASH_OFF, DASH_OFF};   // how the blobs of a side (SIDE_LEFT, SIDE_RIGHT) may dash, whatever the mode
	bool dashBoost = true;                        // a hit during or just after a dash is DASH_HIT_BOOST times as fast
	uint8_t dashDelay = DELAY_SHORT;              // the dash cooldown (team::DashDelay)
	uint8_t power[MAX_SLOTS] = {0, 0, 0, 0};      // the character of each slot (team::Power, Power.h); not in flags()
	// room flags byte: bits 0-1 left dash mode, 2-3 right dash mode, 4 fast dash hits, 5-6 dash delay
	unsigned char flags() const { return (dashMode[0] & 3) | ((dashMode[1] & 3) << 2) | (dashBoost ? 16 : 0) | ((dashDelay & 3) << 5); }
	void setFlags(unsigned char f)
	{
		dashMode[0] = std::min(f & 3, (int)DASH_ALL);
		dashMode[1] = std::min((f >> 2) & 3, (int)DASH_ALL);
		dashBoost = f & 16;
		dashDelay = std::min((f >> 5) & 3, (int)DELAY_BALL);
	}
};

struct Blob
{
	int side = SIDE_LEFT;
	Vector2 pos, vel;
	float anim = 0, animSpeed = 0;
	int squish = 0;
	Dash dash;
	PowerState power;
};

struct Event
{
	enum Type : uint8_t { HIT = 1, GROUND, NET, WALL, FAULT_TOUCHES, FAULT_DOUBLE, POINT, SERVE, WIN };
	Type type;
	int8_t slot;   // blob that caused it, -1 if none
	int8_t side;   // side it concerns, -1 if none
	float intensity;
};

/// everything that is needed to draw (and later predict) a team match
struct State
{
	int slots = 0;
	Blob blob[MAX_SLOTS];
	Vector2 ballPos, ballVel;
	float ballRot = 0, ballAngVel = 0.1f;
	bool ballValid = true;     // false between a fault and the next serve
	bool running = false;      // false while the ball hangs for the serve
	int score[2] = {0, 0};
	int touches[2] = {0, 0};
	int lastTouch = -1;        // slot that touched the ball last
	int servingSide = SIDE_LEFT;
	int server[2] = {0, 0};    // which blob of each team serves next (index inside the team)
	int winner = -1;
	uint32_t frame = 0;
	uint8_t input[MAX_SLOTS] = {0, 0, 0, 0};   // input bits each blob used in the last step
	int squishGround = 0, squishWall = 0;
	// a power hit's speed (smash, koloss air hit, swift hit) stays with the ball for the team: the next touch by
	// a teammate hits with it too, times its own (Power.h powerCarry); in hundredths (100: none), from boostSlot's hit
	int boost = 100;
	int boostSlot = -1;
	// hit-stop: frames the game still stands still after a power hit (Power.h powerHitstop); the presses of jump,
	// dash and power in it (Input bits, new against the input before it) are kept for the first frame after it
	int hitstop = 0;
	uint8_t buffered[MAX_SLOTS] = {0, 0, 0, 0};
};

class Match
{
public:
	/// sides[i] = SIDE_LEFT / SIDE_RIGHT for slot i
	Match(const std::vector<int>& sides, const Settings& settings = Settings());
	const Settings& settings() const { return mSet; }

	void step(const Input* inputs);   // one input per slot
	const State& state() const { return mS; }
	void setState(const State& s) { mS = s; }
	std::vector<Event> takeEvents();

	int teamSize(int side) const;
	/// slot of the n-th blob of a side
	int slotOf(int side, int n) const;
	float homeX(int slot) const;

private:
	void handleBlob(int slot, const Input& in);
	bool hitBall(int slot);
	void ballWorld();
	void separateTeammates();
	void onHit(int slot, float intensity);
	void fault(int side, Event::Type why, int slot);
	bool canServe() const;
	void serve();

	State mS;
	Settings mSet;
	std::vector<Event> mEvents;
};

}
