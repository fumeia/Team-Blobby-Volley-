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
#include "Updater.h"
#include "BlobbyApp.h"
#include "RenderManager.h"
#include "MatchSettings.h"
#include "LocalGameState.h"
#include "GameLogic.h"
#include "TeamStates.h"

/* includes */
#include "DuelMatch.h"
#include "InputManager.h"
#include "InputDevice.h"
#include "IMGUI.h"
#include "replays/ReplayRecorder.h"
#include "SoundManager.h"
#include "SpeedController.h"
#include "IUserConfigReader.h"

#include "LocalInputSource.h"
#include "ScriptedInputSource.h"

/* implementation */
LocalGameState::~LocalGameState() = default;

LocalGameState::LocalGameState()
	: mWinner(false), mRecorder(new ReplayRecorder())
{
	IGameLogic::serveToss = Updater::nightly();

}

std::shared_ptr<InputSource> LocalGameState::createInputSource( IUserConfigReader& config, PlayerSide side, const DuelMatch* match ) {
	std::string prefix = side == LEFT_PLAYER ? "left" : "right";
	try
	{
		// these operations may throw, i.e., when the script is not found (should not happen)
		//  or has errors
		if (config.getBool(prefix + "_player_human"))
		{
			return std::make_shared<LocalInputSource>(getInputMgr().beginGame(side), side, match);
		}
		else
		{
			return std::make_shared<ScriptedInputSource>("scripts/" + config.getString(prefix + "_script_name"),
														 side, config.getInteger(prefix + "_script_strength"), match);
		}
	} catch (std::exception& e)
	{
		/// \todo REWORK ERROR REPORTING
		std::cerr << e.what() << std::endl;
		return std::make_shared<InputSource>();
	}
}

void LocalGameState::init()
{
	std::shared_ptr<IUserConfigReader> config = IUserConfigReader::createUserConfigReader("config.xml");
	PlayerIdentity leftPlayer = config->loadPlayerIdentity(LEFT_PLAYER, false);
	PlayerIdentity rightPlayer = config->loadPlayerIdentity(RIGHT_PLAYER, false);

	// create default replay name
	setDefaultReplayName(leftPlayer.getName(), rightPlayer.getName());

	// set speed
	SpeedController::getMainInstance()->setGameSpeed( (float)config->getInteger("gamefps") );

	playSound(SoundManager::WHISTLE, ROUND_START_SOUND_VOLUME);
	if (Updater::nightly())
	{
		// both blobs make their character's entrance
		getApp().getRenderManager().blobIntro(0);
		const int p0 = MatchSettings::power(0), p1 = MatchSettings::power(1);
		playSound("sounds/stage_power_" + std::to_string(std::max(0, std::min(3, p0))) + ".wav", 0.55f);
		if (p1 != p0)
			playSound("sounds/stage_power_" + std::to_string(std::max(0, std::min(3, p1))) + ".wav", 0.55f);
	}

	MatchSettings::loadForLocalGame(Updater::nightly());
	mMatch.reset(new DuelMatch( false, config->getString("rules")));
	std::shared_ptr<InputSource> leftInput = createInputSource(*config, LEFT_PLAYER, mMatch.get());
	std::shared_ptr<InputSource> rightInput = createInputSource(*config, RIGHT_PLAYER, mMatch.get());
	mMatch->setPlayers(leftPlayer, rightPlayer);
	mMatch->setInputSources(leftInput, rightInput);

	mRecorder->setPlayerNames(leftPlayer.getName(), rightPlayer.getName());
	mRecorder->setPlayerColors( leftPlayer.getStaticColor(), rightPlayer.getStaticColor() );
	mRecorder->setGameSpeed((float)config->getInteger("gamefps"));
	mRecorder->setGameRules( config->getString("rules") );
	mCpu[0] = !config->getBool("left_player_human");
	mCpu[1] = !config->getBool("right_player_human");
}



