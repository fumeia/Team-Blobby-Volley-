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
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
=============================================================================*/

/* header include */
#include "MatchSettings.h"
#include "GameState.h"

/* includes */
#include "replays/ReplayRecorder.h"
#include "DuelMatch.h"
#include "BlobbyApp.h"
#include "SoundManager.h"
#include "Ambience.h"
#include "IMGUI.h"
#include "Updater.h"
#include "Blood.h"
#include "FileWrite.h"

/* implementation */


GameState::GameState(DuelMatch* match) : mMatch(match), mSaveReplay(false)
{
}

GameState::~GameState() = default;

void GameState::presentGame()
{
	RenderManager& rmanager = getApp().getRenderManager();

	if(mMatch->getPlayer(LEFT_PLAYER).getOscillating())
	{
		rmanager.setBlobColor(LEFT_PLAYER, rmanager.getOscillationColor());
	}
	else
	{
		rmanager.setBlobColor(LEFT_PLAYER, mMatch->getPlayer(LEFT_PLAYER).getStaticColor());
	}

	if(mMatch->getPlayer(RIGHT_PLAYER).getOscillating())
	{
		rmanager.setBlobColor(RIGHT_PLAYER, rmanager.getOscillationColor());
	}
	else
	{
		rmanager.setBlobColor(RIGHT_PLAYER, mMatch->getPlayer(RIGHT_PLAYER).getStaticColor());
	}

	Ambience& crowd = getApp().getAmbience();
	crowd.inMatch();
	auto events = mMatch->getEvents( );
	// the ball came down (online the score may come apart from the event: then by its height)
	bool ground = mMatch->getBallPosition().y > GROUND_PLANE_HEIGHT_MAX - BALL_RADIUS - 60;
	for(const auto& e : events )
	{
		ground = ground || e.event == MatchEvent::BALL_HIT_GROUND;
		if( e.event == MatchEvent::BALL_HIT_BLOB )
		{
			crowd.touch(mCrowdBallSpeed, mCrowdLastSide >= 0 && mCrowdLastSide != e.side);
			mCrowdLastSide = e.side;
			/// \todo save that position inside the event
			Vector2 hitPos = mMatch->getBallPosition() + (mMatch->getBlobPosition(e.side) - mMatch->getBallPosition()).normalise().scale(31.5);
			getApp().getSoundManager().playSound(SoundManager::IMPACT, e.intensity + BALL_HIT_PLAYER_SOUND_VOLUME,
				SoundManager::panOf(hitPos.x, MatchSettings::courtWidth()));   // heard where it is hit
			getApp().getRenderManager().getBlood().spillBlood(hitPos, e.intensity, e.side);
		}

		if( e.event == MatchEvent::PLAYER_ERROR )
			playSound(SoundManager::WHISTLE, ROUND_START_SOUND_VOLUME);
	}
	// the crowd: a point cheered (the match won roared)
	const int s0 = mMatch->getScore(LEFT_PLAYER), s1 = mMatch->getScore(RIGHT_PLAYER);
	if (mCrowdScore[0] >= 0 && (s0 > mCrowdScore[0] || s1 > mCrowdScore[1]))
	{
		if (mMatch->winningPlayer() != NO_PLAYER)
			crowd.win();
		else
		{
			crowd.point();
			// the point made felt: won or lost for the side played here (none: both or neither)
			const int scorer = s1 > mCrowdScore[1] ? 1 : 0;
			const int mine = ownSide(0) != ownSide(1) ? (ownSide(0) ? 0 : 1) : -1;
			mPoints.point(getApp().getSoundManager(), scorer, mine, mMatch->getBallPosition(), ground, MatchSettings::courtWidth(),
				mMatch->getPlayer((PlayerSide)scorer).getStaticColor());
		}
		mCrowdLastSide = -1;
	}
	mCrowdScore[0] = s0;
	mCrowdScore[1] = s1;
	mCrowdBallSpeed = mMatch->getBallVelocity().length();
	// the characters' powers
	const DuelMatchState st = displayState();
	for (int i = 0; i < 2; ++i)
	{
		const team::PowerState ps = st.getBlobPower((PlayerSide)i);
		const int p = MatchSettings::power(i);
		const float hover = team::powerHover(ps, p, st.getBlobVelocity((PlayerSide)i).y,
			st.getBlobPosition((PlayerSide)i).y < GROUND_PLANE_HEIGHT - 4);
		mPowerSounds.step(i, ps, p, ownSide(i), hover,
			SoundManager::panOf(st.getBlobPosition((PlayerSide)i).x, MatchSettings::courtWidth()), PowerSounds::of(getApp().getSoundManager(), getApp().getAmbience()));
	}
}

