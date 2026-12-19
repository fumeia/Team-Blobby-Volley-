/*=============================================================================
Blobby Volley 2
Copyright (C) 2023 Daniel Knobe (daniel-knobe@web.de)
Copyright (C) 2023 Erik Schultheis (erik-schultheis@freenet.de)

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

/* includes */
#include <ctime>
#include <cstring>
#include <sstream>
#include <atomic>
#include <thread>
#include <iostream>

#include <SDL.h>

#include "Global.h"
#include "UserConfig.h"
#include "FileSystem.h"
#include "ScriptedInputSource.h"
#include "DuelMatch.h"
#include "replays/ReplayRecorder.h"
#include "FileWrite.h"
#include "MatchSettings.h"
#include "GameLogic.h"
#include "DuelMatchState.h"
#include "state/BotLevels.h"
#include "team/TeamBot.h"
#include "team/TeamMatch.h"

/* implementation */

struct DuelResult {
	std::string LeftPlayer;
	std::string RightPlayer;
	int LeftScore;
	int RightScore;
	int Duration;
};

DuelResult duel(std::string left, std::string right, bool verbose=false);
void present(const DuelResult& result);

// ---------------------------------------------------------------- returns: how strong is each CPU level?
// The same random balls, played over the net from the left at the right side, for the 1 vs 1 scripts and the team bots:
// how many come back over the net (nobody plays them on the left). "easy" are high slow balls, "hard" fast flat ones.

struct Shot { Vector2 pos, vel; };

static std::vector<Shot> shots(float width, bool hard, int n)
{
	std::mt19937 rnd(hard ? 2 : 1);
	auto roll = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rnd); };
	std::vector<Shot> out;
	while ((int)out.size() < n)
	{
		const float net = width / 2, y1 = GROUND_PLANE_HEIGHT_MAX - BALL_RADIUS;
		const Vector2 from(roll(net * 0.3f, net - 60), roll(150, 320));
		const float to = roll(net + 60, width - 40), t = hard ? roll(50, 72) : roll(85, 125);
		const Vector2 vel((to - from.x) / t, (y1 - from.y - 0.5f * BALL_GRAVITATION * t * t) / t);
		// over the net, with room; no faster than a hit can be
		const float tn = (net - from.x) / vel.x;
		const float yn = from.y + vel.y * tn + 0.5f * BALL_GRAVITATION * tn * tn;
		if (yn < NET_SPHERE_POSITION - 45 && vel.length() < 19)
			out.push_back({from, vel});
	}
	return out;
}

static float classicReturns(const std::string& script, int delay, const std::vector<Shot>& balls)
{
	DuelMatch match{false, "default.lua", 100000};
	auto bot = std::make_shared<ScriptedInputSource>("scripts/" + script, RIGHT_PLAYER, delay, &match);
	bot->setWaitTime(0);
	match.setPlayers(PlayerIdentity{}, PlayerIdentity{});
	match.setInputSources(std::make_shared<InputSource>(), bot);
	const float net = MatchSettings::net();
	int back = 0;
	for (const Shot& b : balls)
	{
		// between the balls the game rests for a moment, as between points
		DuelMatchState st = match.getState();
		st.logicState.isGameRunning = false;
		st.logicState.isBallValid = true;
		st.logicState.servingPlayer = LEFT_PLAYER;
		st.logicState.hitCount[0] = st.logicState.hitCount[1] = 0;
		st.worldState.ballPosition = Vector2(net / 2, 200);
		st.worldState.ballVelocity = Vector2(0, 0);
		st.worldState.blobPosition[LEFT_PLAYER] = Vector2(10, GROUND_PLANE_HEIGHT);
		st.worldState.blobPosition[RIGHT_PLAYER] = Vector2(net * 1.5f, GROUND_PLANE_HEIGHT);
		st.worldState.blobVelocity[RIGHT_PLAYER] = Vector2(0, 0);
		match.setState(st);
		match.step();
		st = match.getState();
		st.logicState.isGameRunning = true;
		st.logicState.hitCount[LEFT_PLAYER] = 1;
		st.worldState.ballPosition = b.pos;
		st.worldState.ballVelocity = b.vel;
		match.setState(st);
		const int lost = match.getScore(LEFT_PLAYER);
		bool here = false;
		for (int f = 0; f < 75 * 20 && match.getScore(LEFT_PLAYER) == lost; ++f)
		{
			match.step();
			const float x = match.getBallPosition().x;
			here = here || x > net + 40;
			if (here && x < net - 40) { back++; break; }
		}
	}
	return 100.f * back / balls.size();
}

