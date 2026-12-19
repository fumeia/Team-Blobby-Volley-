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
#include "ScriptedInputSource.h"

/* includes */
#include <boost/exception/all.hpp>

#include <SDL.h>

#include "lua.hpp"

#include "DuelMatch.h"
#include "DuelMatchState.h"
#include "GameConstants.h"
#include "MatchSettings.h"
#include "state/BotLevels.h"
#include "team/BotDash.h"
#include <cmath>

/* implementation */

ScriptedInputSource::ScriptedInputSource(const std::string& filename, PlayerSide playerside, unsigned int difficulty,
										 const DuelMatch* match)
: mSide(playerside)
, mDifficulty(difficulty)
, mHandicap(difficulty)
, mMatch(match)
{
	mStartTime = SDL_GetTicks();

	// set game constants
	setGameConstants();
	setGameFunctions();

	// push infos into script
	lua_pushnumber(mState, mDifficulty / 25.0);
	lua_setglobal(mState, "__DIFFICULTY");
	lua_pushinteger(mState, mSide);
	lua_setglobal(mState, "__SIDE");

	openScript("api");
	openScript("bot_api");
	openScript(filename);

	// check whether all required lua functions are available
	bool step = getLuaFunction("__OnStep");
	if (!step)
	{
		std::string error_message = "Missing bot functions, check bot_api.lua! ";
		std::cerr << "Lua Error: " << error_message << std::endl;

		ScriptException except;
		except.luaerror = error_message;
		BOOST_THROW_EXCEPTION(except);
	}

	// clean up stack
	lua_pop(mState, lua_gettop(mState));
}

ScriptedInputSource::~ScriptedInputSource() = default;

void ScriptedInputSource::setWaitTime(int wait_in_ms) {
	mWaitTime = wait_in_ms;
}