DuelMatchState GameState::displayState() const
{
	return mMatch->getState();
}

void GameState::presentGameUI()
{
	{
		CourtView hits;   // a point's hit on the court (PointShow)
		mPoints.into(hits);
		getApp().getRenderManager().setCourtEvents(hits.events);
	}
	getApp().getRenderManager().drawGame(displayState());

	auto& imgui = getIMGUI();

	char textBuffer[64];
	if (Updater::nightly())
	{
		// nightly HUD: one small score panel at the top, serve side marked, small names
		const bool leftServes = mMatch->getServingPlayer() == LEFT_PLAYER;
		const bool rightServes = mMatch->getServingPlayer() == RIGHT_PLAYER;
		imgui.doOverlay(GEN_ID, Vector2(320, 4), Vector2(480, 50), Color(0, 0, 0), 0.45);
		// a point: its side of the score flashes in the scorer's colour
		if (mPoints.flash(0) > 0)
			imgui.doOverlay(GEN_ID, Vector2(320, 4), Vector2(400, 50), mPoints.color(0), 0.75f * mPoints.flash(0));
		if (mPoints.flash(1) > 0)
			imgui.doOverlay(GEN_ID, Vector2(400, 4), Vector2(480, 50), mPoints.color(1), 0.75f * mPoints.flash(1));
		snprintf(textBuffer, 8, "%d", mMatch->getScore(LEFT_PLAYER));
		imgui.doText(GEN_ID, Vector2(388, 9), textBuffer, TF_ALIGN_RIGHT);
		imgui.doText(GEN_ID, Vector2(400, 9), ":", TF_ALIGN_CENTER);
		snprintf(textBuffer, 8, "%d", mMatch->getScore(RIGHT_PLAYER));
		imgui.doText(GEN_ID, Vector2(412, 9), textBuffer);
		if (leftServes)
			imgui.doOverlay(GEN_ID, Vector2(330, 16), Vector2(340, 26), Color(255, 214, 90), 1.0);
		if (rightServes)
			imgui.doOverlay(GEN_ID, Vector2(460, 16), Vector2(470, 26), Color(255, 214, 90), 1.0);
		imgui.doText(GEN_ID, Vector2(400, 37), mMatch->getTimeString(), TF_SMALL_FONT | TF_ALIGN_CENTER);
		imgui.doText(GEN_ID, Vector2(12, 584), mMatch->getPlayer(LEFT_PLAYER).getName(), TF_SMALL_FONT);
		imgui.doText(GEN_ID, Vector2(788, 584), mMatch->getPlayer(RIGHT_PLAYER).getName(), TF_SMALL_FONT | TF_ALIGN_RIGHT);
		return;
	}

	// Scores
	snprintf(textBuffer, 8, mMatch->getServingPlayer() == LEFT_PLAYER ? "%02d!" : "%02d ", mMatch->getScore(LEFT_PLAYER));
	imgui.doText(GEN_ID, Vector2(24, 24), textBuffer);
	snprintf(textBuffer, 8, mMatch->getServingPlayer() == RIGHT_PLAYER ? "%02d!" : "%02d ", mMatch->getScore(RIGHT_PLAYER));
	imgui.doText(GEN_ID, Vector2(800-24, 24), textBuffer, TF_ALIGN_RIGHT);

	// blob name / time textfields
	imgui.doText(GEN_ID, Vector2(12, 550), mMatch->getPlayer(LEFT_PLAYER).getName());
	imgui.doText(GEN_ID, Vector2(788, 550), mMatch->getPlayer(RIGHT_PLAYER).getName(), TF_ALIGN_RIGHT);
	imgui.doText(GEN_ID, Vector2(400, 24), mMatch->getTimeString(), TF_ALIGN_CENTER);
}


