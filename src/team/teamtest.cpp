#include <cmath>
/*
 team-test: checks the team rules on the engine, then (with a server address)
 connects 3 or 4 headless bot clients to a server and plays team games.

   team-test                         engine checks + a simulated 2v2 and 2v1 match
   team-test HOST PORT 2v2|2v1 [SEC] network game against a running blobby-server
*/
#include <cstdio>
#include <functional>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <thread>
#include <memory>
#include <map>
#include <tuple>
#include <vector>
#include <string>

#include "TeamMatch.h"
#include "TeamProtocol.h"
#include "GameConstants.h"
#include "TeamBot.h"
#include "BotDash.h"
#include "TeamClient.h"
#include "raknet/RakClient.h"
#include "raknet/PacketEnumerations.h"

using namespace team;

static int failures = 0;
#define CHECK(c, msg) do { if (!(c)) { std::printf("FAIL: %s\n", msg); failures++; } else std::printf("ok:   %s\n", msg); } while (0)

// simple bot: stand under the ball when it is on our side, jump when it comes low.
// in a team the blob that is nearer to the ball goes, the other one waits at home
static Input bot(const State& s, int slot, const Match* m, const std::vector<int>& sides)
{
	Input in;
	const Blob& me = s.blob[slot];
	bool left = me.side == SIDE_LEFT;
	bool ballMine = left ? s.ballPos.x < NET_POSITION_X : s.ballPos.x > NET_POSITION_X;
	// predicted landing x (rough)
	float target = left ? 200 : 600;
	if (ballMine || !s.running)
	{
		target = s.ballPos.x + (left ? -18 : 18);
		// am I the nearer one of my team? (and I may not touch twice in a row)
		for (int j = 0; j < s.slots; ++j)
			if (j != slot && sides[j] == me.side)
			{
				float dm = std::fabs(me.pos.x - s.ballPos.x), dj = std::fabs(s.blob[j].pos.x - s.ballPos.x);
				bool iMayNot = s.lastTouch == slot && s.touches[me.side] > 0;
				bool otherMayNot = s.lastTouch == j && s.touches[me.side] > 0;
				if ((dj < dm && !otherMayNot) || iMayNot)
					target = m ? m->homeX(slot) : (left ? 150 : 650);
			}
	}
	if (me.pos.x < target - 4) in.right = true;
	if (me.pos.x > target + 4) in.left = true;
	if ((ballMine || !s.running) && std::fabs(me.pos.x - s.ballPos.x) < 60 && s.ballPos.y > 220 && (s.ballVel.y > 0 || !s.running))
		in.up = true;
	return in;
}

