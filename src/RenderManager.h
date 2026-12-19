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

#include <map>
#include <string>
#include <vector>
#include <SDL.h>

#include "Vector.h"
#include "Color.h"
#include "BlobbyDebug.h"
#include "team/Power.h"


class BloodManager;
struct DuelMatchState;

/// everything needed to draw a court of any length with up to 4 blobs
/// (team games, custom court length, previews)
struct CourtView
{
	float width = 800;
	Vector2 ball{400, 300};
	float ballRot = 0;
	bool ballMarker = true;     // the little marker at the top when the ball is above the screen
	int blobs = 0;
	Vector2 blobPos[4];
	float blobAnim[4] = {0, 0, 0, 0};
	Color blobColor[4];
	std::string label[4];       // small name above the blob, empty = none
	struct Ghost { Vector2 pos; int blob; float anim; float alpha; };
	std::vector<Ghost> ghosts;  // dash trail: see-through copies behind a blob
	std::vector<std::string> messages;   // spectator chat, shown on the sand under the court
	// blob characters (team/Power.h): size, glow and the effects of their powers
	uint8_t blobPower[4] = {0, 0, 0, 0};
	team::PowerState blobPowerState[4];
	Vector2 blobVel[4];
	// an idle breath (the room's blobs): height times this, width the other way, the feet stay; drawn
	// in between pixels so it moves smoothly. 1 = as in the game
	float blobSquash[4] = {1, 1, 1, 1};
	// drawn this much smaller (further back; the feet stay)
	float blobScale[4] = {1, 1, 1, 1};
	// a stage (the room): no beach, no net, no court shadows; the menu's picture under its dark veil of this
	// strength (0.65: as an IMGUI overlay), and a soft shadow under each blob's feet. 0 = the court
	float stage = 0;
	// the stage's show (only with stage > 0)
	float blobTilt[4] = {0, 0, 0, 0};     // degrees clockwise, leaning around the feet
	float blobChest[4] = {0, 0, 0, 0};    // a breath in the upper body: its top wider and higher by this much (0.1: 10 %)
	float blobReveal[4] = {1, 1, 1, 1};   // a bot booting up: 0 its outline flickers, then filled from the top, 1 there
	float blobCharge[4] = {0, 0, 0, 0};   // charging up before the start: its aura, 0..1
	float blobGround[4] = {0, 0, 0, 0};   // the floor under the blob (its position's y when it stands): its shadow stays there
	// koloss: where it is in its heavy breath (0: it starts to sink, the floor gives; -1: not breathing yet)
	float blobCrack[4] = {-1, -1, -1, -1};
	Color stageLeft, stageRight;          // the light on each half
	float seam = 0;                       // the clash of the two lights in the middle, 0..1
	float bolts = 0;                      // lightning between the two front blobs (blobs boltFrom, boltTo), 0..1
	int boltFrom = -1, boltTo = -1;
	struct Plate { Vector2 center; float w, h; Color col; float alpha; };
	std::vector<Plate> plates;            // slanted banners (behind names, behind START)
	// SE_TOUCHDOWN: the winning point lands (the court: the ball's impact, in col)
	// SE_POINT: a point for this device's side (or, with none of its own, any), where the ball came down, in the
	// scorers' colour: a flash, a ring, sparks. SE_POINT_LOST: one for the other side: a dark ring, dull sand, no flash
	enum StageEventKind { SE_LAND, SE_BOOT, SE_BURST, SE_SLAM, SE_COUNT, SE_FIGHT, SE_TOUCHDOWN, SE_POINT, SE_POINT_LOST };
	// id: 0 if left out; air (false if left out; a point, the touchdown): the ball did not come down, a blob made a mistake (a double
	// touch, too many touches): the hit up at the ball, nothing on the sand
	struct StageEvent { StageEventKind kind; int blob; Vector2 pos; Color col; unsigned id; bool air; };
	// what happened lately: dust, bursts, shakes, flashes. Each has its own id (rising) and is handled once: they
	// are given again for a while, so that none is lost when a frame is not drawn
	std::vector<StageEvent> events;
	// effects that last some frames (particles, the smash trail, shaking) are kept per channel:
	// 0 = the match on screen, others = previews
	int fxChannel = 0;
	// the camera (the finale): zoomed in this much on camFocus (world coordinates), kept inside the court
	float camZoom = 1;
	Vector2 camFocus{400, 300};
	// how fast the effects run (slow motion: below 1)
	float timeScale = 1;
	// the stage's embers rising from the floor: this many times as many
	float embers = 1;
	// hit-stop (team/Power.h powerHitstop): frames the game still stands still after a power hit; what was hit
	// shakes in it
	int hitstop = 0;
};

