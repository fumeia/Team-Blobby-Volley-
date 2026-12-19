#include "TeamStates.h"

#include <algorithm>
#include <SDL.h>
#include <iostream>
#include <cctype>
#include <cmath>
#include <cstdlib>

#include "BlobbyApp.h"
#include "IMGUI.h"
#include "InputManager.h"
#include "LocalInputSource.h"
#include "MatchSettings.h"
#include "RenderManager.h"
#include "SoundManager.h"
#include "Ambience.h"
#include "UserConfig.h"
#include "PlayerIdentity.h"
#include "InputDevice.h"
#include "GameConstants.h"
#include "Global.h"
#include "state/OptionsState.h"
#include "state/LocalGameState.h"
#include "state/LobbyStates.h"
#include "state/BotLevels.h"
#include "state/NetworkSearchState.h"
#include "NetworkMessage.h"
#include "FileSystem.h"
#include "GameLogic.h"
#include <cstring>

namespace
{
	const Color TEAM_COLOR[2][2] = { { Color(0, 0, 255), Color(80, 140, 255) },
	                                 { Color(255, 0, 0), Color(255, 120, 80) } };
	const int WIDTH_STEP = 50;
	const int TOUCH_INF = MatchSettings::MAX_TOUCH_SETTING + 1;   // slider position "no limit"

	std::string touchText(int t) { return t == 0 ? "INF" : std::to_string(t); }

	/// the dash part of a room's rules line: DASH SIDE/ALL (left/right), FAST, delay
	std::string dashLine(const team::Settings& s)
	{
		if (s.dashMode[0] == team::DASH_OFF && s.dashMode[1] == team::DASH_OFF)
			return "";
		auto m = [](int mode) { return mode == team::DASH_ALL ? "ALL" : mode == team::DASH_SIDEWAYS ? "SIDE" : "OFF"; };
		std::string t = std::string("   DASH ") + m(s.dashMode[0]);
		if (s.dashMode[1] != s.dashMode[0])
			t += std::string("/") + m(s.dashMode[1]);
		if (s.dashBoost) t += " FAST";
		if (s.dashDelay == team::DELAY_SHORT) t += " SHORT COOLDOWN";
		if (s.dashDelay == team::DELAY_BALL) t += " ONCE PER BALL";
		return t;
	}

	std::string rulesLine(team::Mode m, const team::Settings& s)
	{
		return std::string(team::modeName(m)) + "   COURT " + std::to_string((int)s.width) +
			"   TOUCHES " + touchText(s.maxTouches) + "   TO " + std::to_string(s.scoreToWin) +
			dashLine(s);
	}

	/// view of a team state, for the game and the previews
	CourtView viewOf(const team::State& st, float width, const std::vector<Color>& colors, const uint8_t* powers = nullptr)
	{
		CourtView v;
		v.width = width;
		v.ball = st.ballPos;
		v.ballRot = st.ballRot;
		v.blobs = st.slots;
		for (int i = 0; i < st.slots && i < 4; ++i)
		{
			v.blobPos[i] = st.blob[i].pos;
			v.blobAnim[i] = st.blob[i].anim;
			v.blobColor[i] = i < (int)colors.size() ? colors[i] : Color(255, 255, 255);
			v.blobPower[i] = powers ? powers[i] : 0;
			v.blobPowerState[i] = st.blob[i].power;
			v.blobVel[i] = st.blob[i].vel;
		}
		v.hitstop = st.hitstop;
		return v;
	}

	std::vector<Color> previewColors(const std::vector<int>& sides)
	{
		std::vector<Color> c;
		int n[2] = {0, 0};
		for (int s : sides)
			c.push_back(TEAM_COLOR[s][std::min(n[s]++, 1)]);
		return c;
	}

	/// a team match on the screen (online and local games): the court with the blobs' labels and dash trails
	/// (recent positions of each dashing blob, kept in trail), and the score of scored (online: the confirmed state)
	void drawTeamMatch(IMGUI& imgui, RenderManager& rm, const team::State& st, const team::State& scored, const team::Settings& set,
		const std::vector<Color>& colors, const std::vector<std::string>& labels, const std::vector<bool>& bots,
		std::vector<Vector2> (&trail)[4], const PointShow* points = nullptr)
	{
		CourtView view = viewOf(st, set.width, colors, set.power);
		if (points)
			points->into(view);
		for (int i = 0; i < view.blobs && i < (int)labels.size(); ++i)
			view.label[i] = labels[i];
		// whose serve it is, while the ball hangs: only for a player with a bot for a teammate (the bot goes for the
		// ball only on its turn); two players may both serve, and a lone blob or two bots need no telling
		int serving[2] = {0, 0};   // the serving side's players, bots
		for (int i = 0; i < st.slots && i < (int)bots.size(); ++i)
			if (st.blob[i].side == st.servingSide)
				++serving[bots[i] ? 1 : 0];
		if (st.ballValid && !st.running && st.winner < 0 && serving[0] == 1 && serving[1] == 1)
			for (int i = 0, n = 0; i < view.blobs; ++i)
				if (st.blob[i].side == st.servingSide && n++ == st.server[st.servingSide] && i < (int)labels.size())
					view.label[i] = labels[i].empty() ? "SERVE" : "SERVE: " + labels[i];
		for (int i = 0; i < st.slots && i < 4; ++i)
		{
			auto& t = trail[i];
			if (st.blob[i].dash.running())
			{
				t.push_back(st.blob[i].pos);
				if (t.size() > 12) t.erase(t.begin());
			}
			else if (!t.empty())
				t.erase(t.begin(), t.begin() + std::min<size_t>(2, t.size()));
			for (size_t k = 0; k < t.size(); k += 2)
				view.ghosts.push_back({t[k], i, st.blob[i].anim, 0.08f + 0.42f * (k + 1) / t.size()});
		}
		rm.drawCourt(view);

		imgui.doOverlay(imgui.getNextId(), Vector2(320, 4), Vector2(480, 50), Color(0, 0, 0), 0.45);
		// a point: its side of the score flashes in the scorers' colour
		for (int s = 0; points && s < 2; ++s)
			if (points->flash(s) > 0)
				imgui.doOverlay(imgui.getNextId(), Vector2(s ? 400 : 320, 4), Vector2(s ? 480 : 400, 50), points->color(s),
					0.75f * points->flash(s));
		imgui.doText(imgui.getNextId(), Vector2(390, 9), std::to_string(scored.score[0]), TF_ALIGN_RIGHT);
		imgui.doText(imgui.getNextId(), Vector2(400, 9), ":", TF_ALIGN_CENTER);
		imgui.doText(imgui.getNextId(), Vector2(410, 9), std::to_string(scored.score[1]));
		imgui.doOverlay(imgui.getNextId(), scored.servingSide == team::SIDE_LEFT ? Vector2(330, 16) : Vector2(460, 16),
			scored.servingSide == team::SIDE_LEFT ? Vector2(340, 26) : Vector2(470, 26), Color(255, 214, 90), 1.0);
	}

	/// what the finale's stage says: mySide the side of this device's player (-1: watching, or players on both sides)
	std::string winHeadline(const std::vector<Finale::Player>& players, int winner, int mySide)
	{
		std::vector<const Finale::Player*> won;
		for (const auto& p : players)
			if (p.side == winner)
				won.push_back(&p);
		if (mySide == winner)
			return won.size() > 1 ? "YOUR TEAM WINS" : "YOU WIN";
		if (won.size() == 1 && !won[0]->name.empty())
			return won[0]->name + " WINS";
		return winner == team::SIDE_LEFT ? "LEFT TEAM WINS" : "RIGHT TEAM WINS";
	}

	/// a team player's input from its controls, and from b's too if given (keyboard: the other key set works as well).
	/// Mouse / touch aim at a target: blobX is where the blob is, prevTarget the last target (a new touch far from the
	/// blob dashes there)
	team::Input teamInput(LocalInputSource& a, LocalInputSource* b, float blobX, float width, int& prevTarget)
	{
		team::Input in;
		a.updateInput();
		PlayerInputAbs pa = a.getRealInput();
		if (b)
		{
			b->updateInput();
			PlayerInputAbs pb = b->getRealInput();
			if (pa.isRelative() && pb.isRelative())
				pa = PlayerInputAbs(pa.wantsLeft() || pb.wantsLeft(), pa.wantsRight() || pb.wantsRight(), pa.wantsJump() || pb.wantsJump());
		}
		in.up = pa.wantsJump();
		// dash: the dash key or button of the controls (input options), with a direction; down only for a dash in
		// all directions; the power key of the blob character
		in.dash = a.dashPressed() || (b && b->dashPressed());
		in.down = a.downPressed() || (b && b->downPressed());
		in.power = a.powerPressed() || (b && b->powerPressed());
		if (pa.isRelative())
		{
			in.left = pa.wantsLeft();
			in.right = pa.wantsRight();
		}
		else
		{
			// the court is zoomed to the screen; a dead zone of one step, so a corrected position near the finger
			// does not flip the blob left and right
			const float target = pa.getTarget() * width / 800.f;
			if (target > blobX + BLOBBY_SPEED) in.right = true;
			else if (target < blobX - BLOBBY_SPEED) in.left = true;
			// the finger lands far from the blob (a new touch, not a slide): dash there
			const int t = pa.getTarget();
			if (prevTarget >= 0 && std::abs(t - prevTarget) > 100 && std::abs(target - blobX) > width * 0.25f)
				in.dash = true;
			prevTarget = t;
		}
		return in;
	}
}

// ---------------------------------------------------------------- RulesEditor

RulesEditor::RulesEditor()
{
	load();
}

void RulesEditor::load()
{
	auto cfg = IUserConfigReader::createUserConfigReader("config.xml");
	width = (int)cfg->getFloat("court_width", MatchSettings::DEFAULT_WIDTH);
	width = std::max((int)MatchSettings::MIN_WIDTH, std::min((int)MatchSettings::MAX_WIDTH, width));
	touches = std::max(0, cfg->getInteger("max_touches", MatchSettings::DEFAULT_TOUCHES));
	// the ways are kept while the dash is off
	dashWays = cfg->getInteger("dash_ways", team::DASH_SIDEWAYS) == team::DASH_ALL ? team::DASH_ALL : team::DASH_SIDEWAYS;
	setDashModes(std::max(0, std::min(2, cfg->getInteger("dash_mode_left", 0))),
	             std::max(0, std::min(2, cfg->getInteger("dash_mode_right", 0))));
	dashBoost = cfg->getBool("dash_boost", true);
	dashDelay = std::max(0, std::min(2, cfg->getInteger("dash_delay", team::DELAY_SHORT)));
	mShownWidth = mShownTouches = -1;
}

void RulesEditor::save() const
{
	UserConfig cfg;
	cfg.loadFile("config.xml");
	cfg.setInteger("court_width", width);
	cfg.setInteger("max_touches", touches);
	cfg.setInteger("dash_mode_left", dashMode(0));
	cfg.setInteger("dash_mode_right", dashMode(1));
	cfg.setInteger("dash_ways", dashWays);
	cfg.setBool("dash_boost", dashBoost);
	cfg.setInteger("dash_delay", dashDelay);
	cfg.saveFile("config.xml");
}

int RulesEditor::dashMode(int side) const
{
	const bool on = dashSides == SIDES_BOTH || dashSides == (side == 0 ? SIDES_LEFT : SIDES_RIGHT);
	return on ? dashWays : team::DASH_OFF;
}

void RulesEditor::setDashModes(int left, int right)
{
	dashSides = left && right ? SIDES_BOTH : left ? SIDES_LEFT : right ? SIDES_RIGHT : SIDES_OFF;
	if (left || right)
		dashWays = std::max(left, right) == team::DASH_ALL ? team::DASH_ALL : team::DASH_SIDEWAYS;
}

const char* RulesEditor::sidesText() const
{
	static const char* const NAMES[] = { "OFF", "BOTH", "LEFT", "RIGHT" };
	return NAMES[dashSides & 3];
}

bool RulesEditor::drawDash(IMGUI& imgui, bool back)
{
	imgui.doText(imgui.getNextId(), Vector2(40, 16), "DASH");
	const float x = 40, vx = 420;
	float y = 100;
	const float step = 60;
	imgui.doText(imgui.getNextId(), Vector2(x, y), "WHO DASHES");
	if (imgui.doButton(imgui.getNextId(), Vector2(vx, y), sidesText()))
		dashSides = (dashSides + 1) % 4;
	y += step;
	imgui.doText(imgui.getNextId(), Vector2(x, y), "DIRECTIONS");
	if (imgui.doButton(imgui.getNextId(), Vector2(vx, y), dashWays == team::DASH_ALL ? "ALL WAYS" : "SIDEWAYS"))
		dashWays = dashWays == team::DASH_ALL ? team::DASH_SIDEWAYS : team::DASH_ALL;
	imgui.doText(imgui.getNextId(), Vector2(x, y + 28), dashWays == team::DASH_ALL ?
		"also up (jump), down and diagonally" : "left and right", TF_SMALL_FONT);
	y += step;
	imgui.doText(imgui.getNextId(), Vector2(x, y), "DASH COOLDOWN");
	if (imgui.doButton(imgui.getNextId(), Vector2(vx, y), dashDelay == team::DELAY_BALL ? "ONCE PER BALL" :
			dashDelay == team::DELAY_SHORT ? "SHORT" : "LONG"))
		dashDelay = (dashDelay + 1) % 3;
	imgui.doText(imgui.getNextId(), Vector2(x, y + 28), dashDelay == team::DELAY_BALL ?
		"one dash per visit of the ball to your side" :
		dashDelay == team::DELAY_SHORT ? "a third of a second from one dash to the next" : "one second from one dash to the next",
		TF_SMALL_FONT);
	y += step;
	imgui.doText(imgui.getNextId(), Vector2(x, y), "FAST DASH HITS");
	if (imgui.doButton(imgui.getNextId(), Vector2(vx, y), dashBoost ? "ON" : "OFF"))
		dashBoost = !dashBoost;
	imgui.doText(imgui.getNextId(), Vector2(x, y + 28), "a hit while dashing sends the ball 1.25 times as fast", TF_SMALL_FONT);

	return imgui.doButton(imgui.getNextId(), Vector2(400, 556), TextManager::LBL_OK, TF_ALIGN_CENTER) || back;
}