static void engineChecks()
{
	// dash: the blobs of a side whose room flag allows it, in any mode, then a cooldown
	{
		auto moved = [](std::vector<int> sides, int slot, int frames, bool dashEveryFrame, bool dashL = true, bool dashR = true) {
			Settings set; set.dashMode[0] = dashL ? DASH_SIDEWAYS : DASH_OFF; set.dashMode[1] = dashR ? DASH_SIDEWAYS : DASH_OFF;
			Match m(sides, set);
			State st = m.state();
			st.blob[slot].pos.x = st.servingSide == st.blob[slot].side ? st.blob[slot].pos.x : st.blob[slot].pos.x;
			m.setState(st);
			float x0 = m.state().blob[slot].pos.x;
			for (int f = 0; f < frames; ++f)
			{
				Input in[4];
				bool goRight = sides[slot] == SIDE_LEFT;   // towards the net, away from the wall
				in[slot].right = goRight; in[slot].left = !goRight;
				in[slot].dash = dashEveryFrame || f == 0;
				m.step(in);
			}
			return std::fabs(m.state().blob[slot].pos.x - x0);
		};
		float solo = moved({SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT}, 0, 10, false);
		float walk = moved({SIDE_LEFT, SIDE_RIGHT}, 0, 10, false, false, true);
		float duel = moved({SIDE_LEFT, SIDE_RIGHT}, 1, 10, false, false, true);
		float team = moved({SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT}, 1, 10, false);
		float teamOff = moved({SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT}, 1, 10, false, true, false);
		float soloLong = moved({SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT}, 0, 40, true);
		std::printf("dash: lone blob %.0f px in 10 frames, left side off %.0f, right side in 1 vs 1 %.0f, team blob %.0f, team blob with its side off %.0f; holding dash 40 frames %.0f\n",
			solo, walk, duel, team, teamOff, soloLong);
		CHECK(solo > walk * 2, "dash: the lone blob of 2 vs 1 dashes");
		// (the teammate it pushes slows the team blob a little)
		CHECK(std::fabs(duel - solo) < 1 && team > walk * 2, "dash: 1 vs 1 and the team of two dash when their side may");
		CHECK(std::fabs(walk - 45) < 1 && std::fabs(teamOff - 45) < 1, "dash: no dash for a side whose flag is off");
		CHECK(soloLong < solo + 30 * 4.5f + 1, "dash: a held dash does not repeat before the cooldown");
		CHECK(Settings().dashMode[0] == DASH_OFF && Settings().dashMode[1] == DASH_OFF, "dash: off by default");
	}
	// dash: the last direction pressed, one dash per press, the delay, all directions
	{
		// run a 1 vs 1 with the left blob driven by script(frame) and return the left blob's track
		auto run = [](int mode, int delay, int frames, std::function<Input(int)> script) {
			Settings set; set.dashMode[0] = (uint8_t)mode; set.dashDelay = (uint8_t)delay;
			Match m({SIDE_LEFT, SIDE_RIGHT}, set);
			std::vector<Vector2> track;
			Input in[2];
			for (int f = 0; f < frames; ++f)
			{
				in[0] = script(f);
				m.step(in);
				m.takeEvents();
				track.push_back(m.state().blob[0].pos);
			}
			return track;
		};
		auto dashes = [](const std::vector<Vector2>& t) {
			// frames in which the blob moved faster than walking: a dash runs
			int n = 0;
			for (size_t i = 1; i < t.size(); ++i)
				n += std::fabs(t[i].x - t[i - 1].x) > BLOBBY_SPEED + 1 || std::fabs(t[i].y - t[i - 1].y) > 9;
			return n;
		};
		// walk left (away from the net) for 5 frames, let go, then dash with no direction held
		auto lastDir = run(DASH_SIDEWAYS, DELAY_NORMAL, 20, [](int f) { Input i; i.left = f < 5; i.dash = f == 8; return i; });
		CHECK(lastDir[19].x < lastDir[7].x - 60, "dash: without a direction held, the dash goes the last way pressed");
		// before any direction: towards the net
		auto first = run(DASH_SIDEWAYS, DELAY_NORMAL, 15, [](int f) { Input i; i.dash = f == 2; return i; });
		CHECK(first[14].x > first[1].x + 60, "dash: before any direction, the dash goes towards the net");
		// holding the key: one dash, even without a delay
		auto held = run(DASH_SIDEWAYS, DELAY_SHORT, 60, [](int) { Input i; i.right = true; i.dash = true; return i; });
		// tapping with the normal and the short delay: the second dash waits
		auto tapsNormal = run(DASH_SIDEWAYS, DELAY_NORMAL, 60, [](int f) { Input i; i.right = f < 30; i.left = f >= 30; i.dash = f % 12 == 0; return i; });
		auto tapsShort = run(DASH_SIDEWAYS, DELAY_SHORT, 60, [](int f) { Input i; i.right = f < 30; i.left = f >= 30; i.dash = f % 12 == 0; return i; });
		std::printf("dash frames in 60: held key %d, taps with the short cooldown %d, the normal one %d\n",
			dashes(held), dashes(tapsShort), dashes(tapsNormal));
		CHECK(dashes(held) <= DASH_FRAMES, "dash: a held key dashes once");
		CHECK(dashes(tapsShort) >= 2 * (DASH_FRAMES - 1) && dashes(tapsNormal) <= DASH_FRAMES,
			"dash: short and normal cooldown between dashes");
		// once per ball: tapping the key every 12 frames, the ball held on one side or the other
		{
			Settings set; set.dashMode[0] = set.dashMode[1] = DASH_SIDEWAYS; set.dashDelay = DELAY_BALL;
			Match m({SIDE_LEFT, SIDE_RIGHT}, set);
			int starts[2] = {0, 0}, startsBallAway[2] = {0, 0};
			for (int f = 0; f < 120; ++f)
			{
				// frames 0-59 and 80-119 the ball is on the left, 60-79 on the right
				const bool ballLeft = f < 60 || f >= 80;
				State st = m.state();
				st.ballPos = Vector2(ballLeft ? 150.f : 650.f, 100);
				st.ballVel = Vector2(0, 0);
				m.setState(st);
				Input in[2];
				for (int k = 0; k < 2; ++k)
				{
					in[k].left = (f / 12) % 2 == 0;
					in[k].right = !in[k].left;
					in[k].dash = f % 12 == 0;
				}
				m.step(in);
				m.takeEvents();
				for (int k = 0; k < 2; ++k)
					if (m.state().blob[k].dash.frames == DASH_FRAMES - 1)
						(ballLeft == (k == 0) ? starts[k] : startsBallAway[k])++;
			}
			std::printf("dash once per ball: left blob %d dashes in two visits of the ball (%d while it was away), right blob %d in one (%d away)\n",
				starts[0], startsBallAway[0], starts[1], startsBallAway[1]);
			CHECK(starts[0] == 2 && starts[1] == 1 && startsBallAway[0] == 0 && startsBallAway[1] == 0,
				"dash once per ball: one dash per visit of the ball, none while it is on the other side");
		}
		// all ways: jump and dash up rises higher than the jump alone; sideways mode ignores up
		auto jump = run(DASH_ALL, DELAY_NORMAL, 60, [](int) { Input i; i.up = true; return i; });
		auto upDash = run(DASH_ALL, DELAY_NORMAL, 60, [](int f) { Input i; i.up = true; i.dash = f == 0; return i; });
		auto upSideways = run(DASH_SIDEWAYS, DELAY_NORMAL, 60, [](int f) { Input i; i.up = true; i.dash = f == 0; return i; });
		// in the air: down and dash falls faster than falling
		auto fall = run(DASH_ALL, DELAY_NORMAL, 30, [](int f) { Input i; i.up = f < 15; return i; });
		auto downDash = run(DASH_ALL, DELAY_NORMAL, 30, [](int f) { Input i; i.up = f < 15; i.down = f >= 15; i.dash = f == 18; return i; });
		auto top = [](const std::vector<Vector2>& t) { float y = 1e9; for (auto& p : t) y = std::min(y, p.y); return y; };
		std::printf("dash all ways: highest y jump %.0f, jump + up dash %.0f, sideways mode %.0f (x %.0f); y at frame 22 falling %.0f, down dash %.0f\n",
			top(jump), top(upDash), top(upSideways), upSideways[11].x - upSideways[0].x, fall[22].y, downDash[22].y);
		CHECK(top(upDash) < top(jump) - 40, "dash all ways: up rises higher than a jump");
		std::printf("dash all ways: up dash %.1f px per frame, a jump starts at %.1f\n", upDash[4].y - upDash[5].y, jump[0].y - jump[1].y);
		CHECK(std::fabs((upDash[4].y - upDash[5].y) - DASH_SPEED_Y) < 0.5f && DASH_SPEED_Y > -BLOBBY_JUMP_ACCELERATION,
			"dash all ways: up goes at its own speed, faster than a jump");
		CHECK(top(upSideways) > top(upDash) + 40 && upSideways[11].x > upSideways[0].x + 60, "dash sideways: up is ignored, the dash goes towards the net");
		CHECK(downDash[22].y > fall[22].y + 40, "dash all ways: down falls faster");
		// late in a fall too: the slam is clearly faster than the fall
		auto lateFall = run(DASH_ALL, DELAY_NORMAL, 40, [](int f) { Input i; i.up = f < 3; return i; });
		auto lateDown = run(DASH_ALL, DELAY_NORMAL, 40, [](int f) { Input i; i.up = f < 3; i.down = f >= 30; i.dash = f == 30; return i; });
		float fallSpeed = 0;
		int landFall = 40, landDown = 40;
		for (int k = 29; k >= 0; --k) if (lateFall[k].y > lateFall[k > 0 ? k - 1 : 0].y) { fallSpeed = lateFall[k].y - lateFall[k - 1].y; break; }
		for (int k = 30; k < 40; ++k) { if (landFall == 40 && lateFall[k].y >= GROUND_PLANE_HEIGHT) landFall = k; if (landDown == 40 && lateDown[k].y >= GROUND_PLANE_HEIGHT) landDown = k; }
		std::printf("dash all ways: a short jump falls at %.1f px per frame at frame 29; from frame 30 it lands at frame %d, with a down dash at frame %d\n",
			fallSpeed, landFall, landDown);
		CHECK(DASH_SPEED_DOWN > 1.5f * fallSpeed && landDown < landFall, "dash all ways: down is clearly faster than a fall, also late in it");
	}
	// dash hit: a hit during or just after a dash sends the ball DASH_HIT_BOOST times as fast,
	// but not the serve toss
	{
		// the ball just touching the top of the head of the left blob, just after a dash (dx, dy)
		auto hit = [](bool afterDash, bool running, bool boostOn = true, int dx = 0, int dy = 0) {
			Settings set; set.dashBoost = boostOn;
			Match m({SIDE_LEFT, SIDE_RIGHT}, set);
			State st = m.state();
			st.running = running;
			st.servingSide = SIDE_LEFT; st.server[0] = 0;
			Blob& b = st.blob[0];
			b.dash = Dash();   // just after a dash: within the grace frames, the blob stands still
			b.dash.age = afterDash ? DASH_FRAMES + 1 : 255;
			b.dash.dx = dx; b.dash.dy = dy;
			b.squish = 0;
			st.ballPos = Vector2(b.pos.x + 5, b.pos.y - BLOBBY_UPPER_SPHERE - (BALL_RADIUS + BLOBBY_UPPER_RADIUS) + 2);
			st.ballVel = Vector2(0, 0);
			m.setState(st);
			Input none[2];
			m.step(none);
			return m.state().ballVel;
		};
		const float plain = hit(false, true).length(), boosted = hit(true, true, true, 1, 0).length();
		const float serve = hit(true, false, true, 1, 0).length();
		std::printf("dash hit: plain %.2f, after a dash %.2f, serve after a dash %.2f\n", plain, boosted, serve);
		CHECK(plain > 1 && std::fabs(boosted / plain - DASH_HIT_BOOST) < 0.05f, "dash hit: the ball is faster");
		CHECK(std::fabs(serve / plain - DASH_HIT_BOOST) < 0.05f, "dash hit: the serve is faster too");
		CHECK(std::fabs(hit(true, true, false, 1, 0).length() - plain) < 0.05f * plain, "dash hit: not faster with the room flag off");
		// the direction: a ball on top goes nearly straight up; a dash tilts it halfway towards the dash
		auto angle = [](Vector2 v) { return std::atan2(v.x, -v.y) * 180.f / 3.14159265f; };   // degrees right of straight up
		const float up = angle(hit(false, true)), side = angle(hit(true, true, true, 1, 0)),
			diag = angle(hit(true, true, true, 1, -1)), back = angle(hit(true, true, true, -1, 0));
		std::printf("dash hit direction (degrees right of up): no dash %.0f, sideways dash right %.0f, diagonal up right %.0f, left %.0f\n",
			up, side, diag, back);
		CHECK(std::fabs(side - (up + 90) / 2) < 3 && std::fabs(diag - (up + 45) / 2) < 3 && std::fabs(back - (up - 90) / 2) < 3,
			"dash hit: the ball goes halfway towards the dash direction");
	}
	// network state: a client that takes over the server's state through the network encoding
	// must compute exactly what the server computes, or every replay drifts (rollback corrections)
	for (auto sides : {std::vector<int>{SIDE_LEFT, SIDE_RIGHT}, std::vector<int>{SIDE_LEFT, SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT}})
	{
		Settings set; set.dashMode[0] = set.dashMode[1] = DASH_ALL; set.maxTouches = 0;
		Match server(sides, set);
		std::vector<Bot> bots;
		for (size_t i = 0; i < sides.size(); ++i) bots.emplace_back((int)i % 3);
		int checks = 0, diverged = 0, firstBad = -1;
		std::string what;
		for (int f = 0; f < 75 * 120 && server.state().winner < 0; ++f)
		{
			if (f % 50 == 0)
			{
				// the client: the state as it arrives over the network, then the same inputs
				RakNet::BitStream bs;
				writeState(bs, server.state());
				State got = server.state();
				readState(bs, got);
				Match client(sides, set);
				client.setState(got);
				Match ref(server);
				for (int k = 0; k < 20; ++k)
				{
					Input in[4];
					for (size_t i = 0; i < sides.size(); ++i) in[i] = bots[i].think(ref, (int)i);
					ref.step(in); client.step(in);
					ref.takeEvents(); client.takeEvents();
				}
				checks++;
				const State& a = ref.state(); const State& b = client.state();
				bool same = (a.ballPos - b.ballPos).length() < 1e-3f && a.score[0] == b.score[0] && a.score[1] == b.score[1];
				for (int i = 0; i < a.slots; ++i) same &= (a.blob[i].pos - b.blob[i].pos).length() < 1e-3f;
				if (!same)
				{
					diverged++;
					if (firstBad < 0)
					{
						firstBad = f;
						const State& o = server.state();
						what = "squishWall " + std::to_string(o.squishWall) + " vs sent " + std::to_string(got.squishWall);
					}
				}
			}
			Input in[4];
			for (size_t i = 0; i < sides.size(); ++i) in[i] = bots[i].think(server, (int)i);
			server.step(in);
			server.takeEvents();
		}
		std::printf("network state %zu blobs: %d of %d replays from a sent state differ (first at frame %d; %s)\n",
			sides.size(), diverged, checks, firstBad, what.c_str());
		CHECK(diverged == 0, "network state: a replay from the sent state matches the server");
	}
	// 0) serve toss: the server may throw the ball up and hit it again; a third touch
	//    in a row is a double touch (2v2), and the toss does not use up a touch
	//    (the same for the teammate whose turn it is not)
	for (int who : {0, 1})
	for (int maxT : {3, 1})
	{
		Settings set;
		set.maxTouches = maxT;
		Match m({SIDE_LEFT, SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT}, set);
		m.takeEvents();
		Input none[4];
		int hits = 0; bool fault = false; int touchesAfter2 = -1;
		for (int k = 0; k < 3 && !fault; ++k)
		{
			State s = m.state();
			s.servingSide = SIDE_LEFT; s.server[0] = 0;
			s.ballPos = Vector2(s.blob[who].pos.x, s.blob[who].pos.y - 70);
			s.ballVel = Vector2(0, 3);
			m.setState(s);
			for (int i = 0; i < 30; ++i)
			{
				m.step(none);
				for (auto& e : m.takeEvents())
				{
					if (e.type == Event::HIT && e.slot == who) hits++;
					if (e.type == Event::FAULT_DOUBLE || e.type == Event::FAULT_TOUCHES) fault = true;
				}
			}
			if (k == 1) touchesAfter2 = m.state().touches[0];
		}
		const std::string t = std::string(who ? " (the teammate" : " (the server") + ", max touches " + std::to_string(maxT) + ")";
		CHECK(hits >= 2 && touchesAfter2 == 1, ("serve toss: toss and hit by the same blob are allowed, the hit is touch 1" + t).c_str());
		CHECK(fault && hits == 3, ("serve toss: a third touch in a row is a fault" + t).c_str());
	}
	// 0a) every bot serves, from wherever it stands (a beginner once stopped a few px too far from its spot to jump)
	for (int team : {1, 2})
		for (int level = 0; level < 5; ++level)
		{
			int hung = 0;
			for (float w : {800.f, 1400.f})
				for (int k = 0; k < 160; ++k)
				{
					Settings set;
					set.width = w;
					for (auto& p : set.power) p = k % POWER_COUNT;
					Match m(team == 2 ? std::vector<int>{SIDE_LEFT, SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT} : std::vector<int>{SIDE_LEFT, SIDE_RIGHT}, set);
					State s = m.state();
					s.servingSide = k / 4 % 2;
					s.server[0] = s.server[1] = team == 2 ? k / 8 % 2 : 0;
					if (s.servingSide == SIDE_RIGHT) s.ballPos.x = w - s.ballPos.x;
					for (int i = 0; i < s.slots; ++i)
						s.blob[i].pos.x = (s.blob[i].side ? w / 2 + 50 : 0) + std::fmod(k * 37.7f + i * 101.3f, w / 2 - 50);
					m.setState(s);
					std::vector<Bot> bots(s.slots, Bot(level));
					for (int f = 0; f < 75 * 10 && !m.state().running; ++f)
					{
						Input in[MAX_SLOTS];
						for (int i = 0; i < s.slots; ++i) in[i] = bots[i].think(m, i);
						m.step(in);
					}
					hung += !m.state().running;
				}
			CHECK(hung == 0, ("bots serve from anywhere (team of " + std::to_string(team) + ", level " + std::to_string(level) + "): "
				+ std::to_string(hung) + " hung").c_str());
		}
	// 0b) the wall does not give touches back: a team with its touches used up (last by the teammate in 2v2),
	//     the ball off the wall onto the blob: too many touches
	for (int team : {1, 2})
	{
		Settings set;
		set.maxTouches = 3;
		std::vector<int> sides = team == 2 ? std::vector<int>{SIDE_LEFT, SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT}
		                                   : std::vector<int>{SIDE_LEFT, SIDE_RIGHT};
		Match m(sides, set);
		m.takeEvents();
		State s = m.state();
		s.running = true;
		s.touches[0] = 3;
		s.lastTouch = team == 2 ? 1 : 0;
		s.blob[0].pos.x = 60;
		if (team == 2) s.blob[1].pos.x = 330;
		s.ballPos = Vector2(LEFT_PLANE + BALL_RADIUS + 4, s.blob[0].pos.y - 110);
		s.ballVel = Vector2(-4, 1);
		m.setState(s);
		Input none[4];
		bool wall = false, tooMany = false, ground = false;
		int touchesAfterWall = -1;
		for (int i = 0; i < 120 && !tooMany && !ground; ++i)
		{
			m.step(none);
			for (auto& e : m.takeEvents())
			{
				if (e.type == Event::WALL && !wall) { wall = true; touchesAfterWall = m.state().touches[0]; }
				if (e.type == Event::FAULT_TOUCHES) tooMany = true;
				if (e.type == Event::GROUND) ground = true;
			}
		}
		const std::string t = team == 2 ? " (2v2)" : " (1v1)";
		CHECK(wall && touchesAfterWall == 3, ("the wall keeps the team's touches" + t).c_str());
		CHECK(tooMany, ("a fourth touch after the wall is too many" + t).c_str());
	}
	// 1) double touch in a team of two is a fault
	{
		Match m({SIDE_LEFT, SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT});
		State s = m.state();
		s.running = true;
		s.touches[0] = 1; s.lastTouch = 0;
		s.ballPos = Vector2(s.blob[0].pos.x, s.blob[0].pos.y - 70);
		s.ballVel = Vector2(0, 3);
		m.setState(s);
		Input none[4];
		bool doubleFault = false;
		for (int i = 0; i < 5; ++i) { m.step(none); for (auto& e : m.takeEvents()) doubleFault |= e.type == Event::FAULT_DOUBLE && e.slot == 0; }
		CHECK(doubleFault, "2v2: same blob touching twice in a row is a fault");
		CHECK(m.state().score[1] == 1, "2v2: the other team gets the point");
		CHECK(m.state().servingSide == SIDE_RIGHT, "2v2: the other team serves");
	}
	// 1b) the same blob again after the ball came off the wall: not a double touch (a receive into the wall)
	{
		Match m({SIDE_LEFT, SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT});
		State s = m.state();
		s.running = true;
		s.touches[0] = 1; s.lastTouch = 0;
		s.blob[0].pos.x = 90;
		s.ballPos = Vector2(LEFT_PLANE + BALL_RADIUS + 2, s.blob[0].pos.y - 85);
		s.ballVel = Vector2(-4, 2);
		m.setState(s);
		Input none[4];
		bool doubleFault = false, wall = false, hit = false;
		for (int i = 0; i < 30 && !hit; ++i)
		{
			m.step(none);
			for (auto& e : m.takeEvents())
			{
				doubleFault |= e.type == Event::FAULT_DOUBLE;
				wall |= e.type == Event::WALL;
				hit |= e.type == Event::HIT && e.slot == 0 && wall;
			}
		}
		CHECK(wall && hit && !doubleFault && m.state().touches[0] == 2,
			"2v2: the same blob may play the ball again after it came off the wall");
	}
	// 2) a pass to the teammate is fine, the fourth team touch is a fault
	{
		Match m({SIDE_LEFT, SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT});
		State s = m.state();
		s.running = true;
		s.touches[0] = 1; s.lastTouch = 0;
		s.ballPos = Vector2(s.blob[1].pos.x, s.blob[1].pos.y - 70);
		s.ballVel = Vector2(0, 3);
		m.setState(s);
		Input none[4];
		bool fault = false, hit = false;
		for (int i = 0; i < 5; ++i) for (auto& e : m.step(none), m.takeEvents()) { fault |= e.type >= Event::FAULT_TOUCHES && e.type <= Event::FAULT_DOUBLE; hit |= e.type == Event::HIT; }
		CHECK(hit && !fault, "2v2: passing to the teammate is allowed");
		s = m.state();
		CHECK(s.touches[0] == 2, "2v2: team touch counter is 2 after the pass");
		s.touches[0] = 3; s.lastTouch = 1;
		s.ballPos = Vector2(s.blob[0].pos.x, s.blob[0].pos.y - 70);
		s.ballVel = Vector2(0, 3);
		for (int i = 0; i < 4; ++i) s.blob[i].squish = 0;
		m.setState(s);
		bool four = false;
		for (int i = 0; i < 5; ++i) for (auto& e : m.step(none), m.takeEvents()) four |= e.type == Event::FAULT_TOUCHES;
		CHECK(four, "2v2: a fourth team touch is a fault");
	}
	// 3) a lone blob may touch up to three times in a row
	{
		Match m({SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT});
		State s = m.state();
		s.running = true;
		s.touches[0] = 2; s.lastTouch = 0;
		s.ballPos = Vector2(s.blob[0].pos.x, s.blob[0].pos.y - 70);
		s.ballVel = Vector2(0, 3);
		m.setState(s);
		Input none[3];
		bool fault = false, hit = false;
		for (int i = 0; i < 5; ++i) for (auto& e : m.step(none), m.takeEvents()) { fault |= e.type == Event::FAULT_DOUBLE || e.type == Event::FAULT_TOUCHES; hit |= e.type == Event::HIT; }
		CHECK(hit && !fault, "2v1: the lone blob may touch again (third touch)");
	}
	// 3b) touch limit 1: the second own touch is a fault; no limit: a 5th touch is fine
	{
		Settings one; one.maxTouches = 1;
		Match m({SIDE_LEFT, SIDE_RIGHT}, one);
		State s = m.state();
		s.running = true; s.touches[0] = 1; s.lastTouch = 0;
		s.ballPos = Vector2(s.blob[0].pos.x, s.blob[0].pos.y - 70); s.ballVel = Vector2(0, 3);
		m.setState(s);
		Input none[2]; bool fault = false;
		for (int i = 0; i < 5; ++i) for (auto& e : m.step(none), m.takeEvents()) fault |= e.type == Event::FAULT_TOUCHES;
		CHECK(fault, "touch limit 1: second touch is a fault");
		Settings inf; inf.maxTouches = 0;
		Match m2({SIDE_LEFT, SIDE_RIGHT}, inf);
		s = m2.state();
		s.running = true; s.touches[0] = 7; s.lastTouch = 0;
		s.ballPos = Vector2(s.blob[0].pos.x, s.blob[0].pos.y - 70); s.ballVel = Vector2(0, 3);
		m2.setState(s);
		bool hit = false; fault = false;
		for (int i = 0; i < 5; ++i) for (auto& e : m2.step(none), m2.takeEvents()) { fault |= e.type == Event::FAULT_TOUCHES; hit |= e.type == Event::HIT; }
		CHECK(hit && !fault, "no touch limit: an 8th touch is fine");
	}
	// 3c) court length: blobs start and serve relative to the court, the net is in the middle
	{
		Settings w; w.width = 1200;
		Match m({SIDE_LEFT, SIDE_RIGHT}, w);
		CHECK(std::fabs(m.state().blob[1].pos.x - 900) < 1 && std::fabs(m.state().ballPos.x - 300) < 1, "court 1200: start and serve positions scale");
		Input in[2]; in[0].right = true;
		for (int i = 0; i < 300; ++i) { m.step(in); m.takeEvents(); }
		CHECK(m.state().blob[0].pos.x < 600 && m.state().blob[0].pos.x > 550, "court 1200: the net stops the left blob at 600");
	}
	// 4) teammates do not overlap
	{
		Match m({SIDE_LEFT, SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT});
		Input in[4];
		in[0].right = true;
		float minGap = 1e9;
		for (int i = 0; i < 200; ++i) { m.step(in); m.takeEvents(); minGap = std::min(minGap, std::fabs(m.state().blob[0].pos.x - m.state().blob[1].pos.x)); }
		CHECK(minGap >= 2 * BLOBBY_LOWER_RADIUS - 7, "a blob walking into its standing teammate pushes it, no overlap");
		Match m2({SIDE_LEFT, SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT});
		Input sw[4];
		sw[0].right = true; sw[1].left = true;
		for (int i = 0; i < 60; ++i) { m2.step(sw); m2.takeEvents(); }
		CHECK(m2.state().blob[0].pos.x > m2.state().blob[1].pos.x, "teammates walking towards each other swap places");
	}
}