static float teamReturns(int size, int level, const std::vector<Shot>& balls, float width)
{
	team::Settings set;
	set.width = width;
	set.scoreToWin = 1000000;
	std::vector<int> sides{team::SIDE_LEFT};
	sides.insert(sides.end(), size, team::SIDE_RIGHT);
	team::Match m(sides, set);
	std::vector<team::Bot> bots(sides.size(), team::Bot(level));
	const float net = width / 2;
	int back = 0;
	for (const Shot& b : balls)
	{
		const auto think = [&] {
			team::Input in[team::MAX_SLOTS];
			for (size_t i = 1; i < sides.size(); ++i) in[i] = bots[i].think(m, (int)i);
			m.step(in);
			m.takeEvents();
		};
		team::State s = m.state();
		s.running = false; s.ballValid = true; s.servingSide = team::SIDE_LEFT;
		s.touches[0] = s.touches[1] = 0; s.lastTouch = -1;
		s.ballPos = Vector2(net / 2, 200); s.ballVel = Vector2(0, 0);
		for (int i = 0; i < s.slots; ++i)
		{
			s.blob[i].pos = Vector2(i == 0 ? 10 : m.homeX(i), GROUND_PLANE_HEIGHT);
			s.blob[i].vel = Vector2(0, 0);
			s.blob[i].squish = 0;
		}
		m.setState(s);
		think();
		s = m.state();
		s.running = true; s.touches[0] = 1; s.lastTouch = 0;
		s.ballPos = b.pos; s.ballVel = b.vel;
		m.setState(s);
		const int lost = s.score[0];
		bool here = false;
		for (int f = 0; f < 75 * 20 && m.state().score[0] == lost; ++f)
		{
			think();
			const float x = m.state().ballPos.x;
			here = here || x > net + 40;
			if (here && x < net - 40) { back++; break; }
		}
	}
	return 100.f * back / balls.size();
}

static void returns()
{
	IGameLogic::serveToss = true;
	for (float width : {800.f, 1400.f})
	{
		MatchSettings::setCourtWidth(width);
		const auto easy = shots(width, false, 400), hard = shots(width, true, 400);
		std::printf("court %.0f, balls played back over the net (easy / hard balls):\n", width);
		for (int l = 0; l < botlevel::COUNT; ++l)
		{
			const int d = botlevel::DELAY[l];
			std::printf("  %-8s  1 vs 1 script %3.0f %% / %3.0f %%   team bot alone %3.0f %% / %3.0f %%   team of two %3.0f %% / %3.0f %%\n",
				botlevel::NAME[l], classicReturns("reduced.lua", d, easy), classicReturns("reduced.lua", d, hard),
				teamReturns(1, 4 - l, easy, width), teamReturns(1, 4 - l, hard, width),
				teamReturns(2, 4 - l, easy, width), teamReturns(2, 4 - l, hard, width));
		}
	}
}

