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

/* includes */
#include "MatchSettings.h"
#include <algorithm>
#include <iostream>

#include <utility>

#include "raknet/RakClient.h"
#include "raknet/PacketEnumerations.h"

#include "NetworkState.h"
#include "Updater.h"
#include "GameLogic.h"
#include "replays/ReplayRecorder.h"
#include "DuelMatch.h"
#include "IMGUI.h"
#include "SoundManager.h"
#include "LocalInputSource.h"
#include "ScriptedInputSource.h"
#include "BotMode.h"
#include "InputDevice.h"
#include "UserConfig.h"
#include "FileExceptions.h"
#include "GenericIO.h"
#include "FileRead.h"
#include "FileWrite.h"
#include "SpeedController.h"
#include <cmath>
#include "LobbyStates.h"
#include <cstdlib>
#include <algorithm>
#include <iostream>

// global variable to save the lag
int CURRENT_NETWORK_LAG = -1;


/* implementation */
NetworkGameState::NetworkGameState( std::shared_ptr<RakClient> client, int rule_checksum, int score_to_win)
	: GameState((MatchSettings::reset(), new DuelMatch(true, DEFAULT_RULES_FILE, score_to_win)))
	, mNetworkState(WAITING_FOR_OPPONENT)
	, mWaitingForReplay(false)
	, mClient(std::move(client))
	, mWinningPlayer(NO_PLAYER)
	, mSelectedChatmessage(0)
	, mChatCursorPosition(0)
	, mRulesChecksum(rule_checksum)
{
	IGameLogic::serveToss = false;   // classic online: the server's rules
}