bool RulesEditor::draw(IMGUI& imgui, float top, bool compact)
{
	bool changed = false;
	// keep the number boxes in sync unless the player is typing in them
	if (mShownWidth != width) { mWidthText = std::to_string(width); mWidthCursor = mWidthText.size(); mShownWidth = width; }
	if (mShownTouches != touches) { mTouchText = touchText(touches); mTouchCursor = mTouchText.size(); mShownTouches = touches; }

	const float x = 40, sw = 520, bx = 600, vx = 460;   // vx: the value in words, after the heading

	// --- court length
	imgui.doText(imgui.getNextId(), Vector2(x, top), "COURT LENGTH");
	imgui.doText(imgui.getNextId(), Vector2(vx, top), width == MatchSettings::DEFAULT_WIDTH ? "STANDARD" :
		(std::to_string(width * 100 / (int)MatchSettings::DEFAULT_WIDTH) + "%"));
	int wpos = (width - (int)MatchSettings::MIN_WIDTH + WIDTH_STEP / 2) / WIDTH_STEP;
	int wmax = ((int)MatchSettings::MAX_WIDTH - (int)MatchSettings::MIN_WIDTH) / WIDTH_STEP;
	if (imgui.doSlider(imgui.getNextId(), Vector2(x, top + 40), sw, wpos, 0, wmax))
	{
		width = (int)MatchSettings::MIN_WIDTH + wpos * WIDTH_STEP;
		changed = true;
	}
	if (imgui.doEditbox(imgui.getNextId(), Vector2(bx, top + 30), 4, mWidthText, mWidthCursor))
	{
		int v = std::atoi(mWidthText.c_str());
		if (v >= MatchSettings::MIN_WIDTH && v <= MatchSettings::MAX_WIDTH)
		{
			width = v;
			mShownWidth = v;   // keep what was typed
			changed = true;
		}
	}

	// --- touches
	float ty = top + 80;
	imgui.doText(imgui.getNextId(), Vector2(x, ty), "TOUCHES PER SIDE");
	imgui.doText(imgui.getNextId(), Vector2(vx, ty), touches == 0 ? "NO LIMIT" : touches == 1 ? "ONE" : "");
	int tpos = touches == 0 ? TOUCH_INF : std::min(touches, (int)MatchSettings::MAX_TOUCH_SETTING);
	if (imgui.doSlider(imgui.getNextId(), Vector2(x, ty + 40), sw, tpos, 1, TOUCH_INF))
	{
		touches = tpos == TOUCH_INF ? 0 : tpos;
		changed = true;
	}
	if (imgui.doEditbox(imgui.getNextId(), Vector2(bx, ty + 30), 4, mTouchText, mTouchCursor))
	{
		std::string t = mTouchText;
		std::transform(t.begin(), t.end(), t.begin(), ::toupper);
		int v = std::atoi(t.c_str());
		if (t == "INF" || t == "0" || t == "-")
		{
			touches = 0; mShownTouches = 0; changed = true;
		}
		else if (v >= 1 && v <= 99)
		{
			touches = v; mShownTouches = v; changed = true;
		}
	}

	// --- preview
	float py = ty + 90;
	float ph = 150;
	float pw = ph * 4 / 3;
	float px = 400 - pw / 2;
	team::Mode modes[3] = { team::Mode::ONE_VS_ONE, team::Mode::TWO_VS_ONE, team::Mode::TWO_VS_TWO };
	if (!compact && showModes)
	{
		for (int i = 0; i < 3; ++i)
		{
			if (previewMode == (int)modes[i])
				imgui.doOverlay(imgui.getNextId(), Vector2(px - 190, py + 26 + i * 40), Vector2(px - 184, py + 54 + i * 40), Color(255, 214, 90), 1.0);
			if (imgui.doButton(imgui.getNextId(), Vector2(px - 180, py + 30 + i * 40), team::modeName(modes[i]),
					previewMode == (int)modes[i] ? TF_HIGHLIGHT : TF_NORMAL))
				previewMode = (int)modes[i];
		}
	}
	team::Settings s;
	s.width = width;
	s.maxTouches = touches;
	auto sides = team::seatSides((team::Mode)previewMode);
	team::Match m(sides, s);
	CourtView view = viewOf(m.state(), (float)width, previewColors(sides), previewPowers);
	view.ballMarker = false;
	imgui.doOverlay(imgui.getNextId(), Vector2(px - 2, py - 2), Vector2(px + pw + 2, py + ph + 2), Color(255, 255, 255), 0.25);
	imgui.doCourtPreview(imgui.getNextId(), Vector2(px, py), Vector2(px + pw, py + ph), view);
	return changed;
}

// ---------------------------------------------------------------- blob characters

namespace
{
	// the color of each character on the selection screens
	Color powerColor(int p)
	{
		switch (p)
		{
			case team::POWER_SPRINGER: return Color(70, 220, 255);
			case team::POWER_KOLOSS: return Color(200, 150, 80);
			case team::POWER_BLITZ: return Color(255, 210, 40);
			default: return Color(170, 170, 170);
		}
	}


}


// ---------------------------------------------------------------- RulesState

// a rule script's file name as shown: "one_hit_wonder" -> "ONE HIT WONDER"
static std::string ruleSetName(std::string n)
{
	for (auto& ch : n)
		ch = ch == '_' ? ' ' : (char)std::toupper((unsigned char)ch);
	return n;
}

/// the rule scripts of local 1 vs 1 games (rules/*.lua, sorted) and the index of the saved one
static std::vector<std::string> ruleSets(int& current)
{
	std::vector<std::string> sets = FileSystem::getSingleton().enumerateFiles("rules", ".lua", false);
	std::sort(sets.begin(), sets.end());
	UserConfig c;
	c.loadFile("config.xml");
	std::string cur = c.getString("rules", "default.lua");
	if (cur.size() > 4 && cur.compare(cur.size() - 4, 4, ".lua") == 0)
		cur.resize(cur.size() - 4);
	auto it = std::find(sets.begin(), sets.end(), cur);
	if (it == sets.end())
		it = std::find(sets.begin(), sets.end(), std::string("default"));
	current = it == sets.end() ? 0 : (int)(it - sets.begin());
	return sets;
}

RulesState::RulesState()
{
	mRuleSets = ruleSets(mRuleSet);
}

namespace
{
	std::vector<std::string> wrapText(const std::string& text, int n);   // below, with the other UI helpers
}

std::vector<RuleChoice> ruleChoices(const std::vector<std::string>& files)
{
	std::vector<RuleChoice> out;
	for (const std::string& f : files)
	{
		RuleChoice c;
		c.name = ruleSetName(f);
		auto logic = createGameLogic(f + ".lua", 15);
		c.author = logic->getAuthor();
		c.about = logic->getDescription();
		out.push_back(c);
	}
	return out;
}

std::string ruleAboutByTitle(const std::string& title)
{
	for (const std::string& f : FileSystem::getSingleton().enumerateFiles("rules", ".lua", false))
	{
		auto logic = createGameLogic(f + ".lua", 15);
		if (logic->getTitle() == title)
			return logic->getDescription();
	}
	return {};
}

int drawRuleList(IMGUI& imgui, const std::vector<RuleChoice>& rules, int current, bool exit)
{
	imgui.doOverlay(imgui.getNextId(), Vector2(0, 0), Vector2(800, 600), Color(0, 0, 0), 0.6);
	imgui.doText(imgui.getNextId(), Vector2(40, 16), "RULE SETS");
	// on the left the names (a click picks one, the current one marked), on the right what the one under the
	// mouse or selected does (else the current one's)
	const int n = (int)rules.size();
	const float top = 76, bottom = 520;
	const float step = n > 0 ? std::min(48.f, (bottom - top) / n) : 48.f;
	int picked = -1, shown = current;
	for (int k = 0; k < n; ++k)
	{
		const int id = imgui.getNextId();
		if (imgui.doButton(id, Vector2(40, top + k * step), rules[k].name, k == current ? TF_SELECTED : TF_NORMAL))
			picked = k;
		if (imgui.isActive(id))
			shown = k;
	}
	if (shown >= 0 && shown < n)
	{
		const RuleChoice& r = rules[shown];
		const float px = 420, pw = 350;
		imgui.doOverlay(imgui.getNextId(), Vector2(px, top - 10), Vector2(px + pw, bottom), Color(0, 0, 0), 0.5);
		// the name over it in the normal font if it fits, the author, then all of the description
		const int chars = (int)((pw - 32) / FONT_WIDTH_SMALL);
		float y = top + 6;
		const bool bigName = r.name.size() * FONT_WIDTH_NORMAL <= pw - 32;
		imgui.doText(imgui.getNextId(), Vector2(px + 16, y), r.name, bigName ? TF_NORMAL : TF_SMALL_FONT);
		y += bigName ? 34 : 22;
		if (!r.author.empty())
		{
			for (const std::string& l : wrapText("by " + r.author, chars))
			{
				imgui.doText(imgui.getNextId(), Vector2(px + 16, y), l, TF_SMALL_FONT);
				y += 16;
			}
			y += 14;
		}
		if (shown == current)
		{
			imgui.doText(imgui.getNextId(), Vector2(px + 16, y), "IN USE", TF_SMALL_FONT);
			y += 30;
		}
		for (const std::string& l : wrapText(r.about.empty() ? std::string("No description.") : r.about, chars))
		{
			if (y > bottom - 24)
				break;
			imgui.doText(imgui.getNextId(), Vector2(px + 16, y), l, TF_SMALL_FONT);
			y += 18;
		}
	}
	if (picked >= 0)
		return picked;
	if (imgui.doButton(imgui.getNextId(), Vector2(400, 556), "BACK", TF_ALIGN_CENTER) || exit)
		return -2;
	return -1;
}

void RulesState::step_impl()
{
	IMGUI& imgui = getIMGUI();
	imgui.doCursor();
	imgui.doImage(GEN_ID, Vector2(400, 300), "background");
	imgui.doOverlay(GEN_ID, Vector2(0, 0), Vector2(800, 600));

	// the dash settings: a view of their own (the cog next to DASH), back here with OK
	if (mDashView)
	{
		if (mEditor.drawDash(imgui, getInputMgr().exit()))
		{
			mDashView = false;
			imgui.resetSelection();
		}
		return;
	}
	if (mRuleList)
	{
		const int r = drawRuleList(imgui, mRuleChoices, mRuleSet, getInputMgr().exit());
		if (r != -1)
		{
			if (r >= 0)
				mRuleSet = r;
			mRuleList = false;
			imgui.resetSelection();
		}
		return;
	}

	imgui.doText(GEN_ID, Vector2(40, 16), "GAME RULES");
	if (imgui.doButton(GEN_ID, Vector2(616, 16), "RESET"))
	{
		mEditor.width = MatchSettings::DEFAULT_WIDTH;
		mEditor.touches = MatchSettings::DEFAULT_TOUCHES;
		mEditor.dashSides = RulesEditor::SIDES_OFF;
		mEditor.dashWays = team::DASH_SIDEWAYS;
		mEditor.dashBoost = true;
		mEditor.dashDelay = team::DELAY_SHORT;
		auto it = std::find(mRuleSets.begin(), mRuleSets.end(), std::string("default"));
		if (it != mRuleSets.end())
			mRuleSet = (int)(it - mRuleSets.begin());
	}
	// court length, touches and the preview (y 64 to 384)
	mEditor.draw(imgui, 64, false);

	// one row each from here, all in the normal font: the name, then the value at vx
	const float x = 40, vx = 420;
	float y = 400;
	const float step = 36;

	// rule script of local 1 vs 1 games: arrow, NAME (click: the rule list), arrow
	if (!mRuleSets.empty())
	{
		const int n = (int)mRuleSets.size();
		imgui.doText(GEN_ID, Vector2(x, y), "RULE SET");
		// the ?: every rule set with what it does
		if (imgui.doButton(GEN_ID, Vector2(x + 8 * FONT_WIDTH_NORMAL + 24, y), "?"))
		{
			mRuleChoices = ruleChoices(mRuleSets);
			mRuleList = true;
			imgui.resetSelection();
			return;
		}
		// the font has no < >: the arrow pictures
		if (imgui.doImageButton(GEN_ID, Vector2(vx - 22, y + 12), Vector2(24, 24), "gfx/pfeil_links.bmp"))
			mRuleSet = (mRuleSet + n - 1) % n;
		// a click on the name: the list (the arrows step)
		if (imgui.doButton(GEN_ID, Vector2(vx, y), ruleSetName(mRuleSets[mRuleSet])))
		{
			mRuleChoices = ruleChoices(mRuleSets);
			mRuleList = true;
			imgui.resetSelection();
			return;
		}
		if (imgui.doImageButton(GEN_ID, Vector2(772, y + 12), Vector2(24, 24), "gfx/pfeil_rechts.bmp"))
			mRuleSet = (mRuleSet + 1) % n;
		y += step;
	}

	// which sides dash (local games and new rooms, in every mode); the cog: the DASH view
	imgui.doText(GEN_ID, Vector2(x, y), "DASH");
	if (imgui.doButton(GEN_ID, Vector2(vx, y), mEditor.sidesText()))
		mEditor.dashSides = (mEditor.dashSides + 1) % 4;
	if (imgui.doImageButton(GEN_ID, Vector2(vx + 172, y + 12), Vector2(28, 28), "gfx/zahnrad.bmp", true))
	{
		mDashView = true;
		imgui.resetSelection();
		return;
	}

	if (imgui.doButton(GEN_ID, Vector2(224, 556), TextManager::LBL_OK))
	{
		mEditor.save();
		if (!mRuleSets.empty())
		{
			UserConfig c;
			c.loadFile("config.xml");
			c.setString("rules", mRuleSets[mRuleSet] + ".lua");
			c.saveFile("config.xml");
		}
		switchState(new OptionState());
		return;
	}
	if (imgui.doButton(GEN_ID, Vector2(424, 556), TextManager::LBL_CANCEL) || getInputMgr().exit())
		switchState(new OptionState());
}

// ---------------------------------------------------------------- TeamOnlineState


namespace
{
	/// < TEXT > in a box of width w: -1 / +1 for the arrows, +1 for a click on the text, else 0
	/// arrow, value, arrow: -1 or 1 for a step; valueHelp: a click on the value is UI_HELP instead of a step
	const int UI_HELP = 2;
	int uiStepper(IMGUI& imgui, float x, float y, float w, const std::string& text, bool valueHelp = false)
	{
		int d = 0;
		if (imgui.doImageButton(imgui.getNextId(), Vector2(x + 11, y + 12), Vector2(22, 24), "gfx/pfeil_links.bmp", true))
			d = -1;
		if (imgui.doButton(imgui.getNextId(), Vector2(x + w / 2, y), text, TF_ALIGN_CENTER))
			d = valueHelp ? UI_HELP : 1;
		if (imgui.doImageButton(imgui.getNextId(), Vector2(x + w - 11, y + 12), Vector2(22, 24), "gfx/pfeil_rechts.bmp", true))
			d = 1;
		return d;
	}

	void uiPanel(IMGUI& imgui, float x, float y, float w, float h, const Color& stripe, float alpha = 0.78f)
	{
		imgui.doOverlay(imgui.getNextId(), Vector2(x, y), Vector2(x + w, y + h), Color(16, 20, 30), alpha);
		imgui.doOverlay(imgui.getNextId(), Vector2(x, y), Vector2(x + w, y + 3), stripe, 1.0);
	}

	/// a text wrapped at spaces to lines of at most n characters
	std::vector<std::string> wrapText(const std::string& text, int n)
	{
		std::vector<std::string> lines;
		std::string line, word;
		for (size_t k = 0; k <= text.size(); ++k)
		{
			if (k == text.size() || text[k] == ' ')
			{
				if (!line.empty() && (int)(line.size() + 1 + word.size()) > n)
				{
					lines.push_back(line);
					line.clear();
				}
				line += (line.empty() ? "" : " ") + word;
				word.clear();
			}
			else
				word += text[k];
		}
		if (!line.empty())
			lines.push_back(line);
		return lines;
	}

	Color scaleColor(const Color& c, float k)
	{
		return Color((int)std::min(255.f, c.r * k), (int)std::min(255.f, c.g * k), (int)std::min(255.f, c.b * k));
	}
	Color brighterColor(const Color& c, float t = 0.5f)
	{
		return Color((int)(c.r + (255 - c.r) * t), (int)(c.g + (255 - c.g) * t), (int)(c.b + (255 - c.b) * t));
	}

	// the room's stage events: the last id given (for the whole run: the renderer remembers the last it handled)
	unsigned gStageEventId = 0;

	/// the court length in steps of 100, within its limits
	int stepWidth(int w, int d)
	{
		return std::max((int)MatchSettings::MIN_WIDTH, std::min((int)MatchSettings::MAX_WIDTH,
			d > 0 ? (w / 100 + 1) * 100 : ((w + 99) / 100 - 1) * 100));
	}

