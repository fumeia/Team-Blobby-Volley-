#include "Ambience.h"

#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

#include "SoundManager.h"

namespace
{
	// the levels (times the ambience volume): the beach in the menus and in a match; the stadium's crowd in the
	// menus, at rest in a match and caught up at most; the lineup's stage
	const float BEACH_MENU = 0.8f, BEACH_MATCH = 0.6f;
	const float CROWD_MENU = 0.3f, CROWD = 0.45f, CROWD_UP = 0.7f;
	const float STAGE = 0.5f, STAGE_HOT = 0.75f;
	const float AFTER = 0.55f;   // the winners' stage
	const int RALLY_FROM = 3, RALLY_FULL = 14;       // touches: the crowd gets caught up from .. to
	const float HARD_BALL = 17.f;                     // a ball this fast saved by the other side: a big moment
	const unsigned BIG_WINDOW = 2500;                 // ms: a point this soon after a big moment is a big one
	const unsigned GULL_MIN = 14000, GULL_MAX = 40000;

	float rnd(float lo, float hi) { return lo + (hi - lo) * (std::rand() % 10000) / 10000.f; }
}

Ambience::Ambience(SoundManager& sound) : mSound(sound)
{
}

void Ambience::setBackground(const std::string& file)
{
	// the stadium full of people; any other picture (strand2's palm beach, one of the player's own) the beach
	mStadium = file.find("strand1") != std::string::npos;
}

void Ambience::touch(float incoming, bool receive)
{
	++mTouches;
	if (receive && incoming > HARD_BALL)
		moment(std::min(1.f, 0.4f + (incoming - HARD_BALL) / 10.f));
}

void Ambience::moment(float strength)
{
	mSurge = std::max(mSurge, std::max(0.f, std::min(1.f, strength)));
	mLastMoment = SDL_GetTicks();
}

void Ambience::point()
{
	if (!mStadium)
		return;   // no one there to cheer
	const unsigned now = SDL_GetTicks();
	const bool big = mTouches >= 8 || (mLastMoment && now - mLastMoment < BIG_WINDOW);
	if (mLastCheer == 0 || now - mLastCheer > 1500)
	{
		mSound.playAmbient(big ? "sounds/crowd_cheer_big.wav" : "sounds/crowd_cheer.wav", big ? 0.9f : 0.7f,
			rnd(-0.3f, 0.3f) * SoundManager::PAN_WIDTH);
		mLastCheer = now;
	}
	mTouches = 0;
	if (big)
		mSurge = std::max(mSurge, 0.8f);
}

void Ambience::win()
{
	if (!mStadium)
		return;
	mSound.playAmbient("sounds/crowd_win.wav", 1.f);
	mLastCheer = SDL_GetTicks();
	mTouches = 0;
	mSurge = 1.f;
}

void Ambience::loop(unsigned& id, const char* file, float level, float& last)
{
	// started when it is not playing (not yet, or while muted), its level set when it changes
	if (!mSound.playing(id))
	{
		if (level <= 0.001f)
			return;
		id = mSound.startLoop(file, level);
		last = level;
		return;
	}
	if (std::abs(level - last) > 0.005f)
	{
		mSound.setLoopVolume(id, level);
		last = level;
	}
}

void Ambience::step()
{
	const unsigned now = SDL_GetTicks();
	const float dt = mLastTick ? std::min(0.25f, (now - mLastTick) / 1000.f) : 0.f;
	mLastTick = now;
	mAfter = mMatchFrame ? -1 : mAfterFrame;
	mAfterFrame = -1;
	mMatch = mMatchFrame;
	mLineup = mLineupFrame && !mMatch && mAfter < 0;
	// how much the stadium is in view: the main menu's pictures in their fade, else the background chosen
	const float stadiumMix = !mMatch && !mLineup && mMenuFrame >= 0 ? mMenuFrame : mStadium ? 1.f : 0.f;
	const bool staged = mLineup || mAfter >= 0;   // a dark stage: no beach, no crowd
	mMatchFrame = mLineupFrame = false;
	mMenuFrame = -1.f;
	if (!mMatch)
	{
		mTouches = 0;
		mSurge = 0;
	}
	// a big moment's surge dies away over a few seconds
	mSurge = std::max(0.f, mSurge - dt / 3.5f);
	const float rally = std::max(0.f, std::min(1.f, (mTouches - RALLY_FROM) / float(RALLY_FULL - RALLY_FROM)));
	const float up = std::max(rally * 0.7f, mSurge);

	// the lineup: its stage alone; else the beach or the stadium's crowd
	const float beach = staged ? 0.f : 1 - stadiumMix, stadium = staged ? 0.f : stadiumMix;
	loop(mAfterWin, "sounds/amb_after_win.wav", mAfter == 1 ? AFTER : 0.f, mWinLevel);
	loop(mAfterLose, "sounds/amb_after_lose.wav", mAfter == 0 ? AFTER : 0.f, mLoseLevel);
	// START: the energy charging into the FIGHT, the stage turning hot; cut away in the rush into the match
	const float count = mLineup ? mCountFrame : -1.f;
	mCountFrame = -1.f;
	if (count >= 0 && mCount < 0)
		mCharge = mSound.playAmbient("sounds/stage_charge.wav", 0.9f);
	if (count < 0 && mCharge)
	{
		if (mCount >= 0 && mCount < 3.f)
			mSound.fadeOut(mCharge, 0.3f);   // START taken back
		mCharge = 0;
	}
	if (count >= 3.15f && !mRushed)
	{
		mSound.fadeOut(mStage, 0.35f);
		mSound.fadeOut(mStageHot, 0.35f);
		mStage = mStageHot = 0;
		mRushed = true;
	}
	if (count < 0)
		mRushed = false;
	mCount = count;
	const float h = count >= 0 ? std::min(1.f, count / 3.f) : 0.f, heat = h * h * (3 - 2 * h);
	loop(mStage, "sounds/amb_stage.wav", mLineup && !mRushed ? STAGE * (1 - 0.6f * heat) : 0.f, mStageLevel);
	loop(mStageHot, "sounds/amb_stage_hot.wav", mLineup && !mRushed ? STAGE_HOT * heat : 0.f, mHotLevel);
	loop(mBeach, "sounds/amb_beach.wav", beach * (mMatch ? BEACH_MATCH : BEACH_MENU), mBeachLevel);
	loop(mCrowd, "sounds/amb_crowd.wav", stadium * (mMatch ? CROWD * (1 - 0.4f * up) : CROWD_MENU), mCrowdLevel);
	loop(mCrowdUp, "sounds/amb_crowd_up.wav", mMatch ? stadium * CROWD_UP * up : 0.f, mUpLevel);

	// a gull far off, now and then (at the beach)
	if (mNextGull == 0)
		mNextGull = now + (unsigned)rnd(4000, GULL_MAX);
	if (beach < 0.5f)
		mNextGull = std::max(mNextGull, now + (unsigned)rnd(3000, 8000));
	if (now >= mNextGull)
	{
		mGull = (mGull + 1 + std::rand() % 3) % 4;
		mSound.playAmbient("sounds/amb_gull" + std::to_string(mGull + 1) + ".wav", mMatch ? 0.3f : 0.4f,
			rnd(-1.f, 1.f) * SoundManager::PAN_WIDTH);
		mNextGull = now + (unsigned)rnd(GULL_MIN, GULL_MAX);
	}
}
