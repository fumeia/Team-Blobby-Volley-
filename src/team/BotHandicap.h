/*=============================================================================
What makes a CPU player human, the weaker its level the more: it reacts late to
an opponent's touch, misjudges the ball's flight for a while, and misjudges where
it stands itself. Shared by the 1 vs 1 scripts (ScriptedInputSource) and the team
bots (TeamBot), so a level means the same in every mode. The limits are the
original game's, by its difficulty: a delay in frames (state/BotLevels.h), 0: none.
=============================================================================*/
#pragma once

#include <algorithm>
#include <cmath>
#include <random>

#include "GameConstants.h"
#include "Vector.h"

namespace team
{

class BotHandicap
{
public:
	explicit BotHandicap(int difficulty = 0, unsigned seed = std::default_random_engine::default_seed)
		: mDifficulty(difficulty), mRandom(seed) {}

	/// once a frame, first: whether the bot has reacted yet (if not, it does nothing). With the ball on its side the
	/// time runs faster: else the level would hardly matter for balls played from the back of the other half
	bool reacted(bool ballOnMySide)
	{
		if (ballOnMySide)
		{
			--mBallPosErrorTimer;
			--mReactionTime;
		}
		--mReactionTime;
		--mBallPosErrorTimer;
		return mReactionTime <= 0 || mDifficulty <= 0;
	}

	/// once a frame, having reacted: the ball as the bot sees it
	void misjudge(Vector2& ballPos, Vector2& ballVel)
	{
		if (mBallPosErrorTimer > 0)
			mBallPosError += mBallVelError;
		else
		{
			mBallPosError.clear();
			mBallVelError.clear();
		}
		ballPos += mBallPosError;
		ballVel += mBallVelError;
	}

	/// how far off the bot believes itself, seen with its side on the left (so never further to the net than it is:
	/// it really stands closer to the net and plays less aggressively)
	int blobError() const { return mBlobPosError; }

	/// once a frame, after its move: what it has to take in next. running: the ball is in play; serving: else, the bot
	/// serves; the touches so far of both sides; the ball's true speed sideways (changed: it hit something)
	void observe(bool running, bool serving, int oppTouches, int ownTouches, float ballVx)
	{
		if (!running)
		{
			if (!serving || mDifficulty < 15)
			{
				mRoundStepCounter = 0;
				setInputDelay(0);
			}
		}
		else
			mRoundStepCounter += 1;

		// whenever the opponent touches the ball, the bot pauses for a short, random amount of time to orient itself.
		// It depends on the level and grows as the rally goes on
		if (oppTouches != mOldOppTouches)
		{
			mOldOppTouches = oppTouches;
			// the opponent's touches are reset to zero when the bot touches the ball: not these
			if (oppTouches != 0)
			{
				const int least = std::max(0, 2 * mDifficulty - 30);
				const int most = std::min(75, least + 2 * currentDifficulty());
				std::uniform_int_distribution<int> dist{least, std::max(least, most)};
				setInputDelay(dist(mRandom));
			}
		}

		// the weakest levels misjudge where they stand, anew with every touch of their side (by the opponent's, all
		// tries of one rally would miss alike, which looks stupid)
		if (ownTouches != mOldOwnTouches)
		{
			mOldOwnTouches = ownTouches;
			std::uniform_int_distribution<int> dice{0, 100};
			if (dice(mRandom) < (mDifficulty - 15) * 8)
			{
				std::uniform_real_distribution<float> error{0.f, BALL_RADIUS};
				mBlobPosError = -error(mRandom);
			}
			else
				mBlobPosError = 0;
		}

		// the ball hit something, a natural moment to misjudge where it goes: not every time (a very jittery bot)
		if (ballVx != mOldBallVx)
		{
			mOldBallVx = ballVx;
			std::uniform_int_distribution<int> dist{0, 100};
			if (dist(mRandom) < mDifficulty)
			{
				const float amount = std::min(25, currentDifficulty()) / 50.f + std::max(0, mDifficulty - 5) / 25.f;
				const int time = 25 + mDifficulty + std::min(75, currentDifficulty());
				setBallError(time, amount);
			}
		}
	}

private:
	void setInputDelay(int delay) { mReactionTime = delay <= 0 ? 0 : std::max(delay, mReactionTime); }

	/// grows with the rally: from about 5 minutes on at the highest level, 10 seconds for an easy one
	int currentDifficulty() const
	{
		const int seconds = mRoundStepCounter / 75;
		const int from = 300 - static_cast<int>(std::sqrt(static_cast<double>(mDifficulty)) * 58);
		return std::max(0, seconds - from) * mDifficulty / 25;
	}

	void setBallError(int duration, float amount)
	{
		mBallPosErrorTimer = duration;
		std::uniform_real_distribution<float> dist{};
		const float angle = 2 * 3.14159265358979 * dist(mRandom);
		mBallVelError.x = std::sin(angle) * amount;
		mBallVelError.y = std::cos(angle) * amount;
		mBallPosError = mBallVelError * 5;
	}

	int mDifficulty;
	int mReactionTime = 0;
	int mRoundStepCounter = 0;
	int mOldOppTouches = 0;
	int mOldOwnTouches = 0;
	float mOldBallVx = 0;
	Vector2 mBallPosError{0, 0};
	Vector2 mBallVelError{0, 0};
	int mBallPosErrorTimer = 0;
	int mBlobPosError = 0;
	std::default_random_engine mRandom;
};

}