void GameState::displayQueryPrompt(const int height, TextManager::STRING title, const QueryOption& opt1, const QueryOption& opt2, const QueryOption& opt3)
{
	auto& imgui = getIMGUI();

	imgui.doOverlay(GEN_ID, Vector2(0, height), Vector2(800, height + 200));
	imgui.doText(GEN_ID, Vector2(400, height + 30), title, TF_ALIGN_CENTER);

	const std::string& leftOptionText = imgui.getText(std::get<0>(opt1));
	const std::string& rightOptionText = imgui.getText(std::get<0>(opt2));

	const int leftOptionTextLength = TextManager::getUTF8Length(leftOptionText);
	const int rightOptionTextLength = TextManager::getUTF8Length(rightOptionText);

	int textOffset = 0;
	if ((leftOptionTextLength + rightOptionTextLength) <= 28)
	{
		if (leftOptionTextLength > 14) {
			textOffset = (leftOptionTextLength - 14) * FONT_WIDTH_NORMAL;
		}
		if (rightOptionTextLength > 14) {
			textOffset = (14 - rightOptionTextLength) * FONT_WIDTH_NORMAL;
		}
	}

	if (imgui.doButton(GEN_ID, Vector2(400 - 40 + textOffset, height + 90), leftOptionText, TF_ALIGN_RIGHT))
	{
		std::get<1>(opt1)();
	}
	if (imgui.doButton(GEN_ID, Vector2(400 + 40 + textOffset, height + 90), rightOptionText, TF_ALIGN_LEFT))
	{
		std::get<1>(opt2)();
	}
	if (imgui.doButton(GEN_ID, Vector2(400, height + 150), std::get<0>(opt3), TF_ALIGN_CENTER))
	{
		std::get<1>(opt3)();
	}
}


bool GameState::displaySaveReplayPrompt()
{
	auto& imgui = getIMGUI();

	imgui.doCursor();

	imgui.doOverlay(GEN_ID, Vector2(0, 200), Vector2(800, 400));
	imgui.doText(GEN_ID, Vector2(400, 230), TextManager::RP_SAVE_NAME, TF_ALIGN_CENTER);
	static unsigned cpos;
	imgui.doEditbox(GEN_ID, Vector2(400, 285), 18, mFilename, cpos, TF_ALIGN_CENTER);

	bool doSave = false;

	if(imgui.doButton(GEN_ID, Vector2(220, 350), TextManager::LBL_OK))
	{
		if(!mFilename.empty())
		{
			imgui.resetSelection();
			doSave = true;
		}
	}

	if (imgui.doButton(GEN_ID, Vector2(440, 350), TextManager::LBL_CANCEL))
	{
		mSaveReplay = false;
		imgui.resetSelection();
		doSave = false;
	}
	return doSave;
}

bool GameState::displayErrorMessageBox()
{
	auto& imgui = getIMGUI();

	imgui.doCursor();

	imgui.doOverlay(GEN_ID, Vector2(100, 200), Vector2(700, 360));
	size_t split = mErrorMessage.find(':');
	std::string mProblem = mErrorMessage.substr(0, split);
	std::string mInfo = mErrorMessage.substr(split+1);
	imgui.doText(GEN_ID, Vector2(120, 220), mProblem);
	imgui.doText(GEN_ID, Vector2(120, 260), mInfo);
	if(imgui.doButton(GEN_ID, Vector2(330, 320), TextManager::LBL_OK))
	{
		mErrorMessage = "";
		return true;
	}
	return false;
}