// Text definitions
static const int FONT_WIDTH_NORMAL 	=	24;	// Height and width of the normal font.
static const int LINE_SPACER_NORMAL	=	 6;	// Extra space between 2 lines in a normal SelectBox.
static const int FONT_WIDTH_SMALL	=	12;	// Height and width of the small font.
static const int LINE_SPACER_SMALL	=	 3;	// Extra space between 2 lines in a small SelectBox.

static const int FONT_INDEX_ASTERISK=	36; // M.W. : Currently a dot because there is no asterisk yet.


// Text flags (usable for the RenderManager::drawText() flag parameter)
// Just using one byte for now - up to 8 flags.
static const int TF_NORMAL		= 0x00; // 0 == false (backward compatibility for state modules)
static const int TF_HIGHLIGHT	= 0x01; // 1 == true (backward compatibility for state modules)
static const int TF_SMALL_FONT	= 0x02; // Draw a smaller font. (8px instead of 24px)
static const int TF_OBFUSCATE	= 0x04; // Obfuscate the text with asterisks. (for password Editboxes)
static const int TF_SELECTED	= 0x20; // the one selected item: drawn with a bar behind it (nightly UI)

// Text Alignment Flags
static const int TF_ALIGN_LEFT	= 0x00;	// Text aligned to the left (default)
static const int TF_ALIGN_CENTER= 0x08;	// Text centered
static const int TF_ALIGN_RIGHT = 0x10;	// Text aligned right



/*! \struct BufferedImage
	\brief image data
	\details couples the raw image data with its size in a way that is
			independent of the used renderer.
*/
struct BufferedImage : public ObjectCounter<BufferedImage>
{
	int w;
	int h;
	union
	{
		SDL_Texture* sdlImage;
		unsigned glHandle;
	};
};


/*! \class RenderManager
	\brief class for managing rendering
	\details
	This rendering class reduces all drawing stuff to a few calls
	to refresh the objects states. It also abstracts from specific
	graphics APIs.
	The following implementations are planned (ordered by importance)

	RenderManagerSDL:
	 Uses standard SDL blits for drawing. It depends on precomputed
	 rotated sprites and colors the blobs manually.
	 Its fixed to the traditional resolution 800x600.
	RenderManagerGL2D:
	 This manager relies on OpenGL to accelerate 2D drawing on systems
	 like Linux/X11 where SDL acceleration is difficult. It rotates and
	 colors its sprites in realtime, but still uses 2D graphics.
	RenderManagerGL3D:
     The GL3D is the top-end RenderManager. It uses newly created meshes
     and therefore supports vertex morphing for the blobs. It makes use
     of OpenGL to present special effects like per-pixel-lighting,
     stencil shadows, motion blur, and much more. It will requiere
     OpenGL 2.0 compliant graphics hardware.

	\todo This classes need a complete rework! They include far too much information about the actual game.
*/
class RenderManager : public ObjectCounter<RenderManager>
{
	public:
		virtual ~RenderManager();

		static std::unique_ptr<RenderManager> createRenderManagerSDL();
		static std::unique_ptr<RenderManager> createRenderManagerGL2D();
		static std::unique_ptr<RenderManager> createRenderManagerNull();

		Color getOscillationColor() const;
		BloodManager& getBlood();

		// This swaps the screen buffers and should be called
		// after all draw calls
		virtual void refresh() {};

