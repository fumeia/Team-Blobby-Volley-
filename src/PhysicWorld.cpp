/*=============================================================================
Blobby Volley 2
Copyright (C) 2006 Jonathan Sieber (jonathan_sieber@yahoo.de)
Copyright (C) 2006 Daniel Knobe (daniel-knobe@web.de)

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
=============================================================================*/

/* header include */
#include "PhysicWorld.h"

/* includes */
#include <algorithm>
#include <utility>
#include <cstdio>
#include <cstdlib>

#include "GameConstants.h"
#include "MatchEvents.h"
#include "MatchSettings.h"
#include "team/TeamMatch.h"   // DASH_HIT_BOOST and the dash (team/Dash.h), shared with the team engine

/* implementation */
// Gamefeeling relevant constants:
const float BLOBBY_ANIMATION_SPEED = 0.5;

// helper function for setting FPU precision
inline short set_fpu_single_precision();
void reset_fpu_flags(short flags);

PhysicWorld::PhysicWorld()
: mBallPosition(Vector2(MatchSettings::courtWidth() / 4, STANDARD_BALL_HEIGHT))
, mBallRotation(0)
, mBallAngularVelocity(STANDARD_BALL_ANGULAR_VELOCITY)
, mCallback( [](const MatchEvent& me) {} )
{
	mCurrentBlobbyAnimationSpeed[LEFT_PLAYER] = 0.0;
	mCurrentBlobbyAnimationSpeed[RIGHT_PLAYER] = 0.0;

	mBlobState[LEFT_PLAYER] = 0.0;
	mBlobState[RIGHT_PLAYER] = 0.0;

	mDash[LEFT_PLAYER] = mDash[RIGHT_PLAYER] = team::Dash();
	mPower[LEFT_PLAYER] = mPower[RIGHT_PLAYER] = team::PowerState();

	mBlobPosition[LEFT_PLAYER] = Vector2( MatchSettings::courtWidth() / 4, GROUND_PLANE_HEIGHT);
	mBlobPosition[RIGHT_PLAYER] = Vector2(MatchSettings::courtWidth() * 3 / 4, GROUND_PLANE_HEIGHT);
}

PhysicWorld::~PhysicWorld() = default;

bool PhysicWorld::blobHitGround(PlayerSide player) const
{
	if (player == LEFT_PLAYER || player == RIGHT_PLAYER)
	{
		return (getBlobPosition(player).y >= GROUND_PLANE_HEIGHT);
	}
	else
		return false;
}

bool PhysicWorld::playerTopBallCollision(int player) const
{
	const int p = MatchSettings::power(player);
	return circleCircleCollision( mBallPosition, BALL_RADIUS,
								  team::upperSphere(mBlobPosition[player], p), team::upperRadius(p) );
}

inline bool PhysicWorld::playerBottomBallCollision(int player) const
{
	const int p = MatchSettings::power(player);
	return circleCircleCollision( mBallPosition, BALL_RADIUS,
								  team::lowerSphere(mBlobPosition[player], p), team::lowerRadius(p) );
}

inline bool PhysicWorld::circleCircleCollision(const Vector2& pos1, float rad1, const Vector2& pos2, float rad2)
{
	Vector2 distance = pos1 - pos2;
	float sum_radii = rad1 + rad2;
	return distance.lengthSQ() < sum_radii * sum_radii;
}

float PhysicWorld::getBallRotation() const
{
	return mBallRotation;
}

Vector2 PhysicWorld::getBlobPosition(PlayerSide player) const
{
	return mBlobPosition[player];
}

Vector2 PhysicWorld::getBlobVelocity(PlayerSide player) const
{
	return mBlobVelocity[player];
}

float PhysicWorld::getBlobState(PlayerSide player) const
{
	return mBlobState[player];
}