bool GameState::displayWinningPlayerScreen(PlayerSide winner)
{
	auto& imgui = getIMGUI();

	std::string tmp = mMatch->getPlayer(winner).getName();
	imgui.doOverlay(GEN_ID, Vector2(0, 150), Vector2(800, 450));
	imgui.doImage(GEN_ID, Vector2(190, 250), "gfx/pokal.bmp");
	imgui.doText(GEN_ID, Vector2(500, 210), tmp, TF_ALIGN_CENTER);
	imgui.doText(GEN_ID, Vector2(500, 270), TextManager::GAME_WIN, TF_ALIGN_CENTER);
	imgui.doCursor();

	return false;
}

int GameState::stepFinale(PlayerSide winner, PlayerSide mySide, const bool cpu[2], const std::vector<std::string>& buttons, bool exit)
{
	RenderManager& rm = getApp().getRenderManager();
	// the crowd stays for the touchdown; the winners' stage its own (won or lost)
	if (mFinale.started() && mFinale.onStage())
		getApp().getAmbience().afterMatch(mFinale.won());
	else
		getApp().getAmbience().inMatch();
	if (!mFinale.started())
	{
		std::vector<Finale::Player> players;
		Color colors[2];
		for (int i = 0; i < 2; ++i)
		{
			const PlayerIdentity& id = mMatch->getPlayer((PlayerSide)i);
			colors[i] = id.getOscillating() ? rm.getOscillationColor() : id.getStaticColor();
			Finale::Player p;
			p.name = id.getName();
			p.tag = i == mySide ? "YOU" : cpu[i] ? "CPU" : "";
			p.color = colors[i];
			p.power = MatchSettings::power(i);
			p.side = i;
			players.push_back(p);
		}
		const std::string headline = winner == mySide ? "YOU WIN" : players[winner].name + " WINS";
		mFinale.start(Finale::classicView(mMatch->getState(), colors[0], colors[1]), mMatch->getBallVelocity(), players,
			winner, mMatch->getScore(LEFT_PLAYER), mMatch->getScore(RIGHT_PLAYER), headline, mySide);
	}
	return mFinale.step(getIMGUI(), rm, buttons, exit, !buttons.empty() && getInputMgr().click(),
		[this](const std::string& s, float v) { playSound(s, v); });
}

void GameState::setDefaultReplayName(const std::string& left, const std::string& right)
{
	mFilename = left;
	if(mFilename.size() > 7)
		mFilename.resize(7);
	mFilename += " vs ";

	std::string opp = right;
	if(right.size() > 7)
		opp.resize(7);
	mFilename += opp;
}

void GameState::saveReplay(ReplayRecorder& recorder)
{
	if (MatchSettings::courtWidth() != MatchSettings::DEFAULT_WIDTH || MatchSettings::maxTouches() != MatchSettings::DEFAULT_TOUCHES ||
		MatchSettings::anyDash())
	{
		// replay files have no room for the court settings or the dash, they would play back wrong
		mErrorMessage = "Replays need the standard court, 3 touches and no dash";
		mSaveReplay = false;
		return;
	}
	try
	{
		if (!mFilename.empty())
		{
			std::string repFileName = std::string("replays/") + mFilename + std::string(".bvr");

			FileWrite savetarget(repFileName);
			/// \todo add a check whether we overwrite a file
			recorder.save(savetarget);
			mSaveReplay = false;
		}
	}
	catch( FileLoadException& ex)
	{
		mErrorMessage = std::string("Unable to create file:" + ex.getFileName());
		mSaveReplay = true;	// try again
	}
	catch( FileAlreadyExistsException& ex)
	{
		mErrorMessage = std::string("File already exists!:"+ ex.getFileName());
		mSaveReplay = true;	// try again
	}
	catch( std::exception& ex)
	{
		mErrorMessage = std::string("Could not save replay: ");
		mSaveReplay = true;	// try again
	}
}