	/// touches per side: 1 .. 10, then no limit (0)
	int stepTouches(int touches, int d)
	{
		int t = touches == 0 ? MatchSettings::MAX_TOUCH_SETTING + 1 : touches;
		t = (t - 1 + d + MatchSettings::MAX_TOUCH_SETTING + 1) % (MatchSettings::MAX_TOUCH_SETTING + 1) + 1;
		return t > MatchSettings::MAX_TOUCH_SETTING ? 0 : t;
	}

	const int POINTS[] = {1, 2, 5, 7, 10, 15, 21, 25};
	const int POINTS_N = 8;

	/// points to win: through POINTS
	int stepPoints(int points, int d)
	{
		int pi = 0;
		for (int k = 0; k < POINTS_N; ++k)
			if (POINTS[k] <= points) pi = k;
		return POINTS[(pi + POINTS_N + d) % POINTS_N];
	}

	/// a team bot's level (0 strong ... 4 weakest) for a CPU strength (botlevel: 0 beginner ... 4 expert)
	int teamBotLevel(int strength) { return std::max(0, std::min(4, 4 - strength)); }

	// the local modes of NEXT MATCH: the seats' sides (player 1 is the first seat, on the left)
	const char* const LOCAL_MODE_NAME[4] = {"1 VS 1", "2 VS 1", "1 VS 2", "2 VS 2"};
	std::vector<int> localSides(int mode)
	{
		switch (mode)
		{
			case 1: return {team::SIDE_LEFT, team::SIDE_LEFT, team::SIDE_RIGHT};
			case 2: return {team::SIDE_LEFT, team::SIDE_RIGHT, team::SIDE_RIGHT};
			case 3: return {team::SIDE_LEFT, team::SIDE_LEFT, team::SIDE_RIGHT, team::SIDE_RIGHT};
			default: return {team::SIDE_LEFT, team::SIDE_RIGHT};
		}
	}
}

TeamOnlineState::TeamOnlineState(const std::string& host, int port, bool lan, bool rejoin)
	: mClient(new team::Client()), mHost(host), mPort(port), mLan(lan), mAutoRejoin(rejoin ? 75 * 30 : 0)
{
	UserConfig config;
	config.loadFile("config.xml");
	PlayerIdentity me = config.loadPlayerIdentity((PlayerSide)config.getInteger("network_side"), true);
	mPower = team::clampPower(config.getInteger("power_left", 0));
	mClient->setPower(mPower);
	mClient->connect(host, port, me.getName(), me.getStaticColor().toInt());
	// input delay (config.xml network_input_delay, frames): the own blob reacts later, the others and the
	// ball need less prediction, so they jump less
	mInputDelay = std::max(0, std::min(3, config.getInteger("network_input_delay", 1)));
	mClient->setInputDelay(mInputDelay);
}

TeamOnlineState::~TeamOnlineState() = default;

void TeamOnlineState::openClassicLobby()
{
	ServerInfo info("Server");
	std::strncpy(info.hostname, mHost.c_str(), sizeof(info.hostname) - 1);
	std::strncpy(info.name, mHost.c_str(), sizeof(info.name) - 1);
	info.port = mPort;
	std::memset(info.description, 0, sizeof(info.description));
	switchState(new LobbyState(info, mLan ? PreviousState::LAN : PreviousState::ONLINE));
}

void TeamOnlineState::backToServerList()
{
	if (mLan)
		switchState(new LANSearchState());
	else
		switchState(new OnlineSearchState());
}

bool TeamOnlineState::showBackButton() const
{
	// during a game the pause button takes that place
	return mClient->status() != team::Client::Status::PLAYING;
}

// Team games use the player's own controls (player 1 in the input options) on
// whichever side the seat is; touch and mouse aim at the own half of that side.
// (The player 2 controls used before often did nothing: other keys, or a device
// missing from an older saved config.)
void TeamOnlineState::makeInput(PlayerSide side)
{
	InputManager* im = &getInputMgr();
	UserConfig c;
	c.loadFile("inputconfig.xml");
	const std::string dev = c.getString("left_blobby_device");
	std::unique_ptr<InputDevice> d;
	mInput2.reset();
	if (dev == "touch")
		d = createTouchInput(im, side, c.getInteger("blobby_touch_type"));
	else if (dev == "mouse")
		d = createMouseInput(im, side, c.getInteger("left_blobby_mouse_jumpbutton"), c.getFloat("left_blobby_mouse_sensitivity"));
	else
	{
		d = im->beginGame(LEFT_PLAYER);
		// keyboard: the player 2 keys (arrows by default) work as well
		if (dev == "keyboard" && c.getString("right_blobby_device") == "keyboard")
			mInput2 = std::make_shared<LocalInputSource>(im->beginGame(RIGHT_PLAYER));
	}
	if (!d)
		d = createKeyboardInput(im, SDLK_LEFT, SDLK_RIGHT, SDLK_UP, SDLK_DOWN);
	mInput = std::make_shared<LocalInputSource>(std::move(d));
}

// messages: the newest two, on the sand strip under the court (the blobs never
// get there), gone after ten seconds. On a computer, Enter opens a line to write
// one; Tab switches between everyone and the own team. The own blob stands
// still while the line is open.
void TeamOnlineState::chatStrip(bool canWrite)
{
	IMGUI& imgui = getIMGUI();
	const unsigned now = team::Client::nowMs();
	std::vector<std::string> shown;
	for (const auto& l : mClient->chatLines())
		if (now - l.at < 10000)
			shown.push_back((l.team ? "TEAM " : "") + l.name + ": " + l.text);
	if (shown.size() > 2)
		shown.erase(shown.begin(), shown.end() - 2);

#if defined(__ANDROID__) || defined(__IPHONEOS__)
	canWrite = false;
#endif
	if (!canWrite)
		mChatActive = false;
	const std::string key = getInputMgr().getLastActionKey();
	if (canWrite && !mChatActive && !mQuitAsked && (key == "Return" || key == "Keypad Enter"))
	{
		mChatActive = true;
		mChatText.clear();
		mChatCursor = 0;
		return;   // this Return is not the one that sends
	}

	if (shown.empty() && !mChatActive)
	{
		if (canWrite)
			imgui.doText(GEN_ID, Vector2(796, 586), "ENTER: WRITE", TF_SMALL_FONT | TF_ALIGN_RIGHT);
		return;
	}
	imgui.doOverlay(GEN_ID, Vector2(0, mChatActive ? 554 : 568), Vector2(800, 600), Color(0, 0, 0), 0.35);
	if (mChatActive)
	{
		if (key == "Tab")
			mChatTeam = !mChatTeam;
		imgui.doText(GEN_ID, Vector2(8, 579), mChatTeam ? "TEAM" : "ALL", TF_SMALL_FONT);
		imgui.doEditbox(GEN_ID, Vector2(60, 572), 36, mChatText, mChatCursor, TF_SMALL_FONT, true);
		imgui.doText(GEN_ID, Vector2(796, 556), "TAB: ALL / TEAM", TF_SMALL_FONT | TF_ALIGN_RIGHT);
		if (key == "Return" || key == "Keypad Enter")
		{
			if (!mChatText.empty())
				mClient->chat(mChatText, mChatTeam);
			mChatActive = false;
		}
		else if (key == "Escape")
			mChatActive = false;
		if (!shown.empty())
			imgui.doText(GEN_ID, Vector2(8, 556), shown.back(), TF_SMALL_FONT);
		return;
	}
	for (size_t i = 0; i < shown.size(); ++i)
		imgui.doText(GEN_ID, Vector2(8, 571 + 14 * (int)(i + 2 - shown.size())), shown[i], TF_SMALL_FONT);
}

team::Input TeamOnlineState::localInput()
{
	team::Input in;
	if (mClient->status() != team::Client::Status::PLAYING || mClient->mySeat() < 0)
		return in;
	int side = mClient->side(mClient->mySeat());
	if (mInputSide != side)
	{
		makeInput(side == team::SIDE_LEFT ? LEFT_PLAYER : RIGHT_PLAYER);
		mInputSide = side;
	}
	if (mQuitAsked || mChatActive)
		return in;
	return teamInput(*mInput, mInput2.get(), mClient->predicted().blob[mClient->mySeat()].pos.x, mClient->settings().width,
		mPrevTarget);
}

// the crowd (Ambience) for a team match's events; before: the state they came from (the ball's speed, who touched
// it last)
static void crowdOf(Ambience& crowd, const std::vector<team::Event>& events, const team::State& before)
{
	int last = before.lastTouch >= 0 && before.lastTouch < before.slots ? before.blob[before.lastTouch].side : -1;
	bool point = false, won = false;
	for (const auto& e : events)
	{
		if (e.type == team::Event::HIT && e.slot >= 0 && e.slot < before.slots)
		{
			const int side = before.blob[e.slot].side;
			crowd.touch(before.ballVel.length(), last >= 0 && last != side);
			last = side;
		}
		point = point || e.type == team::Event::POINT;
		won = won || e.type == team::Event::WIN;
	}
	if (won)
		crowd.win();
	else if (point)
		crowd.point();
}

void TeamOnlineState::playSounds()
{
	getApp().getAmbience().inMatch();
	const auto events = mClient->takeEvents();
	for (const auto& e : events)
	{
		if (e.type == team::Event::HIT)   // heard where the ball is
			getApp().getSoundManager().playSound(SoundManager::IMPACT, e.intensity + BALL_HIT_PLAYER_SOUND_VOLUME,
				SoundManager::panOf(mClient->display().ballPos.x, mClient->settings().width));
	}
	crowdOf(getApp().getAmbience(), events, mCrowdBefore);
	mCrowdBefore = mClient->display();
	// the characters' powers, as drawn (predicted)
	const team::State shown = mClient->display();
	for (int i = 0; i < shown.slots; ++i)
	{
		const auto& b = shown.blob[i];
		const int p = mClient->settings().power[i];
		const float hover = team::powerHover(b.power, p, b.vel.y, b.pos.y < GROUND_PLANE_HEIGHT - 4);
		mPowerSounds.step(i, b.power, p, i == mClient->mySeat(), hover, SoundManager::panOf(b.pos.x, mClient->settings().width),
			PowerSounds::of(getApp().getSoundManager(), getApp().getAmbience()));
	}
	const auto& c = mClient->confirmed();
	if (c.score[0] != mLastScore[0] || c.score[1] != mLastScore[1])
	{
		playSound(SoundManager::WHISTLE, ROUND_START_SOUND_VOLUME);
		// the point made felt (the winning one is the finale's): for this player's side (watching: none)
		const int scorer = c.score[1] > mLastScore[1] ? 1 : 0;
		const bool fresh = c.score[0] + c.score[1] == mLastScore[0] + mLastScore[1] + 1;   // not a jump (joining late)
		if (c.winner < 0 && fresh)
		{
			const int mine = mClient->spectating() || mClient->mySeat() < 0 ? -1 : mClient->side(mClient->mySeat());
			mPoints.point(getApp().getSoundManager(), scorer, mine, mClient->display().ballPos,
				c.squishGround > 0, mClient->settings().width,
				TEAM_COLOR[scorer][0]);
		}
		mLastScore[0] = c.score[0];
		mLastScore[1] = c.score[1];
	}
}

void TeamOnlineState::step_impl()
{
	IMGUI& imgui = getIMGUI();
	mClient->update(localInput());
	using S = team::Client::Status;
	S st = mClient->status();

	if (st == S::PLAYING || st == S::ENDED)
	{
		mWasPlaying = st == S::PLAYING;
		game();
		return;
	}
	mInputSide = -1;
	mQuitAsked = false;
	mIntroPlayed = false;     // the next match starts with the entrances again
	mFinale = Finale();
	mPowerSounds = PowerSounds();

	imgui.doCursor();
	imgui.doImage(GEN_ID, Vector2(400, 300), "background");
	imgui.doOverlay(GEN_ID, Vector2(0, 0), Vector2(800, 600));

	bool back = getInputMgr().exit();
	if (st == S::CONNECTING || st == S::FAILED || st == S::NO_TEAMS)
	{
		const char* msg = st == S::CONNECTING ? "CONNECTING..." : st == S::FAILED ? (mWasPlaying ? "CONNECTION LOST" : "COULD NOT CONNECT")
			: "THIS SERVER HAS NO TEAM GAMES";
		imgui.doText(GEN_ID, Vector2(400, 250), msg, TF_ALIGN_CENTER);
		if (st == S::NO_TEAMS)
		{
			// a classic server: its normal 1 vs 1 lobby
			openClassicLobby();
			return;
		}
		if (st == S::FAILED && mWasPlaying)
		{
			// the connection broke during a game: a bot plays the seat until this player takes it back
			imgui.doText(GEN_ID, Vector2(400, 290), "a bot plays for you until you are back", TF_SMALL_FONT | TF_ALIGN_CENTER);
			if (imgui.doButton(GEN_ID, Vector2(400, 340), "RECONNECT", TF_ALIGN_CENTER))
			{
				switchState(new TeamOnlineState(mHost, mPort, mLan, true));
				return;
			}
		}
		if (imgui.doButton(GEN_ID, Vector2(400, 400), TextManager::LBL_CANCEL, TF_ALIGN_CENTER) || back)
			backToServerList();
		return;
	}

	if (const team::RoomInfo* r = mClient->myRoomInfo())
	{
		if (mDashView)
		{
			// the host's dash details: sent when the view closes
			if (mEditor.drawDash(getIMGUI(), back))
			{
				mDashView = false;
				getIMGUI().resetSelection();
				team::Settings set = r->settings;
				set.dashMode[0] = (uint8_t)mEditor.dashMode(0);
				set.dashMode[1] = (uint8_t)mEditor.dashMode(1);
				set.dashBoost = mEditor.dashBoost;
				set.dashDelay = (uint8_t)mEditor.dashDelay;
				if (mClient->isRoomHost())
					mClient->setRoomSettings(r->mode, set);
				mEditor.save();
			}
			return;
		}
		room(*r);
		if (back)
			mClient->leave();
		return;
	}
	mDashView = false;
	if (mTakeRoom)
	{
		takePanel();
		if (back)
			mTakeRoom = 0;
		return;
	}
	lobby();
	if (back)
		switchState(new MainMenuState());
}

namespace
{
	int botSeats(const team::RoomInfo& r)
	{
		return (int)std::count(r.kind.begin(), r.kind.end(), (unsigned char)team::SEAT_BOT);
	}
	/// the seat a bot took over from this player (who lost the connection or left), or -1
	int oldSeat(const team::RoomInfo& r, const std::string& me)
	{
		const std::string mine = me.substr(0, 25) + " (BOT)";
		for (size_t i = 0; i < r.kind.size(); ++i)
			if (r.running && r.kind[i] == team::SEAT_BOT && r.name[i] == mine)
				return (int)i;
		return -1;
	}
}