// Blobby animation methods
void PhysicWorld::blobbyAnimationStep(PlayerSide player)
{
	if (mBlobState[player] < 0.0)
	{
		mCurrentBlobbyAnimationSpeed[player] = 0;
		mBlobState[player] = 0;
	}

	if (mBlobState[player] >= 4.5)
	{
		mCurrentBlobbyAnimationSpeed[player] = -BLOBBY_ANIMATION_SPEED;
	}

	mBlobState[player] += mCurrentBlobbyAnimationSpeed[player];

	if (mBlobState[player] >= 5)
	{
		mBlobState[player] = 4.99;
	}
}

void PhysicWorld::blobbyStartAnimation(PlayerSide player)
{
	if (mCurrentBlobbyAnimationSpeed[player] == 0)
		mCurrentBlobbyAnimationSpeed[player] = BLOBBY_ANIMATION_SPEED;
}

void PhysicWorld::handleBlob(PlayerSide player, PlayerInput input, bool rally)
{
	float currentBlobbyGravity = GRAVITATION;
	// the blob character's power (team/Power.h, as in team games): air jump, arming the smash
	const int power = MatchSettings::power(player);
	const bool wasStomping = mPower[player].stomping, hadAirJump = mPower[player].airJump;
	team::powerStep(mPower[player], power, input.up, input.power, blobHitGround(player), rally, mBlobVelocity[player],
		GROUND_PLANE_HEIGHT - mBlobPosition[player].y);
	// a stomp ends a running dash: it dives at once (as in team games)
	if (mPower[player].stomping && !wasStomping)
		mDash[player].frames = 0;
	// a springer's air jump ends a running dash too, and gives the dash back (team::dashRecharge)
	if (power == team::POWER_SPRINGER && hadAirJump && !mPower[player].airJump && !blobHitGround(player))
		team::dashRecharge(mDash[player]);
	// KOLOSS: a landing stomp bounces a low ball near it up
	if (team::powerStomp(mPower[player], power, mBlobPosition[player], mBallPosition, mBallVelocity,
		(mBallPosition.x < MatchSettings::net()) == (player == LEFT_PLAYER), rally))
		mHitstop = std::max(mHitstop, team::HITSTOP_LIFT);

	if (input.up)
	{
		if (blobHitGround(player))
		{
			mBlobVelocity[player].y = BLOBBY_JUMP_ACCELERATION * team::powerJump(power, rally);
			blobbyStartAnimation( player );
		}

		currentBlobbyGravity -= BLOBBY_JUMP_BUFFER;
	}

	if ((input.left || input.right) && blobHitGround(player))
	{
		blobbyStartAnimation(player);
	}

	mBlobVelocity[player].x = ((input.right ? BLOBBY_SPEED : 0) -
								(input.left ? BLOBBY_SPEED : 0)) * team::powerSpeed(power, rally);

	// dash (local games, MatchSettings::dashMode of the side): the same as in the team
	// engine (team/Dash.h)
	team::Dash& dash = mDash[player];
	const int mode = MatchSettings::dashMode(player);
	const bool ballHere = (mBallPosition.x < MatchSettings::net()) == (player == LEFT_PLAYER);
	// BLOBBY_DEBUG_DASH=1: log why a wanted dash does not start (once per reason and press)
	static const bool debugDash = std::getenv("BLOBBY_DEBUG_DASH") != nullptr;
	if (debugDash)
	{
		static const char* lastReason[2] = {nullptr, nullptr};
		const char* reason = !input.dash ? nullptr : mode == team::DASH_OFF ? "dash is off for this side" :
			dash.running() ? "still dashing" : !dash.armed ? "key still held from the last dash" :
			dash.age + 1 < team::dashDelayFrames(MatchSettings::dashDelay()) ? "cooldown" :
			MatchSettings::dashDelay() == team::DELAY_BALL && !ballHere ? "ball not on this side" :
			MatchSettings::dashDelay() == team::DELAY_BALL && !dash.charged && dash.ballWasHere ? "already dashed for this ball" : "starts";
		if (reason != lastReason[player])
		{
			if (reason)
				std::fprintf(stderr, "dash: player %d %s (%d frames since the last)\n", (int)player, reason, dash.age);
			lastReason[player] = reason;
		}
	}
	if (team::dashStep(dash, input.left, input.right, input.up, input.down, input.dash, mode,
			MatchSettings::dashDelay(), player == LEFT_PLAYER ? 1 : -1, ballHere))
		blobbyStartAnimation(player);

	if (dash.running())
	{
		// sideways scaled with the court length, no gravity (see team::Match::handleBlob)
		mBlobPosition[player] += team::dashMove(dash, mBlobVelocity[player], team::dashSpeedX(MatchSettings::courtWidth()));
	}
	else
	{
		// compute blobby fall movement (dt = 1)
		// ds = a/2 * dt^2 + v * dt
		mBlobPosition[player] += Vector2(0, 0.5f * currentBlobbyGravity ) + mBlobVelocity[player];
		// dv = a * dt
		mBlobVelocity[player].y += currentBlobbyGravity;
	}

	// Hitting the ground
	if (mBlobPosition[player].y > GROUND_PLANE_HEIGHT)
	{
		if(mBlobVelocity[player].y > 3.5)
		{
			blobbyStartAnimation(player);
		}

		mBlobPosition[player].y = GROUND_PLANE_HEIGHT;
		mBlobVelocity[player].y = 0.0;
	}

	blobbyAnimationStep(player);
}

