/*=============================================================================
Blobby Volley 2 - blob characters with a special power (nightly), shared by the
team engine (team::Match) and the classic engine (PhysicWorld), so a power works
the same in local games, team games and online.

  NORMAL    no power; dashes if the room or the settings allow it
  SPRINGER  jumps higher, runs a bit faster, and can jump once more in the air (jump
            pressed again in the air; recharged on landing). A hit in the air while
            running towards the opponents leaves a bit faster (SWIFT_HIT). The power
            key does nothing.
  KOLOSS    a quarter bigger: blocks and reaches more; runs a bit slower.
            Heavy attacks: its hits in the air are a bit faster. A real attack leaves
            the ball heavy: a spike from the front zone (near the net), flat or down
            (HEAVY_FRONT_ANGLE), or from further back a hard drive at an even flatter
            angle (HEAVY_BACK_ANGLE); a ball hit up is never heavy. The next touch
            by an opponent then keeps part of the ball's speed (HEAVY_CARRY): a spike
            received from above goes out low, a drive pushes the receive back. Any
            other hit is a normal ball, and a teammate's touch keeps the ball heavy
            for the opponents (stacked with its own power hit), without any effect on it.
            Stomp (power key in the air): dives down; landing next to a low ball on
            its own side bounces the ball up (once per rally, recharged for each
            serve). The faster it hits the ground, the further it reaches (stompReach).
  BLITZ     press the power key just before a hit: the ball leaves much
            faster. A press arms it for SMASH_WINDOW frames, the hit uses it, a press
            without a hit wastes it. Recharged SMASH_COOLDOWN after (15 s), or for the
            next serve, whichever comes first. Passive: building charge, each touch of the
            ball takes TOUCH_CHARGE (2.5 s) off the wait. It may be armed for the serve
            too (a miss before the serve costs nothing). Its orbs: one when it is back, each
            own touch while it is there adds one up to SMASH_ORBS, each faster (SMASH_BOOST_ORB).

The power key is a key of its own (input options), apart from jump and dash;
every character may dash when the rules let its side dash.
Everything here is deterministic and part of the simulated state (PowerState),
so the rollback netcode predicts and corrects it like the rest of the match.
=============================================================================*/
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "Vector.h"
#include "GameConstants.h"