		// Init with the desired Resolution.
		// Note: It is not guaranteed that this resolution will be selected
		virtual void init(int xResolution, int yResolution, bool fullscreen) {};

		// Set a background image by filename
		// Note: There is a default, you don't need to do this
		// Returns true on success
		virtual bool setBackground(const std::string& filename) { return true; };

		// Colors the standard blob image, which are red and green by default
		virtual void setBlobColor(int player, Color color) {};

		virtual void showShadow(bool shadow) {};

		void setMouseMarker(float position);

		// This simply draws the given text with its top left corner at the
		// given position and doesn't care about line feeds.
		virtual void drawText(const std::string& text, Vector2 position, unsigned int flags = TF_NORMAL) {};
		/// the font's letters, scaled to height, in one colour, centred on center, a glow of glowCol behind (glow 0..1)
		/// the main menu's title (3D, animated) around center
		virtual void drawTitle(Vector2 center) { drawImage("gfx/titel.bmp", center); }
		// the menu's backdrop: here the background as it is; a renderer may move over the wide pictures
		virtual void drawMenuBackground() { drawImage("background", Vector2(400, 300)); }
		/// how much the menu background now shows the stadium (0 the palm beach .. 1, between them in its fade);
		/// below 0: it shows the background chosen (no camera of its own)
		virtual float menuStadium() const { return -1.f; }
		virtual void drawBigText(const std::string& text, Vector2 center, float height, Color col, float alpha,
			Color glowCol, float glow) {};

		// This loads and draws an image by name
		// The according Surface is automatically colorkeyed
		// The image is centered around position
		virtual void drawImage(const std::string& filename, Vector2 position, Vector2 size = Vector2(0,0)) {};

		// This draws a greyed-out area
		virtual void drawOverlay(float opacity, Vector2 pos1, Vector2 pos2, Color col = Color(0,0,0)) {}

		// Draws a blob
		virtual void drawBlob(const Vector2& pos, const Color& col){};

		// Draws the game
		virtual void drawGame(const DuelMatchState& gameState) = 0;
		/// the classic court's events for the next drawGame (a point's hit: PointShow)
		virtual void setCourtEvents(const std::vector<CourtView::StageEvent>& events) { (void)events; }

		// Draws a court of any length; dest = where on the 800x600 screen (null = whole screen)
		virtual void drawCourt(const CourtView& view, const SDL_Rect* dest = nullptr) {};
		/// every blob of this effect channel makes its character's entrance (a match starts): see blobIntro below
		virtual void blobIntro(int channel) {}
		/// the screen white, over everything, for hold seconds, then fading to the picture in fade seconds
		/// (the room's countdown burning out into the match)
		virtual void whiteIn(float hold, float fade) {}

		// Enables particle drawing
		virtual void startDrawParticles() {};
		//Draw blood particle
		virtual void drawParticle(const Vector2& pos, int player){};
		// Finishes drawing particles
		virtual void endDrawParticles() {};

		// This function may be useful for displaying framerates
		void setTitle(const std::string& title);

		// Returns the window
		SDL_Window* getWindow();
	protected:
		RenderManager();
		// Returns -1 on EOF
		// Returns index for ? on unknown char
		int getNextFontIndex(std::string::const_iterator& iter);
		SDL_Surface* highlightSurface(SDL_Surface* surface, int luminance);
		SDL_Surface* loadSurface(const std::string& filename);
		SDL_Surface* createEmptySurface(unsigned int width, unsigned int height);

		SDL_Window* mWindow;

		Vector2 blobShadowPosition(const Vector2& position);
		Vector2 ballShadowPosition(const Vector2& position);

		SDL_Rect blobRect(const Vector2& position);
		SDL_Rect blobShadowRect(const Vector2& position);
		SDL_Rect ballRect(const Vector2& position);
		SDL_Rect ballShadowRect(const Vector2& position);

		std::map<std::string, BufferedImage*> mImageMap;

		float mMouseMarkerPosition;

	private:
		std::unique_ptr<BloodManager> mBloodMgr;
};
