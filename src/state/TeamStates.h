/*=============================================================================
Nightly screens: game rules (court length, touches) and team / rollback games
online (rooms, seats, bots, the game itself).
=============================================================================*/
#pragma once

#include "Global.h"
#include <functional>
#include <memory>
#include <string>

#include "State.h"
#include "team/TeamClient.h"
#include "team/TeamBot.h"
#include "Color.h"
#include "RenderManager.h"
#include "state/Finale.h"
#include "state/PowerSounds.h"
#include "state/PointShow.h"

class InputSource;
class LocalInputSource;
class IMGUI;

/// a rule set as the rule list shows it: its name, who made it, what it does
struct RuleChoice
{
	std::string name, author, about;
};
/// rule scripts (rules/<file>.lua) for the list: their names, authors and descriptions (__DESCRIPTION__)
std::vector<RuleChoice> ruleChoices(const std::vector<std::string>& files);
/// what a rule set does, found by its title among the local rule scripts (the classic server sends titles only)
std::string ruleAboutByTitle(const std::string& title);
/// the rule list (the ? next to a rule set chooser): every rule set with its description, the current one
/// marked; a click picks one. Returns the one picked, -1 while it stays open, -2 to go back without a change
int drawRuleList(IMGUI& imgui, const std::vector<RuleChoice>& rules, int current, bool exit);

/// slider + number box + preview for court length and touches; used by the
/// rules screen and when a room is created
class RulesEditor
{
public:
	RulesEditor();
	/// returns true when a value changed
	bool draw(IMGUI& imgui, float top, bool compact);
	int width = 800;
	int touches = 3;          // 0 = no limit
	// the dash (local games and new rooms, every mode): which sides dash, and how
	enum { SIDES_OFF, SIDES_BOTH, SIDES_LEFT, SIDES_RIGHT };
	int dashSides = SIDES_OFF;
	int dashWays = 1;           // team::DASH_SIDEWAYS or DASH_ALL, for the sides that dash
	bool dashBoost = true;      // a hit during or just after a dash is faster
	int dashDelay = 1;          // team::DashDelay (SHORT)
	/// team::DashMode of a side (0 = left)
	int dashMode(int side) const;
	void setDashModes(int left, int right);
	/// dashSides as a word: OFF, BOTH, LEFT, RIGHT
	const char* sidesText() const;
	/// the DASH view (ways, delay, fast hits): returns true when it is closed (OK or back)
	bool drawDash(IMGUI& imgui, bool back);
	int previewMode = 3;      // team::Mode of the preview
	const uint8_t* previewPowers = nullptr;   // the blobs' powers in the preview (none: normal blobs)
	bool showModes = true;    // mode buttons next to the preview (not before a local 1 vs 1)
	void load();
	void save() const;
private:
	std::string mWidthText, mTouchText;
	unsigned mWidthCursor = 0, mTouchCursor = 0;
	int mShownWidth = -1, mShownTouches = -1;
};

/// Options, GAME RULES: court length, touches, rule set and dash
class RulesState : public State
{
public:
	RulesState();
	void step_impl() override;
	const char* getStateName() const override { return "RulesState"; }
private:
	RulesEditor mEditor;
	std::vector<std::string> mRuleSets;   // rules/*.lua without the extension
	int mRuleSet = 0;
	bool mDashView = false;     // the DASH view instead of the rules
	bool mRuleList = false;     // the rule list (the ? next to RULE SET) instead of the rules
	std::vector<RuleChoice> mRuleChoices;
};

/// nightly, before a local match (the cog next to START or PLAY AGAIN): the one screen for it. A live
/// preview of the match as set up (two CPUs play it), the two players with their blobs under their halves
/// of the court, the match rules under them
/// The stage before a match, the same for the online room and NEXT MATCH: the teams facing each other (per side the
/// first seat in front, the second further back), their entrances, idles and characters, the VS, the rules in the sky,
/// the countdown. Whoever uses it says what is on it and acts on what it returns
/// PREVIEW: a match as set up, played by bots (one per seat), started again when the setup changes or it ends
class DemoMatch
{
public:
	/// one step; the view of the match
	CourtView step(const std::vector<int>& sides, team::Settings s, const std::vector<Color>& colors);
	void reset() { mMatch.reset(); }
private:
	std::unique_ptr<team::Match> mMatch;
	std::vector<team::Bot> mBots;
	std::string mKey;
	int mFrames = 0;
};