// a running room with bots: which bot's place to take (each seat keeps its blob character)
void TeamOnlineState::takePanel()
{
	IMGUI& imgui = getIMGUI();
	const team::RoomInfo* r = nullptr;
	for (const auto& x : mClient->rooms())
		if (x.id == mTakeRoom)
			r = &x;
	if (!r || !r->running || botSeats(*r) == 0)
	{
		mTakeRoom = 0;
		return;
	}
	imgui.doText(GEN_ID, Vector2(400, 40), "PLAY INSTEAD OF A BOT", TF_ALIGN_CENTER);
	imgui.doText(GEN_ID, Vector2(400, 84), rulesLine(r->mode, r->settings), TF_SMALL_FONT | TF_ALIGN_CENTER);
	imgui.doText(GEN_ID, Vector2(400, 104), "you play on with the score and the blob of that seat", TF_SMALL_FONT | TF_ALIGN_CENTER);
	const std::vector<int> sides = team::seatSides(r->mode);
	float y = 150;
	for (size_t i = 0; i < r->kind.size(); ++i)
	{
		const bool bot = r->kind[i] == team::SEAT_BOT;
		std::string line = std::string(sides[i] == team::SIDE_LEFT ? "LEFT   " : "RIGHT  ") + r->name[i] + "  " + team::powerName(r->power[i]);
		if (bot)
		{
			if (imgui.doButton(GEN_ID, Vector2(60, y), line, TF_SMALL_FONT))
			{
				mClient->take(r->id, (int)i);
				mTakeRoom = 0;
				return;
			}
		}
		else
			imgui.doText(GEN_ID, Vector2(60, y), line + "  (PLAYER)", TF_SMALL_FONT);
		y += 40;
	}
	if (imgui.doButton(GEN_ID, Vector2(400, 530), TextManager::LBL_CANCEL, TF_ALIGN_CENTER))
		mTakeRoom = 0;
}

void TeamOnlineState::openRoom(team::Mode mode, const team::Settings& set)
{
	mClient->create(mode, set);
}

void TeamOnlineState::lobby()
{
	IMGUI& imgui = getIMGUI();
	mStage = MatchStage();     // back in a room: the entrances again
	imgui.doText(GEN_ID, Vector2(20, 12), mLan ? "LAN GAMES" : "ONLINE GAMES");

	const auto& rooms = mClient->rooms();
	// a game that this player lost the connection to: straight back into the old seat
	if (mAutoRejoin > 0)
		--mAutoRejoin;
	for (size_t i = 0; i < rooms.size(); ++i)
		if (mAutoRejoin > 0 && oldSeat(rooms[i], mClient->myName()) >= 0)
		{
			mAutoRejoin = 0;
			mClient->take(rooms[i].id, oldSeat(rooms[i], mClient->myName()));
			return;
		}
	for (size_t i = 0; i < rooms.size(); ++i)
		if (oldSeat(rooms[i], mClient->myName()) >= 0 && mRejoinSeen != rooms[i].id)
		{
			mRejoinSeen = rooms[i].id;
			mSelected = (unsigned)i;
		}
	if (mSelected >= rooms.size())
		mSelected = rooms.empty() ? 0 : (unsigned)rooms.size() - 1;

	// the rooms: one row each, what kind of match, its rules, its seats as blobs in their colours
	const int perPage = 6;
	const int pages = std::max(1, ((int)rooms.size() + perPage - 1) / perPage);
	mRoomPage = std::min(mRoomPage, pages - 1);
	if (rooms.empty())
	{
		uiPanel(imgui, 16, 52, 768, 60, Color(90, 100, 120));
		imgui.doText(GEN_ID, Vector2(400, 66), "NO ROOMS YET", TF_ALIGN_CENTER);
		imgui.doText(GEN_ID, Vector2(400, 92), "OPEN ONE WITH NEW ROOM", TF_SMALL_FONT | TF_ALIGN_CENTER);
	}
	for (int k = 0; k < perPage; ++k)
	{
		const size_t i = (size_t)(mRoomPage * perPage + k);
		if (i >= rooms.size())
			break;
		const team::RoomInfo& r = rooms[i];
		const float y = 52 + k * 64;
		const bool sel = i == mSelected;
		uiPanel(imgui, 16, y, 768, 58, sel ? Color(255, 214, 90) : Color(90, 100, 120), sel ? 0.9f : 0.7f);
		if (imgui.doButton(GEN_ID, Vector2(30, y + 8), team::modeName(r.mode)))
			mSelected = (unsigned)i;
		std::string rules = "COURT " + std::to_string((int)r.settings.width) + "   TOUCHES " +
			(r.settings.maxTouches ? std::to_string(r.settings.maxTouches) : std::string("NO LIMIT")) +
			"   TO " + std::to_string(r.settings.scoreToWin) + dashLine(r.settings);
		imgui.doText(GEN_ID, Vector2(30, y + 38), rules, TF_SMALL_FONT);
		// the seats: a coloured square for a player, a dim one for a bot, an outline for a free seat
		auto sides = team::seatSides(r.mode);
		float sx = 560;
		for (int sd = 0; sd < 2; ++sd)
		{
			int nth = 0;
			for (size_t q = 0; q < r.kind.size() && q < sides.size(); ++q)
			{
				if (sides[q] != sd) continue;
				const Color team = TEAM_COLOR[sd][std::min(nth++, 1)];
				const Color col = r.kind[q] == team::SEAT_PLAYER && q < r.color.size() && r.color[q] ? Color(r.color[q]) : team;
				if (r.kind[q] == team::SEAT_FREE)
				{
					imgui.doOverlay(GEN_ID, Vector2(sx, y + 12), Vector2(sx + 18, y + 30), Color(200, 200, 200), 0.6);
					imgui.doOverlay(GEN_ID, Vector2(sx + 2, y + 14), Vector2(sx + 16, y + 28), Color(16, 20, 30), 1.0);
				}
				else
					imgui.doOverlay(GEN_ID, Vector2(sx, y + 12), Vector2(sx + 18, y + 30), col, r.kind[q] == team::SEAT_BOT ? 0.55 : 1.0);
				sx += 22;
			}
			if (sd == 0)
			{
				imgui.doText(GEN_ID, Vector2(sx + 2, y + 15), "VS", TF_SMALL_FONT);
				sx += 34;
			}
		}
		const std::string state = r.running ? (botSeats(r) ? "PLAYING, A BOT'S PLACE FREE" : "PLAYING")
			: r.freeSeats() ? std::to_string(r.freeSeats()) + " FREE" : "FULL";
		imgui.doText(GEN_ID, Vector2(770, y + 38), state, TF_SMALL_FONT | TF_ALIGN_RIGHT);
	}
	if (pages > 1)
	{
		if (imgui.doImageButton(GEN_ID, Vector2(370, 450), Vector2(24, 24), "gfx/pfeil_links.bmp", true))
			mRoomPage = (mRoomPage + pages - 1) % pages;
		imgui.doText(GEN_ID, Vector2(400, 440), std::to_string(mRoomPage + 1) + "/" + std::to_string(pages), TF_SMALL_FONT | TF_ALIGN_CENTER);
		if (imgui.doImageButton(GEN_ID, Vector2(430, 450), Vector2(24, 24), "gfx/pfeil_rechts.bmp", true))
			mRoomPage = (mRoomPage + 1) % pages;
	}

	// what to do with the selected room; a new one; the classic lobby; back
	const bool any = !rooms.empty();
	const bool canJoin = any && !rooms[mSelected].running && rooms[mSelected].freeSeats() > 0;
	const bool canTake = any && rooms[mSelected].running && botSeats(rooms[mSelected]) > 0;
	const bool canWatch = any && rooms[mSelected].running;
	if (canTake)
	{
		const team::RoomInfo& r = rooms[mSelected];
		const int mine = oldSeat(r, mClient->myName());
		if (imgui.doButton(GEN_ID, Vector2(40, 486), mine >= 0 ? "REJOIN" : "PLAY"))
		{
			if (mine >= 0)
				mClient->take(r.id, mine);
			else
			{
				mTakeRoom = r.id;
				imgui.resetSelection();
			}
			return;
		}
	}
	else if (canJoin && imgui.doButton(GEN_ID, Vector2(40, 486), "JOIN"))
		mClient->join(rooms[mSelected].id);
	if (canWatch && imgui.doButton(GEN_ID, Vector2(220, 486), "WATCH"))
		mClient->watch(rooms[mSelected].id);
	if (imgui.doButton(GEN_ID, Vector2(760, 486), "NEW ROOM", TF_ALIGN_RIGHT))
	{
		// a room with the own last rules, opened at once: they are set in the room
		UserConfig c;
		c.loadFile("config.xml");
		mEditor.load();
		team::Settings s;
		s.width = mEditor.width;
		s.maxTouches = mEditor.touches;
		s.scoreToWin = std::max(1, std::min(50, c.getInteger("online_points", 15)));
		s.dashMode[0] = (uint8_t)mEditor.dashMode(0);
		s.dashMode[1] = (uint8_t)mEditor.dashMode(1);
		s.dashBoost = mEditor.dashBoost;
		s.dashDelay = (uint8_t)mEditor.dashDelay;
		openRoom((team::Mode)std::max(1, std::min(3, c.getInteger("online_mode", 2))), s);
	}
	// the classic 1 vs 1 lobby of this server: standard rules, for players of older versions
	if (imgui.doButton(GEN_ID, Vector2(40, 540), "CLASSIC 1 VS 1"))
	{
		openClassicLobby();
		return;
	}
	if (imgui.doButton(GEN_ID, Vector2(760, 540), TextManager::LBL_CANCEL, TF_ALIGN_RIGHT))
		backToServerList();
}

// ---------------------------------------------------------------- DemoMatch

CourtView DemoMatch::step(const std::vector<int>& sides, team::Settings s, const std::vector<Color>& colors)
{
	s.scoreToWin = 99;
	std::string key = std::to_string((int)s.width) + "/" + std::to_string(s.maxTouches) + "/" + std::to_string(s.flags());
	for (size_t i = 0; i < sides.size(); ++i)
		key += "/" + std::to_string(sides[i]) + std::to_string(s.power[i]);
	if (!mMatch || key != mKey || mMatch->state().winner >= 0 || mFrames > 75 * 60)
	{
		mMatch.reset(new team::Match(sides, s));
		mMatch->takeEvents();
		mBots.assign(sides.size(), team::Bot(1));
		mKey = key;
		mFrames = 0;
	}
	team::Input in[team::MAX_SLOTS];
	for (size_t i = 0; i < mBots.size() && i < (size_t)team::MAX_SLOTS; ++i)
		in[i] = mBots[i].think(*mMatch, (int)i);
	mMatch->step(in);
	mMatch->takeEvents();
	mFrames++;
	CourtView v = viewOf(mMatch->state(), s.width, colors, s.power);
	v.ballMarker = false;
	v.fxChannel = 104;
	return v;
}

// ---------------------------------------------------------------- MatchStage

void MatchStage::label(IMGUI& imgui, const Setup& st, int seat, float cx, float y, float w, int infoLines, Result& out)
{
	// name, who it is (with arrows, if it can be changed here), its character (the same) and what that does
	const Seat& s = st.seats[seat];
	const bool locked = st.countdown >= 0;
	if (s.kind == team::SEAT_FREE)
	{
		imgui.doText(imgui.getNextId(), Vector2(cx, y + 6), "FREE SEAT", TF_SMALL_FONT | TF_ALIGN_CENTER);
		if (locked)
			return;
		if (s.canJoin && imgui.doButton(imgui.getNextId(), Vector2(cx, y + 26), "JOIN", TF_ALIGN_CENTER))
			out.joinSeat = seat;
		if (s.canAddBot && imgui.doButton(imgui.getNextId(), Vector2(cx, y + 58), "ADD BOT", TF_ALIGN_CENTER))
			out.botSeat = seat;
		return;
	}
	if ((int)s.name.size() * FONT_WIDTH_NORMAL <= w)
		imgui.doText(imgui.getNextId(), Vector2(cx, y), s.name, TF_ALIGN_CENTER);
	else
		imgui.doText(imgui.getNextId(), Vector2(cx, y + 6), s.name.substr(0, (size_t)(w / FONT_WIDTH_SMALL)), TF_SMALL_FONT | TF_ALIGN_CENTER);
	if (s.tagStepper && !locked)
	{
		// small arrows around a small text
		const float tw = s.tag.size() * FONT_WIDTH_SMALL + 56;
		if (imgui.doImageButton(imgui.getNextId(), Vector2(cx - tw / 2 + 8, y + 31), Vector2(16, 18), "gfx/pfeil_links.bmp", true))
			{ out.tagSeat = seat; out.tagStep = -1; }
		if (imgui.doButton(imgui.getNextId(), Vector2(cx, y + 27), s.tag, TF_SMALL_FONT | TF_ALIGN_CENTER))
			{ out.tagSeat = seat; out.tagStep = 1; }
		if (imgui.doImageButton(imgui.getNextId(), Vector2(cx + tw / 2 - 8, y + 31), Vector2(16, 18), "gfx/pfeil_rechts.bmp", true))
			{ out.tagSeat = seat; out.tagStep = 1; }
	}
	else
		imgui.doText(imgui.getNextId(), Vector2(cx, y + 27), s.tag, TF_SMALL_FONT | TF_ALIGN_CENTER);
	const int power = s.power;
	const float nw = std::strlen(team::powerName(power)) * FONT_WIDTH_NORMAL;
	if (s.powerStepper && !locked)
	{
		// the name is the switch: a click, the next character
		if (imgui.doButton(imgui.getNextId(), Vector2(cx, y + 44), team::powerName(power), TF_ALIGN_CENTER))
		{
			out.powerSeat = seat;
			out.powerStep = 1;
		}
	}
	else
		imgui.doText(imgui.getNextId(), Vector2(cx, y + 44), team::powerName(power), TF_ALIGN_CENTER);
	imgui.doOverlay(imgui.getNextId(), Vector2(cx - nw / 2, y + 70), Vector2(cx + nw / 2, y + 72), powerColor(power), 1.0);
	auto lines = wrapText(team::powerInfo(power, 0), (int)(w / FONT_WIDTH_SMALL));
	for (size_t k = 0; k < lines.size() && (int)k < infoLines; ++k)
		imgui.doText(imgui.getNextId(), Vector2(cx, y + 78 + 13 * k), lines[k], TF_SMALL_FONT | TF_ALIGN_CENTER);
}

StageIdle stageIdle(int p, float t, int i, float settle)
{
	StageIdle id;
	const float ph0 = t + i * 0.61f;
	float breath = 0, lift = 0;
	switch (p)
	{
		case team::POWER_KOLOSS:
		{
			// a heavy breath, in the chest: the top swells and rises, the feet stay
			breath = 0.015f * std::sin(ph0 * 6.283f / 2.8f);
			id.chest = 0.09f * std::sin(ph0 * 6.283f / 2.8f) * settle;
			// the floor gives as it sinks into the breath (the low point is at 3/4 of the cycle)
			const float cyc = ph0 / 2.8f - 0.68f;
			id.crack = settle > 0.5f ? cyc - std::floor(cyc) : -1.f;
			break;
		}
		case team::POWER_BLITZ:
			breath = 0.03f * std::sin(ph0 * 6.283f / 1.2f);
			id.dx = 0.9f * std::sin(t * 41 + i * 3) * std::sin(t * 2.3f + i);
			break;
		case team::POWER_SPRINGER:
		{
			// like a boxer: light quick hops on the toes, never quite the same height; the feet
			// move only in the air: each hop a step to a new spot (or on the spot), planted on landing
			const float period = 0.46f, air = 0.68f;
			const float c = std::fmod(ph0, period) / period;
			const float hop = std::floor(ph0 / period);
			auto rnd = [&](float k, float salt) {
				const float v = std::sin(k * 12.9898f + i * 78.233f + salt) * 43758.5453f;
				return v - std::floor(v);
			};
			// not every beat a hop: a few, then a beat or two on the toes, then again
			auto hops = [&](float k) { return rnd(k, 11.3f) < 0.6f; };
			// where it stands after beat k: the spot of its last hop
			auto spot = [&](float k) {
				for (int back = 0; back < 8; ++back, k -= 1)
					if (hops(k))
						return rnd(k, 0) < 0.3f ? 0.f : (rnd(k, 3.1f) * 2 - 1) * 16;
				return 0.f;
			};
			const float from = spot(hop - 1), to = spot(hop);
			if (hops(hop) && c < air)
			{
				const float q = c / air;
				lift = (8 + 6 * rnd(hop, 7.7f)) * std::sin(3.14159f * q);
				breath = 0.04f * std::sin(3.14159f * q);
				// travelling to the hop's spot, leaning into the step
				const float e = q * q * (3 - 2 * q);
				id.dx += (from + (to - from) * e) * settle;
				id.tilt += (to - from) * 0.45f * std::sin(3.14159f * q) * settle;
			}
			else if (hops(hop))
			{
				// down on the toes, squashed, standing where it landed
				breath = -0.1f * std::sin(3.14159f * (c - air) / (1 - air));
				id.dx += to * settle;
			}
			else
			{
				// on the toes: a light knee bob, staying put
				breath = -0.04f * std::sin(3.14159f * c) * std::sin(3.14159f * c);
				id.dx += to * settle;
			}
			break;
		}
		default:
			breath = 0.04f * std::sin(ph0 * 6.283f / 1.8f);
	}
	id.squash = 1 + breath * settle;
	id.lift = lift * settle;
	id.dx += 1.8f * std::sin(ph0 * 1.7f) * settle;
	return id;
}