static void simulate(const std::vector<int>& sides, const char* label, Settings set = Settings(), int levelL = 0, int levelR = 2)
{
	set.scoreToWin = 7;
	Match m(sides, set);
	std::vector<Bot> brains;
	for (size_t i = 0; i < sides.size(); ++i) brains.emplace_back(sides[i] == SIDE_LEFT ? levelL : levelR);
	int lastPoint = 0, lastHit = 0;
	std::map<int, int> count;
	int servers[2][2] = {{0, 0}, {0, 0}};
	int frames = 0, idleBumps = 0;
	while (m.state().winner < 0 && frames < 75 * 60 * 10)
	{
		Input in[MAX_SLOTS];
		for (int i = 0; i < m.state().slots; ++i)
			in[i] = brains[i].think(m, i);
		m.step(in);
		frames++;
		// teammates pressed against each other while the ball is in the other half (nothing to play for them)
		{
			const State& t = m.state();
			const float net = set.width / 2;
			for (int i = 0; i < t.slots; ++i)
				for (int j = i + 1; j < t.slots; ++j)
					if (t.blob[i].side == t.blob[j].side && (t.blob[i].side == SIDE_LEFT) != (t.ballPos.x < net)
						&& std::fabs(t.blob[i].pos.x - t.blob[j].pos.x) < 2 * BLOBBY_LOWER_RADIUS + 1)
						idleBumps++;
		}
		for (auto& e : m.takeEvents())
		{
			count[e.type]++;
			if (e.type == Event::POINT) lastPoint = frames;
			if (e.type == Event::HIT) lastHit = frames;
			if (e.type == Event::SERVE && e.slot >= 0)
			{
				int side = sides[e.slot];
				int idx = 0;
				for (int j = 0; j < e.slot; ++j) idx += sides[j] == side;
				servers[side][idx]++;
			}
		}
	}
	if (frames - lastPoint > 75 * 60)
	{
		const State& t = m.state();
		std::printf("  stalled: ball %.0f,%.0f vel %.1f,%.1f valid %d running %d touches %d/%d last %d serving %d\n",
			t.ballPos.x, t.ballPos.y, t.ballVel.x, t.ballVel.y, t.ballValid, t.running, t.touches[0], t.touches[1], t.lastTouch, t.servingSide);
		for (int i = 0; i < t.slots; ++i)
			std::printf("  blob %d at %.0f,%.0f input %d\n", i, t.blob[i].pos.x, t.blob[i].pos.y, t.input[i]);
	}
	const State& s = m.state();
	std::printf("%s: %d:%d winner %d after %d s, hits %d, ground %d, double %d, 4-touch %d, serves L %d/%d R %d/%d, idle bumps %.1f %%\n",
		label, s.score[0], s.score[1], s.winner, frames / 75, count[Event::HIT], count[Event::GROUND],
		count[Event::FAULT_DOUBLE], count[Event::FAULT_TOUCHES], servers[0][0], servers[0][1], servers[1][0], servers[1][1],
		100.f * idleBumps / std::max(1, frames));
	// not stuck: points are played, or at least the ball is still in play (strong bots on a long court with no
	// touch limit can rally for minutes)
	CHECK(s.winner >= 0 || s.score[0] + s.score[1] >= 3 || frames - lastHit < 75 * 5, (std::string(label) + ": the game is not stuck").c_str());
	// with nothing to play the teammates split up, they do not stand pushing into each other
	CHECK(idleBumps < frames / 20, (std::string(label) + ": idle teammates keep apart").c_str());
}

// ---------------------------------------------------------------- powers (Power.h)
// points to win: ahead by two, by one when one point wins
static void winChecks()
{
	auto winnerAt = [](int points, int left, int right) {
		Settings set; set.scoreToWin = points;
		Match m({SIDE_LEFT, SIDE_RIGHT}, set);
		State st = m.state();
		st.score[0] = left; st.score[1] = right;
		st.running = true;
		st.ballValid = true;
		st.squishGround = 0;
		st.servingSide = SIDE_LEFT;
		// the next point to the left: the ball on the right's ground, away from its blob
		st.ballPos = Vector2(set.width - 40, GROUND_PLANE_HEIGHT_MAX - 40);
		st.ballVel = Vector2(0, 8);
		m.setState(st);
		for (int f = 0; f < 200 && m.state().winner < 0 && m.state().score[0] == left; ++f)
		{
			Input in[4];
			m.step(in);
		}
		return std::make_pair(m.state().score[0], (int)m.state().winner);
	};
	const auto one = winnerAt(1, 0, 0), two = winnerAt(2, 1, 0), twoClose = winnerAt(2, 1, 1), fifteen = winnerAt(15, 14, 14);
	std::printf("win: to 1 at 1:0 %d, to 2 at 2:0 %d, to 2 at 2:1 %d, to 15 at 15:14 %d (score %d %d %d %d)\n",
		one.second, two.second, twoClose.second, fifteen.second, one.first, two.first, twoClose.first, fifteen.first);
	CHECK(one.first == 1 && one.second == SIDE_LEFT, "points to win 1: the first point wins");
	CHECK(two.first == 2 && two.second == SIDE_LEFT, "points to win 2: 2:0 wins");
	CHECK(twoClose.first == 2 && twoClose.second < 0, "points to win 2: 2:1 is not a win (ahead by two)");
	CHECK(fifteen.first == 15 && fifteen.second < 0, "points to win 15: 15:14 is not a win");
}

/// hit-stop: after a smash with this many orbs (0: a plain hit), how many frames the ball stands still, and its
/// speed once it moves again
static std::pair<int, float> hitstopAfter(int orbs)
{
	Settings set; set.power[0] = POWER_BLITZ;
	Match m({SIDE_LEFT, SIDE_RIGHT}, set);
	State st = m.state();
	st.running = true;
	st.ballValid = true;
	st.blob[0].power.armed = orbs > 0 ? SMASH_WINDOW : 0;
	st.blob[0].power.orbs = (uint8_t)std::max(1, orbs);
	st.ballPos = Vector2(st.blob[0].pos.x + 10, st.blob[0].pos.y - 150);
	st.ballVel = Vector2(0, 9);
	m.setState(st);
	Input in[2];
	int f = 0;
	while (f++ < 60 && m.state().ballVel.y >= 0)
		m.step(in);
	const Vector2 at = m.state().ballPos;
	int still = 0;
	while (still < 40)
	{
		m.step(in);
		if (!(m.state().ballPos == at))
			break;
		++still;
	}
	return std::make_pair(still, m.state().ballVel.length());
}

static void hitstopChecks()
{
	const auto plain = hitstopAfter(0), one = hitstopAfter(1), two = hitstopAfter(2), three = hitstopAfter(3);
	std::printf("hit-stop: plain %d, smash with 1 orb %d, 2 orbs %d, 3 orbs %d frames (speed after it %.1f %.1f %.1f %.1f)\n",
		plain.first, one.first, two.first, three.first, plain.second, one.second, two.second, three.second);
	CHECK(plain.first == 0, "hit-stop: none after a plain hit");
	CHECK(one.first == HITSTOP_SMASH[1] && two.first == HITSTOP_SMASH[2] && three.first == HITSTOP_SMASH[3],
		"hit-stop: a smash stands still longer with more orbs");
	CHECK(three.second > two.second && two.second > one.second && one.second > plain.second,
		"hit-stop: the smash keeps its speed after it");
	// the other player's jump pressed (and let go) in the hit-stop is not lost: it jumps on the first frame after
	// it; one held through it jumps then too
	auto jumpAfter = [](bool letGo) {
		Settings set; set.power[0] = POWER_BLITZ;
		Match m({SIDE_LEFT, SIDE_RIGHT}, set);
		State st = m.state();
		st.running = true; st.ballValid = true;
		st.blob[0].power.armed = SMASH_WINDOW; st.blob[0].power.orbs = 3;
		st.ballPos = Vector2(st.blob[0].pos.x + 10, st.blob[0].pos.y - 150);
		st.ballVel = Vector2(0, 9);
		m.setState(st);
		Input in[2];
		int f = 0;
		while (f++ < 60 && m.state().hitstop == 0)
			m.step(in);
		const int frozen = m.state().hitstop;
		in[1].up = true;
		m.step(in);
		if (letGo)
			in[1].up = false;
		for (int k = 1; k < frozen; ++k)
			m.step(in);
		const bool stillDuring = m.state().blob[1].vel.y == 0;
		m.step(in);
		return stillDuring && m.state().blob[1].vel.y < 0;
	};
	CHECK(jumpAfter(true), "hit-stop: a jump pressed in it is kept for the frame after it");
	CHECK(jumpAfter(false), "hit-stop: a jump held through it jumps after it");
}

