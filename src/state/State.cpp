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
#include "State.h"
#include "Ambience.h"

/* includes */
#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "LocalGameState.h"
#include "ReplaySelectionState.h"
#include "NetworkState.h"
#include "NetworkSearchState.h"
#include "LobbyStates.h"
#include "BotMode.h"
#include <SDL_timer.h>
#include "NetworkMessage.h"
#include "IUserConfigReader.h"
#include <cstring>
#include "OptionsState.h"
#include "TeamStates.h"

#include "BlobbyApp.h"
#include "SoundManager.h"
#include "IMGUI.h"
#include "TextManager.h"
#include "SpeedController.h"
#include "InputManager.h"
#include "Updater.h"
#include "IScriptableComponent.h"

/* implementation */

State::State() = default;

void State::playSound(const std::string& sound, float volume) {
	assert(m_App);
	m_App->getSoundManager().playSound(sound, volume);
}

bool State::is_exiting() const {
	return getInputMgr().exit();
}

bool State::clicked() const {
	return getInputMgr().click();
}

void State::setApp(BlobbyApp* app) {
	assert(app);
	m_App = app;
}

void State::switchState(State* newState)
{
	assert(m_App);
	m_App->switchToState(std::unique_ptr<State>(newState));
}

BlobbyApp& State::getApp() const
{
	assert(m_App);
	return *m_App;
}

IMGUI& State::getIMGUI() const {
	return getApp().getIMGUI();
}

InputManager& State::getInputMgr() const {
	return getApp().getInputManager();
}

// --------------------------------------------------------------------------------------------------------------------------------
//  concrete implementation of MainMenuState and CreditsState
// -----------------------------------------------------------

MainMenuState::MainMenuState()
{
	// set main menu fps
	SpeedController::getMainInstance()->setGameSpeed(75);
}

MainMenuState::~MainMenuState() = default;

void MainMenuState::step_impl()
{
	IMGUI& imgui = getIMGUI();

	imgui.doCursor();
	if (Updater::nightly())
	{
		imgui.doMenuBackground(GEN_ID);
		getApp().getAmbience().menu(getApp().getRenderManager().menuStadium());   // heard as it is seen
	}
	else
		imgui.doImage(GEN_ID, Vector2(400.0, 300.0), "background");
	imgui.doOverlay(GEN_ID, Vector2(0.0, 0.0), Vector2(800.0, 600.0));
	if (Updater::nightly())
	{
		// its entrance plays once, when the game starts (as the title's animation does)
		static bool titleSound = false;
		if (!titleSound)
		{
			titleSound = true;
			playSound("sounds/title.wav", 0.8f);
		}
		imgui.doTitle(GEN_ID, Vector2(400, 168));
	}
	else
		imgui.doImage(GEN_ID, Vector2(400.0, 175.0), "gfx/titel.bmp");
	// bot: rejoin the lobby by itself, 3 s after entering the menu
	if (mCreatedAt == 0) mCreatedAt = SDL_GetTicks() + 1;
	bool botGo = isBot() && SDL_GetTicks() - mCreatedAt > 3000;
	if (imgui.doButton(GEN_ID, Vector2(34, 300.0), TextManager::MNU_LABEL_ONLINE) || botGo)
	{
		// players get the normal server browser (official list, LAN, direct connect);
		// only the server bot goes straight to the lobby of its server ("additional_network_server", host[:port])
		std::string address = IUserConfigReader::createUserConfigReader("config.xml")->getString("additional_network_server");
		std::string host = address;
		int port = BLOBBY_PORT;
		std::size_t colon = address.find(':');
		if (colon != std::string::npos)
		{
			host = address.substr(0, colon);
			try { port = std::stoi(address.substr(colon + 1)); } catch (...) { port = BLOBBY_PORT; }
			if (port <= 0 || port > 65535) port = BLOBBY_PORT;
		}
		if (!isBot() || host.empty() || host == "0.0.0.0")
		{
			// nightly: one online menu; each server shows its team rooms (1 vs 1 to 2 vs 2)
			// and falls back to the classic lobby when it has no team games
			NetworkSearchState::teamMode = Updater::nightly();
			switchState( new OnlineSearchState() );
		}
		else
		{
			ServerInfo info("Server");
			std::strncpy(info.hostname, host.c_str(), sizeof(info.hostname) - 1);
			std::strncpy(info.name, host.c_str(), sizeof(info.name) - 1);
			info.port = port;
			std::memset(info.description, 0, sizeof(info.description));
			switchState( new LobbyState(info, PreviousState::ONLINE) );
		}
	}
	if (imgui.doButton(GEN_ID, Vector2(34, 340.0), TextManager::MNU_LABEL_LAN))
	{
		// nightly: LAN servers show their room list too (classic lobby when they have no team games)
		NetworkSearchState::teamMode = Updater::nightly();
		switchState( new LANSearchState() );
	}
	// nightly: START plays with the saved settings, the cog next to it opens them first
	// (court length, touches, dash, opponent)
	const bool startHit = imgui.doButton(GEN_ID, Vector2(34.0, 380.0), TextManager::MNU_LABEL_START);
	if (Updater::nightly() && imgui.doImageButton(GEN_ID, Vector2(196, 392), Vector2(28, 28), "gfx/zahnrad.bmp", true))
	{
		switchState(new MatchSetupState());
		return;
	}
	if (startHit)
	{
		try
		{
			// with the saved settings and blobs, in the saved mode (the cog: NEXT MATCH, where they are chosen)
			switchState(Updater::nightly() ? MatchSetupState::savedMatch() : new LocalGameState());
		}
		catch (const ScriptException& except)
		{
			FILE* file = fopen("lualog.txt", "wb");
			fprintf(file, "Lua Error: %s\n",
				except.luaerror.c_str());
			fclose(file);
		}
	}

	if (imgui.doButton(GEN_ID, Vector2(34.0, 420.0), TextManager::MNU_LABEL_OPTIONS))
	{
		switchState(new OptionState());
	}

	if (imgui.doButton(GEN_ID, Vector2(34.0, 460.0), TextManager::MNU_LABEL_REPLAY))
	{
		switchState(new ReplaySelectionState());
	}

	if (imgui.doButton(GEN_ID, Vector2(34.0, 500.0), TextManager::MNU_LABEL_CREDITS))
	{
		switchState(new CreditsState());
	}

	if (imgui.doButton(GEN_ID, Vector2(34.0, 540.0), TextManager::MNU_LABEL_EXIT))
	{
		getInputMgr().setEndBlobby();
	}

	// version, and in-game updates from the website
	if (!isBot())
	{
		Updater::startCheck();
		if (Updater::quitRequested())
			getInputMgr().setEndBlobby();
		imgui.doText(GEN_ID, Vector2(788, 584), Updater::versionName(), TF_SMALL_FONT | TF_ALIGN_RIGHT);
		Updater::Status us = Updater::status();
		// test hook (CI): install an offered update right away, once
		if (us == Updater::Status::AVAILABLE && std::getenv("BLOBBY_UPDATE_AUTO") && !std::getenv("BLOBBY_UPDATED"))
			Updater::startUpdate();
		if (us == Updater::Status::AVAILABLE)
		{
			imgui.doText(GEN_ID, Vector2(788, 516), "NEW VERSION " + Updater::message(), TF_SMALL_FONT | TF_ALIGN_RIGHT);
			if (imgui.doButton(GEN_ID, Vector2(788, 536), "UPDATE", TF_ALIGN_RIGHT))
				Updater::startUpdate();
		}
		else if (us == Updater::Status::WORKING || us == Updater::Status::FAILED)
		{
			imgui.doText(GEN_ID, Vector2(788, 560), Updater::message(), TF_SMALL_FONT | TF_ALIGN_RIGHT);
		}
	}
}