float neckCrack(unsigned me, float t)
{
	// over to one side and back, or over to one side, then the other, then back up
	auto hash = [](unsigned a) {
		a ^= a >> 16; a *= 0x7feb352du; a ^= a >> 15; a *= 0x846ca68bu; a ^= a >> 16;
		return a;
	};
	auto rnd = [&](unsigned salt) { return (hash(salt) % 10000) / 10000.f; };
	float start = -100, at = 2 + 6 * rnd(me);
	unsigned n = 0;
	while (at <= t)
	{
		start = at;
		++n;
		at += 9 + 11 * rnd(me + n * 7919u);
	}
	const float c = t - start;
	auto ease = [](float a, float b, float x) {
		const float f = std::max(0.f, std::min(1.f, (x - a) / (b - a)));
		return f * f * (3 - 2 * f);
	};
	const unsigned variant = hash(me * 31u + n * 104729u);
	const float first = variant & 1 ? -1.f : 1.f;
	const float A = 6;
	return variant % 3 == 0
		? first * A * (ease(0.f, 0.35f, c) - ease(0.85f, 1.25f, c))                                 // one side
		: first * A * (ease(0.f, 0.35f, c) - 2 * ease(0.8f, 1.25f, c) + ease(1.75f, 2.15f, c));   // both
}

