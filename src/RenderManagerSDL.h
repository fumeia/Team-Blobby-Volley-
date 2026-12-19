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

#pragma once

#include <SDL.h>
#include <vector>

#include "RenderManager.h"
#include "Global.h"

/*! \class RenderManagerSDL
	\brief Render Manager on top of SDL
	\details This render manager uses SDL for all drawing operations. This means it is
			highly portable, but somewhat slow (e.g. when doing morphing blobs).
*/
class RenderManagerSDL : public RenderManager
{
	public:
		RenderManagerSDL();
		~RenderManagerSDL();

		void init(int xResolution, int yResolution, bool fullscreen) override;
		void refresh() override;

		bool setBackground(const std::string& filename) override;
		void setBlobColor(int player, Color color) override;
		void showShadow(bool shadow) override;

		void drawText(const std::string& text, Vector2 position, unsigned int flags = TF_NORMAL) override;
		void drawImage(const std::string& filename, Vector2 position, Vector2 size) override;
		void drawOverlay(float opacity, Vector2 pos1, Vector2 pos2, Color col) override;
		void drawBlob(const Vector2& pos, const Color& col) override;
		void drawParticle(const Vector2& pos, int player) override;
		void drawGame(const DuelMatchState& gameState) override;
		void setCourtEvents(const std::vector<CourtView::StageEvent>& events) override;

	private:
		struct DynamicColoredTexture
		{
			// constructors
			// start surface is expected to have color 0xffffff
			DynamicColoredTexture() : mSDLsf(nullptr), mColor(255, 255, 255) {};
			explicit DynamicColoredTexture(SDL_Texture* sf) : mSDLsf(sf), mColor(255, 255, 255) {};

			DynamicColoredTexture(SDL_Texture* sf, Color c) : mSDLsf(sf), mColor(c) {};

			SDL_Texture* mSDLsf;
			Color mColor;
		};


		SDL_Texture* mBackground;
		SDL_Texture* mBallShadow;
		SDL_Texture* mMarker[2];

		std::vector<SDL_Texture*> mBall;
		std::vector<SDL_Surface*> mStandardBlob;
		std::vector<SDL_Surface*> mStandardBlobShadow;
		SDL_Surface* mStandardBlobBlood;
		std::vector<DynamicColoredTexture> mLeftBlob;
		std::vector<DynamicColoredTexture> mLeftBlobShadow;
		DynamicColoredTexture mLeftBlobBlood;

		std::vector<DynamicColoredTexture> mRightBlob;
		std::vector<DynamicColoredTexture> mRightBlobShadow;
		DynamicColoredTexture mRightBlobBlood;

		std::vector<SDL_Texture*> mFont;
		std::vector<SDL_Texture*> mHighlightFont;
		std::vector<SDL_Texture*> mWhiteFont;   // the letters in white with their shading: tinted for big text

		SDL_Texture* mOverlayTexture = nullptr;

		SDL_Renderer* mRenderer = nullptr;

		bool mShowShadow;

		// Store color for caching
		Color mBlobColor[MAX_PLAYERS];
		std::vector<Vector2> mDashTrail[MAX_PLAYERS];   // dash trail of the classic game
		std::vector<CourtView::StageEvent> mCourtEvents;   // the classic court's (setCourtEvents)

		// Rendertarget to make windowmode resizeable
		SDL_Texture* mRenderTarget = nullptr;

		// colors a surface
		// the returned SDL_Surface* is already converted into DisplayFormat
		SDL_Surface* colorSurface(SDL_Surface *surface, Color color);

		void drawTextImpl(const std::string& text, Vector2 position, unsigned int flags);
		void colorizeBlobs(int player, int frame);