static void powerChecks()
{
	// a springer's air jump gives the dash back (long cooldown): dash up, air jump in the dash, dash sideways at once
	{
		auto secondDash = [](int power) {
			Settings set; set.power[0] = (uint8_t)power; set.dashMode[0] = DASH_ALL; set.dashDelay = DELAY_NORMAL;
			Match m({SIDE_LEFT, SIDE_RIGHT}, set);
			State st = m.state(); st.running = true; st.ballValid = false; m.setState(st);
			bool rose = false, again = false;
			for (int f = 0; f < 30; ++f)
			{
				Input in[4];
				if (f < 3) in[0].up = true;
				if (f == 3) { in[0].up = true; in[0].dash = true; }         // dash up
				if (f == 7) in[0].up = true;                                 // air jump, in the dash
				if (f == 9) { in[0].right = true; in[0].dash = true; }       // dash sideways
				const float vy = m.state().blob[0].vel.y;
				m.step(in);
				if (f == 7) rose = m.state().blob[0].vel.y < vy - 1 || m.state().blob[0].power.fx == FX_AIRJUMP;
				if (f == 9) again = m.state().blob[0].dash.running() && m.state().blob[0].dash.dx == 1;
			}
			return std::make_pair(rose, again);
		};
		const auto spring = secondDash(POWER_SPRINGER), normal = secondDash(POWER_NONE);
		CHECK(spring.first && spring.second, "springer: an air jump in a dash ends it, and the dash is back at once");
		CHECK(!normal.second, "normal blob: no second dash during the cooldown");
	}
	// hover: jump held after the air jump, the springer sinks slowly for a moment; bots let go and fall as before
	{
		auto airTime = [](bool hold) {
			Settings set; set.power[0] = POWER_SPRINGER;
			Match m({SIDE_LEFT, SIDE_RIGHT}, set);
			State st = m.state(); st.running = true; st.ballValid = false; m.setState(st);
			float slowest = 99;
			int shown = 0;   // frames the renderer shows it hovering
			for (int f = 0; f < 300; ++f)
			{
				Input in[4];
				in[0].up = f < 30 || (f >= 31 && (f == 31 || hold));   // the jump, let go, air jump at 31, held or not
				m.step(in);
				const Blob& b = m.state().blob[0];
				if (f > 40 && b.vel.y > 0 && b.pos.y < GROUND_PLANE_HEIGHT) slowest = std::min(slowest, b.vel.y);
				shown += powerHover(b.power, POWER_SPRINGER, b.vel.y, b.pos.y < GROUND_PLANE_HEIGHT - 4) > 0;
				if (f > 31 && b.pos.y >= GROUND_PLANE_HEIGHT)
					return std::make_tuple(f, slowest, shown);
			}
			return std::make_tuple(999, slowest, shown);
		};
		const auto held = airTime(true), let = airTime(false);
		std::printf("springer after an air jump: lands at frame %d holding jump (falling at %.1f, hover shown %d frames), "
			"%d letting go (shown %d)\n", std::get<0>(held), std::get<1>(held), std::get<2>(held), std::get<0>(let), std::get<2>(let));
		CHECK(std::get<0>(held) > std::get<0>(let) + 20 && std::get<1>(held) <= HOVER_FALL + GRAVITATION && std::get<2>(held) > 20,
			"springer: holding jump after the air jump hovers (and shows it)");
		CHECK(std::get<2>(let) == 0, "springer: no hover shown letting go of jump");
		PowerState s; s.fx = FX_AIRJUMP; s.fxAge = 10;
		PowerState later = s; later.fxAge = HOVER_UNTIL + 1;
		CHECK(!botJump(s, POWER_SPRINGER, true, false, 2.f) && botJump(s, POWER_SPRINGER, true, false, -5.f)
			&& botJump(s, POWER_SPRINGER, true, false, 0.f) && botJump(later, POWER_SPRINGER, true, false, 2.f),
			"springer bots let go of jump falling after the air jump (no hover), and jump again on the ground");
	}
	// the stomp in a dash: it ends the dash and dives at once, never slower than the dash or a plain fall
	{
		// dashUp: a dash up from the jump, else a down dash from the top of the jump; stomp: 2 frames into the dash
		auto fall = [](bool dashUp, bool stomp) {
			Settings set; set.power[0] = POWER_KOLOSS; set.dashMode[0] = DASH_ALL;
			Match m({SIDE_LEFT, SIDE_RIGHT}, set);
			State st = m.state(); st.running = true; st.ballValid = false; m.setState(st);
			const int dashAt = dashUp ? 3 : 18;
			float fastest = 0;
			for (int f = 0; f < 120; ++f)
			{
				Input in[4];
				if (f < 3) in[0].up = true;
				if (f == dashAt) { in[0].dash = true; in[0].up = dashUp; in[0].down = !dashUp; }
				if (stomp && f == dashAt + 2) in[0].power = true;
				m.step(in);
				if (f > dashAt) fastest = std::max(fastest, m.state().blob[0].vel.y);
				if (f > dashAt && m.state().blob[0].pos.y >= GROUND_PLANE_HEIGHT)
					return std::make_pair(f - dashAt, fastest);
			}
			return std::make_pair(999, fastest);
		};
		const auto upPlain = fall(true, false), upStomp = fall(true, true);
		const auto downPlain = fall(false, false), downStomp = fall(false, true);
		std::printf("stomp in a dash: after a dash up lands in %d frames (%d without), in a down dash %d (%d), "
			"fastest %.0f (%.0f)\n", upStomp.first, upPlain.first, downStomp.first, downPlain.first, downStomp.second, downPlain.second);
		CHECK(upStomp.first < 12 && upStomp.first < upPlain.first / 3, "koloss: a stomp during a dash up dives at once");
		CHECK(downStomp.first <= downPlain.first && downStomp.second >= DASH_SPEED_DOWN - 0.5f,
			"koloss: a stomp during a down dash is never slower than the dash");
	}


	// a spike received while the right blob stands, jumps into it or dashes into it: the ball when the touch is over
	// (the last contact frame). heavy: from the left koloss; armed: the right blob is a blitz with its smash armed
	auto receiveOut = [](int mode, bool heavy, bool armed = false) {
		Settings set; set.power[0] = POWER_KOLOSS; set.power[1] = armed ? POWER_BLITZ : POWER_NONE;
		set.dashMode[1] = DASH_ALL;
		Match m({SIDE_LEFT, SIDE_RIGHT}, set);
		State st = m.state();
		st.running = true;
		st.blob[0].power.heavy = heavy;
		st.ballPos = Vector2(st.blob[1].pos.x - 60, st.blob[1].pos.y - 200);
		st.ballVel = Vector2(4, 11);
		m.setState(st);
		Vector2 out;
		for (int f = 0; f < 30; ++f)
		{
			Input in[4];
			if (mode == 1 && f >= 8) in[1].up = true;
			if (mode == 2 && f >= 9) { in[1].left = true; in[1].dash = f == 9; }
			if (armed && f == 7) in[1].power = true;
			const Vector2 before = m.state().ballVel;
			m.step(in);
			if ((m.state().ballVel - before).length() > 3 && m.state().ballValid)
				out = m.state().ballVel;
		}
		return out;
	};
	{
		const Vector2 stand = receiveOut(0, true), jumpN = receiveOut(1, false), jumpH = receiveOut(1, true);
		const Vector2 dashN = receiveOut(2, false), dashH = receiveOut(2, true);
		std::printf("receives of a spike, normal / heavy ball: jumping (%.1f, %.1f) / (%.1f, %.1f), dashing (%.1f, %.1f) / "
			"(%.1f, %.1f), standing heavy (%.1f, %.1f)\n", jumpN.x, jumpN.y, jumpH.x, jumpH.y, dashN.x, dashN.y, dashH.x, dashH.y,
			stand.x, stand.y);
		CHECK(std::fabs(jumpH.x) < std::fabs(jumpN.x) * 0.7f, "koloss: jumping into a heavy ball does not shake the weight off");
		CHECK(dashH.length() < dashN.length() * 0.8f && (dashH - stand).length() > 2,
			"koloss: a dash into a heavy ball still feels it, and goes out other than standing still");
		const Vector2 smashJump = receiveOut(1, false, true);
		std::printf("a jump into the ball with the smash armed: %.1f (plain jump %.1f)\n", smashJump.length(), jumpN.length());
		CHECK(smashJump.length() > jumpN.length() * 1.3f, "blitz: a smash stays a smash while the jump pushes the ball on");
	}
	// the stomp's lift is a normal ball, and the koloss's own touch from the ground decides afresh (not heavy)
	{
		PowerState s;
		s.fx = FX_STOMP; s.fxAge = 0; s.charged = true;
		Vector2 ballVel(2, 3);
		const bool lifted = powerStomp(s, POWER_KOLOSS, Vector2(200, GROUND_PLANE_HEIGHT), Vector2(230, GROUND_PLANE_HEIGHT_MAX - 30),
			ballVel, true, true);
		CHECK(lifted && !s.heavy, "koloss: a ball its stomp lifted is not heavy");
		Settings set; set.power[0] = POWER_KOLOSS;
		Match m({SIDE_LEFT, SIDE_RIGHT}, set);
		State st = m.state();
		st.running = true;
		st.blob[0].power.heavy = true;
		st.ballPos = Vector2(st.blob[0].pos.x + 20, st.blob[0].pos.y - 170);
		st.ballVel = Vector2(0, 8);
		m.setState(st);
		for (int f = 0; f < 40 && m.state().ballVel.y >= 0; ++f)
		{
			Input in[4];
			m.step(in);
		}
		CHECK(m.state().ballVel.y < 0 && !m.state().blob[0].power.heavy, "koloss: its own touch from the ground leaves a normal ball");
	}



	// jump height of slot 0 (1 vs 1, left blob) with a character, holding jump; airJumpAt: jump let go the frame
	// before and pressed again at this frame (-1: never)
	auto peak = [](int power, int airJumpAt) {
		Settings set; set.power[0] = (uint8_t)power;
		Match m({SIDE_LEFT, SIDE_RIGHT}, set);
		State st0 = m.state(); st0.running = true; st0.ballPos = Vector2(600, 100); m.setState(st0);
		float top = GROUND_PLANE_HEIGHT;
		for (int f = 0; f < 120; ++f)
		{
			Input in[4];
			in[0].up = f != airJumpAt - 1;
			m.step(in);
			top = std::min(top, m.state().blob[0].pos.y);
		}
		return GROUND_PLANE_HEIGHT - top;
	};
	const float normal = peak(POWER_NONE, -1), spring = peak(POWER_SPRINGER, -1), giant = peak(POWER_KOLOSS, -1);
	std::printf("jump heights: normal %.0f, springer %.0f, springer + air jump at the top %.0f, koloss %.0f\n", normal, spring,
		peak(POWER_SPRINGER, 20), giant);
	CHECK(spring > normal * 1.12f && spring < normal * 1.18f, "springer jumps about 15 % higher");
	CHECK(std::fabs(peak(POWER_SPRINGER, 26) - spring * (1 + AIR_JUMP * AIR_JUMP)) < 20,
		"springer: jump pressed again in the air jumps once more (AIR_JUMP of the speed, its square of the height)");
	{
		// pressed early on the way up it adds to the jump: as high as from the top, never higher
		const float early = peak(POWER_SPRINGER, 3), mid = peak(POWER_SPRINGER, 12), top = peak(POWER_SPRINGER, 26);
		std::printf("springer air jump at frame 3: %.0f, 12: %.0f, at the top: %.0f\n", early, mid, top);
		CHECK(early > spring + 70 && mid > spring + 70, "springer: an air jump on the way up adds to the jump");
		CHECK(early <= top + 3 && mid <= top + 3, "springer: never higher than an air jump from the top");
	}
	{
		// the power key does nothing for a springer
		Settings set; set.power[0] = POWER_SPRINGER;
		Match m({SIDE_LEFT, SIDE_RIGHT}, set);
		State st0 = m.state(); st0.running = true; st0.ballPos = Vector2(600, 100); m.setState(st0);
		float top = GROUND_PLANE_HEIGHT;
		for (int f = 0; f < 120; ++f) { Input in[4]; in[0].up = true; in[0].power = f == 26; m.step(in); top = std::min(top, m.state().blob[0].pos.y); }
		CHECK(GROUND_PLANE_HEIGHT - top < spring + 1, "springer: the power key does nothing");
	}
	CHECK(peak(POWER_NONE, 20) <= normal + 0.5f, "normal blob: no air jump");
	CHECK(std::fabs(giant - normal) < 1.f, "koloss jumps as high as a normal blob");

	// running speed
	auto run = [](int power) {
		Settings set; set.power[0] = (uint8_t)power;
		Match m({SIDE_LEFT, SIDE_RIGHT}, set);
		State st0 = m.state(); st0.running = true; st0.ballPos = Vector2(600, 100); m.setState(st0);
		float x0 = m.state().blob[0].pos.x;
		for (int f = 0; f < 10; ++f) { Input in[4]; in[0].right = true; m.step(in); }
		return m.state().blob[0].pos.x - x0;
	};
	CHECK(run(POWER_SPRINGER) > run(POWER_NONE) * 1.05f, "springer runs faster");
	CHECK(run(POWER_KOLOSS) < run(POWER_NONE), "koloss runs slower");

	// koloss: bigger, the feet stay on the ground, kept off the net by its size
	CHECK(std::fabs(lowerSphere(Vector2(0, GROUND_PLANE_HEIGHT), POWER_KOLOSS).y + lowerRadius(POWER_KOLOSS)
		- (lowerSphere(Vector2(0, GROUND_PLANE_HEIGHT), POWER_NONE).y + lowerRadius(POWER_NONE))) < 1.f,
		"koloss stands on the ground like any blob");
	CHECK(upperSphere(Vector2(0, 0), POWER_KOLOSS).y - upperRadius(POWER_KOLOSS) < -60, "koloss reaches higher");
	{
		Settings set; set.power[0] = POWER_KOLOSS;
		Match m({SIDE_LEFT, SIDE_RIGHT}, set);
		for (int f = 0; f < 200; ++f) { Input in[4]; in[0].right = true; m.step(in); }
		CHECK(std::fabs(m.state().blob[0].pos.x - (400 - NET_RADIUS - lowerRadius(POWER_KOLOSS))) < 0.5f, "koloss stops at the net by its size");
	}

	// blitz: the ball hits the blob's head; armed (key pressed a few frames before) it leaves faster
	auto hitSpeed = [](int power, int pressAt, bool rally, bool jump = false) {
		Settings set; set.power[0] = (uint8_t)power;
		Match m({SIDE_LEFT, SIDE_RIGHT}, set);
		State st = m.state();
		st.running = rally;
		st.ballPos = Vector2(st.blob[0].pos.x, st.blob[0].pos.y - 150);
		st.ballVel = Vector2(0, 2);
		m.setState(st);
		for (int f = 0; f < 60; ++f)
		{
			Input in[4];
			in[0].power = f == pressAt;
			in[0].up = jump;
			const Vector2 before = m.state().ballVel;
			m.step(in);
			const Vector2 after = m.state().ballVel;
			if (after.y < 0 && before.y > 0)
				return after.length();
		}
		return 0.f;
	};
	const float plain = hitSpeed(POWER_BLITZ, -1, true), smash = hitSpeed(POWER_BLITZ, 2, true);
	std::printf("hit speed: %.1f, smash %.1f\n", plain, smash);
	CHECK(plain > 0 && smash > plain * 1.3f, "blitz: power key just before the hit smashes the ball");
	CHECK(hitSpeed(POWER_NONE, 2, true) < plain * 1.05f, "normal blob: the power key does nothing");
	// the smash's orbs: one when it is there, each own touch adds one up to three, each faster
	{
		PowerState s;
		const int start = s.orbs;
		powerHit(s, POWER_BLITZ, true, false, false);
		const int afterOne = s.orbs;
		powerHit(s, POWER_BLITZ, true, false, false);
		powerHit(s, POWER_BLITZ, true, false, false);
		const int afterThree = s.orbs;
		s.armed = SMASH_WINDOW;
		const float full = powerHit(s, POWER_BLITZ, true, false, false);
		const int afterSmash = s.orbs;
		// while it recharges a touch takes time off the wait, no orb
		powerHit(s, POWER_BLITZ, true, false, false);
		const int recharging = s.orbs;
		std::printf("blitz orbs: %d, after a touch %d, after three %d, smash with them %.2f, then %d (recharging, a touch: %d)\n",
			start, afterOne, afterThree, full, afterSmash, recharging);
		CHECK(start == 1 && afterOne == 2 && afterThree == SMASH_ORBS && afterSmash == SMASH_ORBS && recharging == SMASH_ORBS && !s.charged,
			"blitz: one orb, each own touch adds one up to three, the smash uses them (kept for its effect, no new ones)");
		CHECK(std::fabs(full - SMASH_BOOST_ORB[3]) < 1e-4f && SMASH_BOOST_ORB[1] == SMASH_BOOST
			&& SMASH_BOOST_ORB[2] > SMASH_BOOST_ORB[1] && SMASH_BOOST_ORB[3] > SMASH_BOOST_ORB[2],
			"blitz: the more orbs, the faster the smash");
		// back after the cooldown, and at the serve: one orb; a wasted smash loses them
		PowerState w; w.orbs = 3; w.armed = 1;
		Vector2 vel;
		powerStep(w, POWER_BLITZ, false, false, true, true, vel, 0);
		const bool wasted = !w.charged && w.orbs == 1;
		w.recharge = 1;
		powerStep(w, POWER_BLITZ, false, false, true, true, vel, 0);
		const bool back = w.charged && w.orbs == 1;
		PowerState sv; sv.charged = false; sv.orbs = 2; sv.recharge = 500;
		powerStep(sv, POWER_BLITZ, false, false, true, false, vel, 0);
		PowerState kept; kept.orbs = 3;
		powerStep(kept, POWER_BLITZ, false, false, true, false, vel, 0);
		CHECK(wasted && back && sv.charged && sv.orbs == 1 && kept.orbs == 3,
			"blitz: a wasted smash loses its orbs, back with one, at the serve one (a smash kept keeps them)");
	}
	// in a match: a smash with three orbs against one
	{
		auto smashWith = [](int orbs) {
			Settings set; set.power[0] = POWER_BLITZ;
			Match m({SIDE_LEFT, SIDE_RIGHT}, set);
			State st = m.state();
			st.running = true;
			st.blob[0].power.orbs = (uint8_t)orbs;
			st.ballPos = Vector2(st.blob[0].pos.x, st.blob[0].pos.y - 150);
			st.ballVel = Vector2(0, 2);
			m.setState(st);
			for (int f = 0; f < 60; ++f)
			{
				Input in[4];
				in[0].power = f == 2;
				const Vector2 before = m.state().ballVel;
				m.step(in);
				if (m.state().ballVel.y < 0 && before.y > 0)
					return m.state().ballVel.length();
			}
			return 0.f;
		};
		const float one = smashWith(1), three = smashWith(3);
		std::printf("smash with one orb %.1f, with three %.1f\n", one, three);
		CHECK(std::fabs(three / one - SMASH_BOOST_ORB[3] / SMASH_BOOST_ORB[1]) < 0.03f, "blitz: three orbs smash faster in a match");
	}
	// the serve: the blitz jumps into the hanging ball, the power key pressed pressAt frames before the contact
	// (-1: not at all); returns the ball's speed off the serve and whether the smash is still there after it
	{
		auto serve = [](int before) {
			Settings set; set.power[0] = POWER_BLITZ;
			Match m({SIDE_LEFT, SIDE_RIGHT}, set);
			State st = m.state();
			st.running = false;
			st.servingSide = SIDE_LEFT; st.server[0] = 0;
			st.ballPos = Vector2(st.blob[0].pos.x + 10, st.blob[0].pos.y - 160);
			st.ballVel = Vector2(0, 0);
			m.setState(st);
			// the contact comes at a fixed frame of the jump: find it, then press that many frames before
			int contact = -1;
			{
				Match t = m;
				for (int f = 0; f < 60 && contact < 0; ++f)
				{
					Input in[4]; in[0].up = f >= 3;
					t.step(in);
					if (t.state().running) contact = f;
				}
			}
			for (int f = 0; f < 60; ++f)
			{
				Input in[4]; in[0].up = f >= 3;
				in[0].power = before >= 0 && f == contact - before;
				m.step(in);
				if (m.state().running)
					return std::make_pair(m.state().ballVel.length(), m.state().blob[0].power.charged);
			}
			return std::make_pair(0.f, false);
		};
		const auto plainServe = serve(-1), smashServe = serve(3), missed = serve(SMASH_WINDOW + 8);
		std::printf("serve: plain %.1f, smash armed before it %.1f, armed too early %.1f (smash still there: %d)\n",
			plainServe.first, smashServe.first, missed.first, missed.second);
		CHECK(plainServe.first > 0 && smashServe.first > plainServe.first * 1.3f, "blitz: a smash armed before the serve smashes the serve");
		CHECK(std::fabs(missed.first - plainServe.first) < 0.5f && missed.second,
			"blitz: armed too early before the serve, no smash and none lost");
	}
	// blitz and a dash hit together: the two speed-ups multiply (and the dash turns the ball its way)
	{
		auto combo = [](bool armed, bool dashed) {
			Settings set; set.power[0] = POWER_BLITZ; set.dashMode[0] = DASH_SIDEWAYS; set.dashBoost = true;
			Match m({SIDE_LEFT, SIDE_RIGHT}, set);
			State st = m.state();
			st.running = true;
			Blob& b = st.blob[0];
			b.dash = Dash();
			if (dashed) { b.dash.age = DASH_FRAMES + 1; b.dash.dx = 1; }   // just after a dash, in its grace frames
			b.squish = 0;
			st.ballPos = Vector2(b.pos.x + 5, b.pos.y - BLOBBY_UPPER_SPHERE - (BALL_RADIUS + BLOBBY_UPPER_RADIUS) + 2);
			st.ballVel = Vector2(0, 0);
			m.setState(st);
			Input in[2];
			in[0].power = armed;          // pressed in the frame of the hit: armed before the hit is done
			m.step(in);
			return m.state().ballVel.length();
		};
		const float p0 = combo(false, false), pd = combo(false, true), pb = combo(true, false), pbd = combo(true, true);
		std::printf("blitz + dash hit: plain %.2f, dash %.2f (x%.3f), blitz %.2f (x%.3f), both %.2f (x%.3f, expected x%.4f)\n",
			p0, pd, pd / p0, pb, pb / p0, pbd, pbd / p0, DASH_HIT_BOOST * SMASH_BOOST);
		CHECK(std::fabs(pbd / p0 - DASH_HIT_BOOST * SMASH_BOOST) < 0.01f, "blitz and a dash hit: the speed-ups multiply");
	}
	// the CPU players' dash planner (BotDash.h)
	{
		DashView v;
		v.me = Vector2(100, GROUND_PLANE_HEIGHT);
		v.ball = Vector2(300, 150);
		v.ballVel = Vector2(0, 9);       // comes down fast, 200 px away: running is too slow
		v.oppX = 600;
		v.opp = Vector2(600, GROUND_PLANE_HEIGHT);
		v.runDir = 1;                    // the bot runs for it already
		v.mode = DASH_SIDEWAYS;
		const DashChoice far = botDash(v);
		DashView there = v;
		there.me.x = 290;
		const DashChoice near = botDash(there);
		DashView beginner = v;
		beginner.level = 0;
		DashView off = v;
		off.mode = DASH_OFF;
		std::printf("dash planner: far ball %s (%d, %d, gain %.2f), under it %s, beginner %s, dash off %s\n",
			far.dash ? "dashes" : "no dash", far.dx, far.dy, far.gain, near.dash ? "dashes" : "no dash",
			botDash(beginner).dash ? "dashes" : "no dash", botDash(off).dash ? "dashes" : "no dash");
		CHECK(far.dash && far.dx == 1 && far.dy == 0, "dash planner: dashes for a ball running would not reach");
		CHECK(!near.dash, "dash planner: no dash when the bot gets there anyway");
		CHECK(!botDash(beginner).dash && !botDash(off).dash, "dash planner: never for a beginner, nor if the side may not dash");
		CHECK(botFlat(Vector2(15, -3), 1) && botFlat(Vector2(12, 6), 1) && !botFlat(Vector2(5, -15), 1) && !botFlat(Vector2(-12, -3), 1),
			"dash planner: a flat attack is towards the opponents, at most about 35 degrees up");
	}
	// koloss: heavy hits
	const float jumpHit = hitSpeed(POWER_NONE, -1, true, true), heavyHit = hitSpeed(POWER_KOLOSS, -1, true, true);
	std::printf("jump hit: normal %.1f, koloss %.1f, koloss from the ground %.1f\n", jumpHit, heavyHit, hitSpeed(POWER_KOLOSS, -1, true));
	CHECK(jumpHit > 0 && heavyHit > jumpHit * 1.07f && heavyHit < jumpHit * 1.13f, "koloss hits 10 % faster in the air");
	CHECK(std::fabs(hitSpeed(POWER_KOLOSS, -1, true) - plain) < 0.3f, "koloss hits from the ground like a normal blob");
	{
		// a spike from above and the net side lands on the head of the right blob
		// fast: the incoming ball this many times as fast (from above and the net side all the same)
		auto receive = [](bool heavy, float fast = 1.f) {
			Settings set; set.power[0] = POWER_KOLOSS;
			Match m({SIDE_LEFT, SIDE_RIGHT}, set);
			State st = m.state();
			st.running = true;
			st.blob[0].power.heavy = heavy;
			st.ballPos = Vector2(st.blob[1].pos.x - 20 * fast, st.blob[1].pos.y - 170);
			st.ballVel = Vector2(4, 11) * fast;
			m.setState(st);
			for (int f = 0; f < 40; ++f)
			{
				Input in[4];
				m.step(in);
				if (m.state().ballVel.y < 0)
					return std::make_pair(m.state().ballVel, m.state());
			}
			return std::make_pair(Vector2(0, 0), m.state());
		};
		const auto plainRecv = receive(false), heavyRecv = receive(true);
		std::printf("receive of a spike: normal ball (%.1f, %.1f), heavy ball (%.1f, %.1f)\n", plainRecv.first.x, plainRecv.first.y,
			heavyRecv.first.x, heavyRecv.first.y);
		CHECK(heavyRecv.first.y > plainRecv.first.y + 4 && heavyRecv.first.x > plainRecv.first.x + 1,
			"koloss: a heavy ball received goes out lower and is pushed on");
		CHECK(!heavyRecv.second.blob[0].power.heavy && heavyRecv.second.blob[1].power.fx == FX_HEAVY,
			"koloss: the receive takes the weight off the ball");
		// the weight goes with the ball's speed: a heavy ball a teammate dash-smashed on (dash hit 1.25, smash 1.4,
		// the koloss's 1.1 within the team's cap: about twice as fast) pushes on more than twice as hard; it goes
		// out lower at least as much (no more: HEAVY_KEEP, the receive still rises)
		{
			const float fast = 2.f;   // a dash hit's 1.25 times a team's 1.6 (faster still, the receive's own angle turns)
			const auto plainFast = receive(false, fast), heavyFast = receive(true, fast);
			const float pushNormal = heavyRecv.first.x - plainRecv.first.x, pushFast = heavyFast.first.x - plainFast.first.x;
			const float lowNormal = heavyRecv.first.y - plainRecv.first.y, lowFast = heavyFast.first.y - plainFast.first.y;
			std::printf("heavy receive, ball %.1f times as fast: pushed on %.1f (normal ball %.1f), lower by %.1f (%.1f)\n",
				fast, pushFast, pushNormal, lowFast, lowNormal);
			CHECK(pushFast > pushNormal * 2 && lowFast >= lowNormal - 0.1f,
				"koloss: the faster the heavy ball comes, the harder it pushes the receive");
		}
		// a heavy drive met with the side of the head: the carried speed must not turn it into a dead ball
		{
			PowerState owner, receiver; owner.heavy = true;
			const Vector2 side = heavyReceive(owner, receiver, Vector2(10, 8), Vector2(-14, 8));
			owner.heavy = true;
			const Vector2 spike = heavyReceive(owner, receiver, Vector2(2.9f, -12.8f), Vector2(4, 13));
			std::printf("heavy receive: side of the head (%.1f, %.1f), spike (%.1f, %.1f)\n", side.x, side.y, spike.x, spike.y);
			CHECK(side.x >= 5.4f && side.y <= 8.f, "koloss: a heavy ball off the side of the head still goes forward, no steeper than a normal one");
			CHECK(spike.y <= -7.f, "koloss: a received heavy spike still goes up");
		}
		// 2 on 2: a teammate's touch keeps the ball heavy (no effect on the teammate), for the opponents
		{
			Settings set; set.power[0] = POWER_KOLOSS;
			Match m({SIDE_LEFT, SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT}, set);
			State st = m.state();
			st.running = true;
			st.blob[0].power.heavy = true;
			st.ballPos = Vector2(st.blob[1].pos.x - 20, st.blob[1].pos.y - 170);
			st.ballVel = Vector2(4, 11);
			m.setState(st);
			for (int f = 0; f < 40 && m.state().ballVel.y >= 0; ++f)
			{
				Input in[4];
				m.step(in);
			}
			CHECK(m.state().blob[0].power.heavy && m.state().blob[1].power.fx != FX_HEAVY && m.state().ballVel.y < 0,
				"koloss: a heavy ball touched by a teammate stays heavy");
		}
		// a team's power hits stay with the ball and stack: the speed of the next touch (blob 1, the left
		// back blob) with the ball carrying boost from boostSlot's hit; smash: blob 1 is a blitz with its smash armed
		{
			auto next = [](int boost, int boostSlot, bool smash) {
				Settings set; set.power[1] = smash ? POWER_BLITZ : POWER_NONE;
				Match m({SIDE_LEFT, SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT}, set);
				State st = m.state();
				st.running = true;
				st.boost = boost;
				st.boostSlot = boostSlot;
				st.blob[1].power.armed = smash ? SMASH_WINDOW : 0;
				st.ballPos = Vector2(st.blob[1].pos.x - 20, st.blob[1].pos.y - 170);
				st.ballVel = Vector2(4, 11);
				m.setState(st);
				for (int f = 0; f < 40 && m.state().ballVel.y >= 0; ++f)
				{
					Input in[4];
					m.step(in);
				}
				return std::make_pair(m.state().ballVel.length(), m.state().boost);
			};
			const float plain = next(100, -1, false).first;
			const float carried = next(140, 0, false).first, fromOpp = next(140, 2, false).first, own = next(140, 1, false).first;
			const auto stack = next(110, 0, true), capped = next(150, 0, true);
			std::printf("next touch: plain %.1f, plain after a teammate's smash %.1f, the opponents' %.1f, its own %.1f, "
				"heavy hit + smash %.1f (boost %d), smash on a stacked ball %.1f (boost %d)\n",
				plain, carried, fromOpp, own, stack.first, stack.second, capped.first, capped.second);
			CHECK(std::fabs(carried / plain - 1) < 0.02f && next(140, 0, false).second == 100,
				"power: a plain touch after a teammate's smash hits as any, the ball's boost gone");
			CHECK(std::fabs(fromOpp / plain - 1) < 0.02f && std::fabs(own / plain - 1) < 0.02f,
				"power: no carry from the opponents or from the own hit before");
			CHECK(stack.second == 154 && std::fabs(stack.first / plain - 1.54f) < 0.03f, "power: a smash on a koloss's hit stacks");
			CHECK(capped.second == BOOST_MAX, "power: a team's stack is capped");
		}
		// which koloss hits are heavy: a spike (a left blob, half court 400, net at x 400)
		{
			auto heavyFor = [](bool air, Vector2 out, float netDist) {
				PowerState s; s.heavy = true;
				powerHeavy(s, POWER_KOLOSS, true, air, out, 1.f, netDist, 400);
				return s.heavy;
			};
			CHECK(heavyFor(true, Vector2(12, 5), 80), "koloss: a spike down from the front zone is heavy");
			CHECK(heavyFor(true, Vector2(12, -5), 80), "koloss: a flat spike from the front zone is heavy");
			CHECK(!heavyFor(true, Vector2(6, -12), 80), "koloss: a high ball from the front zone is not heavy");
			CHECK(heavyFor(true, Vector2(13, -2), 300), "koloss: a flat drive from the back is heavy");
			CHECK(!heavyFor(true, Vector2(9, -9), 300), "koloss: a lob from the back is not heavy");
			CHECK(!heavyFor(false, Vector2(12, 5), 80), "koloss: a hit from the ground is not heavy");
			CHECK(!heavyFor(true, Vector2(-12, 5), 80), "koloss: a ball back to its own side is not heavy");
		}
		// springer: a hit in the air running forward leaves faster, with its effect
		{
			PowerState s;
			const float swift = powerHit(s, POWER_SPRINGER, true, true, true);
			CHECK(swift > 1.05f && s.fx == FX_SMASH, "springer: a hit in the air on the run is faster");
			PowerState t;
			CHECK(powerHit(t, POWER_SPRINGER, true, true, false) == 1.f && powerHit(t, POWER_SPRINGER, true, false, true) == 1.f
				&& t.fx == FX_NONE, "springer: standing or from the ground a normal hit");
		}
	}
	{
		// the stomp: jump, dive at the top; a low ball next to the koloss bounces up, once per rally
		auto stomp = [](bool press, bool second) {
			Settings set; set.power[0] = POWER_KOLOSS;
			Match m({SIDE_LEFT, SIDE_RIGHT}, set);
			State st = m.state();
			st.running = true;
			if (second) st.blob[0].power.charged = false;
			st.ballPos = Vector2(st.blob[0].pos.x + 120, 330);
			st.ballVel = Vector2(0, 3);
			m.setState(st);
			int landed = -1;
			for (int f = 0; f < 60; ++f)
			{
				Input in[4];
				in[0].up = f == 0;
				in[0].power = press && f == 8;
				State keep = m.state();
				keep.ballPos = Vector2(keep.blob[0].pos.x + 120, 380);   // hold the ball low until the landing
				if (landed < 0) { keep.ballVel = Vector2(0, 3); m.setState(keep); }
				m.step(in);
				if (landed < 0 && (m.state().blob[0].power.fx == FX_STOMP || m.state().blob[0].power.fx == FX_LAND)
					&& m.state().blob[0].power.fxAge == 0)
					return m.state().ballVel.y;
			}
			return 99.f;
		};
		const float lifted = stomp(true, false), plainLand = stomp(false, false), again = stomp(true, true);
		std::printf("stomp: ball speed up after the landing %.1f (plain landing %.1f, second stomp %.1f)\n", lifted, plainLand, again);
		CHECK(lifted <= STOMP_LIFT + 0.5f, "koloss: a stomp lifts a low ball next to it");
		CHECK(plainLand > 0 && again > 0, "koloss: no lift from a plain landing or a second stomp in the rally");
		// the faster it lands, the further it reaches: as a dive from the top of a jump, from 400 px up, out of a
		// down dash (its 35 px a frame)
		auto landing = [](float from) { return std::sqrt(STOMP_SPEED * STOMP_SPEED + 2 * GRAVITATION * from); };
		PowerState low, high, dashed;
		low.stompSpeed = (uint8_t)(landing(STOMP_HEIGHT) * 4);
		high.stompSpeed = (uint8_t)(landing(400) * 4);
		dashed.stompSpeed = (uint8_t)(DASH_SPEED_DOWN * 4);
		std::printf("stomp reach: from the top of a jump %.0f, from 400 up %.0f, out of a down dash %.0f\n",
			STOMP_REACH * stompReach(low), STOMP_REACH * stompReach(high), STOMP_REACH * stompReach(dashed));
		CHECK(std::fabs(stompReach(low) - 1) < 0.03f, "koloss: a stomp from the top of a jump reaches as far as before");
		CHECK(STOMP_REACH * stompReach(low) < 200 && STOMP_REACH * stompReach(high) > 300,
			"koloss: a stomp that lands faster reaches further");
	}
	{
		PowerState a, b;
		a.heavy = true; a.stomping = true; a.armed = 16; a.charged = false; a.stompSpeed = 77; a.recharge = 1000; a.orbs = 3;
		uint8_t buf[PowerState::PACKED]; a.pack(buf); b.unpack(buf);
		CHECK(b.heavy && b.stomping && b.armed == 16 && !b.charged && b.stompSpeed == 77 && b.recharge == 1000 && b.orbs == 3,
			"the power state goes through the network");
	}
	{
		Settings set; set.power[0] = POWER_BLITZ;
		Match m({SIDE_LEFT, SIDE_RIGHT}, set);
		State st = m.state(); st.running = true; st.ballPos = Vector2(600, 200); m.setState(st);
		for (int f = 0; f < SMASH_WINDOW + 3; ++f) { Input in[4]; in[0].power = f == 0; m.step(in); }
		CHECK(!m.state().blob[0].power.charged, "blitz: a press without a hit wastes the smash");
		st = m.state(); st.running = false; m.setState(st);
		Input none[4]; m.step(none);
		CHECK(m.state().blob[0].power.charged, "blitz: recharged while the ball waits for the serve");
		// in a long rally: back after the cooldown
		st = m.state(); st.running = true; st.ballPos = Vector2(600, 200); m.setState(st);
		for (int f = 0; f < SMASH_WINDOW + 3; ++f) { Input in[4]; in[0].power = f == 0; m.step(in); }
		bool early = false;
		for (int f = 0; f < SMASH_COOLDOWN - 10; ++f)
		{
			State hold = m.state(); hold.ballPos = Vector2(600, 200); hold.ballVel = Vector2(0, 0); m.setState(hold);
			Input in[4]; m.step(in);
			early = early || m.state().blob[0].power.charged;
		}
		for (int f = 0; f < 20; ++f)
		{
			State hold = m.state(); hold.ballPos = Vector2(600, 200); hold.ballVel = Vector2(0, 0); m.setState(hold);
			Input in[4]; m.step(in);
		}
		CHECK(!early && m.state().blob[0].power.charged, "blitz: the smash is back 15 s later in the same rally");
		// building charge: each touch takes 2.5 s off the wait; the touch that smashes does not
		{
			PowerState s; s.charged = false; s.recharge = SMASH_COOLDOWN;
			powerHit(s, POWER_BLITZ, true, false, false);
			CHECK(s.recharge == SMASH_COOLDOWN - TOUCH_CHARGE, "blitz: a touch takes 2.5 s off the wait");
			for (int k = 0; k < 6; ++k) powerHit(s, POWER_BLITZ, true, false, false);
			Vector2 vel; powerStep(s, POWER_BLITZ, false, false, true, true, vel, 0);
			CHECK(s.charged, "blitz: six touches bring the smash back");
			PowerState u; u.charged = false; u.recharge = 500;
			powerHit(u, POWER_BLITZ, false, false, false);
			CHECK(u.recharge == 500, "blitz: no charge from touches outside a rally");
		}
	}

	// the CPU players use their powers
	{
		Settings set; set.power[0] = POWER_SPRINGER; set.power[1] = POWER_BLITZ; set.scoreToWin = 99;
		Match m({SIDE_LEFT, SIDE_RIGHT}, set);
		Bot bots[2] = {Bot(1), Bot(1)};
		int air = 0, smash = 0;
		{
			// a koloss bot against a normal one: heavy receives happen, and it stomps
			Settings ks; ks.power[0] = POWER_KOLOSS; ks.scoreToWin = 99;
			Match km({SIDE_LEFT, SIDE_RIGHT}, ks);
			Bot kb[2] = {Bot(1), Bot(1)};
			int heavy = 0, stomps = 0;
			for (int f = 0; f < 75 * 300; ++f)
			{
				Input in[4];
				for (int i = 0; i < 2; ++i) in[i] = kb[i].think(km, i);
				km.step(in);
				heavy += km.state().blob[1].power.fx == FX_HEAVY && km.state().blob[1].power.fxAge == 0;
				stomps += km.state().blob[0].power.fx == FX_STOMP && km.state().blob[0].power.fxAge == 0;
			}
			std::printf("koloss bot in 5 minutes: %d heavy balls received by the other side, %d stomps, score %d:%d\n",
				heavy, stomps, km.state().score[0], km.state().score[1]);
			CHECK(heavy > 4, "koloss: its spikes come over heavy");
		}
		for (int f = 0; f < 75 * 600; ++f)
		{
			Input in[4];
			for (int i = 0; i < 2; ++i) in[i] = bots[i].think(m, i);
			m.step(in);
			air += m.state().blob[0].power.fx == FX_AIRJUMP && m.state().blob[0].power.fxAge == 0;
			smash += m.state().blob[1].power.fx == FX_SMASH && m.state().blob[1].power.fxAge == 0;
		}
		// over ten minutes (a few long rallies alone can leave a blitz without a flat ball for its smash)
		std::printf("bots in 10 minutes: %d air jumps, %d smashes, score %d:%d\n", air, smash, m.state().score[0], m.state().score[1]);
		CHECK(air > 20 && smash >= 4, "CPU players use their powers");
	}

	// the power state goes through the network unchanged
	{
		Settings set; set.power[0] = POWER_SPRINGER; set.power[1] = POWER_BLITZ;
		Match m({SIDE_LEFT, SIDE_RIGHT}, set);
		State st = m.state(); st.running = true; m.setState(st);
		for (int f = 0; f < 30; ++f) { Input in[4]; in[0].up = f != 11; in[1].power = f == 20; m.step(in); }
		RakNet::BitStream bs;
		writeState(bs, m.state());
		State back = m.state();
		back.blob[0].power = PowerState(); back.blob[1].power = PowerState();
		bool ok = readState(bs, back);
		const int P = PowerState::PACKED;
		uint8_t a[P], b[P], c[P], d[P];
		m.state().blob[0].power.pack(a); back.blob[0].power.pack(b);
		m.state().blob[1].power.pack(c); back.blob[1].power.pack(d);
		CHECK(ok && std::memcmp(a, b, P) == 0 && std::memcmp(c, d, P) == 0 && !m.state().blob[0].power.airJump && m.state().blob[1].power.armed > 0,
			"power state survives the network");
	}
}

