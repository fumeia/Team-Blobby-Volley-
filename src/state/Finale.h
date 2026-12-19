#pragma once

#include <functional>
#include <string>
#include <vector>

#include "RenderManager.h"
#include "Vector.h"

class IMGUI;
struct DuelMatchState;

/// The end of a match, the same in every game (classic and team, local and online, nightly):
/// the touchdown of the winning point on the court (a hit that stops time for a moment, then slow motion, the
/// camera pushing in on the ball), the winners jumping for joy, the camera rushing into them and burning out to
/// white; out of the white the winners' stage: the winning blobs make their entrances and celebrate, each in its
/// character's way, fireworks and confetti, the result slammed in, the beaten ones slumped in the dark behind;
/// then the buttons of the game that ended
/// the next id of an event on the court (CourtView::StageEvent): rising, shared by all that give them there
unsigned nextCourtEventId();

class Finale
{
public:
	struct Player
	{
		std::string name, tag;   // tag: small under the name (PLAYER 1, CPU, YOU ...)
		Color color;
		int power = 0;
		int side = 0;            // team::SIDE_*
	};
	using Sound = std::function<void(const std::string&, float)>;
	static const char* const COG;   // a button: the cog (NEXT MATCH)

	/// the winning point has just landed. court: the court as drawn now (its blobs are the players, in order),
	/// ballVel: the ball's speed at the landing, winner: its side; headline: what the stage says ("YOU WIN")
	/// mySide: the side of this device's players (-1: none of its own: watching, or players on both sides): its
	/// sounds won or lost
	void start(const CourtView& court, const Vector2& ballVel, const std::vector<Player>& players, int winner,
		int scoreLeft, int scoreRight, const std::string& headline, int mySide = -1);
	bool started() const { return mStarted; }
	/// won for this device (or none of its own: watching, both sides)
	bool won() const { return mWon; }
	/// on the stage (the court part is over)
	bool onStage() const;
	/// one frame of it. buttons: the stage's buttons from left to right (COG: the cog); returns the index of the
	/// one pressed, -1 none. exit: the exit key (cuts the touchdown short; on the stage it is the first button),
	/// click: a click or touch (cuts the touchdown short). Draws the court or the stage, so the game does not.
	/// No buttons (a prompt over it): only drawn
	int step(IMGUI& imgui, RenderManager& rm, const std::vector<std::string>& buttons, bool exit, bool click, const Sound& sound)
	{
		return run(imgui, rm, buttons, exit, click, sound);
	}

	/// the classic game's court as the finale draws it (any court length, its powers, no dash trail)
	static CourtView classicView(const DuelMatchState& s, const Color& left, const Color& right);

private:
	int run(IMGUI& imgui, RenderManager& rm, const std::vector<std::string>& buttons, bool exit, bool click, const Sound& sound);
	void court(IMGUI& imgui, RenderManager& rm, float t, const Sound& sound);
	int stage(IMGUI& imgui, RenderManager& rm, float s, const std::vector<std::string>& buttons, bool exit, const Sound& sound);
	void event(CourtView& v, CourtView::StageEventKind kind, int blob, const Vector2& pos, const Color& col);

	bool mStarted = false;
	unsigned mStartTicks = 0, mLastTicks = 0;
	float mSkipBy = 0;            // the touchdown cut short: its time moved on by this much
	CourtView mCourt;
	Vector2 mBallVel;
	Vector2 mBlobVel[4];
	float mBallSpin = 0;
	std::vector<Player> mPlayers;
	int mWinner = 0;
	bool mWon = true;    // won for this device (or none of its own): the sounds of the victory, else of the defeat
	int mScore[2] = {0, 0};
	std::string mHeadline;
	Color mWinColor;              // the winners' colour (the first one's)
	Vector2 mFocus;               // where the camera looks, smoothed
	bool mTouchSent = false, mGameSent = false, mRushSound = false, mStageStarted = false, mSlamSent = false;
	bool mHopped[4] = {false, false, false, false};
	// the stage
	float mStageStart = 0;        // touchdown time at which the stage begins
	bool mLanded[4] = {false, false, false, false};
	bool mPowered = false;        // the winners' power-up at the slam
	std::vector<CourtView::StageEvent> mEvents;   // the last second's events (given again, so none is lost)
	std::vector<float> mEventTime;
};