		// court drawing for any length / more blobs
	public:
		void drawCourt(const CourtView& view, const SDL_Rect* dest = nullptr) override;
		void blobIntro(int channel) override { mFx[channel].introAll = true; }
	void drawTitle(Vector2 center) override;
	void drawMenuBackground() override;
	float menuStadium() const override;
	void whiteIn(float hold, float fade) override { mWhiteStart = SDL_GetTicks(); mWhiteHold = hold; mWhiteFade = fade; }
		void drawBigText(const std::string& text, Vector2 center, float height, Color col, float alpha, Color glowCol, float glow) override;
	private:
		// power: the character's look baked in (SPRINGER a headband, KOLOSS cracked at the bottom), the colour kept
		SDL_Texture* blobTexture(int set, int frame, const Color& color, bool shadow, int power = 0);
		void decorateBlob(SDL_Surface* s, int frame, int power, const Color& color);
		// BLITZ: electricity flickering inside the blob (drawn over it like the body, added)
		/// intense: more and brighter bolts, nearly all the time (a smash with all its orbs)
		SDL_Texture* blitzInside(int set, int frame, unsigned tick, bool intense = false);
		SDL_Texture* mBlitzTex[4] = {};
		std::vector<uint8_t> mBlobDepth[5];   // per frame: how deep inside the blob each pixel is (0 outside)
		struct ColoredSet { SDL_Texture* tex[5] = {}; SDL_Texture* shadow[5] = {}; Color col[5]; Color shadowCol[5]; int power[5] = {}; };
		ColoredSet mCourtBlob[4];
		SDL_Texture* mWorld = nullptr;
		// wide version of the background for long courts (backgrounds/<name>-wide.bmp), loaded when needed
		std::string mBackgroundName = "backgrounds/strand2.bmp";
		SDL_Texture* mWideBackground = nullptr;
		bool mWideTried = false;
		SDL_Texture* wideBackground();
		void drawCourtLines(int W, int oy);
		int mWorldW = 0, mWorldH = 0;