int main(int argc, char* argv[])
{
	if (argc == 2 && std::string(argv[1]) == "returns")
	{
		FileSystem filesys(argv[0]);
		filesys.setWriteDir("/tmp");
		filesys.addToSearchPath("data");
		SDL_Init(SDL_INIT_TIMER);
		returns();
		return EXIT_SUCCESS;
	}
	if(argc < 3) {
		std::cerr << "Usage: " << argv[0] << " LEFT RIGHT [COURT_WIDTH] [toss] [dashL] [dashR] [boost]\n"
		          << "       " << argv[0] << " returns (how many balls each CPU level plays back, 1 vs 1 scripts and team bots)\n"
		          << "  COURT_WIDTH: 600 to 1400 (default 800); toss: the nightly serve toss;\n"
		          << "  dashL / dashR: that side's bot may dash sideways (allL / allR: all ways); boost: dash hits are faster;\n"
		          << "  blitzL / blitzR: that bot plays blitz (its smash)\n";
		return EXIT_FAILURE;
	}
	MatchSettings::setDashBoost(false);
	for (int a = 3; a < argc; ++a)
	{
		const std::string arg = argv[a];
		if (arg == "toss") IGameLogic::serveToss = true;
		else if (arg == "dashL") MatchSettings::setDashMode(0, 1);
		else if (arg == "dashR") MatchSettings::setDashMode(1, 1);
		else if (arg == "allL") MatchSettings::setDashMode(0, 2);
		else if (arg == "allR") MatchSettings::setDashMode(1, 2);
		else if (arg == "boost") MatchSettings::setDashBoost(true);
		else if (arg == "blitzR") MatchSettings::setPower(1, team::POWER_BLITZ);
		else if (arg == "blitzL") MatchSettings::setPower(0, team::POWER_BLITZ);
		else MatchSettings::setCourtWidth(std::atof(arg.c_str()));
	}

	std::string left_bot = argv[1];
	std::string right_bot = argv[2];

	FileSystem filesys(argv[0]);
	filesys.setWriteDir("/tmp");
	filesys.addToSearchPath("data");

	SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_JOYSTICK);
	srand(SDL_GetTicks());

	try
	{
		auto result = duel( left_bot, right_bot, true );
		present( result );
	} catch (const boost::exception& ex) {
		// error handling
		std::cerr <<  boost::diagnostic_information(ex);
		exit(EXIT_FAILURE);
	} catch (std::exception& ex) {
		std::cerr << ex.what();
		exit(EXIT_FAILURE);
	}

	return EXIT_SUCCESS;
}