class MatchStage
{
public:
	struct Seat
	{
		int side = 0;                 // team::SIDE_*
		int kind = 0;                 // team::SEAT_FREE / SEAT_PLAYER / SEAT_BOT
		std::string name, tag;        // the tag under the name: YOU, BOT, PLAYER 1...
		bool tagStepper = false;      // the tag has arrows (NEXT MATCH: who the opponent is)
		Color color;
		bool teamColor = false;       // plays in its team's colour (a bot online): color is ignored
		int power = 0;
		bool powerStepper = false;    // its character can be changed here
		bool mine = false;
		bool canJoin = false, canAddBot = false;   // a free seat
	};
	struct Rule
	{
		std::string title, value;
		bool editable = false;
		bool cog = false;             // details behind a cog next to the title
		bool help = false;            // a ? next to the title: the list of the choices with what they do
	};
	struct Setup
	{
		std::string title, note;      // top left; small, top right
		std::vector<Seat> seats;
		std::vector<Rule> rules;
		int session = 0;              // another one (another room): everyone makes an entrance again
		int countdown = -1;           // 3, 2, 1, 0 (FIGHT); -1: none
		bool startButton = false;     // START (during the countdown too: it skips it)
		bool fillButton = false;      // FILL WITH BOTS
		std::string waiting;          // where START would be, for those who cannot start
		std::string leave = "LEAVE";
		bool previewButton = false;   // PREVIEW / LINEUP: the match itself instead of the lineup
		const CourtView* preview = nullptr;   // shown full screen instead of the lineup, the controls on top
	};
	struct Result
	{
		int powerSeat = -1, powerStep = 0;
		int tagSeat = -1, tagStep = 0;
		int joinSeat = -1, botSeat = -1;
		int rule = -1, ruleStep = 0;
		bool cog = false, help = false, start = false, fill = false, leave = false, togglePreview = false;
		bool whiteOut = false;   // the countdown has burnt out to white: the match should come out of it (whiteIn)
	};
	Result draw(IMGUI& imgui, const Setup& s, const std::function<void(const std::string&, float)>& sound);
	/// seconds since START as last drawn (the countdown: 3 to the FIGHT, then the rush), below 0 before it
	float countSeconds() const { return mCountSeconds; }

private:
	void label(IMGUI& imgui, const Setup& s, int seat, float cx, float y, float w, int infoLines, Result& out);
	struct SeatShow
	{
		std::string who;          // kind and name: someone else here starts an entrance
		bool bot = false;
		float enter = -100;       // when its entrance starts (seconds, SDL ticks)
		bool started = false, landed = false;
		int power = -1;
		float burst = -100;       // when it changed its character
	};
	SeatShow mShow[4];
	int mSession = -1;
	bool mShowFull = false;
	float mSlamTime = -100;
	int mShowCount = -1;
	float mCountSeconds = -1.f;
	float mCountTime = -100;
	float mCountStart = -100;   // when this countdown began
	bool mWhiteSent = false;
	std::vector<std::pair<float, CourtView::StageEvent>> mRecent;   // the last second's events, with their time
};

/// a local team match (2 vs 1, 1 vs 2, 2 vs 2, the team engine): at most the two players of this device, the other
/// seats CPUs (team::Bot); set up on NEXT MATCH
/// a blob standing on the stage (the lineup, the winners' stage), by its character: a koloss breathes slow and deep
/// (the floor cracking under it), a blitz quick and twitchy, a springer hops on its toes like a boxer, a normal one
/// bobs. t: the stage's clock, seed: which blob (each in its own time), settle: 0..1 how far it has come to rest
struct StageIdle { float lift = 0, squash = 1, dx = 0, tilt = 0, chest = 0, crack = -1; };
StageIdle stageIdle(int power, float t, int seed, float settle);
/// now and then a blob cracks its neck (gaps of 9 to 20 s, each blob by its seed): its tilt in degrees
float neckCrack(unsigned seed, float t);

class LocalTeamState : public State
{
public:
	struct Seat
	{
		int side = 0;          // team::SIDE_*
		int player = -1;       // 0: player 1, 1: player 2 (their controls), -1: a CPU
		int level = 2;         // a CPU's strength (botlevel)
		uint8_t power = 0;
		Color color;
		std::string name;
	};
	LocalTeamState(const std::vector<Seat>& seats, const team::Settings& set);
	void step_impl() override;
	const char* getStateName() const override { return "LocalTeamState"; }
private:
	void makeInputs();
	std::vector<Seat> mSeats;
	team::Settings mSet;
	std::unique_ptr<team::Match> mMatch;
	std::vector<team::Bot> mBots;
	std::shared_ptr<LocalInputSource> mInput[2];
	std::shared_ptr<LocalInputSource> mInputExtra;   // player 1 alone on the keyboard: the other key set works too
	int mPrevTarget[2] = {-1, -1};
	std::vector<Vector2> mTrail[4];
	bool mIntroPlayed = false, mPaused = false;
	int mLastScore[2] = {0, 0};
	PointShow mPoints;           // a point made felt: its sound, the court's hit, the score flashing
	Finale mFinale;   // the match is over: the touchdown, the winners' stage
	PowerSounds mPowerSounds;
};