namespace team
{

enum Power : uint8_t { POWER_NONE = 0, POWER_SPRINGER = 1, POWER_KOLOSS = 2, POWER_BLITZ = 3, POWER_COUNT = 4 };

inline int clampPower(int p) { return p >= 0 && p < POWER_COUNT ? p : POWER_NONE; }

inline const char* powerName(int p)
{
	switch (clampPower(p))
	{
		case POWER_SPRINGER: return "SPRINGER";
		case POWER_KOLOSS: return "KOLOSS";
		case POWER_BLITZ: return "BLITZ";
		default: return "NORMAL";
	}
}

/// the selection screen: two lines about the power (at most 28 characters each) ...
inline const char* powerInfo(int p, int line)
{
	static const char* text[POWER_COUNT][2] = {
		{"THE CLASSIC BLOB", "NO SPECIAL POWER"},
		{"JUMPS HIGHER, RUNS FASTER", "JUMP AGAIN IN THE AIR"},
		{"SPIKES HEAVY, HARD TO TAKE", "POWER KEY: STOMP LIFTS BALL"},
		{"POWER KEY JUST BEFORE A HIT", "THE BALL FLIES MUCH FASTER"},   // and touches recharge it (powerCost)
	};
	return text[clampPower(p)][line ? 1 : 0];
}
/// ... and its price
inline const char* powerCost(int p)
{
	switch (clampPower(p))
	{
		case POWER_KOLOSS: return "RUNS SLOWER";
		case POWER_BLITZ: return "15 S, LESS WITH EACH TOUCH";
		default: return "";
	}
}

// running speed (times BLOBBY_SPEED) and jump start speed (times BLOBBY_JUMP_ACCELERATION:
// 1.072 = 15 % higher). Only in a rally: while the ball waits for the serve
// every blob moves like a normal one (the CPU scripts line up for the serve in normal steps)
inline float powerSpeed(int p, bool rally = true) { return !rally ? 1.f : p == POWER_SPRINGER ? 1.1f : p == POWER_KOLOSS ? 0.9f : 1.f; }
inline float powerJump(int p, bool rally = true) { return !rally ? 1.f : p == POWER_SPRINGER ? 1.072f : 1.f; }
// body size (collision spheres and picture)
inline float powerSize(int p) { return p == POWER_KOLOSS ? 1.25f : 1.f; }

const float AIR_JUMP = 0.85f;       // the air jump starts at this share of a jump's speed (0.72 of a jump's height)
const int HOVER_UNTIL = 75;         // jump held after the air jump: up to this many frames after it (1 s) ...
const float HOVER_FALL = 1.5f;      // ... the springer falls no faster than this (a slow sink)
const float SMASH_BOOST = 1.4f;     // ball speed of a smash with one orb (times the normal hit) ...
const int SMASH_ORBS = 3;           // ... the orbs it may build up (each own touch while it is there adds one) ...
const float SMASH_BOOST_ORB[SMASH_ORBS + 1] = {1.f, SMASH_BOOST, 1.55f, 1.7f};   // ... and the speed with that many
const int SMASH_WINDOW = 16;        // frames a press of the power key stays armed
const int SMASH_COOLDOWN = 15 * 75; // frames (15 s) until a used or wasted smash is back (or the next serve)
const int TOUCH_CHARGE = 75 * 5 / 2; // frames (2.5 s) each touch of the ball takes off that wait
const float HEAVY_HIT = 1.1f;       // ball speed of a koloss hit (times the normal hit)
const float HEAVY_CARRY = 0.55f;    // share of a heavy ball's speed that a receive keeps ...
const float HEAVY_OWN = 0.85f;      // ... added to this share of a normal hit
const float HEAVY_KEEP = 0.55f;     // a heavy receive keeps at least this share of the normal hit's rise and forward speed
const float HEAVY_FRONT = 0.4f;     // front zone: this share of the own half next to the net
const float HEAVY_FRONT_ANGLE = 0.58f; // there an attack may rise at most this much per unit forward (about 30 degrees)
const float HEAVY_BACK_ANGLE = 0.27f;  // behind it: a drive at most this much (about 15 degrees)
const float SWIFT_HIT = 1.08f;      // ball speed of a springer hit in the air on the run (times the normal hit)
const int BOOST_MAX = 180;          // a team's power hits stack up to this (hundredths of the normal hit's speed)
const float STOMP_SPEED = 20.f;     // the stomp dives down at this speed
const float STOMP_REACH = 190.f;    // a ball this far to the side ...
const float STOMP_LOW = 280.f;      // ... and its middle this low over the ground bounces up from a stomp
const float STOMP_HEIGHT = 130.f;   // as a dive started this high lands (about the top of a jump); faster: further
const float STOMP_LIFT = -13.f;     // to this vertical speed

/// the feet stay on the ground: a bigger blob's middle is higher by this
inline float powerLift(int p) { return (BLOBBY_HEIGHT / 2) * (powerSize(p) - 1); }
inline Vector2 lowerSphere(const Vector2& pos, int p)
{
	return Vector2(pos.x, pos.y - powerLift(p) + BLOBBY_LOWER_SPHERE * powerSize(p));
}
inline Vector2 upperSphere(const Vector2& pos, int p)
{
	return Vector2(pos.x, pos.y - powerLift(p) - BLOBBY_UPPER_SPHERE * powerSize(p));
}
inline float lowerRadius(int p) { return BLOBBY_LOWER_RADIUS * powerSize(p); }
inline float upperRadius(int p) { return BLOBBY_UPPER_RADIUS * powerSize(p); }

/// effects the renderer shows (also on other players' screens: they are part of the state)
enum PowerFx : uint8_t { FX_NONE = 0, FX_AIRJUMP = 1, FX_SMASH = 2, FX_ARM = 3, FX_FIZZLE = 4, FX_LAND = 5,
	FX_STOMP = 6,    // KOLOSS: the stomp lands (FX_LAND is a plain landing)
	FX_HEAVY = 7 };  // any blob: received a heavy ball

struct PowerState
{
	bool upHeld = false;     // jump key in the last frame
	bool keyHeld = false;    // power key in the last frame
	bool airJump = true;     // SPRINGER: the air jump is left; KOLOSS: the stomp of this jump is left
	bool charged = true;     // BLITZ: the smash of this rally is left; KOLOSS: the lift of this rally
	bool inAir = false;      // KOLOSS: in the air in the last frame (its landing)
	bool heavy = false;      // KOLOSS: its hit made the ball heavy, until the next touch by another blob
	bool stomping = false;   // KOLOSS: diving down
	uint8_t stompSpeed = 0;  // KOLOSS: the dive's speed down (at the landing: its impact), in quarters of a px per frame
	uint16_t recharge = 0;   // BLITZ: frames until the smash is back
	uint8_t armed = 0;       // BLITZ: frames the smash stays armed (at most 63)
	uint8_t fx = FX_NONE;    // the last effect ...
	uint8_t fxAge = 255;     // ... and frames since it, up to 255
	uint8_t orbs = 1;        // BLITZ: the smash's orbs (1 .. SMASH_ORBS): its speed (SMASH_BOOST_ORB); after a smash the ones it used