// ---------------------------------------------------------------- network
// scenario: A creates a room, B (and C) join, A fills the rest with bots, everybody plays
// with the team bot brain on its own predicted match. Optionally B leaves halfway.
static int network(const char* host, int port, Mode mode, int seconds, bool leaveHalfway)
{
	// TEAMTEST_TOUCH=x: client 0 steers like the touch screen towards a fixed x (no jumps),
	// the only human; reports how much its blob moves once it is there
	const char* touchEnv = std::getenv("TEAMTEST_TOUCH");
	const float touchX = touchEnv ? (float)std::atof(touchEnv) : -1;
	const int humans = touchEnv ? 1 : mode == Mode::ONE_VS_ONE ? 2 : (mode == Mode::TWO_VS_ONE ? 2 : 3);
	double updUs = 0; int updN = 0;
	float lastDisp = -1, lastPred = -1; double dispMove = 0, predMove = 0; int idleFrames = 0, flips = 0, lastDir = 0;
	std::vector<std::unique_ptr<team::Client>> cl;
	std::vector<Bot> brains;
	// TEAMTEST_HOLD=n: every player keeps an input at least n frames (people do not change keys every frame);
	// TEAMTEST_DELAY=d: every player's client uses an input delay of d frames
	const int hold = std::getenv("TEAMTEST_HOLD") ? std::atoi(std::getenv("TEAMTEST_HOLD")) : 1;
	const int inputDelay = std::getenv("TEAMTEST_DELAY") ? std::atoi(std::getenv("TEAMTEST_DELAY")) : 0;
	std::vector<Input> held(4);
	std::vector<int> heldFor(4, 0);
	// what client 0 draws for each frame, and the server's truth for it
	struct Pos { Vector2 blob[4]; Vector2 ball; bool valid = false; bool running = false; };
	std::map<unsigned, Pos> drawn, truth;
	// TEAMTEST_SMOOTH="blob,ball;blob,ball;...": other smoothing values, redone on the same corrections as the
	// client's own (BLOBBY_NET_SMOOTH or the built-in), so every variant sees the same match
	struct Variant { float blob, ball; Vector2 off[5]; std::map<unsigned, Pos> drawn; };
	std::vector<Variant> variants;
	float baseBlob = 0.85f, baseBall = 0.80f;
	if (const char* e = std::getenv("BLOBBY_NET_SMOOTH")) std::sscanf(e, "%f,%f", &baseBlob, &baseBall);
	if (const char* e = std::getenv("TEAMTEST_SMOOTH"))
	{
		std::string list = e;
		for (size_t p0 = 0; p0 < list.size();)
		{
			size_t p1 = list.find(';', p0);
			std::string one = list.substr(p0, p1 == std::string::npos ? std::string::npos : p1 - p0);
			Variant v{};
			if (std::sscanf(one.c_str(), "%f,%f", &v.blob, &v.ball) == 2) variants.push_back(v);
			if (p1 == std::string::npos) break;
			p0 = p1 + 1;
		}
	}
	Vector2 lastOff[5];
	unsigned lastPredFrame = 0, lastConfFrame = 0;
	for (int i = 0; i < humans; ++i)
	{
		cl.emplace_back(new team::Client());
		cl.back()->connect(host, port, "bot" + std::to_string(i), 0x3060ff);
		cl.back()->setInputDelay(inputDelay);
		brains.emplace_back(1);
	}
	// a spectator: watches the running room, writes one message, must see the states
	std::unique_ptr<team::Client> watcher(new team::Client());
	watcher->connect(host, port, "watcher", 0xffffff);
	int watchPhase = 0, watchStates = 0; unsigned lastWatchFrame = 0;
	Settings set;
	set.width = 1000;
	set.maxTouches = 1;   // short rallies, so the test ends; the netcode is what is tested here
	set.scoreToWin = std::getenv("TEAMTEST_POINTS") ? std::atoi(std::getenv("TEAMTEST_POINTS")) : 3;   // longer matches measure better
	auto t0 = std::chrono::steady_clock::now();
	auto next = t0;
	int phase = 0, tick = 0, leftAt = -1;
	double ownSum = 0, otherSum = 0; int corrN = 0; float ownMax = 0;
	int aheadMin = 999, aheadMax = -999;
	double aheadSum = 0; int aheadN = 0;
	bool started = false, sawBotReplace = false, rejoinSent = false, rejoined = false;
	int leftSeat = -1;
	while (std::chrono::steady_clock::now() - t0 < std::chrono::seconds(seconds))
	{
		tick++;
		for (size_t i = 0; i < cl.size(); ++i)
		{
			team::Client& c = *cl[i];
			Input in;
			if (c.status() == team::Client::Status::PLAYING && c.predictedMatch())
			{
				if (i == 0 && touchX >= 0)
				{
					float x = c.predicted().blob[c.mySeat()].pos.x;
					if (touchX > x + BLOBBY_SPEED) in.right = true;
					else if (touchX < x - BLOBBY_SPEED) in.left = true;
				}
				else
				{
					Input want = brains[i].think(*c.predictedMatch(), c.mySeat());
					if (++heldFor[i] >= hold) { held[i] = want; heldFor[i] = 0; }
					in = held[i];
				}
			}
			auto u0 = std::chrono::steady_clock::now();
			c.update(in);
			if (i == 0) updUs += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - u0).count(), updN++;
		}
		watcher->update(Input());
		if (watchPhase == 0 && cl[0]->status() == team::Client::Status::PLAYING && cl[0]->myRoom())
		{
			watcher->watch(cl[0]->myRoom());
			watchPhase = 1;
		}
		if (watchPhase >= 1 && watcher->status() == team::Client::Status::PLAYING && watcher->confirmed().frame != lastWatchFrame)
		{
			lastWatchFrame = watcher->confirmed().frame;
			if (++watchStates == 100) { watcher->chat("nice rally"); cl[0]->chat("go left", true); watchPhase = 2; }
		}
		team::Client& a = *cl[0];
		if (phase == 0 && a.status() == team::Client::Status::LOBBY && cl.back()->status() == team::Client::Status::LOBBY)
		{
			a.create(mode, set);
			phase = 1;
		}
		else if (phase == 1 && a.myRoom())
		{
			for (size_t i = 1; i < cl.size(); ++i) cl[i]->join(a.myRoom());
			phase = 2;
		}
		else if (phase == 2 && a.myRoomInfo() && a.myRoomInfo()->kind.size() - a.myRoomInfo()->freeSeats() >= (size_t)humans + (std::getenv("TEAMTEST_EXTRA") ? std::atoi(std::getenv("TEAMTEST_EXTRA")) : 0))
		{
			for (int k = a.myRoomInfo()->freeSeats(); k > 0; --k) a.addBot();
			phase = 3;
		}
		else if (phase == 3 && a.myRoomInfo() && a.myRoomInfo()->freeSeats() == 0)
		{
			// a room never starts by itself: a player starts it
			a.begin();
			phase = 4;
		}
		if (a.status() == team::Client::Status::PLAYING)
		{
			started = true;
			if (a.confirmed().frame > 75 * 3) { aheadSum += a.framesAhead(); aheadN++; }
			if (tick % 75 == 0)
			{
				aheadMin = std::min(aheadMin, a.framesAhead());
				aheadMax = std::max(aheadMax, a.framesAhead());
			}
			if (touchX >= 0)
			{
				float d = a.display().blob[a.mySeat()].pos.x, p = a.predicted().blob[a.mySeat()].pos.x;
				if (lastDisp >= 0 && std::fabs(p - touchX) < 40 && a.confirmed().frame > 150)
				{
					idleFrames++;
					dispMove += std::fabs(d - lastDisp);
					predMove += std::fabs(p - lastPred);
					int dir = d > lastDisp + 0.01f ? 1 : d < lastDisp - 0.01f ? -1 : 0;
					if (dir && lastDir && dir != lastDir) flips++;
					if (dir) lastDir = dir;
				}
				lastDisp = d; lastPred = p;
			}
			ownSum += a.ownCorrection(); otherSum += a.lastCorrection(); corrN++;
			{
				// the picture of this tick, and the newest server state
				Pos d; State ds = a.display();
				for (int s2 = 0; s2 < ds.slots; ++s2) d.blob[s2] = ds.blob[s2].pos;
				d.ball = ds.ballPos; d.valid = true;
				drawn[a.predictedFrame()] = d;
				// the variants: the correction of this tick from the client's own offsets, then smoothed their way
				// (the client only smooths when it advanced: a new frame or a new server state)
				const State& ps = a.predicted();
				const bool advanced = a.predictedFrame() != lastPredFrame || a.confirmed().frame != lastConfFrame;
				lastPredFrame = a.predictedFrame(); lastConfFrame = a.confirmed().frame;
				Vector2 off[5];
				for (int s2 = 0; s2 < ds.slots; ++s2) off[s2] = ds.blob[s2].pos - ps.blob[s2].pos;
				off[4] = ds.ballPos - ps.ballPos;
				for (auto& v : variants)
				{
					Pos vd;
					for (int k = 0; k < 5; ++k)
					{
						if (k >= ds.slots && k < 4) continue;
						const float base = k == 4 ? baseBall : baseBlob, mine = k == 4 ? v.ball : v.blob;
						if (advanced)
						{
							// off = (last + corr) * base  =>  corr = off / base - last
							const Vector2 corr = off[k].scale(1.f / base) - lastOff[k];
							v.off[k] = (v.off[k] + corr).scale(mine);
							if (v.off[k].length() > 150.f) v.off[k] = Vector2();
						}
						if (k < 4) vd.blob[k] = ps.blob[k].pos + v.off[k];
						else vd.ball = ps.ballPos + v.off[k];
					}
					vd.valid = true;
					v.drawn[a.predictedFrame()] = vd;
				}
				for (int k = 0; k < 5; ++k) lastOff[k] = off[k];
				Pos t; const State& cs = a.confirmed();
				for (int s2 = 0; s2 < cs.slots; ++s2) t.blob[s2] = cs.blob[s2].pos;
				t.ball = cs.ballPos; t.valid = true; t.running = cs.running && cs.ballValid;
				truth[cs.frame] = t;
			}
			ownMax = std::max(ownMax, a.ownCorrection());
			if (leaveHalfway && leftAt < 0 && a.confirmed().frame > 75 * 5 && cl.size() > 1)
			{
				leftSeat = cl[1]->mySeat();
				cl[1]->leave();
				leftAt = tick;
			}
			if (leftAt > 0)
				for (int s2 = 0; s2 < a.seats(); ++s2)
					if (a.isBot(s2) && a.name(s2) == cl[1]->myName() + " (BOT)") sawBotReplace = true;
			// 3 seconds later the player comes back: takes the bot's place again
			if (leftAt > 0 && !rejoinSent && tick > leftAt + 225 && sawBotReplace)
			{
				cl[1]->take(a.myRoom(), leftSeat);
				rejoinSent = true;
			}
			if (rejoinSent && !rejoined && cl[1]->status() == team::Client::Status::PLAYING && cl[1]->mySeat() == leftSeat
				&& !a.isBot(leftSeat) && a.name(leftSeat) == cl[1]->myName())
				rejoined = true;
		}
		if (started && a.status() == team::Client::Status::ENDED)
			break;
		// TEAMTEST_TICK_US=20000 draws like a slow phone (50 frames a second)
		static const long tickUs = std::getenv("TEAMTEST_TICK_US") ? std::atol(std::getenv("TEAMTEST_TICK_US")) : 13333;
		next += std::chrono::microseconds(tickUs);
		std::this_thread::sleep_until(next);
	}
	// the end message reaches the other clients a moment later
	for (int k = 0; k < 300 && cl.size() > 1 && cl[1]->status() != team::Client::Status::ENDED; ++k)
	{
		for (auto& c : cl) c->update(Input());
		std::this_thread::sleep_for(std::chrono::milliseconds(13));
	}
	team::Client& a = *cl[0];
	{
		// error: drawn against true position, for the other players and the ball; jerk: how much more the
		// drawn movement changes from frame to frame than the true one (only frames drawn one after another)
		const int me = a.mySeat();
		auto evaluate = [&](const std::map<unsigned, Pos>& drawnMap, const std::string& label) {
		double errBlob = 0, errBall = 0, jerkBlob = 0, jerkBall = 0; int nErr = 0, nJerk = 0;
		for (auto& kv : drawnMap)
		{
			auto t = truth.find(kv.first);
			if (t == truth.end() || kv.first < 75 * 3 || !t->second.running) continue;   // only while a rally runs
			int others = 0; double e = 0;
			for (int s2 = 0; s2 < a.seats(); ++s2)
				if (s2 != me) { e += (kv.second.blob[s2] - t->second.blob[s2]).length(); others++; }
			errBlob += others ? e / others : 0;
			errBall += (kv.second.ball - t->second.ball).length();
			nErr++;
			auto d1 = drawnMap.find(kv.first - 1), d2 = drawnMap.find(kv.first - 2);
			auto t1 = truth.find(kv.first - 1), t2 = truth.find(kv.first - 2);
			if (d1 == drawnMap.end() || d2 == drawnMap.end() || t1 == truth.end() || t2 == truth.end()) continue;
			auto acc = [](Vector2 a0, Vector2 a1, Vector2 a2) { return (a0 - a1 - a1 + a2).length(); };
			const float ballTrue = acc(t->second.ball, t1->second.ball, t2->second.ball);
			if (ballTrue > 40) continue;   // a serve or reset: the ball jumps in truth too
			double jb = 0;
			for (int s2 = 0; s2 < a.seats(); ++s2)
				if (s2 != me) jb += acc(kv.second.blob[s2], d1->second.blob[s2], d2->second.blob[s2]) - acc(t->second.blob[s2], t1->second.blob[s2], t2->second.blob[s2]);
			jerkBlob += jb / std::max(1, a.seats() - 1);
			jerkBall += acc(kv.second.ball, d1->second.ball, d2->second.ball) - ballTrue;
			nJerk++;
		}
		std::printf("network %s: %sdrawn vs true: other blobs off by %.1f px, ball by %.1f px on average; extra jerk blobs %.2f, ball %.2f px/frame^2 (%d frames, %d in a row)\n",
			modeName(mode), label.c_str(), nErr ? errBlob / nErr : 0, nErr ? errBall / nErr : 0, nJerk ? jerkBlob / nJerk : 0, nJerk ? jerkBall / nJerk : 0, nErr, nJerk);
		};
		evaluate(drawn, "");
		for (auto& v : variants)
		{
			char label[64];
			std::snprintf(label, sizeof label, "smoothing %.2f,%.2f: ", v.blob, v.ball);
			evaluate(v.drawn, label);
		}
	}
	std::printf("network %s: frames ahead on average %.1f\n", modeName(mode), aheadN ? aheadSum / aheadN : 0);
	std::printf("network %s: started %d, score %d:%d, winner %d, frames ahead %d..%d, lead %d, ping %d, "
				"own correction avg %.2f max %.1f, any correction avg %.2f\n",
		modeName(mode), started, a.confirmed().score[0], a.confirmed().score[1], a.winner(), aheadMin, aheadMax,
		a.lead(), a.ping(), corrN ? ownSum / corrN : 0, ownMax, corrN ? otherSum / corrN : 0);
	if (touchX >= 0)
	{
		std::printf("client update: %.0f us average\n", updN ? updUs / updN : 0);
		std::printf("touch idle: %d ticks, shown blob moved %.1f px (%.2f per tick), predicted moved %.1f, direction flips %d\n",
			idleFrames, dispMove, idleFrames ? dispMove / idleFrames : 0, predMove, flips);
		return failures;
	}
	CHECK(started, "network: room filled with players and bots starts");
	{
		bool heard = false;
		for (auto& l : cl[0]->chatLines()) heard |= l.text == "nice rally" && l.name == "watcher";
		std::printf("spectator: %d states, spectating %d, chat heard by a player %d\n", watchStates, watcher->spectating(), heard);
		CHECK(watchStates > 100 && watcher->spectating(), "network: a spectator sees the game");
		CHECK(heard, "network: players see the spectator's message");
		// team message from player 0: its teammates only
		auto got = [](team::Client& c) { for (auto& l : c.chatLines()) if (l.text == "go left" && l.team) return true; return false; };
		bool teamOk = got(*cl[0]) && !got(*watcher);
		int mates = 0, others = 0;
		const int mySide = cl[0]->side(cl[0]->mySeat());
		for (size_t i = 1; i < cl.size(); ++i)
		{
			if (leaveHalfway && i == 1)
				continue;   // left and came back: a new game screen, the chat before it is gone
			bool mate = cl[i]->side(cl[i]->mySeat()) == mySide;
			(mate ? mates : others)++;
			teamOk &= got(*cl[i]) == mate;
		}
		std::printf("team chat: %d teammates, %d opponents, routed right %d\n", mates, others, teamOk);
		CHECK(teamOk, "network: a team message reaches the own team only");
	}
	CHECK(a.status() == team::Client::Status::ENDED && a.winner() >= 0, "network: match is played to the end");
	if (mode == Mode::ONE_VS_ONE)
		CHECK(corrN && ownSum / corrN < 0.5, "network: own blob is predicted exactly (1 vs 1)");
	else
		CHECK(corrN && ownSum / corrN < 3.0, "network: own blob only moves when a teammate bumps it");
	if (leaveHalfway)
	{
		CHECK(sawBotReplace, "network: a bot takes over when a player leaves, named after the player");
		CHECK(rejoined, "network: the player takes the seat back from the bot");
	}
	if (cl.size() > 1)
		CHECK(cl[1]->status() == team::Client::Status::ENDED && cl[1]->winner() == a.winner(), "network: everybody sees the same winner");
	return failures;
}