void LocalGameState::step_impl()
{
	IMGUI& imgui = getIMGUI();

	// nightly: the match is won, its finale; the replay prompt (or its error) over it
	if (mWinner && Updater::nightly())
	{
		// "YOU": the one human against a CPU
		const PlayerSide me = mCpu[0] == mCpu[1] ? NO_PLAYER : mCpu[0] ? RIGHT_PLAYER : LEFT_PLAYER;
		const bool prompt = mSaveReplay || !mErrorMessage.empty();
		const int r = stepFinale(mMatch->winningPlayer(), me, mCpu,
			prompt ? std::vector<std::string>() : std::vector<std::string>{"OK", "PLAY AGAIN", Finale::COG, "SAVE REPLAY"},
			!prompt && getInputMgr().exit());
		if (!mErrorMessage.empty())
			displayErrorMessageBox();
		else if (mSaveReplay)
		{
			if (displaySaveReplayPrompt())
				saveReplay(*mRecorder);
			// Escape: out of the prompt, back to the stage
			else if (getInputMgr().exit())
			{
				mSaveReplay = false;
				imgui.resetSelection();
			}
		}
		else if (r == 0)
			switchState(new MainMenuState());
		else if (r == 1)
			switchState(new LocalGameState());
		else if (r == 2)
			switchState(new MatchSetupState());
		else if (r == 3)
		{
			mSaveReplay = true;
			imgui.resetSelection();
		}
		return;
	}

	if(!mErrorMessage.empty())
	{
		displayErrorMessageBox();
	}
	else if (mSaveReplay)
	{
		if ( displaySaveReplayPrompt() )
		{
			saveReplay( *mRecorder );
		}
	}
	else if (mMatch->isPaused())
	{
		displayQueryPrompt(200,
			TextManager::LBL_CONF_QUIT,
			std::make_tuple(TextManager::LBL_YES, [&](){ switchState(new MainMenuState); }),
			std::make_tuple(TextManager::LBL_NO,  [&](){ mMatch->unpause(); }),
			std::make_tuple(TextManager::RP_SAVE, [&](){ mSaveReplay = true; imgui.resetSelection(); }));

		imgui.doCursor();
	}
	else if (mWinner)
	{
		displayWinningPlayerScreen( mMatch->winningPlayer() );
		if (imgui.doButton(GEN_ID, Vector2(310, 340), TextManager::LBL_OK))
		{
			switchState(new MainMenuState());
		}
		// nightly: PLAY AGAIN plays with the same settings, the cog next to it opens them first
		if (Updater::nightly())
		{
			if (imgui.doButton(GEN_ID, Vector2(420, 340), "PLAY AGAIN"))
			{
				switchState(new LocalGameState());
				return;
			}
			if (imgui.doImageButton(GEN_ID, Vector2(690, 352), Vector2(28, 28), "gfx/zahnrad.bmp", true))
			{
				switchState(new MatchSetupState());
				return;
			}
		}
		else if (imgui.doButton(GEN_ID, Vector2(420, 340), TextManager::GAME_TRY_AGAIN))
		{
			switchState(new LocalGameState());
		}
		if (imgui.doButton(GEN_ID, Vector2(500, 390), TextManager::RP_SAVE, TF_ALIGN_CENTER))
		{
			mSaveReplay = true;
			imgui.resetSelection();
		}
	}
	else if (is_exiting())
	{
		if (mSaveReplay)
		{
			mSaveReplay = false;
			getIMGUI().resetSelection();
		}
		else if (mMatch->isPaused())
		{
			switchState(new MainMenuState);
		}
		else
		{
			mMatch->pause();
		}
	}
	else
	{
		mRecorder->record(mMatch->getState());
		mMatch->step();

		if (mMatch->winningPlayer() != NO_PLAYER)
		{
			mWinner = true;
			mRecorder->record(mMatch->getState());
			mRecorder->finalize( mMatch->getScore(LEFT_PLAYER), mMatch->getScore(RIGHT_PLAYER) );
		}

		presentGame();
		// on-screen pause, for touch screens and anyone who does not know about Esc / Back
		if (imgui.doPauseButton(GEN_ID))
			mMatch->pause();
	}

	presentGameUI();
}

const char* LocalGameState::getStateName() const
{
	return "LocalGameState";
}