		// --- effects of the blob powers (team/Power.h); only drawn, the game never sees them
		enum PartKind { P_DOT, P_STREAK, P_CHUNK, P_SMOKE };
		struct Particle
		{
			Vector2 pos, vel;
			float life = 0, maxLife = 1, size = 8, grow = 0, gravity = 0, drag = 0.96f;
			float floor = 1e9f;      // chunks bounce on this height
			Color col, col2;         // color at the start and at the end of its life
			bool additive = false;
			PartKind kind = P_DOT;
		};
		struct Ring { Vector2 pos; float age = 0, maxAge = 20, radius = 40, width = 14; Color col; bool flat = false, additive = false; };
		struct SpeedLines { Vector2 pos; float age = 0, maxAge = 14; float ang[28], len[28]; };
		struct Afterimage { Vector2 pos; int blob; float anim, sx, sy; Color col; float age = 0, maxAge = 14; };
		struct Crack { Vector2 p[6]; float age = 0, maxAge = 110; };
		struct FxChannel
		{
			std::vector<Particle> parts;
			std::vector<Ring> rings;
			std::vector<SpeedLines> lines;
			std::vector<Afterimage> after;
			std::vector<Crack> cracks;
			std::vector<Vector2> ballTrail;
			std::vector<Vector2> heavyTrail;   // a heavy ball (KOLOSS): its dark trail
			Vector2 prevBall, ballVel;
			int trailFrames = 0;     // frames the smash trail is still drawn
			float trauma = 0;        // screen shake, 0..1, shakes with its square
			Vector2 kick;            // the court pushed in one direction, springs back
			float punch = 0;         // the court zoomed in a little, springs back
			float flash = 0;         // white flash over the court, 0..1
			int impact = 0;          // frames of the impact frame (dark court, glowing silhouettes)
			int impactBlob = -1;
			int armFlash[4] = {0, 0, 0, 0};
			// BLITZ: the orbs shown (0: no smash), how far apart they stand (gliding to the count), the newest's age
			int orbsShown[4] = {0, 0, 0, 0};
			float orbSpread[4] = {0, 0, 0, 0};
			int orbPop[4] = {99, 99, 99, 99};
			int smashLevel = 1;      // the last blitz smash's orbs: how big its effect and trail are
			// hit-stop: the last power hit's direction and whether it was a blitz smash, the hit-stop last frame
			Vector2 hitDir{0, -1};
			bool hitSmash = false;
			int lastHitstop = 0;
			unsigned hitTick = 0;    // the tick a hit's effect set hitDir, hitSmash and impactBlob
			// a blitz smash: its hit-stop's length (game frames, for the phases: impact frame, gathering), and the
			// burst waiting for its release (the level, 0: none)
			int hitTotal = 0;
			int pendingBurst = 0;
			float stageFlash[4] = {0, 0, 0, 0};
			float lastCrack[4] = {2, 2, 2, 2};   // the stage: a koloss's last breath phase (a new breath: the floor gives)
			// the stage: the cracks a koloss has made in the floor, growing with every heavy breath, staying
			struct CrackSeg { Vector2 a, b; int gen; float width; };
			struct CrackNet
			{
				std::vector<CrackSeg> segs;
				Vector2 anchor;
				float growth = 0, target = 0, alpha = 0;
				bool live = false;
			};
			CrackNet net[4];
			// each character's entrance (a match starts, a power is picked): its frame, -1: none
			int introAge[4] = {-1, -1, -1, -1};
			int introPower[4] = {0, 0, 0, 0};
			bool introPending[4] = {false, false, false, false};
			bool introAll = false;
			unsigned lastEvent = 0;   // the stage: the last event handled   // the stage: a blob lit up by a burst, in stageFlashCol
			Color stageFlashCol[4];
			uint8_t lastFx[4] = {0, 0, 0, 0};
			uint8_t lastAge[4] = {255, 255, 255, 255};
			unsigned tick = 0;
		};
		std::map<int, FxChannel> mFx;
		SDL_Texture* mGlow = nullptr;   // soft white dot, drawn tinted (added or blended)
		SDL_Texture* glow();
		void spawnPowerFx(FxChannel& fx, const CourtView& v);
		void smashBurst(FxChannel& fx, const Vector2& ball, const Vector2& dir, int level);
		void airHit(FxChannel& fx, const Vector2& pos, const Color& col, bool bright, float size);   // a mistake with the ball in the air
		void stageEvents(FxChannel& fx, const CourtView& v);   // the view's events not handled yet: dust, bursts, slams
		void spawnStageFx(FxChannel& fx, const CourtView& v);
		void introStep(FxChannel& fx, const CourtView& v);
		void drawStageBack(FxChannel& fx, const CourtView& v, int W, int H, int oy);
		void drawStageFront(FxChannel& fx, const CourtView& v, int W, int H, int oy);
		void drawPlate(const CourtView::Plate& p);
		void drawGlow(const Vector2& at, float size, const Color& col, float alpha, bool additive);
		void drawShock(const Vector2& at, float r, float w, bool flat, const Color& col, float alpha, bool additive);
		void drawStreak(const Vector2& head, const Vector2& dir, float len, float w, const Color& col, float alpha, bool additive);
		void drawThickLine(const Vector2& a, const Vector2& b, float w, const Color& col, float alpha, bool additive);
		void drawRibbon(const std::vector<Vector2>& pts, float oy, float headW, const Color& col, float alpha, bool additive);
		void drawBolt(const Vector2& from, const Vector2& to, const Color& col, int depth = 1);
		void drawBlobCopy(SDL_Texture* t, const SDL_Rect& r, const Color& col, float alpha);
		/// the same, leaning by angle degrees around feet (a point on the screen), as a tilted blob
		void drawBlobCopy(SDL_Texture* t, const SDL_Rect& r, const Color& col, float alpha, float angle, const Vector2& feet);
		static SDL_Rect powerBlobRect(const Vector2& pos, float sx, float sy);

#if !BLOBBY_FEATURE_HAS_BACKBUTTON
		SDL_Texture* mBackFlag;
#endif
	Uint32 mWhiteStart = 0;
	float mWhiteHold = 0, mWhiteFade = 0;
	SDL_Texture* mTitleTex = nullptr;
	Uint32 mTitleStart = 0;
	float mTitleLast = 0, mTitleShake = 0, mEmberAcc = 0;
	struct TitleEmber { Vector2 pos, v; float age, life, size; int kind; };   // kind: 0 fire, 1 blue, 2 red
	std::vector<TitleEmber> mEmbers;
	SDL_Texture* mTitleBg = nullptr;   // the band of elements behind the title
	SDL_Texture* mMenuBg[2] = {nullptr, nullptr};   // the two wide beaches, for the menu
	bool mMenuBgStadium[2] = {false, false};         // which of them is the stadium (strand1)
	bool mMenuBgTried = false;
	unsigned mMenuBgStart = 0, mMenuBgSeed = 0;
	float mWindA = 0, mWindB = 0;      // how far its wind has flowed
	float mBlastAt = -10, mBlastNext = 3, mDebrisAcc = 0;
	std::vector<TitleEmber> mDebris;   // kind 0 sand, 1 a leaf, 2 a twig
	float mStrikeAt = -10, mStrikeNext = 0, mStrikeOff = 0;   // its lightning
};