MatchStage::Result MatchStage::draw(IMGUI& imgui, const Setup& st, const std::function<void(const std::string&, float)>& playSound)
{
	Result out;
	// the teams as a group: per side the first seat in front, near the middle and facing its opponent,
	// the second one further back and further out; everyone breathing while they wait
	const int n = (int)std::min<size_t>(st.seats.size(), 4);
	const float FRONT_Y = 422, BACK_Y = 352;          // where the feet are
	const float FRONT_X = 110, BACK_X = 265;          // from the middle
	const float BACK_SCALE = 0.8f;
	float seatX[4] = {0, 0, 0, 0};
	bool back[4] = {false, false, false, false};
	int nth[2] = {0, 0};
	for (int i = 0; i < n; ++i)
		back[i] = nth[st.seats[i].side]++ > 0;
	// each seat's show by its place on the stage (side, front or back), not by its number: another mode orders the
	// seats differently (2 vs 1: the right front blob is the third seat), and the blobs already there stay
	auto show = [&](int i) -> SeatShow& { return mShow[std::max(0, std::min(1, st.seats[i].side)) * 2 + (back[i] ? 1 : 0)]; };
	// one against one: a little more room between them
	const float frontX = nth[0] <= 1 && nth[1] <= 1 ? FRONT_X + 25 : FRONT_X;
	for (int i = 0; i < n; ++i)
		seatX[i] = 400 + (st.seats[i].side == team::SIDE_LEFT ? -1 : 1) * (back[i] ? BACK_X : frontX);
	auto kindOf = [&](int i) { return st.seats[i].kind; };
	const float t = SDL_GetTicks() / 1000.f;
	const bool counting = st.countdown >= 0;
	bool full = true;
	for (int i = 0; i < n; ++i)
		full = full && kindOf(i) != team::SEAT_FREE;
	auto powerOf = [&](int i) { return st.seats[i].power; };
	const Vector2 VS_AT(400, FRONT_Y - 56);
	const Vector2 COUNT_AT(400, 232);
	std::vector<CourtView::StageEvent> events;
	auto sound = [&](const char* name, float vol) { playSound(std::string("sounds/") + name, vol); };

	// what happened since the last frame: who came, who changed their character, the stage filling, the countdown
	if (mSession != st.session)
	{
		// just came in: everyone makes an entrance, one after the other
		mSession = st.session;
		mShowFull = false;
		mShowCount = -1;
		int order = 0;
		for (int k = 0; k < 4; ++k)
			mShow[k] = SeatShow();
		for (int i = 0; i < n; ++i)
			if (kindOf(i) != team::SEAT_FREE)
				show(i).enter = t + 0.2f + 0.16f * order++;
	}
	{
		// a place nobody stands on any more: whoever comes there next makes an entrance
		bool used[4] = {false, false, false, false};
		for (int i = 0; i < n; ++i)
			used[&show(i) - mShow] = true;
		for (int k = 0; k < 4; ++k)
			if (!used[k] && !mShow[k].who.empty())
				mShow[k] = SeatShow();
	}
	for (int i = 0; i < n; ++i)
	{
		SeatShow& sh = show(i);
		const std::string who = kindOf(i) == team::SEAT_FREE ? std::string() : std::to_string(kindOf(i)) + st.seats[i].name;
		// somebody sat down (not one of the entrances on coming in, which are already timed)
		if (who != sh.who && !who.empty() && !(sh.who.empty() && sh.enter > t - 5))
			sh.enter = t;
		if (who.empty())
			sh.enter = -100;
		if (who != sh.who)
		{
			sh.started = sh.landed = false;
			sh.power = -1;
		}
		sh.who = who;
		sh.bot = kindOf(i) == team::SEAT_BOT;
		const int p = powerOf(i);
		if (!who.empty() && sh.power >= 0 && p != sh.power && sh.landed)
		{
			sh.burst = t;
			events.push_back({CourtView::SE_BURST, -2 - i, Vector2(), powerColor(p)});
			// each character sounds like itself
			sound(("stage_power_" + std::to_string(std::max(0, std::min(3, p))) + ".wav").c_str(), 0.7f);
		}
		sh.power = p;
	}
	float lastEnter = -100;
	for (int i = 0; i < n; ++i)
		if (kindOf(i) != team::SEAT_FREE)
			lastEnter = std::max(lastEnter, show(i).enter);
	// the VS slams in once the last one has arrived
	if (full && !mShowFull && t > lastEnter + 0.9f)
	{
		mSlamTime = t;
		events.push_back({CourtView::SE_SLAM, -1, VS_AT, Color(255, 120, 20)});
		// its boom marks the room filling up; in 1v1 the stage is full the moment the two have arrived, and
		// their entrances are sound enough
		if (n > 2)
			sound("stage_boom.wav", 0.9f);
	}
	if (!full || t > lastEnter + 0.9f)
		mShowFull = full;
	if (st.countdown != mShowCount)
	{
		if (counting)
		{
			if (mShowCount < 0)
			{
				mCountStart = t;
				mWhiteSent = false;
			}
			mCountTime = t;
			const bool fight = st.countdown == 0;
			events.push_back({fight ? CourtView::SE_FIGHT : CourtView::SE_COUNT, -1, COUNT_AT,
				fight ? Color(255, 110, 20) : Color(255, 200, 90)});
			sound("stage_boom.wav", fight ? 1.f : 0.75f);
			if (fight)
			{
				sound("stage_crowd.wav", 0.9f);
				playSound(SoundManager::WHISTLE, 0.6f);
			}
		}
		mShowCount = st.countdown;
	}
	const float charge = counting ? std::min(1.f, (3 - st.countdown + std::min(1.f, t - mCountTime)) / 3.f) : 0.f;
	mCountSeconds = counting ? 3 - st.countdown + std::min(1.f, t - mCountTime) : -1.f;
	const bool pv = st.preview != nullptr;

	// START pressed: the lineup turns into a scene. Black bars slide in, the controls slide out, the camera
	// moves in on the pair in front while they close in on each other: fast at first, then slower and slower,
	// as if time stood still, until BLOB snaps it
	const float sinceCount = t - mCountTime;
	float cine = 0, zoom = 1, slow = 0, rush = 0;
	Vector2 pan;
	const Vector2 CAM_AT(400, 390);
	if (counting && !pv)
	{
		const float q = std::min(1.f, (t - mCountStart) / 0.55f);
		cine = q * q * (3 - 2 * q);
		// like a fist: fast, then slower and slower just before contact (BLOB is the contact)
		const float p = std::min(1.f, (t - mCountStart) / 3.f);
		slow = 1 - std::pow(1 - p, 2.2f);
		zoom = 1 + 0.36f * slow + (st.countdown == 0 ? 0.14f * std::exp(-sinceCount * 7) : 0.f);
		// after the contact: the camera rushes into the clash and everything burns out to white
		if (st.countdown == 0)
		{
			rush = std::max(0.f, std::min(1.f, (sinceCount - 0.3f) / 0.5f));
			zoom *= 1 + 5 * std::pow(rush, 2.2f);
		}
		pan = Vector2(0, -16 * slow);
	}
	auto cam = [&](const Vector2& p) { return CAM_AT + (p - CAM_AT) * zoom + pan; };

	// the stage: each half lit in its front blob's colour, the clash in the middle hotter once everyone is there
	CourtView v;
	v.width = 800;
	v.stage = 0.97f;      // the menu's picture, all but dark: a stage, not the beach
	v.ball = Vector2(-500, -500);
	v.ballMarker = false;
	v.fxChannel = 140;
	float labelY[4] = {0, 0, 0, 0};
	int viewOf[4] = {-1, -1, -1, -1};
	int front[2] = {-1, -1};
	for (int i = 0; i < n; ++i)
	{
		if (!back[i])
			front[st.seats[i].side] = i;
		const float k = kindOf(i) == team::SEAT_FREE ? 1.f : team::powerSize(powerOf(i));
		labelY[i] = back[i] ? BACK_Y - 89 * BACK_SCALE * k - (kindOf(i) == team::SEAT_FREE ? 96 : 112) : FRONT_Y + 14;
	}
	// over the match: the labels in a row under the rules, out of the way of the play
	float labelX[4];
	for (int i = 0; i < n; ++i)
	{
		labelX[i] = seatX[i];
		if (pv)
		{
			const int sd = st.seats[i].side, cnt = nth[sd];
			int idx = 0;
			for (int j = 0; j < i; ++j)
				idx += st.seats[j].side == sd;
			// the front one nearer the middle
			const float slot = cnt == 1 ? 0.5f : (sd == team::SIDE_LEFT ? 1 - idx : idx) * 0.5f + 0.25f;
			labelX[i] = (sd == team::SIDE_LEFT ? 0 : 400) + 400 * slot;
			labelY[i] = 146;
		}
	}
	auto colorOf = [&](int i) {
		const Seat& s = st.seats[i];
		return s.kind == team::SEAT_FREE || s.teamColor ? TEAM_COLOR[s.side][back[i] ? 1 : 0] : s.color;
	};
	v.stageLeft = front[0] >= 0 && kindOf(front[0]) != team::SEAT_FREE ? colorOf(front[0]) : TEAM_COLOR[0][0];
	v.stageRight = front[1] >= 0 && kindOf(front[1]) != team::SEAT_FREE ? colorOf(front[1]) : TEAM_COLOR[1][0];
	v.seam = full ? 1.f : 0.4f;
	const float DROP = 0.42f;
	// the back row first: the front one stands before it
	for (int row = 1; row >= 0; --row)
		for (int i = 0; i < n; ++i)
		{
			if (back[i] != (row == 1))
				continue;
			const int b = v.blobs++;
			viewOf[i] = b;
			const int sd = st.seats[i].side;
			v.blobColor[b] = colorOf(i);
			// counting down, the back ones step up behind their partners: forward, a little bigger
			const float stepUp = back[i] && kindOf(i) != team::SEAT_FREE ? slow : 0.f;
			v.blobScale[b] = back[i] ? BACK_SCALE + 0.12f * stepUp : 1.f;
			const Vector2 at(seatX[i], (back[i] ? BACK_Y + (FRONT_Y - BACK_Y) * 0.4f * stepUp : FRONT_Y) - 45);
			v.blobGround[b] = at.y;
			if (kindOf(i) == team::SEAT_FREE)
			{
				// a free seat: a faint blob in the team's colour holds the place
				v.blobPos[b] = Vector2(-2000, at.y);
				v.ghosts.push_back({at, b, 0.f, 0.2f + 0.07f * std::sin(t * 2.2f + i)});
				continue;
			}
			SeatShow& sh = show(i);
			const int p = powerOf(i);
			v.blobPower[b] = (uint8_t)p;
			v.blobCharge[b] = charge;
			// the entrance: a player drops in from above and lands with a thud, a bot boots up
			const float u = t - sh.enter;
			if (u < 0)
			{
				v.blobPos[b] = Vector2(-2000, at.y);
				continue;
			}
			if (!sh.started)
			{
				sh.started = true;
				if (sh.bot)
				{
					events.push_back({CourtView::SE_BOOT, -2 - i, Vector2(), Color()});
					sound("stage_zap.wav", 0.55f);
				}
			}
			float lift = 0, squash = 1, tilt = 0, dx = 0;
			if (!sh.bot && u < DROP)
			{
				const float q = u / DROP;
				lift = 560 * (1 - q * q);
				squash = 1.14f;
			}
			else
			{
				if (!sh.landed)
				{
					sh.landed = true;
					if (!sh.bot)
					{
						events.push_back({CourtView::SE_LAND, -2 - i, Vector2(), Color()});
						sound("stage_boom.wav", 0.45f);
					}
				}
				if (sh.bot)
					v.blobReveal[b] = u < 0.45f ? 0.f : std::min(1.f, (u - 0.45f) / 0.65f);
				else if (u - DROP < 1.2f)
				{
					// landed: squashed flat, springing back
					const float w = u - DROP;
					squash = 1 - 0.32f * std::exp(-6 * w) * std::cos(15 * w);
				}
				// idle, by character
				const float settle = std::min(1.f, std::max(0.f, (u - DROP - 0.6f) / 0.6f));
				const StageIdle id = stageIdle(p, t, i, settle);
				squash *= id.squash;
				lift += id.lift;
				dx += id.dx;
				tilt += id.tilt;
				v.blobChest[b] = id.chest;
				v.blobCrack[b] = id.crack;
				// before the fight: now and then the two in front crack their necks, each in its own time (random
				// gaps of 9 to 20 s): over to one side and back, or over to one side, then the other, then back up
				const int other = front[1 - sd];
				if (!back[i] && other >= 0 && kindOf(other) != team::SEAT_FREE)
				{
					tilt += neckCrack((unsigned)i * 977u + (unsigned)sd * 31u + 5u, t) * settle;
				}
				// charging up before the start: crouched, trembling, the front pair edging towards each other;
				// at FIGHT they lunge
				if (charge > 0)
				{
					squash *= 1 - 0.08f * charge;
					// the trembling dies down as time slows
					dx += std::sin(t * 60 + i) * 1.6f * charge * (1 - 0.7f * slow);
					if (!back[i])
					{
						// closing in until they all but touch, then BLOB: the contact
						const float dir = sd == team::SIDE_LEFT ? 1.f : -1.f;
						const float reach = frontX - 52;
						dx += dir * reach * slow;
						if (st.countdown == 0)
						{
							const float l = std::min(1.f, sinceCount / 0.06f);
							dx += dir * 14 * l - dir * 22 * std::max(0.f, std::min(1.f, (sinceCount - 0.08f) / 0.25f));
							squash *= 1 - 0.14f * l * std::exp(-sinceCount * 6);
						}
					}
					else
					{
						// right behind the partner, leaning in; on 1 they leap, fast at first, then slower and
						// slower, hanging all but still in the air at BLOB: the whole team goes in
						const float dir = sd == team::SIDE_LEFT ? 1.f : -1.f;
						dx += dir * (BACK_X - frontX - 40) * slow;
						tilt += dir * 7 * slow;
						const float sinceStart = t - mCountStart;
						const float crouch = std::max(0.f, std::min(1.f, (sinceStart - 1.55f) / 0.25f));
						const float j = std::max(0.f, std::min(1.f, (sinceStart - 1.8f) / 1.4f));
						const float rise = 1 - std::pow(1 - j, 4.f);
						lift += 62 * rise;
						dx += dir * 26 * rise;
						// down into it, then stretched by the launch
						squash *= j <= 0 ? 1 - 0.18f * crouch : 1 + 0.2f * std::exp(-j * 9);
					}
				}
			}
			v.blobSquash[b] = squash;
			v.blobTilt[b] = tilt;
			v.blobPos[b] = Vector2(at.x + dx, at.y - lift);
			// its nameplate, once it is there
			const float nw = (float)st.seats[i].name.size() * FONT_WIDTH_NORMAL;
			v.plates.push_back({Vector2(seatX[i], labelY[i] + 13), std::max(170.f, nw + 80), 30, scaleColor(colorOf(i), 0.8f),
				st.seats[i].mine ? 0.85f : 0.6f});
		}
	// this frame's events join the last second's (given again, so that none is lost to a frame not drawn)
	for (auto& e : events)
	{
		e.id = ++gStageEventId;
		mRecent.push_back({t, e});
	}
	while (!mRecent.empty() && mRecent.front().first < t - 1.f)
		mRecent.erase(mRecent.begin());
	for (const auto& re : mRecent)
	{
		CourtView::StageEvent e = re.second;
		if (e.blob <= -2)
			e.blob = viewOf[-2 - e.blob];   // a seat's event: its blob in the view
		else if (e.blob >= 0)
			e.blob = -1;
		v.events.push_back(e);
	}
	// lightning between the two in front once everyone is there (stronger while counting down)
	if (full && front[0] >= 0 && front[1] >= 0 && show(front[0]).landed && show(front[1]).landed)
	{
		v.bolts = counting ? 1.f : 0.55f;
		v.boltFrom = viewOf[front[0]];
		v.boltTo = viewOf[front[1]];
	}
	// START glows, waiting to be pressed
	if (st.startButton && full && !counting)
		v.plates.push_back({Vector2(712, 574), 190, 44, Color(255, 170, 30), 0.4f + 0.3f * std::sin(t * 6)});
	if (pv)
	{
		// the match instead of the lineup; dark bands behind the controls
		imgui.doCourtPreview(imgui.getNextId(), Vector2(0, 0), Vector2(800, 600), *st.preview);
		imgui.doOverlay(imgui.getNextId(), Vector2(0, 0), Vector2(800, 140), Color(8, 10, 18), 0.6);
		for (int i = 0; i < n; ++i)
		{
			const float w = n > 2 ? 190.f : 260.f;
			uiPanel(imgui, labelX[i] - w / 2, labelY[i] - 6, w, kindOf(i) == team::SEAT_FREE ? 90.f : 112.f, colorOf(i), 0.62f);
		}
		imgui.doOverlay(imgui.getNextId(), Vector2(0, 548), Vector2(800, 600), Color(8, 10, 18), 0.6);
	}
	else
	{
		imgui.doCourtPreview(imgui.getNextId(), cam(Vector2(0, 0)), cam(Vector2(800, 600)), v);
		if (cine > 0)
		{
			imgui.doOverlay(imgui.getNextId(), Vector2(0, 0), Vector2(800, 50 * cine), Color(0, 0, 0), 1.0);
			imgui.doOverlay(imgui.getNextId(), Vector2(0, 600 - 50 * cine), Vector2(800, 600), Color(0, 0, 0), 1.0);
		}
	}
	const float upOff = -160 * cine, downOff = 70 * cine;   // the controls sliding away

	// VS: beating like a heart, slammed in when the stage fills, on fire once everyone is there
	{
		const float ph = std::fmod(t, 0.95f);
		const float beat = std::exp(-ph * ph / 0.0025f) + 0.55f * std::exp(-(ph - 0.2f) * (ph - 0.2f) / 0.0025f);
		float scale = 1 + (full ? 0.16f : 0.05f) * beat;
		const float u = t - mSlamTime;
		if (u < 0.22f)
			scale *= 1 + 3.5f * (1 - u / 0.22f) * (1 - u / 0.22f);
		else if (u < 0.5f)
			scale *= 1 - 0.1f * std::sin(3.14159f * (u - 0.22f) / 0.28f);
		float h = 66 * scale * zoom;
		// counting down it burns off, at FIGHT it blows up and is gone: the two face each other
		float va = 1;
		if (counting && !pv)
		{
			va = std::max(0.f, 1 - 1.6f * slow);   // out of the way as they close in
			if (st.countdown == 0)
			{
				va *= std::max(0.f, 1 - sinceCount / 0.3f);
				h *= 1 + 1.5f * sinceCount;
			}
		}
		if (pv || va <= 0)
			;
		else if (counting)
		{
			imgui.doBigText(imgui.getNextId(), "VS", cam(VS_AT), h * 1.14f, Color(210, 40, 0), 0.95f * va, Color(255, 80, 0), (0.8f + 0.5f * beat) * va);
			imgui.doBigText(imgui.getNextId(), "VS", cam(VS_AT), h, Color(255, 214, 80), va);
		}
		else if (full)
		{
			imgui.doBigText(imgui.getNextId(), "VS", cam(VS_AT), h * 1.14f, Color(210, 40, 0), 0.95f, Color(255, 80, 0), 0.8f + 0.5f * beat);
			imgui.doBigText(imgui.getNextId(), "VS", cam(VS_AT), h, Color(255, 214, 80), 1.f);
		}
		else
			imgui.doBigText(imgui.getNextId(), "VS", cam(VS_AT), h, Color(190, 170, 160), 0.7f, Color(255, 120, 40), 0.25f + 0.2f * beat);
	}

	imgui.doText(imgui.getNextId(), Vector2(20, 8 + upOff), st.title);
	imgui.doText(imgui.getNextId(), Vector2(780, 14 + upOff), st.note, TF_SMALL_FONT | TF_ALIGN_RIGHT);

	// the rules, in the sky: up to three in a row, the rest under them
	{
		const int count = (int)st.rules.size();
		const int first = count <= 3 ? count : (count + 1) / 2;
		for (int k = 0; k < count; ++k)
		{
			const Rule& rl = st.rules[k];
			const int row = k < first ? 0 : 1;
			const int m = row == 0 ? first : count - first, idx = row == 0 ? k : k - first;
			const float cx = 800.f * (idx + 0.5f) / m, y = (row == 0 ? 40.f : 92.f) + upOff;
			const float w = std::min(260.f, 800.f / m - 30);
			imgui.doText(imgui.getNextId(), Vector2(cx, y), rl.title, TF_SMALL_FONT | TF_ALIGN_CENTER);
			if (rl.cog && rl.editable && !counting
				&& imgui.doImageButton(imgui.getNextId(), Vector2(cx + rl.title.size() * FONT_WIDTH_SMALL / 2.f + 16, y + 6),
					Vector2(20, 20), "gfx/zahnrad.bmp", true))
				out.cog = true;
			// the ?: the font's own, a text button like the rest
			if (rl.help && rl.editable && !counting
				&& imgui.doButton(imgui.getNextId(), Vector2(cx + rl.title.size() * FONT_WIDTH_SMALL / 2.f + 10, y), "?", TF_SMALL_FONT))
				out.help = true;
			// a long value in the small font
			const bool small = (rl.value.size() * FONT_WIDTH_NORMAL) > w - 56;
			if (rl.editable && !counting)
			{
				int d = 0;
				if (small)
				{
					if (imgui.doImageButton(imgui.getNextId(), Vector2(cx - w / 2 + 11, y + 28), Vector2(22, 24), "gfx/pfeil_links.bmp", true)) d = -1;
					if (imgui.doButton(imgui.getNextId(), Vector2(cx, y + 22), rl.value, TF_SMALL_FONT | TF_ALIGN_CENTER))
						d = rl.help ? UI_HELP : 1;
					if (imgui.doImageButton(imgui.getNextId(), Vector2(cx + w / 2 - 11, y + 28), Vector2(22, 24), "gfx/pfeil_rechts.bmp", true)) d = 1;
				}
				else
					d = uiStepper(imgui, cx - w / 2, y + 16, w, rl.value, rl.help);
				// a click on the value of a rule with a list: the list (the arrows step)
				if (d == UI_HELP)
					out.help = true;
				else if (d)
				{
					out.rule = k;
					out.ruleStep = d;
				}
			}
			else
				imgui.doText(imgui.getNextId(), Vector2(cx, small ? y + 22 : y + 16), rl.value, (small ? TF_SMALL_FONT : 0) | TF_ALIGN_CENTER);
		}
	}

	// each seat's label: above the blobs at the back, under the ones in front (once the blob is there)
	for (int i = 0; i < n; ++i)
	{
		if (kindOf(i) != team::SEAT_FREE && t < show(i).enter)
			continue;
		// the back ones leaping: their labels (above them) out of the way
		if (!pv && counting && back[i] && t - mCountStart > 1.55f)
			continue;
		Vector2 lp(labelX[i], labelY[i]);
		if (!pv && back[i] && kindOf(i) != team::SEAT_FREE)
		{
			// with its blob stepping up
			const float dir = st.seats[i].side == team::SIDE_LEFT ? 1.f : -1.f;
			lp += Vector2(dir * (BACK_X - frontX - 40) * slow, (FRONT_Y - BACK_Y) * 0.4f * slow);
		}
		if (!pv)
			lp = cam(lp);
		label(imgui, st, i, lp.x, lp.y, pv ? (n > 2 ? 180.f : 240.f) : back[i] ? 240.f : 200.f, pv ? 2 : back[i] ? 2 : 3, out);
		// a new character: its name stamps in
		const float u = t - show(i).burst;
		if (kindOf(i) != team::SEAT_FREE && u < 0.75f)
		{
			const float q = std::min(1.f, u / 0.16f);
			const float a = u < 0.4f ? 1.f : 1 - (u - 0.4f) / 0.35f;
			const int p = powerOf(i);
			const float h = 24 * (1 + 2.6f * (1 - q) * (1 - q)) * (u < 0.4f ? 1.f : 1 + (u - 0.4f) * 0.6f);
			imgui.doBigText(imgui.getNextId(), team::powerName(p), Vector2(lp.x, lp.y + 56), h,
				brighterColor(powerColor(p)), a, powerColor(p), 1.2f * a);
		}
	}

	// at the bottom: leave on one side; on the other what to do next
	if (imgui.doButton(imgui.getNextId(), Vector2(20, 560 + downOff), st.leave))
		out.leave = true;
	if (st.previewButton && !counting
		&& imgui.doButton(imgui.getNextId(), Vector2(400, 560 + downOff), pv ? "LINEUP" : "PREVIEW", TF_ALIGN_CENTER))
		out.togglePreview = true;
	if (st.startButton && (full || counting))
	{
		// START (during the countdown: no countdown, straight into the match)
		if (imgui.doButton(imgui.getNextId(), Vector2(780, 560), "START", TF_ALIGN_RIGHT))
			out.start = true;
	}
	else if (counting)
		;
	else if (!full && st.fillButton)
	{
		if (imgui.doButton(imgui.getNextId(), Vector2(780, 566), "FILL WITH BOTS", TF_ALIGN_RIGHT | TF_SMALL_FONT))
			out.fill = true;
	}
	else if (!st.waiting.empty())
		imgui.doText(imgui.getNextId(), Vector2(780, 566), st.waiting, TF_SMALL_FONT | TF_ALIGN_RIGHT);

	// the countdown: 3, 2, 1 slammed in one after the other, then FIGHT
	if (counting)
	{
		const float u = t - mCountTime;
		const float q = std::min(1.f, u / 0.18f);
		const float a = u < 0.72f ? 1.f : std::max(0.f, 1 - (u - 0.72f) / 0.28f);
		const float sc = 1 + 2.2f * (1 - q) * (1 - q);
		if (st.countdown > 0)
		{
			imgui.doBigText(imgui.getNextId(), std::to_string(st.countdown), cam(COUNT_AT), 130 * sc * 1.1f, Color(200, 50, 0), a, Color(255, 100, 0), a);
			imgui.doBigText(imgui.getNextId(), std::to_string(st.countdown), cam(COUNT_AT), 130 * sc, Color(255, 236, 170), a);
		}
		else
		{
			imgui.doBigText(imgui.getNextId(), "BLOB", cam(COUNT_AT), 104 * sc * 1.1f * (1 + 1.5f * rush), Color(200, 30, 0), a, Color(255, 60, 0), 1.2f * a);
			imgui.doBigText(imgui.getNextId(), "BLOB", cam(COUNT_AT), 104 * sc * (1 + 1.5f * rush), Color(255, 220, 90), a);
		}
	}
	if (rush > 0)
	{
		imgui.doOverlay(imgui.getNextId(), Vector2(0, 0), Vector2(800, 600), Color(255, 255, 255), std::pow(rush, 1.6f));
		if (rush >= 1 && !mWhiteSent)
		{
			mWhiteSent = true;
			out.whiteOut = true;
		}
	}
	return out;
}

// ---------------------------------------------------------------- TeamOnlineState: the room