bool PhysicWorld::handleBlobbyBallCollision(PlayerSide player)
{
	const int power = MatchSettings::power(player);
	Vector2 collision_center;
	float radius;
	// check for impact
	if(playerBottomBallCollision(player))
	{
		collision_center = team::lowerSphere(mBlobPosition[player], power);
		radius = team::lowerRadius(power);
	}
	else if(playerTopBallCollision(player))
	{
		collision_center = team::upperSphere(mBlobPosition[player], power);
		radius = team::upperRadius(power);
	} else
	{	// no impact!
		return false;
	}

	// ok, if we get here, there actually was a collision

	// calculate hit intensity
	float intensity = std::min(1.f, Vector2(mBallVelocity, mBlobVelocity[player]).length() / 25.f);

	// set ball velocity
	const Vector2 incoming = mBallVelocity;   // for a heavy ball (KOLOSS)
	mBallVelocity = -Vector2( mBallPosition, collision_center);
	// a dash hit (team/Dash.h, as in team games): towards the dash direction, faster with the setting
	mBallVelocity = team::dashHitDirection(mDash[player], mBallVelocity.normalise());
	const bool boost = MatchSettings::dashBoost() && team::dashHit(mDash[player]);
	// still the touch it just made (jumping or running into the ball): pushed on as that touch did, as in team
	// games (team::powerRecontact)
	if (mRally && mLastToucher == player && mTouchAge[player] <= team::TOUCH_FRAMES)
	{
		const Vector2 plain = mBallVelocity.scale(BALL_COLLISION_VELOCITY * (boost ? team::DASH_HIT_BOOST : 1.f) * mTouchFactor[player]);
		const bool heavy = team::heavyTouch(mPower[player]);
		mBallVelocity = team::powerRecontact(plain, incoming, mBallPosition, mBlobVelocity[player], collision_center, radius, heavy);
		if (!heavy)
			mBallPosition += mBallVelocity;
		else
			mPower[player].fxAge = 0;
		// one touch for as long as it lasts: no new hit for the rules (their debounce would end on a long carry)
		mTouchAge[player] = 0;
		return true;
	}
	// BLITZ: an armed smash, KOLOSS: a heavy hit
	// KOLOSS and SPRINGER: what a hit in the air on the run towards the opponents does
	const bool running = team::onTheRun(mBlobVelocity[player].x, player == LEFT_PLAYER ? 1.f : -1.f);
	const float smash = team::powerHit(mPower[player], power, mRally, !blobHitGround(player), running);
	mBallVelocity = mBallVelocity.scale(BALL_COLLISION_VELOCITY * (boost ? team::DASH_HIT_BOOST : 1.f) * smash);
	// KOLOSS: only a spike makes the ball heavy (team/Power.h powerHeavy)
	team::powerHeavy(mPower[player], power, mRally, !blobHitGround(player), mBallVelocity,
		player == LEFT_PLAYER ? 1.f : -1.f, std::fabs(mBlobPosition[player].x - MatchSettings::net()), MatchSettings::net());
	mLastToucher = player;
	mTouchAge[player] = 0;
	mTouchFactor[player] = smash;
	// a heavy ball from the other side's koloss: the receive keeps part of its speed
	team::PowerState& other = mPower[player == LEFT_PLAYER ? RIGHT_PLAYER : LEFT_PLAYER];
	if (mRally && other.heavy)
		mBallVelocity = team::heavyReceive(other, mPower[player], mBallVelocity, incoming);
	mBallPosition += mBallVelocity;
	// a power hit: the game stands still for a moment
	if (mRally)
		mHitstop = std::max(mHitstop, team::powerHitstop(mPower[player], power));

	mCallback( MatchEvent{MatchEvent::BALL_HIT_BLOB, player, intensity} );

	return true;
}