void NetworkGameState::init()
{
	std::shared_ptr<IUserConfigReader> config = IUserConfigReader::createUserConfigReader("config.xml");
	mOwnSide = (PlayerSide)config->getInteger("network_side");
	mUseRemoteColor = config->getBool("use_remote_color");
	mPredict = config->getBool("network_prediction", true) && std::getenv("BLOBBY_NO_PREDICT") == nullptr;
	if (isBot())
		mLocalInput.reset(new ScriptedInputSource("scripts/" + botScript(), mOwnSide, botStrength(), mMatch.get()));
	else
		mLocalInput.reset(new LocalInputSource(getInputMgr().beginGame(mOwnSide)));

	// game is not started until two players are connected
	mMatch->pause();

	// load/init players

	if(mOwnSide == LEFT_PLAYER)
	{
		PlayerIdentity localplayer = config->loadPlayerIdentity(LEFT_PLAYER, true);
		PlayerIdentity remoteplayer = config->loadPlayerIdentity(RIGHT_PLAYER, true);
		mLocalPlayer = &mMatch->getPlayer( LEFT_PLAYER );
		mRemotePlayer = &mMatch->getPlayer( RIGHT_PLAYER );
		mMatch->setPlayers( localplayer, remoteplayer );
	}
	else
	{
		PlayerIdentity localplayer = config->loadPlayerIdentity(RIGHT_PLAYER, true);
		PlayerIdentity remoteplayer = config->loadPlayerIdentity(LEFT_PLAYER, true);
		mLocalPlayer = &mMatch->getPlayer( RIGHT_PLAYER );
		mRemotePlayer = &mMatch->getPlayer( LEFT_PLAYER );
		mMatch->setPlayers( remoteplayer, localplayer );
	}

	mRemotePlayer->setName("");

	// check the rules
	int ourChecksum = 0;
	if (mRulesChecksum != 0)
	{
		try
		{
			FileRead rulesFile(TEMP_RULES_NAME);
			ourChecksum = rulesFile.calcChecksum(0);
			rulesFile.close();
		}
		catch( FileLoadException& ex )
		{
			// file doesn't exist - nothing to do here
		}
	}

	RakNet::BitStream stream2;
	stream2.Write((unsigned char)ID_RULES);
	stream2.Write(bool(mRulesChecksum != 0 && mRulesChecksum != ourChecksum));
	mClient->Send(&stream2, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
}

NetworkGameState::~NetworkGameState()
{
	CURRENT_NETWORK_LAG = -1;
	mClient->Disconnect(50);
}

void NetworkGameState::predictionStep(const PlayerInputAbs& input, unsigned now)
{
	if (mHaveServerState)
	{
		mHaveServerState = false;
		Vector2 oldBlob = mMatch->getBlobPosition(mOwnSide);
		Vector2 oldBall = mMatch->getBallPosition();
		Vector2 oldPos[3] = { mMatch->getBlobPosition(LEFT_PLAYER), mMatch->getBlobPosition(RIGHT_PLAYER), oldBall };

		// sounds and hits the server sent this frame must survive the replay steps below
		std::vector<MatchEvent> pending = mMatch->takeEvents();
		mMatch->setState( mServerState );
		// drop what the server has applied already, replay the rest
		while (!mSentInputs.empty() && (int)(mSentInputs.front().time - mServerAck) <= 0)
			mSentInputs.pop_front();
		for (const auto& sent : mSentInputs)
		{
			mMatch->setPlayerInput(mOwnSide, sent.input);
			mMatch->step();
		}
		for (const auto& e : pending)
			mMatch->trigger(e);

		Vector2 newPos[3] = { mMatch->getBlobPosition(LEFT_PLAYER), mMatch->getBlobPosition(RIGHT_PLAYER), mMatch->getBallPosition() };
		for (int i = 0; i < 3; i++)
		{
			mDrawOffset[i] = mDrawOffset[i] + (oldPos[i] - newPos[i]);
			// big jumps are real events (new serve, side change): show them at once
			if (mDrawOffset[i].length() > (i == 2 ? 200 : 80))
				mDrawOffset[i] = Vector2();
		}

		float db = (mMatch->getBlobPosition(mOwnSide) - oldBlob).length();
		float dl = (mMatch->getBallPosition() - oldBall).length();
		mCorrBlobSum += db; mCorrBallSum += dl; mCorrCount++;
		mCorrBlobMax = std::max(mCorrBlobMax, db);
		mCorrBallMax = std::max(mCorrBallMax, dl);
	}

	mMatch->setPlayerInput(mOwnSide, input);
	mSentInputs.push_back({now, input});
	// never replay more than ~1 s (server gone quiet, paused, ...)
	while (mSentInputs.size() > 75)
		mSentInputs.pop_front();

	static Uint32 lastLog = 0;
	if (SDL_GetTicks() - lastLog > 10000 && mCorrCount > 0)
	{
		lastLog = SDL_GetTicks();
		std::cout << "predict: " << mSentInputs.size() << " frames ahead, correction blob avg "
		          << mCorrBlobSum / mCorrCount << " max " << mCorrBlobMax
		          << ", ball avg " << mCorrBallSum / mCorrCount << " max " << mCorrBallMax << std::endl;
		mCorrBlobSum = mCorrBlobMax = mCorrBallSum = mCorrBallMax = 0;
		mCorrCount = 0;
	}
}

void NetworkGameState::addSnap(const DuelMatchState& s)
{
	const double now = SDL_GetTicks();
	const double step = 1000.0 / std::max(1.f, SpeedController::getMainInstance()->getGameSpeed());
	// the server sends one state per step: give each the next tick of an even clock that slowly follows the arrivals
	double t = mSnapClock < 0 ? now : mSnapClock + step;
	if (std::abs(now - t) > 300)
	{
		t = now;	// first packet, pause, or a long stall: start over
		mSnaps.clear();
	}
	t += 0.04 * (now - t);
	if (!mSnaps.empty() && t <= mSnaps.back().t)
		t = mSnaps.back().t + 0.1;
	mSnapClock = t;
	mJitter += 0.03 * (std::abs(now - t) - mJitter);
	double target = std::min(160.0, std::max(20.0, step * 1.5 + 2.5 * mJitter));
	mPlayDelay += 0.02 * (target - mPlayDelay);

	PlayerSide other = mOwnSide == LEFT_PLAYER ? RIGHT_PLAYER : LEFT_PLAYER;
	mSnaps.push_back({t, s.worldState.blobPosition[other], s.worldState.ballPosition});
	while (mSnaps.size() > 120)
		mSnaps.pop_front();
	if (!mHaveLast)
	{
		mRemoteDisp = mSnaps.back().blob;
		mServerBall = mSnaps.back().ball;
	}
	mHaveLast = true;
}

void NetworkGameState::playSnaps()
{
	if (mSnaps.empty())
		return;
	const double r = SDL_GetTicks() - mPlayDelay;
	if (r <= mSnaps.front().t)
	{
		mRemoteDisp = mSnaps.front().blob;
		mServerBall = mSnaps.front().ball;
		return;
	}
	for (size_t i = 0; i + 1 < mSnaps.size(); i++)
	{
		const Snap& a = mSnaps[i];
		const Snap& b = mSnaps[i + 1];
		if (r >= b.t)
			continue;
		float f = float((r - a.t) / (b.t - a.t));
		// a reset (new serve) is a jump, not a movement
		mRemoteDisp = (b.blob - a.blob).length() > 60 ? (f < 0.5f ? a.blob : b.blob) : a.blob + (b.blob - a.blob).scale(f);
		mServerBall = (b.ball - a.ball).length() > 60 ? (f < 0.5f ? a.ball : b.ball) : a.ball + (b.ball - a.ball).scale(f);
		return;
	}
	// ran out (packets late): hold the newest
	mRemoteDisp = mSnaps.back().blob;
	mServerBall = mSnaps.back().ball;
}

DuelMatchState NetworkGameState::displayState() const
{
	DuelMatchState state = mMatch->getState();
	state.worldState.blobPosition[LEFT_PLAYER] = state.worldState.blobPosition[LEFT_PLAYER] + mDrawOffset[0];
	state.worldState.blobPosition[RIGHT_PLAYER] = state.worldState.blobPosition[RIGHT_PLAYER] + mDrawOffset[1];
	state.worldState.ballPosition = state.worldState.ballPosition + mDrawOffset[2];
	if (mPredict && mHaveLast && mNetworkState == PLAYING)
	{
		// only our own blob is predicted. The opponent is drawn where the server last saw it: guessing their
		// next moves from their last key makes the blob twitch left and right whenever they change direction.
		PlayerSide other = mOwnSide == LEFT_PLAYER ? RIGHT_PLAYER : LEFT_PLAYER;
		state.worldState.blobPosition[other] = mRemoteDisp;
		// the ball follows our prediction on our side and the server on theirs, so it meets each blob where that blob is drawn
		Vector2 pred = state.worldState.ballPosition, srv = mServerBall;
		auto ownness = [&](const Vector2& p) {
			float o = (mOwnSide == LEFT_PLAYER ? 400.f - p.x : p.x - 400.f) / 220.f + 0.5f;
			return std::max(0.f, std::min(1.f, o));
		};
		// an incoming ball switches to the prediction only once the server's ball has crossed too: by then the
		// opponent's hit is known and the prediction is right; an outgoing ball leaves the prediction as soon as it crosses
		float own = std::min(ownness(pred), ownness(srv));
		state.worldState.ballPosition = srv + (pred - srv).scale(own);
	}
	return state;
}

void NetworkGameState::step_impl()
{
	IMGUI& imgui = getIMGUI();

	packet_ptr packet;
	while (nullptr != (packet = mClient->Receive()))
	{
		switch(packet->data[0])
		{
			case ID_GAME_UPDATE:
			{
				RakNet::BitStream stream(packet->data, packet->length, false);
				stream.IgnoreBytes(1);	//ID_GAME_UPDATE
				unsigned timeBack;
				stream.Read(timeBack);
				CURRENT_NETWORK_LAG = SDL_GetTicks() - timeBack;
				DuelMatchState ms;
				/// \todo this is a performance nightmare: we create a new reader for every packet!
				///			there should be a better way to do that
				std::shared_ptr<GenericIn> in = createGenericReader(&stream);
				in->generic<DuelMatchState> (ms);
				// inject network data into game; while playing with prediction the
				// state is applied in predictionStep, together with our unconfirmed inputs
				if (mPredict && mNetworkState == PLAYING)
				{
					mServerState = ms;
					mServerAck = timeBack;
					mHaveServerState = true;
					mLastServer = ms;
					addSnap(ms);
				}
				else
				{
					mMatch->setState( ms );
				}
				break;
			}

			case ID_GAME_EVENTS:
			{
				RakNet::BitStream stream(packet->data, packet->length, false);
				stream.IgnoreBytes(1);	//ID_GAME_EVENTS
				//printf("Physic packet received. Time: %d\n", ival);
				// read events
				char event = 0;
				for(stream.Read(event); event != 0; stream.Read(event))
				{
					char side;
					float intensity = -1;
					stream.Read(side);
					if( event == MatchEvent::BALL_HIT_BLOB )
						stream.Read(intensity);
					MatchEvent me{ MatchEvent::EventType(event), (PlayerSide)side, intensity };
					mMatch->trigger( me );
				}
				break;
			}
			case ID_WIN_NOTIFICATION:
			{
				RakNet::BitStream stream(packet->data, packet->length, false);
				stream.IgnoreBytes(1);	//ID_WIN_NOTIFICATION
				stream.Read((int&)mWinningPlayer);

				// last point must not be added anymore, because
				// the score is also simulated local, so it is already
				// right. under strange circumstances this need not
				// be true, but then the score is set to the correy value
				// by ID_BALL_RESET

				mNetworkState = PLAYER_WON;
				break;
			}
			case ID_OPPONENT_DISCONNECTED:
			{
				// In this state, a leaving opponent would not be very surprising
				if (mNetworkState != PLAYER_WON)
					mNetworkState = OPPONENT_DISCONNECTED;
				break;
			}
			case ID_PAUSE:
				if (mNetworkState == PLAYING)
				{
					mNetworkState = PAUSING;
					mMatch->pause();
				}
				break;
			case ID_UNPAUSE:
				if (mNetworkState == PAUSING)
				{
					SDL_StopTextInput();
					mNetworkState = PLAYING;
					mMatch->unpause();
				}
				break;
			case ID_GAME_READY:
			{
				char charName[16];
				RakNet::BitStream stream(packet->data, packet->length, false);

				stream.IgnoreBytes(1);	// ignore ID_GAME_READY

				// read gamespeed
				int speed;
				stream.Read(speed);
				SpeedController::getMainInstance()->setGameSpeed(speed);

				// read playername
				stream.Read(charName, sizeof(charName));

				// ensures that charName is null terminated
				charName[sizeof(charName)-1] = '\0';

				// read colors
				int temp;
				stream.Read(temp);
				auto ncolor = Color(temp);

				mRemotePlayer->setName(charName);

				setDefaultReplayName(mLocalPlayer->getName(), mRemotePlayer->getName());

				// check whether to use remote player color
				if(mUseRemoteColor)
				{
					mRemotePlayer->setStaticColor(ncolor);
				}

				mNetworkState = PLAYING;
				// start game
				mMatch->unpause();

				// game ready whistle
				playSound(SoundManager::WHISTLE, ROUND_START_SOUND_VOLUME);
				break;
			}
			case ID_RULES_CHECKSUM:
			{
				assert(0);
				break;
			}
			case ID_RULES:
			{
				RakNet::BitStream stream(packet->data, packet->length, false);

				stream.IgnoreBytes(1);	// ignore ID_RULES

				int rulesLength;
				stream.Read(rulesLength);
				if (rulesLength)
				{
					std::vector<char> rulesString(rulesLength + 1, '\0');
					stream.Read(rulesString.data(), rulesLength);
					FileWrite rulesFile("rules/"+TEMP_RULES_NAME);
					rulesFile.write(rulesString.data(), rulesLength);
					rulesFile.close();
					mMatch->setRules(TEMP_RULES_NAME);
				}
				else
				{
					// either old server, or we have to use fallback ruleset
					mMatch->setRules( FALLBACK_RULES_NAME );
				}

				break;
			}
			// status messages we don't care about
			case ID_REMOTE_DISCONNECTION_NOTIFICATION:
			case ID_REMOTE_CONNECTION_LOST:
			case ID_SERVER_STATUS:
			case ID_REMOTE_NEW_INCOMING_CONNECTION:
			case ID_REMOTE_EXISTING_CONNECTION:
				break;
			case ID_DISCONNECTION_NOTIFICATION:
			case ID_CONNECTION_LOST:
				if (mNetworkState != PLAYER_WON)
					mNetworkState = DISCONNECTED;
				break;
			case ID_NO_FREE_INCOMING_CONNECTIONS:
				mNetworkState = SERVER_FULL;
				break;
			case ID_CHAT_MESSAGE:
			{
				RakNet::BitStream stream(packet->data, packet->length, false);
				stream.IgnoreBytes(1);	// ID_CHAT_MESSAGE
				// Insert Message in the log and focus the last element
				char message[31];
				stream.Read(message, sizeof(message));
				message[30] = '\0';

				// Insert Message in the log and focus the last element
				mChatlog.push_back((std::string) message);
				mChatOrigin.push_back(false);
				mSelectedChatmessage = mChatlog.size() - 1;
				playSound(SoundManager::CHAT, ROUND_START_SOUND_VOLUME);
				break;
			}
			case ID_REPLAY:
			{
				/// \todo we should take more action if server sends replay
				///		even if not requested!
				if(!mWaitingForReplay)
					break;

				RakNet::BitStream stream(packet->data, packet->length, false);
				stream.IgnoreBytes(1);	// ID_REPLAY

				// read stream into a dummy replay recorder
				std::shared_ptr<GenericIn> reader = createGenericReader( &stream );
				ReplayRecorder dummyRec;
				dummyRec.receive( *reader );
				// and save that
				saveReplay(dummyRec);

				// mWaitingForReplay will be set to false even if replay could not be saved because
				// the server won't send it again.
				mWaitingForReplay = false;

				break;
			}

			// we never do anything that should cause such a packet to be received!
			case ID_CONNECTION_REQUEST_ACCEPTED:
			case ID_CONNECTION_ATTEMPT_FAILED:
				assert( 0 );
				break;

			case ID_BLOBBY_SERVER_PRESENT:
			{
				// this should only be called if we use the stay on server option
				RakNet::BitStream stream(packet->data, packet->length, false);
				stream.IgnoreBytes(1);	//ID_BLOBBY_SERVER_PRESENT
				ServerInfo info(stream,	mClient->PlayerIDToDottedIP(packet->playerId), packet->playerId.port);

				if (packet->length == ServerInfo::BLOBBY_SERVER_PRESENT_PACKET_SIZE )
				{
					switchState(new LobbyState(info, PreviousState::MAIN));
				}
				break;
			}
			default:
				printf("Received unknown Packet %d\n", packet->data[0]);
				std::cout<<packet->data<<"\n";
				break;
		}
	}

	// does this generate any problems if we pause at the exact moment an event is set ( i.e. the ball hit sound
	// could be played in a loop)?
	// nightly: the match is won, its finale in place of the court (the prompts over it)
	const bool finale = mNetworkState == PLAYER_WON && Updater::nightly() && !isBot();
	if (finale)
	{
		mMatch->updateEvents(); // so the last whistle will be sounded
		const bool prompt = mSaveReplay || mWaitingForReplay || !mErrorMessage.empty();
		const bool cpu[2] = {false, false};
		const int r = stepFinale(mWinningPlayer, mOwnSide, cpu,
			prompt ? std::vector<std::string>() : std::vector<std::string>{"OK", "SAVE REPLAY"}, !prompt && is_exiting());
		if (r == 0)
		{
			switchState(new MainMenuState());
			return;
		}
		if (r == 1)
		{
			mSaveReplay = true;
			imgui.resetSelection();
		}
		if (!prompt)
			return;
	}
	else
	{
		presentGame();
		presentGameUI();
	}

	if (finale && is_exiting() && mWaitingForReplay)
	{
		mWaitingForReplay = false;
		imgui.resetSelection();
	}
	else if (is_exiting() && mNetworkState != PLAYING && !finale)
	{
		if(mNetworkState == PAUSING)
		{
			// end pause
			RakNet::BitStream stream;
			stream.Write((unsigned char)ID_UNPAUSE);
			mClient->Send(&stream, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
		}
		else
		{
			switchState(new MainMenuState);
		}
	}
	else if (is_exiting() && mSaveReplay)
	{
		mSaveReplay = false;
		getIMGUI().resetSelection();
	}
	else if (!mErrorMessage.empty())
	{
		displayErrorMessageBox();
	}
	else if (mSaveReplay)
	{
		if ( displaySaveReplayPrompt() )
		{

			// request replay from server
			RakNet::BitStream stream;
			stream.Write((unsigned char)ID_REPLAY);
			mClient->Send(&stream, LOW_PRIORITY, RELIABLE_ORDERED, 0);

			mSaveReplay = false;
			mWaitingForReplay = true;
		}
	}
	else if (mWaitingForReplay)
	{
		imgui.doOverlay(GEN_ID, Vector2(150, 200), Vector2(650, 400));
		imgui.doText(GEN_ID, Vector2(190, 220), TextManager::RP_WAIT_REPLAY);
		if (imgui.doButton(GEN_ID, Vector2(440, 330), TextManager::LBL_CANCEL))
		{
			mSaveReplay = false;
			mWaitingForReplay = false;
			imgui.resetSelection();
		}
		imgui.doCursor();
	}
	else if (isBot() && (mNetworkState == PLAYER_WON || mNetworkState == OPPONENT_DISCONNECTED ||
	                     mNetworkState == DISCONNECTED || mNetworkState == SERVER_FULL) && (std::cout << "bot: match over (state " << int(mNetworkState) << "), back to lobby" << std::endl))
	{
		switchState(new MainMenuState);
	}
	else if (false && (mNetworkState == PLAYER_WON || mNetworkState == OPPONENT_DISCONNECTED ||
	                     mNetworkState == DISCONNECTED || mNetworkState == SERVER_FULL))
	{
		// bot: straight back to the lobby for the next player
		switchState(new MainMenuState);
	}
	else switch (mNetworkState)
	{
		case WAITING_FOR_OPPONENT:
		{
			imgui.doOverlay(GEN_ID, Vector2(100.0, 210.0),
					Vector2(700.0, 310.0));
			imgui.doText(GEN_ID, Vector2(150.0, 250.0),
					TextManager::GAME_WAITING);
			break;
		}
		case OPPONENT_DISCONNECTED:
		{
			imgui.doCursor();

			displayQueryPrompt(200,
				TextManager::GAME_OPP_LEFT,
				std::make_tuple(TextManager::LBL_OK, [&](){ switchState(new MainMenuState); }),
				std::make_tuple(TextManager::RP_SAVE, [&](){ mSaveReplay = true; imgui.resetSelection(); }),
				std::make_tuple(TextManager::NET_STAY_ON_SERVER, [&](){
					// Send a blobby server connection request
					RakNet::BitStream stream;
					stream.Write((unsigned char)ID_BLOBBY_SERVER_PRESENT);
					stream.Write(BLOBBY_VERSION_MAJOR);
					stream.Write(BLOBBY_VERSION_MINOR);
					mClient->Send(&stream, LOW_PRIORITY, RELIABLE_ORDERED, 0);
				 }));
			break;
		}
		case DISCONNECTED:
		{
			imgui.doCursor();
			imgui.doOverlay(GEN_ID, Vector2(100.0, 210.0),
					Vector2(700.0, 370.0));
			imgui.doText(GEN_ID, Vector2(120.0, 250.0),
					TextManager::NET_DISCONNECT);
			if (imgui.doButton(GEN_ID, Vector2(230.0, 320.0),
					TextManager::LBL_OK))
			{
				switchState(new MainMenuState);
			}
			if (imgui.doButton(GEN_ID, Vector2(350.0, 320.0), TextManager::RP_SAVE))
			{
				mSaveReplay = true;
				imgui.resetSelection();
			}
			break;
		}
		case SERVER_FULL:
		{
			imgui.doCursor();
			imgui.doOverlay(GEN_ID, Vector2(100.0, 210.0),Vector2(700.0, 370.0));
			imgui.doText(GEN_ID, Vector2(200.0, 250.0),	TextManager::NET_SERVER_FULL);
			if (imgui.doButton(GEN_ID, Vector2(350.0, 300.0), TextManager::LBL_OK))
			{
				switchState(new MainMenuState);
			}
			break;
		}
		case PLAYING:
		{
			if (isBot())
			{
				// frames until we see the effect of our input: a full round trip at 75 fps, plus server/client ticks.
				// with prediction the match already shows that future state, so no extra compensation
				int lag = mPredict ? 0 : 2 + int(mClient->GetLastPing() / (1000.0 / 75.0) + 0.5);
				static_cast<ScriptedInputSource*>(mLocalInput.get())->setLagFrames(lag);
			}
			mLocalInput->updateInput();
			PlayerInputAbs input = mLocalInput->getRealInput();
			// strictly increasing stamp: the server echoes the newest one it applied
			unsigned now = SDL_GetTicks();
			if ((int)(now - mLastSentTime) <= 0)
				now = mLastSentTime + 1;
			mLastSentTime = now;

			if (mPredict)
				predictionStep(input, now);
			mMatch->step();
			// own-blob corrections are small (a key press applied a frame early or late on the server): fade them gently
			mDrawOffset[0] = mDrawOffset[0].scale(0.86f);
			mDrawOffset[1] = mDrawOffset[1].scale(0.86f);
			mDrawOffset[2] = mDrawOffset[2].scale(0.8f);
			if (mPredict)
			{
				playSnaps();
				static const bool trace = std::getenv("BLOBBY_TRACE") != nullptr;
				if (trace && mHaveLast)
				{
					PlayerSide other = mOwnSide == LEFT_PLAYER ? RIGHT_PLAYER : LEFT_PLAYER;
					DuelMatchState d = displayState();
					std::cout << "trace " << SDL_GetTicks() << " opp " << mLastServer.worldState.blobPosition[other].x
					          << " drawn " << mRemoteDisp.x << " pred " << mMatch->getBlobPosition(other).x
					          << " ball " << d.worldState.ballPosition.x << " " << d.worldState.ballPosition.y
					          << " me " << d.worldState.blobPosition[mOwnSide].x << " delay " << int(mPlayDelay) << std::endl;
				}
			}
			// on-screen pause, for touch screens and anyone who does not know about Esc / Back
			if (!isBot() && imgui.doPauseButton(GEN_ID))
			{
				RakNet::BitStream ps;
				ps.Write((unsigned char)ID_PAUSE);
				mClient->Send(&ps, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
			}
			if (isBot())
			{
				static Uint32 lastLog = 0;
				if (SDL_GetTicks() - lastLog > 10000)
				{
					lastLog = SDL_GetTicks();
					Vector2 b = mMatch->getBallPosition();
					std::cout << "bot: score " << mMatch->getScore(LEFT_PLAYER) << ":" << mMatch->getScore(RIGHT_PLAYER)
					          << " ball " << int(b.x) << "," << int(b.y)
					          << " me " << int(mMatch->getBlobPosition(mOwnSide).x)
					          << " ping " << mClient->GetLastPing() << "ms" << std::endl;
				}
			}

			if (is_exiting())
			{
				RakNet::BitStream stream;
				stream.Write((unsigned char)ID_PAUSE);
				mClient->Send(&stream, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
			}
			RakNet::BitStream stream;
			stream.Write((unsigned char)ID_INPUT_UPDATE);
			stream.Write( now );
			input.writeTo(stream);
			mClient->Send(&stream, HIGH_PRIORITY, UNRELIABLE_SEQUENCED, 0);
			break;
		}
		case PLAYER_WON:
		{
			mMatch->updateEvents(); // so the last whistle will be sounded
			displayWinningPlayerScreen(mWinningPlayer);
			if (imgui.doButton(GEN_ID, Vector2(290, 360), TextManager::LBL_OK))
			{
				switchState(new MainMenuState());
			}
			if (imgui.doButton(GEN_ID, Vector2(380, 360), TextManager::RP_SAVE))
			{
				mSaveReplay = true;
				imgui.resetSelection();
			}
			break;
		}
		case PAUSING:
		{
			// Query
			displayQueryPrompt(20,
				TextManager::GAME_PAUSED,
				std::make_tuple(TextManager::LBL_CONTINUE, [&](){
					RakNet::BitStream stream;
					stream.Write((unsigned char)ID_UNPAUSE);
					mClient->Send(&stream, HIGH_PRIORITY, RELIABLE_ORDERED, 0);
				}),
				std::make_tuple(TextManager::GAME_QUIT,    [&](){ switchState(new MainMenuState); }),
				std::make_tuple(TextManager::RP_SAVE, [&](){ mSaveReplay = true; imgui.resetSelection(); }));

			// Chat
			imgui.doChatbox(GEN_ID, Vector2(10, 240), Vector2(790, 500), mChatlog, mSelectedChatmessage, mChatOrigin);
			if (imgui.doEditbox(GEN_ID, Vector2(30, 510), 30, mChattext, mChatCursorPosition, 0, true))
			{

				// GUI-Hack, so that we can send messages
				if ((getInputMgr().getLastActionKey() == "Return") && (!mChattext.empty()))
				{
					RakNet::BitStream stream;
					char message[31];

					strncpy(message, mChattext.c_str(), sizeof(message));
					stream.Write((unsigned char)ID_CHAT_MESSAGE);
					stream.Write(message, sizeof(message));
					mClient->Send(&stream, LOW_PRIORITY, RELIABLE_ORDERED, 0);
					mChatlog.push_back(mChattext);
					mChatOrigin.push_back(true);
					mSelectedChatmessage = mChatlog.size() - 1;
					mChattext = "";
					mChatCursorPosition = 0;
					playSound(SoundManager::CHAT, ROUND_START_SOUND_VOLUME);
				}
			}
			imgui.doCursor();
		}
	}
}

const char* NetworkGameState::getStateName() const
{
	return "NetworkGameState";
}

// definition of syslog for client hosted games
void syslog(int pri, const char* format, ...)
{
	// do nothing?
}

// debug counters
int SWLS_PacketCount;
int SWLS_Connections;
int SWLS_Games;
int SWLS_GameSteps;
int SWLS_ServerEntered;
