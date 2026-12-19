#pragma once

#include <vector>

#include "Color.h"
#include "RenderManager.h"
#include "Vector.h"

class SoundManager;

/// a point made felt (the team matches and the classic ones): its sound, for this device's
/// side (mine, -1: none of its own: two players on both sides, or watching) won or lost, at the ball; the court's
/// hit there (CourtView::SE_POINT / SE_POINT_LOST, given again for a while: none lost) and the score flashing in the
/// scorers' colour
class PointShow
{
public:
	/// the sound of a point for side scorer (heard at pan); returns whether it counts as won for this device
	static bool sound(SoundManager& sm, int scorer, int mine, float pan);
	/// a point for side scorer, the ball at ball, in the scorers' colour; ground: the ball came down (else a mistake
	/// with the ball in the air: the hit is shown where the ball is)
	void point(SoundManager& sm, int scorer, int mine, const Vector2& ball, bool ground, float width, const Color& col);
	/// into the court's view: the hits of the last moments
	void into(CourtView& v) const;
	/// the score's flash for side (0 .. 1) and its colour
	float flash(int side) const;
	Color color(int side) const { return mCol[side & 1]; }
private:
	std::vector<CourtView::StageEvent> mEvents;
	std::vector<unsigned> mAt;
	unsigned mFlashAt[2] = {0, 0};
	Color mCol[2];
};
