#include "TeamMatch.h"

#include <cmath>
#include <algorithm>

#include "GameConstants.h"

namespace team
{

namespace
{
	const float ANIM_SPEED = 0.5f;      // same as PhysicWorld
	const int SQUISH = 11;              // same as GameLogic SQUISH_TOLERANCE

	bool circles(const Vector2& a, float ra, const Vector2& b, float rb)
	{
		Vector2 d = a - b;
		float s = ra + rb;
		return d.lengthSQ() < s * s;
	}
}

int playersFor(Mode m)
{
	return m == Mode::TWO_VS_ONE ? 3 : m == Mode::ONE_VS_ONE ? 2 : 4;
}

const char* modeName(Mode m)
{
	return m == Mode::TWO_VS_ONE ? "2 VS 1" : m == Mode::ONE_VS_ONE ? "1 VS 1" : "2 VS 2";
}

Match::Match(const std::vector<int>& sides, const Settings& settings) : mSet(settings)
{
	mS.slots = std::min<int>(sides.size(), MAX_SLOTS);
	for (int i = 0; i < mS.slots; ++i)
		mS.blob[i].side = sides[i];
	for (int i = 0; i < mS.slots; ++i)
		mS.blob[i].pos = Vector2(homeX(i), GROUND_PLANE_HEIGHT);
	mS.servingSide = SIDE_LEFT;
	serve();
}

int Match::teamSize(int side) const
{
	int n = 0;
	for (int i = 0; i < mS.slots; ++i)
		n += mS.blob[i].side == side;
	return n;
}

int Match::slotOf(int side, int n) const
{
	for (int i = 0; i < mS.slots; ++i)
		if (mS.blob[i].side == side && n-- == 0)
			return i;
	return -1;
}

float Match::homeX(int slot) const
{
	int side = mS.blob[slot].side;
	int size = teamSize(side);
	int idx = 0;
	for (int i = 0; i < slot; ++i)
		idx += mS.blob[i].side == side;
	float x = mSet.width / 4;
	if (size == 2)
		x = mSet.width * (idx == 0 ? 0.15f : 0.35f);      // back blob, front blob
	return side == SIDE_LEFT ? x : mSet.width - x;
}

void Match::handleBlob(int i, const Input& in)
{
	Blob& b = mS.blob[i];
	const int p = mSet.power[i];
	bool ground = b.pos.y >= GROUND_PLANE_HEIGHT;
	float g = GRAVITATION;
	// the character's power (Power.h): the air jump, arming the smash
	const bool wasStomping = b.power.stomping, hadAirJump = b.power.airJump;
	powerStep(b.power, p, in.up, in.power, ground, mS.running, b.vel, GROUND_PLANE_HEIGHT - b.pos.y);
	// a stomp ends a running dash: it dives at once (the dash set the blob's speed each frame and ate the dive)
	if (b.power.stomping && !wasStomping)
		b.dash.frames = 0;
	// a springer's air jump ends a running dash too, and gives the dash back (Dash.h dashRecharge)
	if (p == POWER_SPRINGER && hadAirJump && !b.power.airJump && !ground)
		dashRecharge(b.dash);
	// KOLOSS: a landing stomp bounces a low ball near it up
	if (powerStomp(b.power, p, b.pos, mS.ballPos, mS.ballVel,
		(mS.ballPos.x < mSet.width / 2) == (b.side == SIDE_LEFT), mS.running && mS.ballValid))
		mS.hitstop = std::max(mS.hitstop, HITSTOP_LIFT);
	if (in.up)
	{
		if (ground)
		{
			b.vel.y = BLOBBY_JUMP_ACCELERATION * powerJump(p, mS.running);
			if (b.animSpeed == 0) b.animSpeed = ANIM_SPEED;
		}
		g -= BLOBBY_JUMP_BUFFER;
	}
	if ((in.left || in.right) && ground && b.animSpeed == 0)
		b.animSpeed = ANIM_SPEED;

	b.vel.x = ((in.right ? BLOBBY_SPEED : 0) - (in.left ? BLOBBY_SPEED : 0)) * powerSpeed(p, mS.running);
	// dash (Dash.h): the way the room lets this side dash, in any mode
	if (dashStep(b.dash, in.left, in.right, in.up, in.down, in.dash, mSet.dashMode[b.side], mSet.dashDelay,
			b.side == SIDE_LEFT ? 1 : -1, (mS.ballPos.x < mSet.width / 2) == (b.side == SIDE_LEFT)) && b.animSpeed == 0)
		b.animSpeed = ANIM_SPEED;
	if (b.dash.running())
	{
		// sideways the dash covers the same share of a long court as of the standard one;
		// no gravity while it lasts (see dashMove for the speed it ends with)
		b.pos += dashMove(b.dash, b.vel, dashSpeedX(mSet.width));
	}
	else
	{
		b.pos += Vector2(0, 0.5f * g) + b.vel;
		b.vel.y += g;
	}
	if (b.pos.y > GROUND_PLANE_HEIGHT)
	{
		if (b.vel.y > 3.5f && b.animSpeed == 0)
			b.animSpeed = ANIM_SPEED;
		b.pos.y = GROUND_PLANE_HEIGHT;
		b.vel.y = 0;
	}
	// animation, as in PhysicWorld::blobbyAnimationStep
	if (b.anim < 0) { b.animSpeed = 0; b.anim = 0; }
	if (b.anim >= 4.5f) b.animSpeed = -ANIM_SPEED;
	b.anim += b.animSpeed;
	if (b.anim >= 5) b.anim = 4.99f;
}

bool Match::hitBall(int i)
{
	Blob& b = mS.blob[i];
	const int p = mSet.power[i];
	Vector2 c;
	float r;
	if (circles(mS.ballPos, BALL_RADIUS, lowerSphere(b.pos, p), lowerRadius(p)))
		c = lowerSphere(b.pos, p), r = lowerRadius(p);
	else if (circles(mS.ballPos, BALL_RADIUS, upperSphere(b.pos, p), upperRadius(p)))
		c = upperSphere(b.pos, p), r = upperRadius(p);
	else
		return false;

	float intensity = std::min(1.f, Vector2(mS.ballVel, b.vel).length() / 25.f);
	// a dash hit (Dash.h): towards the dash direction, and faster with the room flag
	float speed = BALL_COLLISION_VELOCITY * (mSet.dashBoost && dashHit(b.dash) ? DASH_HIT_BOOST : 1.f);
	// still the touch it just made (jumping or running into the ball): pushed on as that touch did, its power
	// factor and a heavy receive kept (before, the next contact frame hit it afresh: a jump into a heavy ball or
	// a smash lost it)
	if (mS.ballValid && mS.running && b.squish > 0 && mS.lastTouch == i)
	{
		const float factor = mS.boostSlot == i ? mS.boost / 100.f : 1.f;
		const Vector2 plain = dashHitDirection(b.dash, (-Vector2(mS.ballPos, c)).normalise()).scale(speed * factor);
		const bool heavy = heavyTouch(b.power);
		mS.ballVel = powerRecontact(plain, mS.ballVel, mS.ballPos, b.vel, c, r, heavy);
		if (!heavy)
			mS.ballPos += mS.ballVel;
		b.squish = SQUISH;   // one touch for as long as it lasts
		if (heavy)
			b.power.fxAge = 0;
		return true;
	}
	// BLITZ: an armed smash, KOLOSS: a heavy hit (only for a valid ball in play)
	const Vector2 incoming = mS.ballVel;
	// KOLOSS and SPRINGER: what a hit in the air on the run towards the opponents does
	const bool running = onTheRun(b.vel.x, b.side == SIDE_LEFT ? 1.f : -1.f);
	if (mS.ballValid)
	{
		const float own = powerHit(b.power, p, mS.running, b.pos.y < GROUND_PLANE_HEIGHT, running);
		// a teammate's power hit stays with the ball and stacks with this one, if this is a power hit too (a
		// plain touch hits as any, and the ball's speed is gone: it does not pass round the team); not the own
		// again (a lone blob hits as before); from the opponents it starts afresh
		const bool mate = mS.running && own > 1.f && mS.boostSlot >= 0 && mS.boostSlot != i && mS.blob[mS.boostSlot].side == b.side;
		mS.boost = powerCarry(own, mate ? mS.boost : 100);
		mS.boostSlot = i;
		speed *= mS.boost / 100.f;
	}
	mS.ballVel = dashHitDirection(b.dash, (-Vector2(mS.ballPos, c)).normalise()).scale(speed);
	// KOLOSS: only a spike makes the ball heavy (Power.h powerHeavy), a new touch decides afresh
	powerHeavy(b.power, p, mS.ballValid && mS.running, b.pos.y < GROUND_PLANE_HEIGHT, mS.ballVel,
		b.side == SIDE_LEFT ? 1.f : -1.f, std::fabs(b.pos.x - mSet.width / 2), mSet.width / 2);
	// a heavy ball from an opposing koloss: the receive keeps part of its speed; a teammate's touch keeps it
	// heavy (the koloss's weight and a blitz's smash go over together, stacked)
	for (int j = 0; j < mS.slots; ++j)
		if (j != i && mS.blob[j].power.heavy)
		{
			if (mS.blob[j].side == b.side && mS.ballValid && mS.running)
				continue;
			if (mS.ballValid && mS.running)
				mS.ballVel = heavyReceive(mS.blob[j].power, b.power, mS.ballVel, incoming);
			mS.blob[j].power.heavy = false;
		}
	mS.ballPos += mS.ballVel;
	if (mS.ballValid)
		onHit(i, intensity);
	// a power hit: the game stands still for a moment
	if (mS.ballValid && mS.running)
		mS.hitstop = std::max(mS.hitstop, powerHitstop(b.power, p));
	return true;
}

void Match::onHit(int i, float intensity)
{
	Blob& b = mS.blob[i];
	if (b.squish > 0)
		return;
	b.squish = SQUISH;
	for (int j = 0; j < mS.slots; ++j)
		if (j != i) mS.blob[j].squish = 0;

	const bool wasRunning = mS.running;
	mS.running = true;
	int side = b.side;
	mEvents.push_back({Event::HIT, (int8_t)i, (int8_t)side, intensity});

	// serve toss, like in volleyball: the first touch only throws the ball up. It does not count as a touch, and
	// the same blob may hit it again right away. Whoever of the serving team makes it: the ball hangs in the back,
	// where the one whose turn it is not may well stand (before, its next touch was a double touch, unless the ball
	// came off the wall)
	if (!wasRunning && side == mS.servingSide)
	{
		mS.touches[0] = mS.touches[1] = 0;
		mS.lastTouch = i;
		return;
	}

	bool sameAgain = mS.lastTouch == i && mS.touches[side] > 0;
	mS.touches[side]++;
	mS.touches[1 - side] = 0;
	mS.lastTouch = i;

	if (teamSize(side) >= 2 && sameAgain)
		fault(side, Event::FAULT_DOUBLE, i);
	else if (mSet.maxTouches > 0 && mS.touches[side] > mSet.maxTouches)
		fault(side, Event::FAULT_TOUCHES, i);
}

void Match::fault(int side, Event::Type why, int slot)
{
	if (!mS.ballValid || mS.winner >= 0)
		return;
	mEvents.push_back({why, (int8_t)slot, (int8_t)side, 0});
	int other = 1 - side;
	mS.score[other]++;
	mEvents.push_back({Event::POINT, -1, (int8_t)other, 0});
	mS.ballValid = false;
	mS.ballVel = mS.ballVel.scale(0.6f);
	if (mS.servingSide != other)
	{
		// side out: the team that wins the serve rotates its server
		mS.server[other] = (mS.server[other] + 1) % std::max(1, teamSize(other));
		mS.servingSide = other;
	}
	// ahead by two (by one when one point wins)
	const int a = mS.score[0], c = mS.score[1], lead = std::min(2, mSet.scoreToWin);
	if ((a >= mSet.scoreToWin && a >= c + lead) || (c >= mSet.scoreToWin && c >= a + lead))
	{
		mS.winner = a > c ? SIDE_LEFT : SIDE_RIGHT;
		mEvents.push_back({Event::WIN, -1, (int8_t)mS.winner, 0});
	}
}

void Match::ballWorld()
{
	Vector2& p = mS.ballPos;
	Vector2& v = mS.ballVel;
	if (p.y + BALL_RADIUS > GROUND_PLANE_HEIGHT_MAX)
	{
		v = v.reflectY().scale(0.95f);
		p.y = GROUND_PLANE_HEIGHT_MAX - BALL_RADIUS;
		int side = p.x > (mSet.width / 2) ? SIDE_RIGHT : SIDE_LEFT;
		if (mS.squishGround <= 0 && mS.ballValid)
		{
			mS.squishGround = SQUISH;
			mS.touches[1 - side] = 0;
			fault(side, Event::GROUND, -1);
		}
		else if (!mS.ballValid)
			v = v.scale(0.6f);
	}

	if (p.x - BALL_RADIUS <= LEFT_PLANE && v.x < 0)
	{
		v = v.reflectX();
		p.x = LEFT_PLANE + BALL_RADIUS;
		mEvents.push_back({Event::WALL, -1, SIDE_LEFT, 0});
		mS.lastTouch = -1;   // off a wall the same blob may play the ball again (not a double touch)
	}
	else if (p.x + BALL_RADIUS >= mSet.width && v.x > 0)
	{
		v = v.reflectX();
		p.x = mSet.width - BALL_RADIUS;
		mEvents.push_back({Event::WALL, -1, SIDE_RIGHT, 0});
		mS.lastTouch = -1;
	}
	else if (p.y > NET_SPHERE_POSITION && std::fabs(p.x - (mSet.width / 2)) < BALL_RADIUS + NET_RADIUS)
	{
		bool right = p.x - (mSet.width / 2) > 0;
		v = v.reflectX();
		p.x = (mSet.width / 2) + (right ? (BALL_RADIUS + NET_RADIUS) : (-BALL_RADIUS - NET_RADIUS));
		mEvents.push_back({Event::NET, -1, (int8_t)(right ? SIDE_RIGHT : SIDE_LEFT), 0});
		mS.lastTouch = -1;   // the same off the net
	}
	else
	{
		Vector2 top((mSet.width / 2), NET_SPHERE_POSITION);
		float dist = Vector2(p, top).length();
		if (dist < NET_RADIUS + BALL_RADIUS)
		{
			Vector2 normal = Vector2(p, top).normalise();
			float perp = normal.dotProduct(v);
			perp *= perp;
			float para = v.lengthSQ() - perp;
			float speed = std::sqrt(perp * 0.7f + para * 0.9f);
			v = Vector2(v.reflect(normal).normalise().scale(speed));
			p = top - normal * (NET_RADIUS + BALL_RADIUS);
			mEvents.push_back({Event::NET, -1, -1, 0});
			mS.lastTouch = -1;
		}
	}
}

void Match::separateTeammates()
{
	// blobs of one team push each other apart sideways, so they can stand next
	// to each other but never inside each other. A blob held by the wall or the
	// net doesn't give way, then the other one is pushed back the whole way.
	auto clampX = [&](Blob& b) {
		const float r = lowerRadius(mSet.power[&b - mS.blob]);
		float lo = b.side == SIDE_LEFT ? LEFT_PLANE : mSet.width / 2 + NET_RADIUS + r;
		float hi = b.side == SIDE_LEFT ? mSet.width / 2 - NET_RADIUS - r : mSet.width;
		b.pos.x = std::max(lo, std::min(hi, b.pos.x));
	};
	for (int i = 0; i < mS.slots; ++i)
		clampX(mS.blob[i]);
	for (int i = 0; i < mS.slots; ++i)
		for (int j = i + 1; j < mS.slots; ++j)
		{
			Blob& a = mS.blob[i];
			Blob& b = mS.blob[j];
			if (a.side != b.side || std::fabs(a.pos.y - b.pos.y) > BLOBBY_HEIGHT * 0.8f)
				continue;
			// two blobs walking towards each other swap places instead of blocking
			if (a.vel.x * b.vel.x < 0)
				continue;
			const float minDist = lowerRadius(mSet.power[i]) + lowerRadius(mSet.power[j]) - 6;
			float dx = b.pos.x - a.pos.x;
			if (std::fabs(dx) >= minDist)
				continue;
			float push = (minDist - std::fabs(dx)) / 2;
			float dir = dx > 0 || (dx == 0 && i < j) ? 1 : -1;
			float ax = a.pos.x, bx = b.pos.x;
			a.pos.x -= dir * push;
			b.pos.x += dir * push;
			clampX(a);
			clampX(b);
			// whatever one of them could not move, the other moves
			float lostA = std::fabs((ax - dir * push) - a.pos.x);
			float lostB = std::fabs((bx + dir * push) - b.pos.x);
			b.pos.x += dir * lostA;
			a.pos.x -= dir * lostB;
			clampX(a);
			clampX(b);
		}
}

bool Match::canServe() const
{
	int s = slotOf(mS.servingSide, mS.server[mS.servingSide]);
	if (s < 0) return false;
	return mS.blob[s].pos.y >= GROUND_PLANE_HEIGHT && mS.ballVel.y < 1.5f && mS.ballVel.y > -1.5f
		&& mS.ballPos.y > 430;
}

void Match::serve()
{
	int s = slotOf(mS.servingSide, mS.server[mS.servingSide]);
	float x = s >= 0 ? homeX(s) : mSet.width / 2;
	// a two-blob team serves from the back position, whoever's turn it is
	if (s >= 0 && teamSize(mS.servingSide) == 2)
		x = mS.servingSide == SIDE_LEFT ? mSet.width * 0.15f : mSet.width * 0.85f;
	mS.ballPos = Vector2(x, STANDARD_BALL_HEIGHT);
	mS.ballVel = Vector2(0, 0);
	mS.ballAngVel = (mS.servingSide == SIDE_RIGHT ? -1 : 1) * STANDARD_BALL_ANGULAR_VELOCITY;
	mS.ballValid = true;
	mS.running = false;
	mS.touches[0] = mS.touches[1] = 0;
	mS.lastTouch = -1;
	mS.boost = 100;
	mS.boostSlot = -1;
	for (int i = 0; i < mS.slots; ++i)
		mS.blob[i].squish = 0;
	mEvents.push_back({Event::SERVE, (int8_t)s, (int8_t)mS.servingSide, 0});
}

void Match::step(const Input* in)
{
	mS.frame++;
	// hit-stop: everything stands still; a press of jump, dash or power in it is not lost but kept for the first
	// frame after it (as a fighting game buffers it), for every player alike
	const uint8_t PRESS = 4 | 8 | 32;   // up, dash, power (Input::bits)
	if (mS.hitstop > 0)
	{
		mS.hitstop--;
		for (int i = 0; i < mS.slots; ++i)
			mS.buffered[i] |= in[i].bits() & ~mS.input[i] & PRESS;
		return;
	}
	for (int i = 0; i < mS.slots; ++i)
	{
		Input x = mS.winner >= 0 ? Input() : Input::fromBits(in[i].bits() | mS.buffered[i]);
		mS.buffered[i] = 0;
		mS.input[i] = x.bits();
		handleBlob(i, x);
		if (mS.blob[i].squish > 0) mS.blob[i].squish--;
	}
	if (mS.squishGround > 0) mS.squishGround--;

	if (mS.running)
	{
		mS.ballPos += Vector2(0, 0.5f * BALL_GRAVITATION) + mS.ballVel;
		mS.ballVel.y += BALL_GRAVITATION;
	}

	if (mS.ballValid)
		for (int i = 0; i < mS.slots; ++i)
			hitBall(i);

	ballWorld();

	separateTeammates();
	for (int i = 0; i < mS.slots; ++i)
	{
		Blob& b = mS.blob[i];
		const float r = lowerRadius(mSet.power[i]);
		if (b.side == SIDE_LEFT)
			b.pos.x = std::max(LEFT_PLANE, std::min(b.pos.x, (mSet.width / 2) - NET_RADIUS - r));
		else
			b.pos.x = std::min(mSet.width, std::max(b.pos.x, (mSet.width / 2) + NET_RADIUS + r));
	}

	if (!mS.running)
		mS.ballRot -= mS.ballAngVel;
	else
		mS.ballRot += (mS.ballVel.x > 0 ? 1 : -1) * mS.ballAngVel * (mS.ballVel.length() / 6);
	if (mS.ballRot <= 0) mS.ballRot += 6.25f;
	else if (mS.ballRot >= 6.25f) mS.ballRot -= 6.25f;

	if (!mS.ballValid && mS.winner < 0 && canServe())
		serve();
}

std::vector<Event> Match::takeEvents()
{
	std::vector<Event> e;
	e.swap(mEvents);
	return e;
}

}