void TeamOnlineState::room(const team::RoomInfo& r)
{
	IMGUI& imgui = getIMGUI();
	const bool host = mClient->isRoomHost();
	const bool counting = r.countdown >= 0;
	auto sides = team::seatSides(r.mode);
	const int n = (int)std::min(r.kind.size(), sides.size());

	MatchStage::Setup st;
	st.title = "ROOM " + std::to_string(r.id);
	st.note = host ? "YOU ARE THE HOST" : "THE HOST SETS THE RULES";
	st.session = r.id;
	st.countdown = r.countdown;
	st.startButton = host;
	st.fillButton = true;
	st.waiting = host ? "" : "WAITING FOR THE HOST";
	for (int i = 0; i < n; ++i)
	{
		MatchStage::Seat s;
		s.side = sides[i];
		s.kind = r.kind[i];
		s.name = r.name[i];
		s.mine = i == mClient->myRoomSeat();
		const bool player = r.kind[i] == team::SEAT_PLAYER;
		s.tag = !player ? "BOT" : s.mine ? "YOU" : "PLAYER";
		if (i == r.hostSeat)
			s.tag += " - HOST";
		s.teamColor = !player || i >= (int)r.color.size() || !r.color[i];
		s.color = s.teamColor ? Color() : Color(r.color[i]);
		s.power = s.mine ? mPower : i < (int)r.power.size() ? r.power[i] : 0;
		// the own character; the host's for the bots
		s.powerStepper = s.mine || (r.kind[i] == team::SEAT_BOT && host);
		s.canJoin = s.canAddBot = true;
		st.seats.push_back(s);
	}
	// the rules: the host steps through them (each change goes to the server at once)
	team::Mode mode = r.mode;
	team::Settings set = r.settings;
	RulesEditor dash;
	dash.setDashModes(set.dashMode[0], set.dashMode[1]);
	auto rule = [&](const char* title, const std::string& value, bool cog = false) {
		MatchStage::Rule rl;
		rl.title = title;
		rl.value = value;
		rl.editable = host;
		rl.cog = cog;
		st.rules.push_back(rl);
	};
	rule("MODE", team::modeName(mode));
	rule("COURT LENGTH", std::to_string((int)set.width));
	rule("POINTS TO WIN", std::to_string(set.scoreToWin));
	rule("TOUCHES PER SIDE", set.maxTouches ? std::to_string(set.maxTouches) : std::string("NO LIMIT"));
	rule("DASH", dash.sidesText(), true);

	// PREVIEW: the room's match as set up, every seat played by a bot (here only, the server knows nothing of it)
	st.previewButton = true;
	CourtView demoView;
	if (mPreview)
	{
		team::Settings s = set;
		std::vector<int> demoSides(sides.begin(), sides.begin() + n);
		std::vector<Color> colors;
		for (int i = 0; i < n; ++i)
		{
			s.power[i] = (uint8_t)st.seats[i].power;
			int nthOfSide = 0;
			for (int j = 0; j < i; ++j)
				nthOfSide += sides[j] == sides[i];
			const bool own = !st.seats[i].teamColor && st.seats[i].kind != team::SEAT_FREE;
			colors.push_back(own ? st.seats[i].color : TEAM_COLOR[sides[i]][nthOfSide > 0 ? 1 : 0]);
		}
		demoView = mDemo.step(demoSides, s, colors);
		st.preview = &demoView;
	}

	const MatchStage::Result res = mStage.draw(imgui, st, [this](const std::string& s, float v) { playSound(s, v); });
	getApp().getAmbience().lineup(mStage.countSeconds());   // the stage's sound, flaring up with START
	if (res.whiteOut)
		getApp().getRenderManager().whiteIn(0.3f, 0.55f);
	if (res.togglePreview)
		mPreview = !mPreview;

	if (res.powerSeat >= 0)
	{
		const int was = st.seats[res.powerSeat].power;
		const int p = (was + team::POWER_COUNT + res.powerStep) % team::POWER_COUNT;
		if (st.seats[res.powerSeat].mine)
		{
			mPower = p;
			mClient->setPower(mPower);
			UserConfig c;
			c.loadFile("config.xml");
			c.setInteger("power_left", mPower);
			c.saveFile("config.xml");
		}
		else
			mClient->setBotPower(res.powerSeat, p);
	}
	if (res.joinSeat >= 0)
		mClient->moveSeat(res.joinSeat);
	if (res.botSeat >= 0)
		mClient->addBot(res.botSeat);
	if (res.fill)
		for (std::size_t i = 0; i < r.kind.size(); ++i)
			if (r.kind[i] == team::SEAT_FREE)
				mClient->addBot((int)i);
	if (res.start)
		mClient->begin();
	if (res.leave)
	{
		mClient->leave();
		return;
	}
	if (res.cog && host && !counting)
	{
		// the dash details: the editor's view, sent when it closes
		mEditor.setDashModes(set.dashMode[0], set.dashMode[1]);
		mEditor.dashBoost = set.dashBoost;
		mEditor.dashDelay = set.dashDelay;
		mDashView = true;
		imgui.resetSelection();
		return;
	}
	if (res.rule >= 0 && host && !counting)
	{
		const int d = res.ruleStep;
		switch (res.rule)
		{
			case 0:
				mode = (team::Mode)(((int)mode - 1 + 3 + d) % 3 + 1);
				break;
			case 1:
				set.width = (float)stepWidth((int)set.width, d);
				break;
			case 2:
				set.scoreToWin = stepPoints(set.scoreToWin, d);
				break;
			case 3:
				set.maxTouches = stepTouches(set.maxTouches, d);
				break;
			case 4:
				dash.dashSides = (dash.dashSides + 4 + d) % 4;
				set.dashMode[0] = (uint8_t)dash.dashMode(0);
				set.dashMode[1] = (uint8_t)dash.dashMode(1);
				break;
		}
		mClient->setRoomSettings(mode, set);
		// the host's rules are its own for the next room too
		RulesEditor e;
		e.width = (int)set.width;
		e.touches = set.maxTouches;
		e.setDashModes(set.dashMode[0], set.dashMode[1]);
		e.dashBoost = set.dashBoost;
		e.dashDelay = set.dashDelay;
		e.save();
		UserConfig c;
		c.loadFile("config.xml");
		c.setInteger("online_mode", (int)mode);
		c.setInteger("online_points", set.scoreToWin);
		c.saveFile("config.xml");
	}
	(void)n;
}

// ---------------------------------------------------------------- MatchSetupState: NEXT MATCH

MatchSetupState::MatchSetupState()
{
	mRuleSets = ruleSets(mRuleSet);
	UserConfig c;
	c.loadFile("config.xml");
	mMode = std::max(0, std::min(3, c.getInteger("local_mode", 0)));
	mPoints = std::max(1, std::min(50, c.getInteger("local_points", 15)));
	// the opponent in front as before (PLAYER 2 or a CPU), the other seats CPUs unless one is player 2
	const int level = botlevel::fromDelay(c.getInteger("right_script_strength"));
	mKind[1] = c.getBool("right_player_human") ? -1 : level;
	mKind[2] = std::max(-1, std::min(botlevel::COUNT - 1, c.getInteger("local_mate", level)));
	mKind[3] = std::max(-1, std::min(botlevel::COUNT - 1, c.getInteger("local_opponent2", level)));
	for (int r = 2; r < 4; ++r)
		if (mKind[r] < 0 && (mKind[1] < 0 || (r == 3 && mKind[2] < 0)))
			mKind[r] = level;   // one player 2 at most
	const char* const POWER_KEY[4] = {"power_left", "power_right", "power_mate", "power_opponent2"};
	for (int r = 0; r < 4; ++r)
		mPower[r] = (uint8_t)team::clampPower(c.getInteger(POWER_KEY[r], 0));
	for (int i = 0; i < 2; ++i)
	{
		const PlayerIdentity id = c.loadPlayerIdentity((PlayerSide)i, true);
		mColor[i] = id.getStaticColor();
		mName[i] = id.getName();
	}
}

std::vector<int> MatchSetupState::sides() const
{
	return localSides(mMode);
}

std::vector<int> MatchSetupState::roles() const
{
	// per side the first seat in front: player 1 and the opponent, then the teammate and the second opponent
	std::vector<int> r;
	int n[2] = {0, 0};
	for (int s : sides())
		r.push_back(s == team::SIDE_LEFT ? (n[0]++ == 0 ? 0 : 2) : (n[1]++ == 0 ? 1 : 3));
	return r;
}

void MatchSetupState::save()
{
	// everything chosen here is kept for next time (START in the main menu plays with it)
	mEditor.save();
	UserConfig c;
	c.loadFile("config.xml");
	if (!mRuleSets.empty())
		c.setString("rules", mRuleSets[mRuleSet] + ".lua");
	c.setInteger("local_mode", mMode);
	c.setInteger("local_points", mPoints);
	c.setInteger("scoretowin", mPoints);   // the classic 1 vs 1 (DuelMatch) plays to it
	c.setBool("right_player_human", mKind[1] < 0);
	if (mKind[1] >= 0)
	{
		c.setInteger("right_script_strength", botlevel::DELAY[mKind[1]]);
		if (c.getString("right_script_name").empty())
			c.setString("right_script_name", "reduced");
	}
	c.setInteger("local_mate", mKind[2]);
	c.setInteger("local_opponent2", mKind[3]);
	const char* const POWER_KEY[4] = {"power_left", "power_right", "power_mate", "power_opponent2"};
	for (int r = 0; r < 4; ++r)
		c.setInteger(POWER_KEY[r], mPower[r]);
	c.saveFile("config.xml");
}

State* MatchSetupState::savedMatch()
{
	MatchSetupState setup;
	return setup.makeMatch();
}

void MatchSetupState::launch()
{
	save();
	try
	{
		switchState(makeMatch());
	}
	catch (const std::exception& e)
	{
		std::cerr << "could not start the game: " << e.what() << std::endl;
		switchState(new MainMenuState());
	}
}

State* MatchSetupState::makeMatch() const
{
	{
		if (mMode == 0)
			return new LocalGameState();
		// a team mode: the team engine, here
		team::Settings s;
		s.width = (float)mEditor.width;
		s.maxTouches = mEditor.touches;
		s.scoreToWin = mPoints;
		s.dashMode[0] = (uint8_t)mEditor.dashMode(0);
		s.dashMode[1] = (uint8_t)mEditor.dashMode(1);
		s.dashBoost = mEditor.dashBoost;
		s.dashDelay = (uint8_t)mEditor.dashDelay;
		std::vector<LocalTeamState::Seat> seats;
		const std::vector<int> sd = sides(), rl = roles();
		int nth[2] = {0, 0};
		for (size_t i = 0; i < sd.size(); ++i)
		{
			LocalTeamState::Seat seat;
			seat.side = sd[i];
			const int r = rl[i];
			seat.player = r == 0 ? 0 : mKind[r] < 0 ? 1 : -1;
			seat.level = std::max(0, mKind[r]);
			seat.power = mPower[r];
			s.power[i] = mPower[r];
			const Color team = TEAM_COLOR[sd[i]][std::min(nth[sd[i]]++, 1)];
			seat.color = seat.player >= 0 ? mColor[seat.player] : team;
			seat.name = seat.player >= 0 ? mName[seat.player] : std::string("CPU");
			seats.push_back(seat);
		}
		return new LocalTeamState(seats, s);
	}
}

void MatchSetupState::step_impl()
{
	IMGUI& imgui = getIMGUI();
	imgui.doCursor();
	imgui.doImage(GEN_ID, Vector2(400, 300), "background");
	imgui.doOverlay(GEN_ID, Vector2(0, 0), Vector2(800, 600), Color(0, 0, 0), 0.82);

	if (mDashView)
	{
		if (mEditor.drawDash(imgui, getInputMgr().exit()))
		{
			mDashView = false;
			imgui.resetSelection();
		}
		return;
	}
	if (mRuleList)
	{
		const int r = drawRuleList(imgui, mRuleChoices, mRuleSet, getInputMgr().exit());
		if (r != -1)
		{
			if (r >= 0)
				mRuleSet = r;
			mRuleList = false;
			imgui.resetSelection();
		}
		return;
	}

	// START: the countdown, then the match
	const float t = SDL_GetTicks() / 1000.f;
	int countdown = -1;
	if (mStartAt >= 0)
	{
		const float el = t - mStartAt;
		if (el >= 4)
		{
			launch();
			return;
		}
		countdown = 3 - (int)el;
	}

	// the same stage as an online room: player 1 and its side against the other (each other seat PLAYER 2 or a CPU
	// of a strength; in a team mode the CPUs play in their team's colours)
	MatchStage::Setup st;
	st.title = "NEXT MATCH";
	st.session = 1;
	st.countdown = countdown;
	st.startButton = true;
	st.leave = imgui.getText(TextManager::LBL_CANCEL);
	const std::vector<int> sd = sides(), rl = roles();
	const bool teamMode = mMode != 0;
	for (size_t i = 0; i < sd.size(); ++i)
	{
		MatchStage::Seat s;
		s.side = sd[i];
		const int r = rl[i];
		const bool cpu = r != 0 && mKind[r] >= 0;
		s.kind = cpu ? team::SEAT_BOT : team::SEAT_PLAYER;
		s.name = cpu ? std::string("CPU") : mName[r == 0 ? 0 : 1];
		s.tag = r == 0 ? "PLAYER 1" : cpu ? std::string("CPU - ") + botlevel::NAME[mKind[r]] : std::string("PLAYER 2");
		s.tagStepper = r != 0;
		s.color = !cpu ? mColor[r == 0 ? 0 : 1] : mColor[1];
		s.teamColor = cpu && teamMode;
		s.power = mPower[r];
		s.powerStepper = true;
		s.mine = r == 0;
		st.seats.push_back(s);
	}
	auto rule = [&](const std::string& title, const std::string& value, bool cog = false, bool help = false) {
		MatchStage::Rule rl;
		rl.title = title;
		rl.value = value;
		rl.editable = true;
		rl.cog = cog;
		rl.help = help;
		st.rules.push_back(rl);
	};
	// the rules of the mode: points to win in every mode, a 1 vs 1 also by its rule set (a rule set may change the points)
	enum { R_MODE, R_WIDTH, R_POINTS, R_TOUCHES, R_RULESET, R_DASH };
	std::vector<int> shown;
	rule("MODE", LOCAL_MODE_NAME[mMode]);
	shown.push_back(R_MODE);
	rule("COURT LENGTH", std::to_string(mEditor.width));
	shown.push_back(R_WIDTH);
	rule("POINTS TO WIN", std::to_string(mPoints));
	shown.push_back(R_POINTS);
	rule("TOUCHES PER SIDE", mEditor.touches == 0 ? std::string("NO LIMIT") : std::to_string(mEditor.touches));
	shown.push_back(R_TOUCHES);
	if (!teamMode)
	{
		rule("RULE SET", mRuleSets.empty() ? std::string("-") : ruleSetName(mRuleSets[mRuleSet]), false, !mRuleSets.empty());
		shown.push_back(R_RULESET);
	}
	rule("DASH", mEditor.sidesText(), true);
	shown.push_back(R_DASH);

	// PREVIEW: the match as it will be, CPUs play it with these blobs, on this court, with this dash
	st.previewButton = true;
	CourtView demoView;
	if (mPreview)
	{
		team::Settings s;
		s.width = (float)mEditor.width;
		s.maxTouches = mEditor.touches;
		s.dashMode[0] = (uint8_t)mEditor.dashMode(0);
		s.dashMode[1] = (uint8_t)mEditor.dashMode(1);
		s.dashBoost = mEditor.dashBoost;
		s.dashDelay = (uint8_t)mEditor.dashDelay;
		std::vector<Color> colors;
		const std::vector<Color> teamColors = previewColors(sd);
		for (size_t i = 0; i < sd.size(); ++i)
		{
			s.power[i] = mPower[rl[i]];
			colors.push_back(st.seats[i].teamColor ? teamColors[i] : st.seats[i].color);
		}
		demoView = mDemo.step(sd, s, colors);
		st.preview = &demoView;
	}

	const MatchStage::Result res = mStage.draw(imgui, st, [this](const std::string& s, float v) { playSound(s, v); });
	getApp().getAmbience().lineup(mStage.countSeconds());   // the stage's sound, flaring up with START

	if (res.whiteOut)
		getApp().getRenderManager().whiteIn(0.3f, 0.55f);
	if (res.togglePreview)
		mPreview = !mPreview;
	if (res.powerSeat >= 0)
	{
		uint8_t& p = mPower[rl[res.powerSeat]];
		p = (uint8_t)((p + team::POWER_COUNT + res.powerStep) % team::POWER_COUNT);
	}
	if (res.tagSeat > 0)
	{
		// one list: PLAYER 2, then the CPU strengths; player 2 plays one seat at most
		const int r = rl[res.tagSeat];
		const int n = 1 + botlevel::COUNT;
		int o = (mKind[r] + 1 + n + res.tagStep) % n;
		mKind[r] = o - 1;
		if (mKind[r] < 0)
			for (int k = 1; k < 4; ++k)
				if (k != r && mKind[k] < 0)
					mKind[k] = 2;
	}
	if (res.rule >= 0 && res.rule < (int)shown.size())
	{
		const int d = res.ruleStep;
		switch (shown[res.rule])
		{
			case R_MODE:
				mMode = (mMode + 4 + d) % 4;
				break;
			case R_WIDTH:
				// in steps of 100 (the exact length: Options, GAME RULES)
				mEditor.width = stepWidth(mEditor.width, d);
				break;
			case R_POINTS:
				mPoints = stepPoints(mPoints, d);
				break;
			case R_TOUCHES:
				mEditor.touches = stepTouches(mEditor.touches, d);
				break;
			case R_RULESET:
				if (!mRuleSets.empty())
					mRuleSet = (mRuleSet + (int)mRuleSets.size() + d) % (int)mRuleSets.size();
				break;
			case R_DASH:
				mEditor.dashSides = (mEditor.dashSides + 4 + d) % 4;
				break;
		}
	}
	if (res.cog)
	{
		mDashView = true;
		imgui.resetSelection();
		return;
	}
	if (res.help)
	{
		mRuleChoices = ruleChoices(mRuleSets);
		mRuleList = true;
		imgui.resetSelection();
		return;
	}
	if (res.start)
	{
		if (mStartAt < 0)
		{
			save();
			mStartAt = t;
		}
		else
		{
			// START again: no countdown
			launch();
			return;
		}
	}
	if (res.leave || getInputMgr().exit())
	{
		save();
		switchState(new MainMenuState());
	}
}