const char* MainMenuState::getStateName() const
{
	return "MainMenuState";
}

CreditsState::CreditsState()
{
	mYPosition = 600;
}

void CreditsState::step_impl()
{
	IMGUI& imgui = getIMGUI();
	imgui.doCursor();
	if (Updater::nightly())
	{
		imgui.doMenuBackground(GEN_ID);
		getApp().getAmbience().menu(getApp().getRenderManager().menuStadium());   // heard as it is seen
	}
	else
		imgui.doImage(GEN_ID, Vector2(400.0, 300.0), "background");
	imgui.doOverlay(GEN_ID, Vector2(0.0, 0.0), Vector2(800.0, 600.0));

	const float xPosition = 50;

	imgui.doText(GEN_ID, Vector2(xPosition, mYPosition), TextManager::CRD_PROGRAMMERS);
	imgui.doText(GEN_ID, Vector2(xPosition, mYPosition+30), "Daniel Knobe");
	imgui.doText(GEN_ID, Vector2(xPosition, mYPosition+60), "  (daniel-knobe(at)web.de)", TF_SMALL_FONT);
	imgui.doText(GEN_ID, Vector2(xPosition, mYPosition+85), "Jonathan Sieber");
	imgui.doText(GEN_ID, Vector2(xPosition, mYPosition+115), "  (jonathan_sieber(at)yahoo.de)", TF_SMALL_FONT);
	imgui.doText(GEN_ID, Vector2(xPosition, mYPosition+140), "Sven Rech");
	imgui.doText(GEN_ID, Vector2(xPosition, mYPosition+170), "  (svenrech(at)gmx.de)", TF_SMALL_FONT);
	imgui.doText(GEN_ID, Vector2(xPosition, mYPosition+195), "Erik Schultheis");
	imgui.doText(GEN_ID, Vector2(xPosition, mYPosition+225), "  (erik-schultheis(at)freenet.de)", TF_SMALL_FONT);

	imgui.doText(GEN_ID, Vector2(xPosition, mYPosition+255), TextManager::CRD_GRAPHICS);
	imgui.doText(GEN_ID, Vector2(xPosition, mYPosition+285), "Silvio Mummert");
	imgui.doText(GEN_ID, Vector2(xPosition, mYPosition+315), "  (mummertathome(at)t-online.de)", TF_SMALL_FONT);
	imgui.doText(GEN_ID, Vector2(xPosition, mYPosition+340), "Richard Bertrand");
	imgui.doText(GEN_ID, Vector2(xPosition, mYPosition+370), "  (ricbertrand(at)hotmail.com)", TF_SMALL_FONT);

	imgui.doText(GEN_ID, Vector2(xPosition, mYPosition+415), TextManager::CRD_THX);
	imgui.doText(GEN_ID, Vector2(xPosition, mYPosition+445), "Daniel Skoraszewsky");
	imgui.doText(GEN_ID, Vector2(xPosition, mYPosition+475), "  (skoraszewsky(at)t-online.de)", TF_SMALL_FONT);

	if (mYPosition > 20)
		mYPosition -= 2.5;

	if (imgui.doButton(GEN_ID, Vector2(400.0, 560.0), TextManager::LBL_CANCEL))
	{
		switchState(new MainMenuState());
	}
}

const char* CreditsState::getStateName() const
{
	return "CreditsState";
}