PlayerInputAbs ScriptedInputSource::getNextInput()
{
	DuelMatchState state = mMatch->getState();
	if(mSide == RIGHT_PLAYER) {
		state.swapSides();
	}

	// own serve on a long or short court: the ball waits at a quarter of the court, but the
	// bot scripts serve from fixed spots made for the standard court (ball at 200). Shift the
	// bot's view so the ball is where the script expects it; the script only compares its
	// own position with these numbers, so its moves still line up with the ball.
	// (no serving player yet at the start of a match: the side the ball waits on, as in bot_api.lua)
	const PlayerSide serveSide = state.logicState.servingPlayer != NO_PLAYER ? state.logicState.servingPlayer :
		state.worldState.ballPosition.x < MatchSettings::net() ? LEFT_PLAYER : RIGHT_PLAYER;
	if (!state.logicState.isGameRunning && serveSide == LEFT_PLAYER &&
		MatchSettings::courtWidth() != MatchSettings::DEFAULT_WIDTH)
	{
		// The ball moves by exactly (800 - width) / 4: some scripts (Union) wait for it at exactly
		// x = 200. The blobs move by that rounded to whole steps from the net, as on the standard
		// court: some scripts (hyp014) line up on that step grid at the net. The difference is
		// at most half a step (2.25), less than the bots' own deliberate errors.
		const float ballShift = (MatchSettings::DEFAULT_WIDTH - MatchSettings::courtWidth()) / 4;
		const float netShift = MatchSettings::DEFAULT_WIDTH / 2 - MatchSettings::net();
		const float blobShift = netShift + BLOBBY_SPEED * std::round((ballShift - netShift) / BLOBBY_SPEED);
		state.worldState.ballPosition.x += ballShift;
		state.worldState.blobPosition[LEFT_PLAYER].x += blobShift;
		state.worldState.blobPosition[RIGHT_PLAYER].x += blobShift;
	}

	// if the ball is on the bots side, decrease the error timers more quickly.
	// if we did not do this, then the difficulty would have almost no effect on
	// any plays made by the player from the back of their half, as the counters
	// would have reached zero by the time the ball arrives at the bot's half. This
	// way, we can give the counters larger initial values, and still don't get completely
	// stupid play.
	// (the limits themselves: team/BotHandicap.h, shared with the team bots)
	if (!mHandicap.reacted(state.getBallPosition().x < 400))
	{
		recordDir(0);
		return {false, false, false};
	}
	mHandicap.misjudge(state.worldState.ballPosition, state.worldState.ballVelocity);
	state.worldState.blobPosition[LEFT_PLAYER].x += mHandicap.blobError();

	if (mLagFrames > 0)
	{
		// latency compensation: our recent inputs have not reached the server yet
		int sum = 0, n = 0;
		for (auto it = mRecentDirs.rbegin(); it != mRecentDirs.rend() && n < mLagFrames; ++it, ++n)
			sum += *it;
		state.worldState.blobPosition[LEFT_PLAYER].x += sum * BLOBBY_SPEED;
		if (mMatch->getBallActive())
		{
			float k = mLagFrames;
			state.worldState.ballPosition.x += state.worldState.ballVelocity.x * k;
			state.worldState.ballPosition.y += state.worldState.ballVelocity.y * k + 0.5f * BALL_GRAVITATION * k * k;
			state.worldState.ballVelocity.y += BALL_GRAVITATION * k;
		}
	}

	setMatchState( state );


	bool serving = false;
	// reset input
	lua_pushboolean(mState, false);
	lua_setglobal(mState, "__WANT_LEFT");
	lua_pushboolean(mState, false);
	lua_setglobal(mState, "__WANT_RIGHT");
	lua_pushboolean(mState, false);
	lua_setglobal(mState, "__WANT_JUMP");

	lua_getglobal(mState, "__OnStep");
	callLuaFunction();

	if (!mMatch->getBallActive() && mSide ==
			// if no player is serving player, assume the left one is
			(mMatch->getServingPlayer() == NO_PLAYER ? LEFT_PLAYER : mMatch->getServingPlayer() ))
	{
		serving = true;
	}

	// read input info from lua script
	lua_getglobal(mState, "__WANT_LEFT");
	lua_getglobal(mState, "__WANT_RIGHT");
	lua_getglobal(mState, "__WANT_JUMP");
	bool wantleft = lua_toboolean(mState, -3);
	bool wantright = lua_toboolean(mState, -2);
	bool wantjump = lua_toboolean(mState, -1);
	lua_pop(mState, 3);

	int stacksize = lua_gettop(mState);
	if (stacksize > 0)
	{
		std::cerr << "Warning: Stack messed up!" << std::endl;
		std::cerr << "Element on stack is a ";
		std::cerr << lua_typename(mState, -1) << std::endl;
		lua_pop(mState, stacksize);
	}

	if (mStartTime + mWaitTime > SDL_GetTicks() && serving)
	{
		recordDir(0);
		return {};
	}

	// (the ball's real speed, not the one misjudged: the error would count as a new bounce at once)
	mHandicap.observe(mMatch->getBallActive(), serving, state.getHitcount(RIGHT_PLAYER), state.getHitcount(LEFT_PLAYER),
		mMatch->getBallVelocity().x);

	recordDir((wantright ? 1 : 0) - (wantleft ? 1 : 0));
	// the blob character's power (team/Power.h): air jump, smash (the real, unmirrored state)
	bool powerKey = false;
	const int power = MatchSettings::power(mSide);
	if (power != team::POWER_NONE)
	{
		const DuelMatchState real = mMatch->getState();
		const Vector2 me = real.getBlobPosition(mSide);
		const Vector2 ball = real.getBallPosition();
		powerKey = team::powerBot(real.getBlobPower(mSide), power, me, real.getBlobVelocity(mSide), me.y >= GROUND_PLANE_HEIGHT,
			ball, real.getBallVelocity(), (ball.x < MatchSettings::net()) == (mSide == LEFT_PLAYER),
			real.logicState.isGameRunning, mSide == LEFT_PLAYER ? 1 : -1);
		// a springer's air jump is a press of jump
		wantjump = team::botJump(real.getBlobPower(mSide), power, wantjump, powerKey, real.getBlobVelocity(mSide).y);
		if (power == team::POWER_SPRINGER)
			powerKey = false;
	}
	// the scripts know no dash: the dash planner (team/BotDash.h, shared with the team bots) adds one where it pays,
	// seen as the script sees the game (its side on the left, its level's errors and delay), around the script's own
	// run and jump. A dash hit on purpose only on some balls, by level. The engine dashes only if the side may.
	// A blitz of a high level also judges its smash by the hit it foresees (team::botSmash): flat attacks, not up.
	bool dash = false, down = false;
	if ((MatchSettings::dashMode(mSide) != team::DASH_OFF || power == team::POWER_BLITZ) && mMatch->getBallActive())
	{
		const int level = botlevel::fromDelay(mDifficulty);
		const bool ballHere = state.worldState.ballPosition.x < MatchSettings::net();
		if (ballHere && !mBallWasHere)
		{
			std::uniform_real_distribution<float> roll{0.f, 1.f};
			mAttackThisBall = roll(mRandom) < team::BOT_DASH_ATTACK[level];
		}
		mBallWasHere = ballHere;
		team::DashView v;
		v.me = state.worldState.blobPosition[LEFT_PLAYER];
		v.meVel = state.worldState.blobVelocity[LEFT_PLAYER];
		v.ball = state.worldState.ballPosition;
		v.ballVel = state.worldState.ballVelocity;
		v.oppX = state.worldState.blobPosition[RIGHT_PLAYER].x;
		v.opp = state.worldState.blobPosition[RIGHT_PLAYER];
		v.oppVel = state.worldState.blobVelocity[RIGHT_PLAYER];
		v.oppPower = MatchSettings::power(mSide == LEFT_PLAYER ? RIGHT_PLAYER : LEFT_PLAYER);
		v.oppDash = MatchSettings::dashMode(mSide == LEFT_PLAYER ? RIGHT_PLAYER : LEFT_PLAYER) != team::DASH_OFF;
		v.width = MatchSettings::courtWidth();
		v.net = MatchSettings::net();
		v.dir = 1;
		v.power = power;
		v.runDir = (wantright ? 1 : 0) - (wantleft ? 1 : 0);
		v.jump = wantjump;
		v.touches = mMatch->getTouches(mSide);
		v.maxTouches = MatchSettings::maxTouches();
		v.mode = MatchSettings::dashMode(mSide);
		v.delay = MatchSettings::dashDelay();
		v.boost = MatchSettings::dashBoost();
		v.dash = state.worldState.blobDash[LEFT_PLAYER];
		v.level = level;
		v.attacks = mAttackThisBall;
		const team::PowerState& ps = state.worldState.blobPower[LEFT_PLAYER];
		v.armed = power == team::POWER_BLITZ ? ps.armed : 0;
		v.smashReady = power == team::POWER_BLITZ && ps.charged && ps.armed == 0 && !ps.keyHeld &&
			state.logicState.isGameRunning;
		v.smashBoost = team::smashBoost(ps);
		if (power == team::POWER_BLITZ && level >= 3)
			powerKey = team::botSmash(v);
		const team::DashChoice c = v.mode != team::DASH_OFF ? team::botDash(v) : team::DashChoice();
		if (c.dash)
		{
			powerKey = powerKey || c.smash;
			// the dash's direction is what is held this frame (right: towards the net here)
			wantright = c.dx > 0;
			wantleft = c.dx < 0;
			wantjump = c.dy < 0;
			down = c.dy > 0;
			dash = true;
		}
	}
	PlayerInputAbs raw_input{wantleft, wantright, wantjump};
	raw_input.setPower(powerKey);
	raw_input.setDash(dash);
	raw_input.setDown(down);
	if(mSide == RIGHT_PLAYER) {
		raw_input.swapSides();
	}
	return raw_input;
}
