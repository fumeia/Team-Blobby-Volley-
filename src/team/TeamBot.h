/*=============================================================================
CPU player for the team modes. It knows the team rules: in a team of two the
blob nearer to where the ball comes down takes it, the one that touched last
waits, and when the team has no touch left the ball is played over the net.
=============================================================================*/
#pragma once

#include "BotHandicap.h"
#include "TeamMatch.h"

namespace team
{

class Bot
{
public:
	/// level 0 = strong ... 3 = weak, 4 = a beginner: the CPU strengths of the 1 vs 1 (state/BotLevels.h) from the top,
	/// with the same human limits (BotHandicap.h: reacts late, misjudges the ball and its own place), and it aims worse
	explicit Bot(int level = 1) : mLevel(level) {}
	Input think(const Match& m, int slot);

private:
	/// x where the ball comes down to height y (walls and net bounce included, blobs ignored)
	float landing(const State& s, float width, float y, int& steps) const;
	int mLevel;
	int mTick = 0;
	BotHandicap mHandicap;
	int mHandicapSlot = -1;     // the slot mHandicap was made for (each blob of a team errs on its own)
	// a new aiming error for every ball contact, so rallies end (bigger for weaker bots)
	int mFlightKey = -1;
	float mErr = 0;
	bool mDashAttack = false;   // this ball contact gets a dash attack (by level, BOT_DASH_ATTACK in Dash.h)
	unsigned int mSeed = 12345;
};

}