DuelResult duel(std::string left, std::string right, bool verbose) {
	DuelMatch match{false, "default.lua"};
	auto leftInput = std::make_shared<ScriptedInputSource>("scripts/" + left, LEFT_PLAYER, 0, &match);
	auto rightInput = std::make_shared<ScriptedInputSource>("scripts/" + right, RIGHT_PLAYER, 0, &match);
	leftInput->setWaitTime(0);
	rightInput->setWaitTime(0);

	match.setPlayers(PlayerIdentity{}, PlayerIdentity{});
	match.setInputSources(leftInput, rightInput);

	ReplayRecorder recorder;
	recorder.setGameSpeed( 75 );
	recorder.setGameRules( "default.lua" );
	recorder.setPlayerNames(left, right);

	int timer = 0;
	// serves: how many, how many got over the net, how many hung (no touch for 20 s)
	int serves[2] = {0, 0}, over[2] = {0, 0}, stuck[2] = {0, 0}, dashes[2] = {0, 0}, dashHits[2] = {0, 0};
	Vector2 lastBallVel;
	// after a dash hit of a side: did the ball get over, and who won that rally
	int dashOver[2] = {0, 0}, dashWon[2] = {0, 0}, dashLost[2] = {0, 0}, watch = -1, watchFrames = 0;
	bool watchOver = false;
	// blitz smashes: used (flat or down, steeply up) and wasted
	int smashFlat[2] = {0, 0}, smashUp[2] = {0, 0}, smashWasted[2] = {0, 0};
	// combos: a dash touch, then another one by the same side before the ball crossed (a set, then the dash hit)
	int combos[2] = {0, 0}, lastTouch[2] = {-100, -100};
	bool dashSet[2] = {false, false};
	int lastScore[2] = {0, 0};
	bool wasRunning = false, crossed = false;
	int waiting = 0;
	PlayerSide server = NO_PLAYER;

	while (match.winningPlayer() == NO_PLAYER)
	{
		++timer;
		recorder.record(match.getState());
		match.step();
		{
			const PhysicState& w = match.getState().worldState;
			for (int s = 0; s < 2; ++s)
				dashes[s] += w.blobDash[s].age == 0;
			// a hit by a blob during or just after its dash (a touch: the ball's speed changed beyond gravity, near the blob)
			const Vector2 bv = w.ballVelocity;
			if (std::fabs(bv.x - lastBallVel.x) > 0.5f || std::fabs(bv.y - lastBallVel.y - BALL_GRAVITATION) > 0.5f)
				for (int s = 0; s < 2; ++s)
				{
					if ((w.ballPosition - w.blobPosition[s]).length() < 110 && timer - lastTouch[s] > 12)
					{
						lastTouch[s] = timer;
						const bool dashed = team::dashHit(w.blobDash[s]);
						if (dashed && dashSet[s]) combos[s]++;
						dashSet[s] = dashed;
					}
					if ((w.ballPosition - w.blobPosition[s]).length() < 110 && team::dashHit(w.blobDash[s]))
					{
						dashHits[s]++;
						if (watch != s) { watch = s; watchOver = false; watchFrames = 0; }
					}
				}
			for (int s = 0; s < 2; ++s)
				if (w.blobPower[s].recharge == team::SMASH_COOLDOWN)
				{
					const float len = bv.length();
					if (len < 17.f) smashWasted[s]++;
					else if (bv.y < -0.35f * len) smashUp[s]++;
					else smashFlat[s]++;
				}
			lastBallVel = bv;
			for (int s = 0; s < 2; ++s)
				if ((s == 0) != (w.ballPosition.x < MatchSettings::net()))
					dashSet[s] = false;
			if (watch >= 0)
			{
				const bool across = watch == 0 ? w.ballPosition.x > MatchSettings::net() : w.ballPosition.x < MatchSettings::net();
				if (!watchOver && across && ++watchFrames < 75) { watchOver = true; dashOver[watch]++; }
				const int sc[2] = {match.getScore(LEFT_PLAYER), match.getScore(RIGHT_PLAYER)};
				for (int t = 0; t < 2; ++t)
					if (sc[t] != lastScore[t])
					{
						(t == watch ? dashWon : dashLost)[watch]++;
						watch = -1;
						break;
					}
			}
			lastScore[0] = match.getScore(LEFT_PLAYER);
			lastScore[1] = match.getScore(RIGHT_PLAYER);
		}
		{
			const auto st = match.getState().logicState;
			const float bx = match.getBallPosition().x;
			if (!st.isGameRunning)
			{
				if (wasRunning || server == NO_PLAYER)
				{
					server = st.servingPlayer != NO_PLAYER ? st.servingPlayer :
						bx < MatchSettings::net() ? LEFT_PLAYER : RIGHT_PLAYER;
					waiting = 0;
					crossed = false;
				}
				if (++waiting == 75 * 20 && server != NO_PLAYER)
				{
					stuck[server]++;
					std::cout << "serve of " << (server == LEFT_PLAYER ? "left" : "right") << " hangs at "
					          << match.getScore(LEFT_PLAYER) << " - " << match.getScore(RIGHT_PLAYER) << "\n";
					break;
				}
			}
			else
			{
				if (!wasRunning && server != NO_PLAYER)
					serves[server]++;
				if (server != NO_PLAYER && !crossed && (server == LEFT_PLAYER ? bx > MatchSettings::net() : bx < MatchSettings::net()))
				{
					crossed = true;
					over[server]++;
				}
			}
			wasRunning = st.isGameRunning;
		}
		if(verbose && timer % 10000 == 0) {
			std::cout << timer / 1000 << "k steps: ";
			std::cout << match.getScore(LEFT_PLAYER) << " - " << match.getScore(RIGHT_PLAYER) << "\n";
		}

		// stop at 12 hours
		if(timer > 75 * 60 * 60 * 12) {
			break;
		}
	}

	if (verbose)
		for (int s = 0; s < 2; ++s)
			std::cout << (s == 0 ? "left" : "right") << " serves: " << serves[s] << ", over the net: " << over[s]
			          << ", hung: " << stuck[s] << ", dashes: " << dashes[s] << ", dash hits: " << dashHits[s] << " (over " << dashOver[s] << ", rally won "
			          << dashWon[s] << ", lost " << dashLost[s] << "), smashes flat " << smashFlat[s] << ", up "
			          << smashUp[s] << ", wasted " << smashWasted[s] << ", combos " << combos[s] << "\n";

	recorder.record( match.getState() );
	recorder.finalize( match.getScore(LEFT_PLAYER), match.getScore(RIGHT_PLAYER) );

	FileWrite save_target{"bot-fight.bvr"};
	recorder.save(save_target);

	return {std::move(left), std::move(right), match.getScore(LEFT_PLAYER), match.getScore(RIGHT_PLAYER), timer / 75};
}

void present(const DuelResult& result) {
	std::cout << result.LeftPlayer << " vs " << result.RightPlayer << ": "
	          << result.LeftScore << " - " << result.RightScore << " in "
			  << result.Duration << " seconds of game time\n";
}