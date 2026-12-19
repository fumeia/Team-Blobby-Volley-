#include "state/PointShow.h"

#include <SDL.h>
#include <algorithm>

#include "GameConstants.h"
#include "SoundManager.h"
#include "state/Finale.h"

bool PointShow::sound(SoundManager& sm, int scorer, int mine, float pan)
{
	// won and lost the same recorded hit over a heavy thud, the ring after it deep and bright (won) or far lower and dull (lost); none
	// of one's own: the scorers', softer
	if (mine < 0)
		sm.playSound("sounds/point_win.wav", 0.75f, pan);
	else if (mine == scorer)
		sm.playSound("sounds/point_win.wav", 1.0f, pan);
	else
		sm.playSound("sounds/point_lose.wav", 0.9f, pan);
	return mine < 0 || mine == scorer;
}

void PointShow::point(SoundManager& sm, int scorer, int mine, const Vector2& ball, bool ground, float width, const Color& col)
{
	const bool won = sound(sm, scorer, mine, SoundManager::panOf(ball.x, width));
	CourtView::StageEvent e;
	e.kind = won ? CourtView::SE_POINT : CourtView::SE_POINT_LOST;
	e.blob = -1;
	e.pos = Vector2(std::max(20.f, std::min(width - 20, ball.x)), ground ? GROUND_PLANE_HEIGHT_MAX - 6 : ball.y);
	e.air = !ground;
	e.col = col;
	e.id = nextCourtEventId();
	const unsigned now = SDL_GetTicks();
	mEvents.push_back(e);
	mAt.push_back(now);
	mFlashAt[scorer & 1] = now;
	mCol[scorer & 1] = col;
	// kept for a while (a frame not drawn loses none), then let go
	while (!mAt.empty() && now - mAt.front() > 1500)
	{
		mAt.erase(mAt.begin());
		mEvents.erase(mEvents.begin());
	}
}

void PointShow::into(CourtView& v) const
{
	const unsigned now = SDL_GetTicks();
	for (size_t i = 0; i < mEvents.size(); ++i)
		if (now - mAt[i] < 500)
			v.events.push_back(mEvents[i]);
}

float PointShow::flash(int side) const
{
	const unsigned at = mFlashAt[side & 1];
	if (at == 0)
		return 0;
	const float t = (SDL_GetTicks() - at) / 1000.f;
	return t < 0.7f ? (1 - t / 0.7f) * (1 - t / 0.7f) : 0.f;
}