// scenario: the only player of a 1 vs 1 against a bot loses the connection; the game waits;
// the player connects again under the same name and takes the seat back from the bot
static int dropAndRejoin(const char* host, int port)
{
	auto pump = [](team::Client& c, int ticks, Bot* brain = nullptr) {
		for (int k = 0; k < ticks; ++k)
		{
			Input in;
			if (brain && c.status() == team::Client::Status::PLAYING && c.predictedMatch())
				in = brain->think(*c.predictedMatch(), c.mySeat());
			c.update(in);
			std::this_thread::sleep_for(std::chrono::microseconds(13333));
		}
	};
	std::unique_ptr<team::Client> c(new team::Client());
	c->connect(host, port, "dropper", 0x30c060);
	for (int k = 0; k < 300 && c->status() != team::Client::Status::LOBBY; ++k) pump(*c, 1);
	Settings set; set.scoreToWin = 1;
	c->create(Mode::ONE_VS_ONE, set);
	for (int k = 0; k < 300 && !c->myRoom(); ++k) pump(*c, 1);
	const unsigned short roomId = c->myRoom();
	c->addBot();
	for (int k = 0; k < 300 && c->status() != team::Client::Status::PLAYING; ++k) pump(*c, 1);
	pump(*c, 150);
	const unsigned int droppedAt = c->confirmed().frame;
	const int mySeat = c->mySeat();
	CHECK(c->status() == team::Client::Status::PLAYING && droppedAt > 100, "rejoin: the game runs before the connection drops");
	c.reset();   // gone without leaving the room
	std::this_thread::sleep_for(std::chrono::seconds(2));

	std::unique_ptr<team::Client> back(new team::Client());
	back->connect(host, port, "dropper", 0x30c060);
	for (int k = 0; k < 300 && back->status() != team::Client::Status::LOBBY; ++k) pump(*back, 1);
	bool found = false;
	for (const auto& r : back->rooms())
		if (r.id == roomId && r.running && mySeat >= 0 && mySeat < (int)r.kind.size())
			found = r.kind[mySeat] == team::SEAT_BOT && r.name[mySeat] == "dropper (BOT)";
	CHECK(found, "rejoin: the room waits, a bot named after the player holds the seat");
	back->take(roomId, mySeat);
	for (int k = 0; k < 300 && !(back->status() == team::Client::Status::PLAYING && back->confirmed().frame > 0); ++k) pump(*back, 1);
	const unsigned int resumedAt = back->confirmed().frame;
	std::printf("rejoin: dropped at frame %u, back at frame %u (seat %d)\n", droppedAt, resumedAt, back->mySeat());
	CHECK(back->mySeat() == mySeat && resumedAt >= droppedAt && resumedAt < droppedAt + 75,
		"rejoin: back in the own seat, the game waited meanwhile");
	Bot brain(1);
	for (int k = 0; k < 75 * 60 && back->status() == team::Client::Status::PLAYING; ++k) pump(*back, 1, &brain);
	const State& cs = back->confirmed();
	std::printf("rejoin: at the end status %d, frame %u, score %d:%d, lead %d, running %d, ball (%.0f, %.0f), serving side %d, touches %d/%d, me at (%.0f, %.0f)\n",
		(int)back->status(), cs.frame, cs.score[0], cs.score[1], back->lead(), cs.running, cs.ballPos.x, cs.ballPos.y, cs.servingSide,
		cs.touches[0], cs.touches[1], cs.blob[mySeat].pos.x, cs.blob[mySeat].pos.y);
	CHECK((back->status() == team::Client::Status::ENDED && back->winner() >= 0)
		|| back->confirmed().frame > resumedAt + 75 * 50,
		"rejoin: the game goes on with the player back in it");
	return failures;
}