class MatchSetupState : public State
{
public:
	MatchSetupState();
	void step_impl() override;
	const char* getStateName() const override { return "MatchSetupState"; }
	/// the match as last set up here (START in the main menu, PLAY AGAIN): the classic 1 vs 1 or a team mode
	static State* savedMatch();
private:
	void save();
	void launch();
	State* makeMatch() const;
	/// the seats' sides in the chosen mode, and each seat's role (0 player 1, 1 the opponent in front, 2 player 1's
	/// teammate, 3 the opponent behind)
	std::vector<int> sides() const;
	std::vector<int> roles() const;
	MatchStage mStage;
	RulesEditor mEditor;
	std::vector<std::string> mRuleSets;
	int mRuleSet = 0;
	bool mDashView = false;
	bool mRuleList = false;     // the rule list (the ? next to RULE SET)
	std::vector<RuleChoice> mRuleChoices;
	int mMode = 0;            // 0: 1 VS 1 (the classic local game), 1: 2 VS 1, 2: 1 VS 2, 3: 2 VS 2 (LocalTeamState)
	int mPoints = 15;         // points to win in a team mode (a 1 vs 1 plays by its rule set)
	// who plays each role (roles()): -1 PLAYER 2, else a CPU of this strength (botlevel); role 0 is player 1
	int mKind[4] = {0, 2, 2, 2};
	uint8_t mPower[4] = {0, 0, 0, 0};
	Color mColor[2];
	std::string mName[2];
	float mStartAt = -1;      // START: when the countdown began (seconds)
	// PREVIEW: the match as set up, played by two CPUs
	bool mPreview = false;
	DemoMatch mDemo;
};

class TeamOnlineState : public State
{
public:
	/// lan: reached from the LAN list (back goes there)
	/// rejoin: after a lost connection, go straight back into the old seat if a bot still holds it
	TeamOnlineState(const std::string& host, int port, bool lan = false, bool rejoin = false);
	~TeamOnlineState() override;
	void step_impl() override;
	const char* getStateName() const override { return "TeamOnlineState"; }
	bool showBackButton() const override;

private:
	void lobby();
	void room(const team::RoomInfo& r);
	MatchStage mStage;
	bool mPreview = false;       // PREVIEW: the room's match, played by bots, instead of the lineup
	DemoMatch mDemo;
	bool mIntroPlayed = false;   // this match's entrances
	Finale mFinale;              // this match is over: the touchdown, the winners' stage
	PowerSounds mPowerSounds;    // the characters' power moments, in the state drawn
	team::State mCrowdBefore;    // the state drawn last frame (for the crowd: Ambience)
	void openRoom(team::Mode mode, const team::Settings& set);
	void game();
	void playSounds();
	team::Input localInput();
	void makeInput(PlayerSide side);
	void chatStrip(bool canWrite);

	std::unique_ptr<team::Client> mClient;
	std::string mHost;   // the server, for its classic 1 vs 1 lobby
	int mPort = 0;
	bool mLan = false;
	void backToServerList();
	void openClassicLobby();
	std::shared_ptr<LocalInputSource> mInput;
	std::shared_ptr<LocalInputSource> mInput2;   // keyboard: the other key set works too
	int mInputSide = -1;
	// dash: the players' dash keys (input options), or a touch far from the blob
	int mPrevTarget = -1;
	// chat
	bool mChatActive = false;
	bool mChatTeam = false;   // the open line goes to the own team only
	std::string mChatText;
	unsigned mChatCursor = 0;
	// dash trail: recent positions of each dashing blob
	std::vector<Vector2> mTrail[4];
	unsigned mSelected = 0;
	unsigned short mTakeRoom = 0;     // a running room: choosing which bot's place to take
	unsigned short mRejoinSeen = 0;   // the room with the own old seat, selected once
	int mAutoRejoin = 0;              // frames left to take the own old seat as soon as the room list shows it
	                                  // (the server notices a lost connection only after some seconds)
	bool mWasPlaying = false;         // a game was on: a lost connection offers RECONNECT
	void takePanel();
	bool mDashView = false;     // the host's DASH view of the room
	int mRoomPage = 0;          // the page of the room list
	int mInputDelay = 1;        // frames (config.xml network_input_delay, default 1)
	bool mQuitAsked = false;
	RulesEditor mEditor;
	int mLastScore[2] = {0, 0};
	PointShow mPoints;           // a point made felt: its sound, the court's hit, the score flashing
	// the own blob (team/Power.h; config.xml power_left)
	int mPower = 0;

};