void PhysicWorld::step(const PlayerInput& leftInput, const PlayerInput& rightInput,
					bool isBallValid, bool isGameRunning)
{
	// Deterministic IEEE 754 floating point computations
	short fpf = set_fpu_single_precision();

	// Compute independent actions
	mRally = isGameRunning;
	for (int i = 0; i < MAX_PLAYERS; ++i)
		mTouchAge[i] = std::min(mTouchAge[i] + 1, 100);
	if (!isGameRunning)
		mLastToucher = -1;
	handleBlob(LEFT_PLAYER, leftInput, isGameRunning);
	handleBlob(RIGHT_PLAYER, rightInput, isGameRunning);

	// Move ball when game is running
	if (isGameRunning)
	{
		// dt = 1 !!
		// move ball ds = a/2 * dt^2 + v * dt
		mBallPosition += Vector2(0, 0.5f * BALL_GRAVITATION) + mBallVelocity;
		// dv = a*dt
		mBallVelocity.y += BALL_GRAVITATION;
	}

	// Collision detection
	if(isBallValid)
	{
		handleBlobbyBallCollision(LEFT_PLAYER);
		handleBlobbyBallCollision(RIGHT_PLAYER);
	}

	handleBallWorldCollisions();

	// Collision between blobby and the net
	const float rL = team::lowerRadius(MatchSettings::power(LEFT_PLAYER));
	const float rR = team::lowerRadius(MatchSettings::power(RIGHT_PLAYER));
	if (mBlobPosition[LEFT_PLAYER].x+rL>MatchSettings::net()-NET_RADIUS) // Collision with the net
		mBlobPosition[LEFT_PLAYER].x=MatchSettings::net()-NET_RADIUS-rL;

	if (mBlobPosition[RIGHT_PLAYER].x-rR<MatchSettings::net()+NET_RADIUS)
		mBlobPosition[RIGHT_PLAYER].x=MatchSettings::net()+NET_RADIUS+rR;

	// Collision between blobby and the border
	if (mBlobPosition[LEFT_PLAYER].x < LEFT_PLANE)
		mBlobPosition[LEFT_PLAYER].x=LEFT_PLANE;

	if (mBlobPosition[RIGHT_PLAYER].x > MatchSettings::courtWidth())
		mBlobPosition[RIGHT_PLAYER].x=MatchSettings::courtWidth();

	// Velocity Integration
	if( !isGameRunning )
		mBallRotation -= mBallAngularVelocity;
	else if (mBallVelocity.x > 0.0)
		mBallRotation += mBallAngularVelocity * (mBallVelocity.length() / 6);
	else
		mBallRotation -= mBallAngularVelocity * (mBallVelocity.length()/ 6);

	// Overflow-Protection
	if (mBallRotation <= 0)
		mBallRotation = 6.25f + mBallRotation;
	else if (mBallRotation >= 6.25f)
		mBallRotation = mBallRotation - 6.25f;


	reset_fpu_flags(fpf);
}

