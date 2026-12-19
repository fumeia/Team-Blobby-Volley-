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

#pragma once

#include "State.h"
#include "TextManager.h"
#include "Global.h"
#include "DuelMatchState.h"
#include "state/Finale.h"
#include "state/PowerSounds.h"
#include "state/PointShow.h"

#include <functional>
#include <tuple>

/*! \class GameState
	\brief base class for any game related state (Local, Network, Replay)
*/

class GameState : public State
{
public:
	bool showBackButton() const override { return false; }
	explicit GameState(DuelMatch* match = nullptr);
	~GameState() override;

	// step function defines the steps actual work
	void step_impl() override = 0;

protected:

	/// static protected helper function that
	/// draws the game. It is in State because
	/// this functionality is shared by
	/// LocalGameState, NetworkGameState and ReplayState
	void presentGame();
	/// state that gets drawn; network games add smoothing on top of the simulated state
	virtual DuelMatchState displayState() const;

	/// this draws the ui in the game, i.e. clock, score and player names
	void presentGameUI();

	// ui helpers
	using QueryOption = std::tuple<TextManager::STRING, std::function<void()> >;
	/// this function draws a query with 3 options
	/// it calls the function inside the QueryOption when the corresponding text is clicked
	void displayQueryPrompt(int height, TextManager::STRING title, const QueryOption& opt1, const QueryOption& opt2, const QueryOption& opt3);

	/// this function draws the save replay ui
	/// it returns true if the player clicks on the OK button
	bool displaySaveReplayPrompt();

	/// this function draws the error message box
	/// it returns true if the player clicks on the OK button
	bool displayErrorMessageBox();

	/// this function draws the winning player screen
	/// does not display any buttons because they depend on the game type
	bool displayWinningPlayerScreen(PlayerSide winner);

	/// nightly: the match is won, its finale (the touchdown of the winning point, the winner's stage), drawn in
	/// place of presentGame and presentGameUI. mySide: this device's player's side (NO_PLAYER: none, or both);
	/// cpu: that side is a bot. buttons, exit: as Finale::step (no buttons: only drawn, under a prompt). Returns the
	/// button pressed, -1 none
	int stepFinale(PlayerSide winner, PlayerSide mySide, const bool cpu[2], const std::vector<std::string>& buttons, bool exit);
	Finale mFinale;
	PowerSounds mPowerSounds;   // the characters' power moments (presentGame)
	PointShow mPoints;          // a point made felt: its sound, the court's hit, the score flashing
	// for the crowd (Ambience): the score last seen, who touched the ball last, its speed the frame before
	int mCrowdScore[2] = {-1, -1};
	int mCrowdLastSide = -1;
	float mCrowdBallSpeed = 0;
	/// a side played by a player on this device (its own power sounds: PowerSounds); none by default (a replay)
	virtual bool ownSide(int side) const { (void)side; return false; }


	/// calculates the default name for a replay file
	void setDefaultReplayName(const std::string& left, const std::string& right);

	/// saves the replay to the desired file
	void saveReplay(ReplayRecorder& recorder);


	std::unique_ptr<DuelMatch> mMatch;

	// ui helper variable for storing a filename
	bool mSaveReplay;

	std::string mErrorMessage;
private:
	std::string mFilename;
};
