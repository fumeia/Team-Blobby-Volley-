#include "TeamBot.h"

#include <algorithm>

#include <cmath>

#include "BotDash.h"
#include "GameConstants.h"
#include "state/BotLevels.h"

namespace team
{

// a flat spike (a koloss's heavy one, a blitz's smash): this far behind the ball (for a koloss's size; a smaller
// blob less), the ball at this height, jump this many frames before
static const float SPIKE_BEHIND = 55.f;
static const float SPIKE_Y = 170.f;
static const int SPIKE_JUMP = 18;

float Bot::landing(const State& s, float width, float y, int& steps) const
{
	return ballLanding(s.ballPos, s.ballVel, width, y, steps);
}

Input Bot::think(const Match& m, int slot)
{
	const State& real = m.state();
	State s = real;                           // as the bot sees it
	const float width = m.settings().width;
	const float net = width / 2;
	const Blob& me = s.blob[slot];
	const int side = me.side;
	const bool left = side == SIDE_LEFT;
	const float dir = left ? 1 : -1;          // towards the net
	Input in;
	mTick++;

	auto onMySide = [&](float x) { return left ? x < net : x > net; };

	// its human limits, by level
	if (mHandicapSlot != slot)
	{
		mHandicapSlot = slot;
		mHandicap = BotHandicap(botlevel::DELAY[std::max(0, std::min(botlevel::COUNT - 1, botlevel::COUNT - 1 - mLevel))], slot + 1);
	}
	const bool reacted = mHandicap.reacted(onMySide(real.ballPos.x));
	if (reacted && real.running)   // the hanging ball of the serve is seen as it is: it must be hit
	{
		mHandicap.misjudge(s.ballPos, s.ballVel);
		s.blob[slot].pos.x += dir * mHandicap.blobError();
	}
	if (reacted)
		mHandicap.observe(real.running, real.servingSide == side, real.touches[1 - side], real.touches[side], real.ballVel.x);
	else
		return in;

	// where would the ball meet a blob's head?
	int steps = 0;
	const float hitY = BOT_HIT_Y;
	float land = s.running ? landing(s, width, hitY, steps) : s.ballPos.x;
	// a koloss spike: where the ball comes down to the head near the top of a jump
	// a koloss always, a blitz with its smash ready: the ball leaves flat, where the heavy ball and the smash work
	const int power = m.settings().power[slot];
	const bool flatSpike = s.running && (power == POWER_KOLOSS || (power == POWER_BLITZ && me.power.charged));
	const float spikeBehind = SPIKE_BEHIND * powerSize(power) / powerSize(POWER_KOLOSS);
	int stepsHigh = 0;
	const float landHigh = flatSpike ? landing(s, width, SPIKE_Y, stepsHigh) : land;

	// who of my team goes for it?
	int mate = -1;
	for (int i = 0; i < s.slots; ++i)
		if (i != slot && s.blob[i].side == side)
			mate = i;
	// mine: the ball comes down here, or my team serves (the ball hangs above our server)
	bool mine = s.running ? onMySide(land) : onMySide(s.ballPos.x);
	bool iGo = mine;
	if (mine && mate >= 0)
	{
		bool iTouchedLast = s.lastTouch == slot && s.touches[side] > 0;
		bool mateTouchedLast = s.lastTouch == mate && s.touches[side] > 0;
		float dMe = std::fabs(me.pos.x - land), dMate = std::fabs(s.blob[mate].pos.x - land);
		if (iTouchedLast) iGo = false;
		else if (mateTouchedLast) iGo = true;
		else iGo = dMe < dMate - 1 || (std::fabs(dMe - dMate) <= 1 && slot < mate);   // one of the two, never both
		if (!s.running)   // serve: the server blob goes
			iGo = m.slotOf(side, s.server[side]) == slot;
	}

	float target;
	bool attack = false;
	if (!iGo)
	{
		float back = left ? width * 0.13f : width * 0.87f;
		float front = left ? width * 0.37f : width * 0.63f;
		if (mine)
		{
			// the mate plays it: wait in the half of the own court the ball is not coming down in
			float ref = s.running ? land : s.ballPos.x;
			bool ballInBack = std::fabs(ref - back) < std::fabs(ref - front);
			target = ballInBack ? front : back;
		}
		else
		{
			// nothing to play (the ball is over there): the team splits up, the one further from the net to the back,
			// the other to the front, so they never cross or walk into each other (the mate sees it the same way)
			const float meToNet = std::fabs(net - me.pos.x);
			const float mateToNet = mate >= 0 ? std::fabs(net - s.blob[mate].pos.x) : 0;
			const bool iBack = meToNet > mateToNet + 0.5f || (std::fabs(meToNet - mateToNet) <= 0.5f && slot < mate);
			target = iBack ? back : front;
		}
		if (mate < 0) target = m.homeX(slot);
	}
	else
	{
		// how many touches are left for my team?
		int limit = m.settings().maxTouches;
		int used = s.touches[side];
		// play it over with the last allowed touch, and anyway with the third
		bool over = (limit > 0 && used + 1 >= limit) || used >= 2 || mate < 0;
		bool pass = mate >= 0 && !over && used == 0;
		// stand behind the ball (seen from the net): the further the blob is behind it,
		// the flatter and longer the ball flies, so aim by the distance to the net
		float toNet = std::fabs(net - (s.running ? land : s.ballPos.x));
		float longShot = std::fmax(12.f, std::fmin(34.f, 10 + toNet * 0.045f));
		float behind = over ? longShot : (pass ? 6 : 10);
		int key = s.lastTouch * 8 + s.touches[0] * 64 + s.touches[1] * 1024 + (s.score[0] + s.score[1]) * 16384;
		if (key != mFlightKey)
		{
			mFlightKey = key;
			mSeed = mSeed * 1103515245u + 12345u + (unsigned)slot;
			float range = 5.f + 6.f * mLevel;
			mErr = ((mSeed >> 16) % 1000 / 999.f * 2 - 1) * range;
			mSeed = mSeed * 1103515245u + 12345u;
			mDashAttack = (mSeed >> 16) % 1000 < 1000 * BOT_DASH_ATTACK[std::max(0, std::min(4, 4 - mLevel))];
		}
		behind += over ? mErr : mErr * 0.4f;
		target = land - dir * behind;
		// near the net: attack, jump early and hit the ball high and hard
		attack = over && s.running && toNet < width * 0.18f && mLevel <= 2 && ((mFlightKey >> 3) + slot) % 3 != 0;
		if (attack && flatSpike)   // it meets the ball high in its jump, from behind it, so it leaves flat
			target = landHigh - dir * (spikeBehind + mErr * 0.2f);
		else if (attack)
			target = land - dir * (4 + mErr * 0.2f);
		if (!s.running)
			target = s.ballPos.x - dir * longShot;
	}
	// stay on my side
	float lo = left ? 0 : net + NET_RADIUS + BLOBBY_LOWER_RADIUS;
	float hi = left ? net - NET_RADIUS - BLOBBY_LOWER_RADIUS : width;
	target = std::fmax(lo, std::fmin(hi, target));

	const float slack = 3 + mLevel;
	if (me.pos.x < target - slack) in.right = true;
	if (me.pos.x > target + slack) in.left = true;

	if (iGo)
	{
		float dx = std::fabs(me.pos.x - s.ballPos.x);
		if (!s.running)
		{
			// serve: standing where it wanted to (no nearer than it walks, else it would wait there for ever), jump at
			// the hanging ball
			if (!in.left && !in.right && dx < 45 && (mTick % 20) < 2) in.up = true;
		}
		else if (attack && flatSpike)
			in.up = onMySide(s.ballPos.x) && std::fabs(me.pos.x - target) < 30 && (stepsHigh < SPIKE_JUMP || me.pos.y < GROUND_PLANE_HEIGHT);
		else if (attack && onMySide(s.ballPos.x) && dx < 60 && steps > 12 && steps < 32)
			in.up = true;
		else if (!attack && onMySide(s.ballPos.x) && s.ballVel.y > 0 && dx < 70 && s.ballPos.y > 180 && s.ballPos.y < 360)
			in.up = true;
	}
	// the character's power (Power.h): air jump, smash
	const int p = m.settings().power[slot];
	if (p != POWER_NONE)
	{
		const bool want = powerBot(me.power, p, real.blob[slot].pos, me.vel, me.pos.y >= GROUND_PLANE_HEIGHT, real.ballPos,
			real.ballVel, onMySide(real.ballPos.x), s.running, left ? 1 : -1);
		// a springer's air jump is a press of jump
		in.up = botJump(me.power, p, in.up, want, me.vel.y);
		in.power = p != POWER_SPRINGER && want;
	}
	// the dash planner (BotDash.h, shared with the Lua bots) adds a dash where it pays, around this bot's own run
	// and jump, for the ball it goes for; a dash hit on purpose only on some balls, by level. The engine dashes only
	// if the side may
	if (s.running && iGo && (m.settings().dashMode[side] != DASH_OFF || p == POWER_BLITZ))
	{
		DashView v;
		v.me = me.pos;
		v.meVel = me.vel;
		v.ball = s.ballPos;
		v.ballVel = s.ballVel;
		v.oppX = left ? width : 0;
		v.opp = Vector2(v.oppX, GROUND_PLANE_HEIGHT);
		for (int i = 0; i < s.slots; ++i)
			if (s.blob[i].side != side && std::fabs(s.blob[i].pos.x - s.ballPos.x) < std::fabs(v.oppX - s.ballPos.x))
			{
				v.oppX = s.blob[i].pos.x;
				v.opp = s.blob[i].pos;
				v.oppVel = s.blob[i].vel;
				v.oppPower = m.settings().power[i];
			}
		v.oppDash = m.settings().dashMode[1 - side] != DASH_OFF;
		v.width = width;
		v.net = net;
		v.dir = left ? 1 : -1;
		v.power = p;
		v.runDir = in.right ? 1 : in.left ? -1 : 0;
		v.jump = in.up;
		v.touches = s.touches[side];
		v.maxTouches = m.settings().maxTouches;
		v.mode = m.settings().dashMode[side];
		v.delay = m.settings().dashDelay;
		v.boost = m.settings().dashBoost;
		v.dash = me.dash;
		v.level = botClamp(4 - mLevel, 0, 4);
		v.attacks = mDashAttack;
		v.armed = p == POWER_BLITZ ? me.power.armed : 0;
		v.smashReady = p == POWER_BLITZ && me.power.charged && me.power.armed == 0 && !me.power.keyHeld;
		v.smashBoost = smashBoost(me.power);
		// a blitz of a high level judges its smash by the hit it foresees: flat attacks, not up
		if (p == POWER_BLITZ && v.level >= 3)
			in.power = botSmash(v, false);
		const DashChoice c = v.mode != DASH_OFF ? botDash(v) : DashChoice();
		if (c.dash)
		{
			in.power = in.power || c.smash;
			in.right = c.dx > 0;
			in.left = c.dx < 0;
			in.up = c.dy < 0;
			in.down = c.dy > 0;
			in.dash = true;
		}
	}
	return in;
}

}