void PhysicWorld::handleBallWorldCollisions()
{
	// Ball to ground Collision
	if (mBallPosition.y + BALL_RADIUS > GROUND_PLANE_HEIGHT_MAX)
	{
		mBallVelocity = mBallVelocity.reflectY();
		mBallVelocity = mBallVelocity.scale(0.95);
		mBallPosition.y = GROUND_PLANE_HEIGHT_MAX - BALL_RADIUS;
		mCallback( MatchEvent{MatchEvent::BALL_HIT_GROUND, mBallPosition.x > MatchSettings::net() ? RIGHT_PLAYER : LEFT_PLAYER, 0} );
	}

	// Border Collision
	if (mBallPosition.x - BALL_RADIUS <= LEFT_PLANE && mBallVelocity.x < 0.0)
	{
		mBallVelocity = mBallVelocity.reflectX();
		// set the ball's position
		mBallPosition.x = LEFT_PLANE + BALL_RADIUS;
		mCallback( MatchEvent{MatchEvent::BALL_HIT_WALL, LEFT_PLAYER, 0} );
	}
	else if (mBallPosition.x + BALL_RADIUS >= MatchSettings::courtWidth() && mBallVelocity.x > 0.0)
	{
		mBallVelocity = mBallVelocity.reflectX();
		// set the ball's position
		mBallPosition.x = MatchSettings::courtWidth() - BALL_RADIUS;
		mCallback( MatchEvent{MatchEvent::BALL_HIT_WALL, RIGHT_PLAYER, 0} );
	}
	else if (mBallPosition.y > NET_SPHERE_POSITION &&
			fabs(mBallPosition.x - MatchSettings::net()) < BALL_RADIUS + NET_RADIUS)
	{
		bool right = mBallPosition.x - MatchSettings::net() > 0;
		mBallVelocity = mBallVelocity.reflectX();
		// set the ball's position so that it touches the net
		mBallPosition.x = MatchSettings::net() + (right ? (BALL_RADIUS + NET_RADIUS) : (-BALL_RADIUS - NET_RADIUS));

		mCallback( MatchEvent{MatchEvent::BALL_HIT_NET, right ? RIGHT_PLAYER : LEFT_PLAYER, 0} );
	}
	else
	{
		// Net Collisions

		float ballNetDistance = Vector2(mBallPosition, Vector2(MatchSettings::net(), NET_SPHERE_POSITION)).length();

		if (ballNetDistance < NET_RADIUS + BALL_RADIUS)
		{
			// calculate
			Vector2 normal = Vector2(mBallPosition,	Vector2(MatchSettings::net(), NET_SPHERE_POSITION)).normalise();

			// normal component of kinetic energy
			float perp_ekin = normal.dotProduct(mBallVelocity);
			perp_ekin *= perp_ekin;
			// parallel component of kinetic energy
			float para_ekin = mBallVelocity.lengthSQ() - perp_ekin;

			// the normal component is damped stronger than the parallel component
			// the values are ~ 0.85 and ca. 0.95, because speed is sqrt(ekin)
			perp_ekin *= 0.7;
			para_ekin *= 0.9;

			float new_speed = sqrt( perp_ekin + para_ekin );

			mBallVelocity = Vector2(mBallVelocity.reflect(normal).normalise().scale(new_speed));

			// pushes the ball out of the net
			mBallPosition = (Vector2(MatchSettings::net(), NET_SPHERE_POSITION) - normal * (NET_RADIUS + BALL_RADIUS));

			mCallback( MatchEvent{MatchEvent::BALL_HIT_NET_TOP, NO_PLAYER, 0} );
		}
		// mBallVelocity = mBallVelocity.reflect( Vector2( mBallPosition, Vector2 (MatchSettings::net(), temp) ).normalise()).scale(0.75);
	}
}
Vector2 PhysicWorld::getBallPosition() const
{
	return mBallPosition;
}

void PhysicWorld::setBallPosition( Vector2 newPosition )
{
	/// \todo should we check here if this new position is valid, i.e. not inside walls etc.
	mBallPosition = newPosition;
}