// a room before its start: two players; it never starts by itself and only for its host; the host's rules
// reach everyone; a smaller mode keeps both players; when the host leaves, the other player is the host
static int roomTest(const char* host, int port)
{
	team::Client a, b;
	a.connect(host, port, "host", 0xff0000);
	b.connect(host, port, "guest", 0x00ff00);
	auto pump = [&](int frames) {
		for (int k = 0; k < frames; ++k)
		{
			a.update(Input()); b.update(Input());
			std::this_thread::sleep_for(std::chrono::milliseconds(13));
		}
	};
	auto waitFor = [&](std::function<bool()> cond, int frames = 300) {
		for (int k = 0; k < frames && !cond(); ++k) pump(1);
		return cond();
	};
	waitFor([&] { return a.status() == team::Client::Status::LOBBY && b.status() == team::Client::Status::LOBBY; });
	Settings set; set.width = 1000;
	a.create(Mode::TWO_VS_TWO, set);
	CHECK(waitFor([&] { return a.myRoomInfo() != nullptr; }), "room: opened");
	CHECK(a.isRoomHost() && a.myRoomSeat() == 0, "room: who opens it is its host, in seat 0");
	const unsigned short id = a.myRoom();
	b.join(id);
	CHECK(waitFor([&] { return b.myRoomInfo() && b.myRoomSeat() > 0; }), "room: a second player sits down");
	CHECK(!b.isRoomHost(), "room: the second player is not the host");
	a.addBot(); a.addBot();
	waitFor([&] { return a.myRoomInfo() && a.myRoomInfo()->freeSeats() == 0; });
	pump(40);
	CHECK(a.status() == team::Client::Status::LOBBY, "room: a full room does not start by itself");
	b.begin();
	pump(40);
	CHECK(a.status() == team::Client::Status::LOBBY, "room: only its host starts it");
	// the bots' blobs: the host's choice, not the guest's
	int bot = -1;
	for (size_t k = 0; k < a.myRoomInfo()->kind.size(); ++k)
		if (a.myRoomInfo()->kind[k] == team::SEAT_BOT) bot = (int)k;
	const int was = a.myRoomInfo()->power[bot];
	b.setBotPower(bot, (was + 1) % team::POWER_COUNT);
	pump(40);
	CHECK(a.myRoomInfo()->power[bot] == was, "room: a guest cannot change a bot's blob");
	a.setBotPower(bot, (was + 2) % team::POWER_COUNT);
	CHECK(waitFor([&] { return b.myRoomInfo() && b.myRoomInfo()->power[bot] == (was + 2) % team::POWER_COUNT; }),
		"room: the host changes a bot's blob, everyone sees it");
	// the guest's rules are refused, the host's reach everyone
	Settings g = a.myRoomInfo()->settings; g.width = 700;
	b.setRoomSettings(Mode::TWO_VS_TWO, g);
	pump(40);
	CHECK(b.myRoomInfo() && (int)b.myRoomInfo()->settings.width == 1000, "room: only the host changes the rules");
	Settings h = a.myRoomInfo()->settings; h.width = 1200; h.scoreToWin = 7;
	a.setRoomSettings(Mode::ONE_VS_ONE, h);
	CHECK(waitFor([&] { return b.myRoomInfo() && b.myRoomInfo()->mode == Mode::ONE_VS_ONE; }), "room: the host's new mode reaches the guest");
	const team::RoomInfo* r = b.myRoomInfo();
	CHECK(r && (int)r->settings.width == 1200 && r->settings.scoreToWin == 7 && r->kind.size() == 2, "room: and its rules");
	CHECK(r && r->kind[0] == team::SEAT_PLAYER && r->kind[1] == team::SEAT_PLAYER && a.myRoomSeat() >= 0 && b.myRoomSeat() >= 0
		&& a.myRoomSeat() != b.myRoomSeat(), "room: 1 vs 1 keeps both players (the bots go)");
	// the host leaves: the guest is the host now, fills the room and starts it
	a.leave();
	CHECK(waitFor([&] { return b.isRoomHost(); }), "room: when the host leaves, the other player is the host");
	b.addBot();
	waitFor([&] { return b.myRoomInfo() && b.myRoomInfo()->freeSeats() == 0; });
	b.begin();
	CHECK(waitFor([&] { return b.myRoomInfo() && b.myRoomInfo()->countdown == 3; }), "room: START counts down (3, 2, 1, FIGHT)");
	b.begin();
	CHECK(waitFor([&] { return b.status() == team::Client::Status::PLAYING; }, 60), "room: START again skips the countdown");
	return failures;
}

