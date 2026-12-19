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

/**
 * @file ScriptedInputSource.h
 * @brief Contains a class which allows using lua scripted bots
 */

#pragma once

#include <string>
#include <random>
#include <deque>

#include "Global.h"
#include "InputSource.h"
#include "Vector.h"
#include "IScriptableComponent.h"
#include "team/BotHandicap.h"

/// \class ScriptedInputSource
/// \brief Bot controller
/// \details ScriptedInputSource provides an implementation of InputSource, which uses
/// Lua scripts to get its input. The given script is automatically initialised
/// and provided with an interface to the game.

/// The API documentation can now be found in doc/ScriptAPI.txt

// The time the bot waits after game start
const int WAITING_TIME = 1500;

struct lua_State;
class DuelMatch;

class ScriptedInputSource : public InputSource, public IScriptableComponent
{
	public:
		/// The constructor automatically loads and initializes the script
		/// with the given filename. The side parameter tells the script
		/// which side is it on.
		ScriptedInputSource(const std::string& filename, PlayerSide side, unsigned int difficulty,
							const DuelMatch* match);
		~ScriptedInputSource() override;

		void setWaitTime(int wait_in_ms);
		/// online play: how many frames our input needs to reach the server.
		/// The script then sees its own blob and the ball where they will be by then.
		void setLagFrames(int frames) { mLagFrames = frames; }

		PlayerInputAbs getNextInput() override;

	private:

		unsigned int mStartTime;
		unsigned int mWaitTime = WAITING_TIME;
		int mLagFrames = 0;
		std::deque<int> mRecentDirs;	// -1 left, 0, +1 right (script coordinates)
		void recordDir(int d) { mRecentDirs.push_back(d); if (mRecentDirs.size() > 120) mRecentDirs.pop_front(); }


		PlayerSide mSide;

		// Difficulty setting of the AI. Small values mean stronger AI
		int mDifficulty;

		// its human limits by difficulty: reacting late, misjudging the ball and its own place
		team::BotHandicap mHandicap;

		std::default_random_engine mRandom;   // the dash attacks
		// dash attacks (getNextInput): this visit of the ball gets one, and where the ball was in the last frame
		bool mAttackThisBall = false;
		bool mBallWasHere = false;
		const DuelMatch* mMatch;
};