Vector2 PhysicWorld::getBallVelocity() const
{
	return mBallVelocity;
}

void PhysicWorld::setBallVelocity( Vector2 newVelocity )
{
	mBallVelocity = newVelocity;
}

void PhysicWorld::setBallAngularVelocity( float angular_velocity )
{
	mBallAngularVelocity = angular_velocity;
}

PhysicState PhysicWorld::getState() const
{
	PhysicState st;
	st.blobPosition[LEFT_PLAYER] = mBlobPosition[LEFT_PLAYER];
	st.blobPosition[RIGHT_PLAYER] = mBlobPosition[RIGHT_PLAYER];
	st.blobVelocity[LEFT_PLAYER] = mBlobVelocity[LEFT_PLAYER];
	st.blobVelocity[RIGHT_PLAYER] = mBlobVelocity[RIGHT_PLAYER];
	st.blobState[LEFT_PLAYER] = mBlobState[LEFT_PLAYER];
	st.blobState[RIGHT_PLAYER] = mBlobState[RIGHT_PLAYER];
	for (int i = 0; i < MAX_PLAYERS; ++i)
	{
		st.blobDash[i] = mDash[i];
		st.blobPower[i] = mPower[i];
	}

	st.ballPosition = mBallPosition;
	st.ballVelocity = mBallVelocity;
	st.ballRotation = mBallRotation;
	st.ballAngularVelocity = mBallAngularVelocity;
	st.hitstop = mHitstop;
	return st;
}

void PhysicWorld::setState(const PhysicState& ps)
{
	mBlobPosition[LEFT_PLAYER] 	= ps.blobPosition[LEFT_PLAYER];
	mBlobPosition[RIGHT_PLAYER] = ps.blobPosition[RIGHT_PLAYER];
	mBlobVelocity[LEFT_PLAYER] 	= ps.blobVelocity[LEFT_PLAYER];
	mBlobVelocity[RIGHT_PLAYER] = ps.blobVelocity[RIGHT_PLAYER];
	mBlobState[LEFT_PLAYER] 	= ps.blobState[LEFT_PLAYER];
	mBlobState[RIGHT_PLAYER] 	= ps.blobState[RIGHT_PLAYER];
	for (int i = 0; i < MAX_PLAYERS; ++i)
	{
		mDash[i] = ps.blobDash[i];
		mPower[i] = ps.blobPower[i];
	}

	mBallPosition = ps.ballPosition;
	mBallVelocity = ps.ballVelocity;
	mBallRotation = ps.ballRotation;
	mBallAngularVelocity = ps.ballAngularVelocity;
	mHitstop = ps.hitstop;
}

void PhysicWorld::setEventCallback( event_callback_fn cb )
{
	mCallback = std::move(cb);
}

inline short set_fpu_single_precision()
{
	short fl = 0;
	#if defined(i386) || defined(__x86_64) // We need to set a precision for diverse x86 hardware
	#if defined(__GNUC__)
		volatile short cw;
		asm volatile ("fstcw %0" : "=m"(cw));
		fl = cw;
		cw = cw & 0xfcff;
		asm volatile ("fldcw %0" :: "m"(cw));
	#elif defined(_MSC_VER)
		short cw;
		asm fstcw cw;
		fl = cw;
		cw = cw & 0xfcff;
		asm fldcw cw;
	#endif
	#elif (defined _MSC_VER)
	#pragma message ( "FPU precision may not conform to IEEE 754" )
	#else
	#warning FPU precision may not conform to IEEE 754
	#endif
	return fl;
}

void reset_fpu_flags(short flags)
{
	#if defined(i386) || defined(__x86_64) // We need to set a precision for diverse x86 hardware
	#if defined(__GNUC__)
		asm volatile ("fldcw %0" :: "m"(flags));
	#elif defined(_MSC_VER)
		asm fldcw flags;
	#endif
	#elif (defined _MSC_VER)
	#pragma message ( "FPU precision may not conform to IEEE 754" )
	#else
	#warning FPU precision may not conform to IEEE 754
	#endif
}