int main(int argc, char** argv)
{
	if (argc == 4 && std::strcmp(argv[3], "rejoin") == 0)
	{
		dropAndRejoin(argv[1], std::atoi(argv[2]));
		std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
		return failures ? 1 : 0;
	}
	if (argc >= 4 && std::strcmp(argv[3], "room") == 0)
	{
		roomTest(argv[1], std::atoi(argv[2]));
		std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
		return failures ? 1 : 0;
	}
	if (argc >= 4)
	{
		Mode m = std::strcmp(argv[3], "2v1") == 0 ? Mode::TWO_VS_ONE : std::strcmp(argv[3], "1v1") == 0 ? Mode::ONE_VS_ONE : Mode::TWO_VS_TWO;
		network(argv[1], std::atoi(argv[2]), m, argc > 4 ? std::atoi(argv[4]) : 120, argc > 5 && std::strcmp(argv[5], "leave") == 0);
	}
	else
	{
		engineChecks();
		powerChecks();
		winChecks();
		hitstopChecks();
		{
			Settings mixed; mixed.power[0] = POWER_SPRINGER; mixed.power[1] = POWER_KOLOSS; mixed.power[2] = POWER_BLITZ; mixed.power[3] = POWER_KOLOSS;
			simulate({SIDE_LEFT, SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT}, "sim 2v2 with powers", mixed, 1, 1);
			Settings duel; duel.power[0] = POWER_BLITZ; duel.power[1] = POWER_SPRINGER;
			simulate({SIDE_LEFT, SIDE_RIGHT}, "sim 1v1 blitz vs springer", duel, 1, 1);
		}
		simulate({SIDE_LEFT, SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT}, "sim 2v2");
		simulate({SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT}, "sim 2v1");
		simulate({SIDE_LEFT, SIDE_RIGHT}, "sim 1v1");
		Settings wide; wide.width = 1300; wide.maxTouches = 0;
		simulate({SIDE_LEFT, SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT}, "sim 2v2 court 1300, no touch limit", wide);
		Settings small; small.width = 640; small.maxTouches = 1;
		simulate({SIDE_LEFT, SIDE_RIGHT}, "sim 1v1 court 640, 1 touch", small);
		Settings net; net.width = 1000;
		simulate({SIDE_LEFT, SIDE_RIGHT}, "sim 1v1 court 1000, level 1", net, 1, 1);
		simulate({SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT}, "sim 2v1 court 1000, level 1", net, 1, 1);
		simulate({SIDE_LEFT, SIDE_LEFT, SIDE_RIGHT, SIDE_RIGHT}, "sim 2v2 court 1000, level 1", net, 1, 1);
	}
	std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
	return failures ? 1 : 0;
}