// ---------------------------------------------------------------- LocalTeamState

LocalTeamState::LocalTeamState(const std::vector<Seat>& seats, const team::Settings& set) : mSeats(seats), mSet(set)
{
	std::vector<int> sides;
	for (const Seat& s : seats)
		sides.push_back(s.side);
	mMatch.reset(new team::Match(sides, set));
	mMatch->takeEvents();
	for (const Seat& s : seats)
		mBots.push_back(team::Bot(teamBotLevel(s.level)));
}

void LocalTeamState::makeInputs()
{
	// each player's own controls (input options); player 1 alone on the keyboard: the player 2 keys work too
	InputManager* im = &getInputMgr();
	bool two = false;
	for (const Seat& s : mSeats)
		two = two || s.player == 1;
	mInput[0] = std::make_shared<LocalInputSource>(im->beginGame(LEFT_PLAYER));
	if (two)
		mInput[1] = std::make_shared<LocalInputSource>(im->beginGame(RIGHT_PLAYER));
	else
	{
		UserConfig c;
		c.loadFile("inputconfig.xml");
		if (c.getString("left_blobby_device") == "keyboard" && c.getString("right_blobby_device") == "keyboard")
			mInputExtra = std::make_shared<LocalInputSource>(im->beginGame(RIGHT_PLAYER));
	}
}

void LocalTeamState::step_impl()
{
	IMGUI& imgui = getIMGUI();
	// the match and the finale's touchdown: the crowd (or the beach); the winners' stage its own (won or lost)
	if (mFinale.started() && mFinale.onStage())
		getApp().getAmbience().afterMatch(mFinale.won());
	else
		getApp().getAmbience().inMatch();
	const bool ended = mMatch->state().winner >= 0;
	if (!mInput[0])
		makeInputs();   // here: the app is known once the state runs
	if (!mIntroPlayed)
	{
		// the match starts: every blob makes its character's entrance, each power heard once
		mIntroPlayed = true;
		getApp().getRenderManager().blobIntro(0);
		bool heard[team::POWER_COUNT] = {};
		for (const Seat& s : mSeats)
		{
			const int p = std::max(0, std::min(team::POWER_COUNT - 1, (int)s.power));
			if (!heard[p])
				playSound("sounds/stage_power_" + std::to_string(p) + ".wav", 0.55f);
			heard[p] = true;
		}
	}

	if (!ended && !mPaused)
	{
		team::Input in[team::MAX_SLOTS];
		for (size_t i = 0; i < mSeats.size() && i < (size_t)team::MAX_SLOTS; ++i)
		{
			const int p = mSeats[i].player;
			if (p >= 0 && mInput[p])
				in[i] = teamInput(*mInput[p], p == 0 ? mInputExtra.get() : nullptr, mMatch->state().blob[i].pos.x,
					mSet.width, mPrevTarget[p]);
			else
				in[i] = mBots[i].think(*mMatch, (int)i);
		}
		const team::State before = mMatch->state();
		mMatch->step(in);
		const auto events = mMatch->takeEvents();
		for (const auto& e : events)
			if (e.type == team::Event::HIT)   // heard where the ball is
				getApp().getSoundManager().playSound(SoundManager::IMPACT, e.intensity + BALL_HIT_PLAYER_SOUND_VOLUME,
					SoundManager::panOf(mMatch->state().ballPos.x, mSet.width));
		crowdOf(getApp().getAmbience(), events, before);
		const team::State& c = mMatch->state();
		for (int i = 0; i < c.slots; ++i)
		{
			const auto& b = c.blob[i];
			const float hover = team::powerHover(b.power, mSet.power[i], b.vel.y, b.pos.y < GROUND_PLANE_HEIGHT - 4);
			mPowerSounds.step(i, b.power, mSet.power[i], i < (int)mSeats.size() && mSeats[i].player >= 0, hover,
				SoundManager::panOf(b.pos.x, mSet.width), PowerSounds::of(getApp().getSoundManager(), getApp().getAmbience()));
		}
		if (c.score[0] != mLastScore[0] || c.score[1] != mLastScore[1])
		{
			playSound(SoundManager::WHISTLE, ROUND_START_SOUND_VOLUME);
			// the point made felt (the winning one is the finale's): won or lost for the side the players here
			// are on (none of their own: players on both sides, or only bots)
			const int scorer = c.score[1] > mLastScore[1] ? 1 : 0;
			if (c.winner < 0)
			{
				int mine = -1;
				bool both = false;
				for (int i = 0; i < c.slots && i < (int)mSeats.size(); ++i)
					if (mSeats[i].player >= 0)
					{
						both = both || (mine >= 0 && mine != c.blob[i].side);
						mine = c.blob[i].side;
					}
				mPoints.point(getApp().getSoundManager(), scorer, both ? -1 : mine, c.ballPos, c.squishGround > 0, mSet.width,
					TEAM_COLOR[scorer][0]);
			}
			mLastScore[0] = c.score[0];
			mLastScore[1] = c.score[1];
		}
	}

	const team::State& st = mMatch->state();
	std::vector<Color> colors;
	std::vector<std::string> labels;
	std::vector<bool> bots;
	for (const Seat& s : mSeats)
	{
		colors.push_back(s.color);
		bots.push_back(s.player < 0);
		labels.push_back(s.player == 0 ? std::string("PLAYER 1") : s.player == 1 ? std::string("PLAYER 2") : s.name);
	}
	if (ended)
	{
		// the match is over: the finale (the touchdown of the winning point, then the winners' stage)
		if (!mFinale.started())
		{
			// the side of player 1 wins or loses; with player 2 on the other side: no side is "yours"
			int mySide = mSeats.empty() ? 0 : mSeats[0].side, otherPlayer = -1;
			for (const Seat& s : mSeats)
				if (s.player == 1) otherPlayer = s.side;
			if (otherPlayer >= 0 && otherPlayer != mySide)
				mySide = -1;
			std::vector<Finale::Player> players;
			for (const Seat& s : mSeats)
			{
				Finale::Player p;
				p.name = s.name;
				p.tag = s.player == 0 ? "PLAYER 1" : s.player == 1 ? "PLAYER 2" : "CPU";
				p.color = s.color;
				p.power = s.power;
				p.side = s.side;
				players.push_back(p);
			}
			mFinale.start(viewOf(st, mSet.width, colors, mSet.power), st.ballVel, players, st.winner, st.score[0], st.score[1],
				winHeadline(players, st.winner, mySide), mySide);
		}
		InputManager& im = getInputMgr();
		const int r = mFinale.step(imgui, getApp().getRenderManager(), {"OK", "PLAY AGAIN", Finale::COG}, im.exit(), im.click(),
			[this](const std::string& s, float v) { playSound(s, v); });
		if (r == 0)
			switchState(new MainMenuState());
		else if (r == 1)
			switchState(new LocalTeamState(mSeats, mSet));   // the same match from the start
		else if (r == 2)
			switchState(new MatchSetupState());              // NEXT MATCH first
		return;
	}
	drawTeamMatch(imgui, getApp().getRenderManager(), st, st, mSet, colors, labels, bots, mTrail, &mPoints);

	// pause: the box under the score, as in the other game modes; Escape or a click on it
	if (!mPaused)
	{
		imgui.doOverlay(GEN_ID, Vector2(364, 56), Vector2(436, 90), Color(0, 0, 0), 0.45);
		imgui.doText(GEN_ID, Vector2(400, 61), "II", TF_ALIGN_CENTER);
	}
	InputManager& im = getInputMgr();
	const Vector2 p = im.position();
	const bool pauseHit = !mPaused && im.click() && p.x > 344 && p.x < 456 && p.y > 40 && p.y < 110;
	if (pauseHit)
		im.swallowClick();
	// the Escape that opens the box must not also press its NO (buttons labelled NO take Escape as a click)
	const bool toggled = pauseHit || im.exit();
	if (toggled)
		mPaused = !mPaused;
	if (mPaused)
	{
		imgui.doCursor();
		imgui.doOverlay(GEN_ID, Vector2(180, 200), Vector2(620, 380), Color(20, 24, 32), 0.9);
		imgui.doText(GEN_ID, Vector2(400, 230), "LEAVE THE GAME?", TF_ALIGN_CENTER);
		if (imgui.doButton(GEN_ID, Vector2(300, 320), TextManager::LBL_YES, TF_ALIGN_CENTER))
		{
			switchState(new MainMenuState());
			return;
		}
		if (imgui.doButton(GEN_ID, Vector2(500, 320), TextManager::LBL_NO, TF_ALIGN_CENTER) && !toggled)
			mPaused = false;
	}
}

void TeamOnlineState::game()
{
	IMGUI& imgui = getIMGUI();
	bool ended = mClient->status() == team::Client::Status::ENDED;
	if (!ended && !mIntroPlayed)
	{
		// the match starts: every blob makes its character's entrance, each power heard once
		mIntroPlayed = true;
		getApp().getRenderManager().blobIntro(0);
		bool heard[team::POWER_COUNT] = {};
		for (int i = 0; i < mClient->seats() && i < team::MAX_SLOTS; ++i)
		{
			const int p = std::max(0, std::min(team::POWER_COUNT - 1, (int)mClient->settings().power[i]));
			if (!heard[p])
				playSound("sounds/stage_power_" + std::to_string(p) + ".wav", 0.55f);
			heard[p] = true;
		}
	}
	if (!ended)
		playSounds();

	// court and score
	std::vector<Color> colors;
	std::vector<std::string> labels;
	std::vector<bool> bots;
	int nth[2] = {0, 0};
	for (int i = 0; i < mClient->seats(); ++i)
	{
		int sd = mClient->side(i);
		Color team = TEAM_COLOR[sd][std::min(nth[sd]++, 1)];
		colors.push_back(mClient->isBot(i) ? team : Color(mClient->color(i)));
		bots.push_back(mClient->isBot(i));
		labels.push_back(i == mClient->mySeat() ? std::string("YOU") : mClient->name(i));
	}
	const bool spectator = mClient->spectating();
	const auto& c = mClient->confirmed();
	if (ended)
	{
		// the match is over: the finale (the touchdown of the winning point, then the winners' stage), the chat open
		// under it, for the gg
		if (!mFinale.started())
		{
			const int w = mClient->winner();
			std::vector<Finale::Player> players;
			for (int i = 0; i < mClient->seats(); ++i)
			{
				Finale::Player p;
				p.name = mClient->name(i);
				p.tag = i == mClient->mySeat() ? "YOU" : mClient->isBot(i) ? "BOT" : "";
				p.color = colors[i];
				p.power = mClient->settings().power[i];
				p.side = mClient->side(i);
				players.push_back(p);
			}
			const team::State last = mClient->display();
			mFinale.start(viewOf(last, mClient->settings().width, colors, mClient->settings().power), last.ballVel, players, w,
				c.score[0], c.score[1], winHeadline(players, w, mClient->mySeat() >= 0 ? mClient->side(mClient->mySeat()) : -1),
				mClient->spectating() || mClient->mySeat() < 0 ? -1 : mClient->side(mClient->mySeat()));
		}
		InputManager& im = getInputMgr();
		const bool chatOpen = mChatActive;
		// the crowd stays for the touchdown; the winners' stage its own (won or lost)
		if (mFinale.onStage())
			getApp().getAmbience().afterMatch(mFinale.won());
		else
			getApp().getAmbience().inMatch();
		const int r = mFinale.step(imgui, getApp().getRenderManager(), {"OK", "PLAY AGAIN"},
			im.exit() && !chatOpen, im.click() && !chatOpen, [this](const std::string& s, float v) { playSound(s, v); });
		chatStrip(mFinale.onStage());
		if (r == 0)
		{
			mClient->backToLobby();
			mLastScore[0] = mLastScore[1] = 0;
		}
		else if (r == 1)
		{
			// a new room with this match's mode and rules, at once
			const team::Mode m = mClient->mode();
			const team::Settings set = mClient->settings();
			mClient->backToLobby();
			mLastScore[0] = mLastScore[1] = 0;
			openRoom(m, set);
		}
		return;
	}
	drawTeamMatch(imgui, getApp().getRenderManager(), mClient->display(), c, mClient->settings(), colors, labels, bots, mTrail, &mPoints);
	if (std::getenv("BLOBBY_TEAM_DEBUG"))
		imgui.doText(GEN_ID, Vector2(8, 584), "ahead " + std::to_string(mClient->framesAhead()) + " lead " +
			std::to_string(mClient->lead()) + " ping " + std::to_string(mClient->ping()), TF_SMALL_FONT);

	const bool chatWasOpen = mChatActive;
	chatStrip(true);

	// pause / leave: a visible box under the score, the same place as in the
	// other game modes; hit-tested with a generous area for fingers
	if (!mQuitAsked)
	{
		imgui.doOverlay(GEN_ID, Vector2(364, 56), Vector2(436, 90), Color(0, 0, 0), 0.45);
		imgui.doText(GEN_ID, Vector2(400, 61), "II", TF_ALIGN_CENTER);
	}
	InputManager& im = getInputMgr();
	Vector2 p = im.position();
	bool pauseHit = !mQuitAsked && im.click() && p.x > 344 && p.x < 456 && p.y > 40 && p.y < 110;
	if (pauseHit)
		im.swallowClick();
	// the Escape that opens the box must not also press its NO (buttons labelled NO take Escape as a click)
	const bool toggled = pauseHit || (im.exit() && !chatWasOpen);
	if (toggled)
		mQuitAsked = !mQuitAsked;
	if (mQuitAsked)
	{
		imgui.doCursor();
		imgui.doOverlay(GEN_ID, Vector2(180, 200), Vector2(620, 380), Color(20, 24, 32), 0.9);
		imgui.doText(GEN_ID, Vector2(400, 230), spectator ? "STOP WATCHING?" : "LEAVE THE GAME?", TF_ALIGN_CENTER);
		if (!spectator)
			imgui.doText(GEN_ID, Vector2(400, 268), "a bot takes your place", TF_SMALL_FONT | TF_ALIGN_CENTER);
		if (imgui.doButton(GEN_ID, Vector2(300, 320), TextManager::LBL_YES, TF_ALIGN_CENTER))
		{
			mClient->leave();
			mQuitAsked = false;
			mLastScore[0] = mLastScore[1] = 0;
		}
		if (imgui.doButton(GEN_ID, Vector2(500, 320), TextManager::LBL_NO, TF_ALIGN_CENTER) && !toggled)
			mQuitAsked = false;
	}
}