	/// seven bytes for the network
	static const int PACKED = 7;
	void pack(uint8_t out[PACKED]) const
	{
		out[0] = (uint8_t)((upHeld ? 1 : 0) | (keyHeld ? 2 : 0) | (airJump ? 4 : 0) | (charged ? 8 : 0) | ((fx & 7) << 4) | (inAir ? 128 : 0));
		out[1] = (uint8_t)((armed & 63) | (heavy ? 64 : 0) | (stomping ? 128 : 0));
		out[2] = fxAge;
		out[3] = stompSpeed;
		out[4] = (uint8_t)(recharge & 255);
		out[5] = (uint8_t)(recharge >> 8);
		out[6] = orbs;
	}
	void unpack(const uint8_t in[PACKED])
	{
		upHeld = in[0] & 1;
		keyHeld = in[0] & 2;
		airJump = in[0] & 4;
		charged = in[0] & 8;
		fx = (in[0] >> 4) & 7;
		inAir = in[0] & 128;
		armed = in[1] & 63;
		heavy = in[1] & 64;
		stomping = in[1] & 128;
		fxAge = in[2];
		stompSpeed = in[3];
		recharge = (uint16_t)(in[4] | (in[5] << 8));
		orbs = (uint8_t)std::max(1, std::min(SMASH_ORBS, (int)in[6]));
	}
	void effect(PowerFx f) { fx = f; fxAge = 0; }
};

/// one frame, before the blob moves: the air jump (sets vel.y), the stomp and arming the smash.
/// rally: the ball is in play (not hanging for the serve); height: the blob over the ground.
inline void powerStep(PowerState& s, int p, bool up, bool key, bool onGround, bool rally, Vector2& vel, float height)
{
	if (s.fxAge < 255)
		s.fxAge++;
	if (p == POWER_SPRINGER)
	{
		// jump pressed again in the air
		if (onGround)
			s.airJump = true;
		else if (up && !s.upHeld && s.airJump)
		{
			// on the way up it adds to the jump (in energy: the air jump's own height on top of where this
			// jump would peak, so never above an air jump from the top); on the way down a fresh one
			const float air = BLOBBY_JUMP_ACCELERATION * powerJump(p) * AIR_JUMP;   // upwards: negative
			vel.y = vel.y < 0 ? -std::sqrt(vel.y * vel.y + air * air) : air;
			s.airJump = false;
			s.effect(FX_AIRJUMP);
		}
		// hover: jump held after the air jump, it sinks slowly for a moment (to time a hit, to wait for the ball)
		else if (up && !onGround && s.fx == FX_AIRJUMP && s.fxAge <= HOVER_UNTIL && vel.y > HOVER_FALL)
			vel.y = HOVER_FALL;
	}
	else if (p == POWER_KOLOSS)
	{
		if (!rally)
		{
			s.charged = true;
			s.heavy = false;
		}
		if (onGround)
		{
			if (s.inAir)
				s.effect(s.stomping ? FX_STOMP : FX_LAND);
			s.stomping = false;
			s.airJump = true;
		}
		else if (key && !s.keyHeld && s.airJump)
		{
			// the stomp: straight down
			vel.y = std::max(vel.y, STOMP_SPEED);
			s.airJump = false;
			s.stomping = true;
		}
		// the dive's speed, for the landing (the engine stops the blob on the ground before the next frame)
		if (s.stomping && !onGround)
			s.stompSpeed = (uint8_t)std::max(0.f, std::min(255.f, vel.y * 4));
		s.inAir = !onGround;
	}
	else if (p == POWER_BLITZ)
	{
		if (!rally)
		{
			// the ball waits for the serve: the smash is there, and may be armed for the serve itself (a miss
			// costs nothing, it is back for the serve anyway)
			if (!s.charged)
				s.orbs = 1;   // back for the serve: one orb (a smash kept from the rally keeps its orbs)
			s.charged = true;
			s.recharge = 0;
			if (s.armed > 0 && --s.armed == 0)
				s.effect(FX_FIZZLE);
			if (key && !s.keyHeld && s.armed == 0)
			{
				s.armed = SMASH_WINDOW;
				s.effect(FX_ARM);
			}
		}
		else
		{
			if (s.armed > 0 && --s.armed == 0)
			{
				s.charged = false;   // pressed, but no hit in time: wasted
				s.recharge = SMASH_COOLDOWN;
				s.orbs = 1;
				s.effect(FX_FIZZLE);
			}
			// back after the cooldown, even in the same rally
			if (!s.charged && s.armed == 0 && s.recharge > 0 && --s.recharge == 0)
			{
				s.charged = true;
				s.orbs = 1;
			}
			if (key && !s.keyHeld && s.charged && s.armed == 0)
			{
				s.armed = SMASH_WINDOW;
				s.effect(FX_ARM);
			}
		}
	}
	s.upHeld = up;
	s.keyHeld = key;
}

/// how far a stomp reaches (1: as a dive from the top of a plain jump lands): more the faster it hits the ground,
/// e.g. from higher, or out of a down dash. The impact speed counts as the fall it takes to reach it from the dive's
/// start (STOMP_SPEED), so a plain stomp reaches as far as when this went by the height
inline float stompReach(const PowerState& s)
{
	const float v = s.stompSpeed / 4.f;
	const float fall = (v * v - STOMP_SPEED * STOMP_SPEED) / (2 * GRAVITATION);
	return std::max(0.8f, std::min(2.2f, (fall + 170) / (STOMP_HEIGHT + 170)));
}

/// the frame a stomp lands (after powerStep): a low ball near the koloss on its side bounces up,
/// once per rally. ballHere: the ball is on the koloss's side. Returns whether it did.
inline bool powerStomp(PowerState& s, int p, const Vector2& pos, const Vector2& ball, Vector2& ballVel,
	bool ballHere, bool rally)
{
	if (p != POWER_KOLOSS || s.fx != FX_STOMP || s.fxAge != 0 || !s.charged || !rally || !ballHere)
		return false;
	const float reach = stompReach(s);
	if (std::abs(ball.x - pos.x) > STOMP_REACH * reach || ball.y < GROUND_PLANE_HEIGHT_MAX - STOMP_LOW * (1 + 0.5f * (reach - 1)))
		return false;
	ballVel.y = std::min(ballVel.y, STOMP_LIFT);
	ballVel.x *= 0.4f;
	s.charged = false;
	return true;
}

/// a blitz's smash speed now, by its orbs
inline float smashBoost(const PowerState& s) { return SMASH_BOOST_ORB[std::max(1, std::min(SMASH_ORBS, (int)s.orbs))]; }

/// a hit: the factor for the ball speed (SMASH_BOOST_ORB by the orbs if an armed smash is used now, HEAVY_HIT for
/// a koloss hit in the air, SWIFT_HIT for a springer hit in the air on the run; from the ground they hit like
/// any blob). running: the blob runs towards the opponents (onTheRun)
inline float powerHit(PowerState& s, int p, bool rally, bool air, bool running)
{
	if (p == POWER_KOLOSS)
	{
		s.heavy = false;    // powerHeavy decides
		return air && rally ? HEAVY_HIT : 1.f;
	}
	if (p == POWER_SPRINGER)
	{
		if (!air || !rally || !running)
			return 1.f;
		s.effect(FX_SMASH);   // for a springer: the swift hit
		return SWIFT_HIT;
	}
	if (p != POWER_BLITZ)
		return 1.f;
	// the serve too, with the smash armed before it
	if (s.armed == 0)
	{
		if (!rally)
			return 1.f;
		// building charge: a touch brings the smash closer (back the next frame if this ends the wait); with the
		// smash there, it adds an orb
		if (!s.charged && s.recharge > 0)
			s.recharge = (uint16_t)std::max(1, s.recharge - TOUCH_CHARGE);
		else if (s.charged && s.orbs < SMASH_ORBS)
			s.orbs++;
		return 1.f;
	}
	const float boost = smashBoost(s);
	s.armed = 0;
	s.charged = false;
	s.recharge = SMASH_COOLDOWN;
	s.effect(FX_SMASH);   // the orbs stay (how strong this smash was, for its effect) until the smash is back with one
	return boost;
}

/// hit-stop (a fighting game's hit lag): frames the whole game stands still at the contact of a power hit, so
/// that it lands with weight: a blitz smash by its orbs (the more, the longer), a springer's swift hit, a koloss
/// spike (the ball heavy), a heavy ball received, a stomp lifting the ball
const int HITSTOP_SMASH[SMASH_ORBS + 1] = {0, 4, 8, 13};
const int HITSTOP_SWIFT = 2, HITSTOP_SPIKE = 4, HITSTOP_RECEIVE = 5, HITSTOP_LIFT = 3;

/// the hit-stop a hit just made asks for (the hitter's state after powerHit, powerHeavy and heavyReceive)
inline int powerHitstop(const PowerState& s, int p)
{
	int f = 0;
	if (s.fx == FX_SMASH && s.fxAge == 0)
		f = p == POWER_BLITZ ? HITSTOP_SMASH[std::max(1, std::min(SMASH_ORBS, (int)s.orbs))] : HITSTOP_SWIFT;
	if (s.fx == FX_HEAVY && s.fxAge == 0)
		f = std::max(f, HITSTOP_RECEIVE);
	if (p == POWER_KOLOSS && s.heavy)
		f = std::max(f, HITSTOP_SPIKE);
	return f;
}

/// frames one touch of the ball lasts: contacts by the same blob this soon after its hit are the same touch
/// (the debounce of both engines, GameLogic SQUISH_TOLERANCE)
const int TOUCH_FRAMES = 11;

/// a blob still in contact with the ball it just hit (jumping or running into it): the same touch goes on.
/// plain: this contact as a new hit with that touch's speed factor (a smash or a team's boost is kept).
/// A heavy receive instead carries the ball: kept on the blob's surface (center c, radius r), it takes only
/// HEAVY_OWN of the blob's push into it, like the receive's own hit in heavyReceive (whatever the push: a jump,
/// a run, a dash), so a heavy ball rises slower than the blob and leaves once the blob slows down. Returns the
/// ball's velocity; pos is moved onto the surface for a heavy ball
inline Vector2 powerRecontact(const Vector2& plain, const Vector2& ball, Vector2& pos, const Vector2& blob,
	const Vector2& c, float r, bool heavy)
{
	if (!heavy)
		return plain;
	const Vector2 n = Vector2(c, pos).normalise();
	pos = c + n * (r + BALL_RADIUS);
	const Vector2 rel = ball - blob;
	const float into = rel.x * n.x + rel.y * n.y;
	return into < 0 ? ball - n * (into * HEAVY_OWN) : ball;
}

/// the receiver of a heavy ball, in that touch (heavyReceive showed it)
inline bool heavyTouch(const PowerState& s) { return s.fx == FX_HEAVY && s.fxAge <= TOUCH_FRAMES; }

/// a team's power hits stack: a hit's own factor (powerHit) times what the ball carries from a teammate's hit
/// (carried, hundredths; 100 when it comes from the opponents or the same blob), at most BOOST_MAX. Returns the new
/// carried value; the hit's speed factor is that / 100
inline int powerCarry(float own, int carried)
{
	const int b = (int)std::lround(own * carried);
	return std::max(100, std::min(BOOST_MAX, b));
}

/// running towards the opponents: blobVelX the blob's sideways speed, toward = +1 if the opponents are at larger x
inline bool onTheRun(float blobVelX, float toward) { return blobVelX * toward > 0.5f; }

/// a koloss hit, after the ball's new speed is set: is it an attack that makes the ball heavy?
/// out = the new ball speed (y grows downwards), toward = +1 if the opponents are at larger x,
/// netDist = the blob's distance to the net, half = the width of one half of the court
inline void powerHeavy(PowerState& s, int p, bool rally, bool air, const Vector2& out, float toward, float netDist, float half)
{
	if (p != POWER_KOLOSS)
		return;
	const float forward = out.x * toward;
	if (!rally || !air || forward <= 0)
		s.heavy = false;
	else if (netDist < half * HEAVY_FRONT)
		s.heavy = -out.y <= forward * HEAVY_FRONT_ANGLE;      // front zone: a spike, flat or down
	else
		s.heavy = -out.y <= forward * HEAVY_BACK_ANGLE;       // back: a flat, hard drive
}

/// a heavy ball received by an opponent: the new ball speed (hit = the receive as a normal hit, in = the ball's
/// speed before it). The koloss loses the heavy ball, the receiver shows the effect.
inline Vector2 heavyReceive(PowerState& owner, PowerState& receiver, const Vector2& hit, const Vector2& in)
{
	owner.heavy = false;
	receiver.effect(FX_HEAVY);
	Vector2 out = hit * HEAVY_OWN + in * HEAVY_CARRY;
	// lower and pushed on, but never a dead ball: it still rises (or at least falls no steeper than a normal
	// receive would), and the carried speed never cancels where the receive sends it
	out.y = std::min(out.y, hit.y < 0 ? hit.y * HEAVY_KEEP : hit.y);
	if (hit.x > 0)
		out.x = std::max(out.x, hit.x * HEAVY_KEEP);
	else if (hit.x < 0)
		out.x = std::min(out.x, hit.x * HEAVY_KEEP);
	return out;
}

/// for the renderer: a springer hovering (jump held after its air jump, the fall held back), how much of the hover
/// is left (1 at the air jump, 0 at its end); 0 when it does not hover. velY: its speed down after the frame
inline float powerHover(const PowerState& s, int p, float velY, bool inAir)
{
	if (p != POWER_SPRINGER || !inAir || !s.upHeld || s.fx != FX_AIRJUMP || s.fxAge > HOVER_UNTIL)
		return 0;
	if (velY <= 0 || velY > HOVER_FALL + GRAVITATION + 0.01f)
		return 0;
	return std::max(0.05f, 1 - s.fxAge / (float)HOVER_UNTIL);
}

/// for the renderer: 0 no glow, 1 charged, 2 armed
inline int powerGlow(const PowerState& s, int p)
{
	if (p != POWER_BLITZ) return 0;
	return s.armed > 0 ? 2 : s.charged ? 1 : 0;
}

/// CPU players: a bot's jump key. A springer that wants its air jump (powerBot) lets go of jump for a frame and
/// presses it again; falling after it, it lets go (the bots plan with a plain fall, no hover)
inline bool botJump(const PowerState& s, int p, bool up, bool wantPower, float velY)
{
	if (p != POWER_SPRINGER)
		return up;
	if (wantPower)
		return !s.upHeld;
	return up && !(s.fx == FX_AIRJUMP && s.fxAge <= HOVER_UNTIL && velY > 0);   // falling (on the ground it is 0)
}
/// whether a bot presses its power key now (a springer: whether it wants its air jump, see botJump). me: blob position and
/// velocity, ball: position and velocity, ballHere: the ball is on the bot's side,
/// towardsNet: 1 for the left side, -1 for the right.
inline bool powerBot(const PowerState& s, int p, const Vector2& me, const Vector2& meVel, bool onGround,
	const Vector2& ball, const Vector2& ballVel, bool ballHere, bool rally, int towardsNet)
{
	if (!rally || !ballHere)
		return false;
	if (p == POWER_SPRINGER && !onGround && s.airJump && meVel.y > -3)
	{
		// near the top of a jump, the ball above and out of reach: jump again
		const Vector2 top = upperSphere(me, p);
		const Vector2 next = ball + ballVel * 6.f;
		const float dx = next.x - me.x;
		if (next.y < top.y - 15 && next.y > top.y - 200 && dx * dx < 80 * 80)
			return true;   // a press of jump (botJump)
	}
	else if (p == POWER_KOLOSS && !onGround && s.airJump && s.charged && meVel.y > -4)
	{
		// falling, a low ball close by about to land: stomp to lift it
		const Vector2 next = ball + ballVel * 8.f;
		if (ballVel.y > 0 && next.y > GROUND_PLANE_HEIGHT_MAX - STOMP_LOW + 60 && std::abs(next.x - me.x) < STOMP_REACH - 40)
			return !s.keyHeld;
	}
	else if (p == POWER_BLITZ && s.charged && s.armed == 0)
	{
		// the ball a few frames from the head: arm the smash
		const Vector2 head = upperSphere(me, p);
		const Vector2 next = ball + ballVel * 5.f;
		const float r = upperRadius(p) + BALL_RADIUS + 12;
		// only a hit that sends the ball towards the net: the ball meets the head on its net side
		if ((next - head).lengthSQ() < r * r && next.y < head.y + 10 && (next.x - head.x) * towardsNet > 4)
			return !s.keyHeld;
	}
	return false;
}

}
