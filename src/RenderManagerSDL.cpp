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
#include "MatchSettings.h"
#include "RenderManagerSDL.h"
#include "TitleGlyphs.h"
#include <chrono>

/* includes */
#include "FileExceptions.h"
#include "DuelMatchState.h"

/* implementation */
SDL_Surface* RenderManagerSDL::colorSurface(SDL_Surface *surface, Color color)
{
	// Create new surface
	SDL_Surface *newSurface = SDL_ConvertSurfaceFormat(surface, SDL_PIXELFORMAT_ABGR8888, 0);

	SDL_LockSurface(newSurface);

	Uint32* surface_pixels = (Uint32*)newSurface->pixels;

	for (int p = 0; p < newSurface->w * newSurface->h; ++p)
	{
		SDL_Color pixel;
		SDL_GetRGBA(surface_pixels[p], newSurface->format, &pixel.r, &pixel.g, &pixel.b, &pixel.a);

		const bool color_key = !(pixel.r | pixel.g | pixel.b);

		if(!color_key)
		{
			int rr = (int(pixel.r) * int(color.r)) >> 8;
			int rg = (int(pixel.g) * int(color.g)) >> 8;
			int rb = (int(pixel.b) * int(color.b)) >> 8;
			int fak = int(pixel.r) * 5 - 4 * 256 - 138;

			auto clamp = [fak](int value) {
				// Bright pixels in the original image should remain bright!
				if (fak > 0)
					value += fak;
				// This is clamped to 1 because dark colors may would be
				// color-keyed otherwise
				return std::max(1, std::min(value, 255));
			};

			surface_pixels[p] = SDL_MapRGBA(newSurface->format, clamp(rr), clamp(rg), clamp(rb), pixel.a);
		}


	}
	SDL_UnlockSurface(newSurface);

	// Use a black color-key
	SDL_SetColorKey(newSurface, SDL_TRUE, SDL_MapRGB(newSurface->format, 0, 0, 0));

	return newSurface;
}

RenderManagerSDL::RenderManagerSDL() = default;

std::unique_ptr<RenderManager> RenderManager::createRenderManagerSDL()
{
	return std::unique_ptr<RenderManager>{new RenderManagerSDL()};
}

void RenderManagerSDL::init(int xResolution, int yResolution, bool fullscreen)
{
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");

	// Set modesetting
	Uint32 screenFlags = 0;
#ifdef __SWITCH__
	screenFlags |= SDL_WINDOW_FULLSCREEN;
#else
	if (fullscreen)
	{
		screenFlags |= SDL_WINDOW_FULLSCREEN;
	}
	else
	{
		screenFlags |= SDL_WINDOW_RESIZABLE;
	}
#endif
	// Create window
	mWindow = SDL_CreateWindow(AppTitle,
		SDL_WINDOWPOS_UNDEFINED,
		SDL_WINDOWPOS_UNDEFINED,
		xResolution, yResolution,
		screenFlags);

#ifndef __SWITCH__
	// Set icon
	SDL_Surface* icon = loadSurface("Icon.bmp");
	SDL_SetColorKey(icon, SDL_TRUE,
			SDL_MapRGB(icon->format, 0, 0, 0));
	SDL_SetWindowIcon(mWindow, icon);
	SDL_FreeSurface(icon);
#endif

	// Create renderer to draw in window
#ifdef __SWITCH__
	mRenderer = SDL_CreateRenderer(mWindow, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
#else
	mRenderer = SDL_CreateRenderer(mWindow, -1, 0);
#endif

	// Hide mousecursor
	SDL_ShowCursor(0);

	// Create rendertarget to make window resizeable
	mRenderTarget = SDL_CreateTexture(mRenderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, xResolution, yResolution);

	// Load all textures and surfaces to render the game
	SDL_Surface* tmpSurface;

	// Create a 1x1 black surface which will be scaled to draw an overlay
	tmpSurface = SDL_CreateRGBSurface(0, 1, 1, 32,
			0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000);
	// Because of SDL bug we can't check at the moment if color mod is available... no risk no fun ;)
	SDL_FillRect(tmpSurface, nullptr, SDL_MapRGB(tmpSurface->format, 255, 255, 255));
	mOverlayTexture = SDL_CreateTextureFromSurface(mRenderer, tmpSurface);
	SDL_FreeSurface(tmpSurface);

	// Create marker texture for mouse and ball
	tmpSurface = SDL_CreateRGBSurface(0, 5, 5, 32,
			0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000);
	SDL_FillRect(tmpSurface, nullptr, SDL_MapRGB(tmpSurface->format, 255, 255, 255));
	mMarker[0] = SDL_CreateTextureFromSurface(mRenderer, tmpSurface);
	SDL_FillRect(tmpSurface, nullptr, SDL_MapRGB(tmpSurface->format, 0, 0, 0));
	mMarker[1] = SDL_CreateTextureFromSurface(mRenderer, tmpSurface);
	SDL_FreeSurface(tmpSurface);

	// Load background
	tmpSurface = loadSurface("backgrounds/strand2.bmp");
	mBackground = SDL_CreateTextureFromSurface(mRenderer, tmpSurface);
	BufferedImage* bgImage = new BufferedImage;
	bgImage->w = tmpSurface->w;
	bgImage->h = tmpSurface->h;
	bgImage->sdlImage = mBackground;
	SDL_FreeSurface(tmpSurface);
	mImageMap["background"] = bgImage;

	// Load ball
	for (int i = 1; i <= 16; ++i)
	{
		char filename[64];
		sprintf(filename, "gfx/ball%02d.bmp", i);
		tmpSurface = loadSurface(filename);
		SDL_SetColorKey(tmpSurface, SDL_TRUE,
				SDL_MapRGB(tmpSurface->format, 0, 0, 0));

		SDL_Texture *ballTexture = SDL_CreateTextureFromSurface(mRenderer, tmpSurface);
		SDL_FreeSurface(tmpSurface);
		mBall.push_back(ballTexture);
	}

	// Load ball shadow
	tmpSurface = loadSurface("gfx/schball.bmp");
	SDL_SetColorKey(tmpSurface, SDL_TRUE,
			SDL_MapRGB(tmpSurface->format, 0, 0, 0));

	SDL_SetSurfaceAlphaMod(tmpSurface, 127);
	mBallShadow = SDL_CreateTextureFromSurface(mRenderer, tmpSurface);
	SDL_FreeSurface(tmpSurface);

	// Load blobby and shadows surface
	// Load streamed textures for coloring
	for (int i = 1; i <= 5; ++i)
	{
		// Load blobby surface
		char filename[64];
		sprintf(filename, "gfx/blobbym%d.bmp", i);
		SDL_Surface* blobImage = loadSurface(filename);
		SDL_Surface* formattedBlobImage = SDL_ConvertSurfaceFormat(blobImage, SDL_PIXELFORMAT_ABGR8888, 0);
		SDL_FreeSurface(blobImage);

		SDL_SetColorKey(formattedBlobImage, SDL_TRUE,
				SDL_MapRGB(formattedBlobImage->format, 0, 0, 0));
		for(int j = 0; j < formattedBlobImage->w * formattedBlobImage->h; j++)
		{
			SDL_Color* pixel = &(((SDL_Color*)formattedBlobImage->pixels)[j]);
			if (!(pixel->r | pixel->g | pixel->b))
			{
				pixel->a = 0;
			}
		}

		mStandardBlob.push_back(formattedBlobImage);

		// Load blobby shadow surface
		sprintf(filename, "gfx/sch1%d.bmp", i);
		SDL_Surface* blobShadow = loadSurface(filename);
		SDL_Surface* formatedBlobShadowImage = SDL_ConvertSurfaceFormat(blobShadow, SDL_PIXELFORMAT_ABGR8888, 0);
		SDL_FreeSurface(blobShadow);

		SDL_SetSurfaceAlphaMod(formatedBlobShadowImage, 127);
		SDL_SetColorKey(formatedBlobShadowImage, SDL_TRUE, SDL_MapRGB(formatedBlobShadowImage->format, 0, 0, 0));
		for(int j = 0; j < formatedBlobShadowImage->w * formatedBlobShadowImage->h; j++)
		{
			SDL_Color* pixel = &(((SDL_Color*)formatedBlobShadowImage->pixels)[j]);
			if (!(pixel->r | pixel->g | pixel->b))
			{
				pixel->a = 0;
			} else {
				pixel->a = 127;
			}
		}

		mStandardBlobShadow.push_back(formatedBlobShadowImage);

		// Prepare blobby textures
		SDL_Texture* leftBlobTex = SDL_CreateTexture(mRenderer,
				SDL_PIXELFORMAT_ABGR8888,
				SDL_TEXTUREACCESS_STREAMING,
				formattedBlobImage->w, formattedBlobImage->h);
		SDL_SetTextureBlendMode(leftBlobTex, SDL_BLENDMODE_BLEND);
		SDL_UpdateTexture(leftBlobTex, nullptr, formattedBlobImage->pixels, formattedBlobImage->pitch);

		mLeftBlob.emplace_back(
				leftBlobTex,
				Color(255, 255, 255));

		SDL_Texture* rightBlobTex = SDL_CreateTexture(mRenderer,
				SDL_PIXELFORMAT_ABGR8888,
				SDL_TEXTUREACCESS_STREAMING,
				formattedBlobImage->w, formattedBlobImage->h);
		SDL_SetTextureBlendMode(rightBlobTex, SDL_BLENDMODE_BLEND);
		SDL_UpdateTexture(rightBlobTex, nullptr, formattedBlobImage->pixels, formattedBlobImage->pitch);

		mRightBlob.emplace_back(
				rightBlobTex,
				Color(255, 255, 255));

		// Prepare blobby shadow textures
		SDL_Texture* leftBlobShadowTex = SDL_CreateTexture(mRenderer,
				SDL_PIXELFORMAT_ABGR8888,
				SDL_TEXTUREACCESS_STREAMING,
				formatedBlobShadowImage->w, formatedBlobShadowImage->h);
		SDL_SetTextureBlendMode(leftBlobShadowTex, SDL_BLENDMODE_BLEND);
		mLeftBlobShadow.emplace_back(
				leftBlobShadowTex,
				Color(255, 255, 255));
		SDL_UpdateTexture(leftBlobShadowTex, nullptr, formatedBlobShadowImage->pixels, formatedBlobShadowImage->pitch);

		SDL_Texture* rightBlobShadowTex = SDL_CreateTexture(mRenderer,
				SDL_PIXELFORMAT_ABGR8888,
				SDL_TEXTUREACCESS_STREAMING,
				formatedBlobShadowImage->w, formatedBlobShadowImage->h);
		SDL_SetTextureBlendMode(rightBlobShadowTex, SDL_BLENDMODE_BLEND);
		mRightBlobShadow.emplace_back(
				rightBlobShadowTex,
				Color(255, 255, 255));
		SDL_UpdateTexture(rightBlobShadowTex, nullptr, formatedBlobShadowImage->pixels, formatedBlobShadowImage->pitch);

		// Load specific icon to cancel a game
#if !BLOBBY_FEATURE_HAS_BACKBUTTON
		tmpSurface = loadSurface("gfx/flag.bmp");
		SDL_SetColorKey(tmpSurface, SDL_TRUE, SDL_MapRGB(tmpSurface->format, 0, 0, 0));
		mBackFlag = SDL_CreateTextureFromSurface(mRenderer, tmpSurface);
		SDL_FreeSurface(tmpSurface);
#endif
	}

	// Load font
	for (int i = 0; i <= 58; ++i)
	{
		char filename[64];
		sprintf(filename, "gfx/font%02d.bmp", i);
		SDL_Surface* tempFont = loadSurface(filename);

		SDL_SetColorKey(tempFont, SDL_TRUE, SDL_MapRGB(tempFont->format, 0, 0, 0));
		mFont.push_back(SDL_CreateTextureFromSurface(mRenderer, tempFont));
		SDL_Surface* tempFont2 = highlightSurface(tempFont, 60);
		mHighlightFont.push_back(SDL_CreateTextureFromSurface(mRenderer, tempFont2));
		{
			// white with the letter's own shading (its brightest channel), transparent around it: a colour mod
			// tints it cleanly
			SDL_Surface* w = SDL_ConvertSurfaceFormat(tempFont, SDL_PIXELFORMAT_ARGB8888, 0);
			SDL_SetColorKey(w, SDL_FALSE, 0);
			SDL_LockSurface(w);
			for (int y = 0; y < w->h; ++y)
			{
				Uint32* row = (Uint32*)((Uint8*)w->pixels + y * w->pitch);
				for (int x = 0; x < w->w; ++x)
				{
					Uint8 r, g, b, a;
					SDL_GetRGBA(row[x], w->format, &r, &g, &b, &a);
					const int m = std::max(r, std::max(g, b));
					if (a == 0 || m < 12)
						row[x] = SDL_MapRGBA(w->format, 0, 0, 0, 0);
					else
					{
						const Uint8 l = (Uint8)(110 + m * 145 / 255);
						row[x] = SDL_MapRGBA(w->format, l, l, l, 255);
					}
				}
			}
			SDL_UnlockSurface(w);
			SDL_Texture* t = SDL_CreateTextureFromSurface(mRenderer, w);
			SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
			SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
			mWhiteFont.push_back(t);
			SDL_FreeSurface(w);
		}
		SDL_FreeSurface(tempFont);
		SDL_FreeSurface(tempFont2);
	}

	// Load blood surface
	SDL_Surface* blobStandardBlood = loadSurface("gfx/blood.bmp");
	SDL_Surface* formatedBlobStandardBlood = SDL_ConvertSurfaceFormat(blobStandardBlood, SDL_PIXELFORMAT_ABGR8888, 0);
	SDL_FreeSurface(blobStandardBlood);

	SDL_SetColorKey(formatedBlobStandardBlood, SDL_TRUE, SDL_MapRGB(formatedBlobStandardBlood->format, 0, 0, 0));
	for(int j = 0; j < formatedBlobStandardBlood->w * formatedBlobStandardBlood->h; j++)
	{
		SDL_Color* pixel = &(((SDL_Color*)formatedBlobStandardBlood->pixels)[j]);
		if (!(pixel->r | pixel->g | pixel->b))
		{
			pixel->a = 0;
		} else {
			pixel->a = 255;
		}
	}

	mStandardBlobBlood = formatedBlobStandardBlood;

	// Create streamed textures for blood
	SDL_Texture* leftBlobBlood = SDL_CreateTexture(mRenderer,
			SDL_PIXELFORMAT_ABGR8888,
			SDL_TEXTUREACCESS_STREAMING,
			formatedBlobStandardBlood->w, formatedBlobStandardBlood->h);
	SDL_SetTextureBlendMode(leftBlobBlood, SDL_BLENDMODE_BLEND);
	mLeftBlobBlood = DynamicColoredTexture(
			leftBlobBlood,
			Color(255, 0, 0));
	SDL_UpdateTexture(leftBlobBlood, nullptr, formatedBlobStandardBlood->pixels, formatedBlobStandardBlood->pitch);

	SDL_Texture* rightBlobBlood = SDL_CreateTexture(mRenderer,
			SDL_PIXELFORMAT_ABGR8888,
			SDL_TEXTUREACCESS_STREAMING,
			formatedBlobStandardBlood->w, formatedBlobStandardBlood->h);
	SDL_SetTextureBlendMode(rightBlobBlood, SDL_BLENDMODE_BLEND);
	mRightBlobBlood = DynamicColoredTexture(
			rightBlobBlood,
			Color(255, 0, 0));
	SDL_UpdateTexture(rightBlobBlood, nullptr, formatedBlobStandardBlood->pixels, formatedBlobStandardBlood->pitch);

SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
}

RenderManagerSDL::~RenderManagerSDL()
{
	SDL_DestroyTexture(mOverlayTexture);
	SDL_DestroyTexture(mRenderTarget);

	for(auto& i : mMarker) {
		SDL_DestroyTexture(i);
	}

	for(auto& i : mBall)
		SDL_DestroyTexture(i);

	SDL_DestroyTexture(mBallShadow);

	for (unsigned int i = 0; i < mStandardBlob.size(); ++i)
	{
		SDL_FreeSurface(mStandardBlob[i]);
		SDL_FreeSurface(mStandardBlobShadow[i]);
		SDL_DestroyTexture(mLeftBlob[i].mSDLsf);
		SDL_DestroyTexture(mLeftBlobShadow[i].mSDLsf);
		SDL_DestroyTexture(mRightBlob[i].mSDLsf);
		SDL_DestroyTexture(mRightBlobShadow[i].mSDLsf);
	}

	SDL_FreeSurface(mStandardBlobBlood);
	SDL_DestroyTexture(mLeftBlobBlood.mSDLsf);
	SDL_DestroyTexture(mRightBlobBlood.mSDLsf);

	for (unsigned int i = 0; i < mFont.size(); ++i)
	{
		SDL_DestroyTexture(mFont[i]);
		SDL_DestroyTexture(mHighlightFont[i]);
	}
	for (auto* t : mWhiteFont)
		SDL_DestroyTexture(t);
	mWhiteFont.clear();

	for(const auto& image : mImageMap) {
		SDL_DestroyTexture(image.second->sdlImage);
		delete image.second;
	}

#if !BLOBBY_FEATURE_HAS_BACKBUTTON
	SDL_DestroyTexture(mBackFlag);
#endif

	SDL_DestroyRenderer(mRenderer);
	SDL_DestroyWindow(mWindow);
}

bool RenderManagerSDL::setBackground(const std::string& filename)
{
	try
	{
		SDL_Surface *tempBackgroundSurface = loadSurface(filename);
		SDL_Texture *tempBackgroundTexture = SDL_CreateTextureFromSurface(mRenderer, tempBackgroundSurface);
		BufferedImage* oldBackground = mImageMap["background"];
		SDL_DestroyTexture(oldBackground->sdlImage);
		delete oldBackground;

		BufferedImage* newImage = new BufferedImage;
		newImage->w = tempBackgroundSurface->w;
		newImage->h = tempBackgroundSurface->h;
		newImage->sdlImage = tempBackgroundTexture;
		SDL_FreeSurface(tempBackgroundSurface);
		mBackground = newImage->sdlImage;
		mImageMap["background"] = newImage;
		mBackgroundName = filename;
		if (mWideBackground)
			SDL_DestroyTexture(mWideBackground);
		mWideBackground = nullptr;
		mWideTried = false;
	}
	catch (const FileLoadException&)
	{
		return false;
	}
	return true;
}

void RenderManagerSDL::setBlobColor(int player, Color color)
{
	if (color != mBlobColor[player]) {
		mBlobColor[player] = color;
	} else {
		return;
	}

	DynamicColoredTexture* handledBlobBlood;

	if (player == LEFT_PLAYER)
	{
		handledBlobBlood = &mLeftBlobBlood;
	}
	if (player == RIGHT_PLAYER)
	{
		handledBlobBlood = &mRightBlobBlood;
	}

	SDL_Surface* tempSurface = colorSurface(mStandardBlobBlood, mBlobColor[player]);
	SDL_UpdateTexture(handledBlobBlood->mSDLsf, nullptr, tempSurface->pixels, tempSurface->pitch);
	SDL_FreeSurface(tempSurface);
}


void RenderManagerSDL::colorizeBlobs(int player, int frame)
{
	std::vector<DynamicColoredTexture> *handledBlob = nullptr;
	std::vector<DynamicColoredTexture> *handledBlobShadow = nullptr;

	if (player == LEFT_PLAYER)
	{
		handledBlob = &mLeftBlob;
		handledBlobShadow = &mLeftBlobShadow;
	}
	if (player == RIGHT_PLAYER)
	{
		handledBlob = &mRightBlob;
		handledBlobShadow = &mRightBlobShadow;
	}

	if( (*handledBlob)[frame].mColor != mBlobColor[player])
	{
		SDL_Surface* tempSurface = colorSurface(mStandardBlob[frame], mBlobColor[player]);
		SDL_UpdateTexture((*handledBlob)[frame].mSDLsf, nullptr, tempSurface->pixels, tempSurface->pitch);
		SDL_FreeSurface(tempSurface);

		SDL_Surface* tempSurface2 = colorSurface(mStandardBlobShadow[frame], mBlobColor[player]);
		SDL_UpdateTexture((*handledBlobShadow)[frame].mSDLsf, nullptr, tempSurface2->pixels, tempSurface2->pitch);
		SDL_FreeSurface(tempSurface2);

		(*handledBlob)[frame].mColor = mBlobColor[player];
	}
}


void RenderManagerSDL::showShadow(bool shadow)
{
	mShowShadow = shadow;
}

void RenderManagerSDL::drawText(const std::string& text, Vector2 position, unsigned int flags)
{
	drawTextImpl(text, position, flags);
}

void RenderManagerSDL::drawBigText(const std::string& text, Vector2 center, float height, Color col, float alpha,
	Color glowCol, float glow)
{
	if (alpha <= 0.01f || mWhiteFont.empty())
		return;
	std::vector<int> idx;
	for (auto it = text.cbegin(); it != text.cend();)
		idx.push_back(getNextFontIndex(it));
	const float cw = height * 0.95f;                  // the letters are square, set a little tighter
	const float x0 = center.x - cw * idx.size() / 2.f, y0 = center.y - height / 2;
	// the glow behind, one soft light per letter
	if (glow > 0)
		for (size_t k = 0; k < idx.size(); ++k)
			drawGlow(Vector2(x0 + cw * (k + 0.5f), center.y), height * 2.6f, glowCol, std::min(1.f, glow * alpha), true);
	auto pass = [&](float dx, float dy, Color c, float a, bool add) {
		for (size_t k = 0; k < idx.size(); ++k)
		{
			if (idx[k] < 0 || idx[k] >= (int)mWhiteFont.size()) continue;
			SDL_Texture* t = mWhiteFont[idx[k]];
			SDL_SetTextureBlendMode(t, add ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND);
			SDL_SetTextureColorMod(t, c.r, c.g, c.b);
			SDL_SetTextureAlphaMod(t, (Uint8)(std::max(0.f, std::min(1.f, a)) * 255));
			SDL_FRect r = {x0 + cw * k + dx, y0 + dy, height, height};
			SDL_RenderCopyF(mRenderer, t, nullptr, &r);
		}
	};
	// a dark edge, then the letters, then a light top
	const float e = std::max(1.5f, height / 22);
	for (int k = 0; k < 8; ++k)
	{
		const float a = k * 0.785f;
		pass(std::cos(a) * e, std::sin(a) * e, Color(10, 4, 0), alpha * 0.8f, false);
	}
	pass(0, 0, col, alpha, false);
	pass(0, -height * 0.04f, Color(255, 255, 255), alpha * 0.35f, true);
	for (auto* t : mWhiteFont)
	{
		SDL_SetTextureColorMod(t, 255, 255, 255);
		SDL_SetTextureAlphaMod(t, 255);
		SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
	}
}

void RenderManagerSDL::drawTextImpl(const std::string& text, Vector2 position, unsigned int flags)
{
	int FontSize = (flags & TF_SMALL_FONT ? FONT_WIDTH_SMALL : FONT_WIDTH_NORMAL);
	int length = 0;

	for (auto iter = text.cbegin(); iter != text.cend(); )
	{
		int index = getNextFontIndex(iter);

		if (flags & TF_OBFUSCATE)
			index = FONT_INDEX_ASTERISK;

		SDL_Rect charRect;
		charRect.x = lround(position.x) + length;
		charRect.y = lround(position.y);

		if (flags & TF_SMALL_FONT)
		{
			charRect.w = FONT_WIDTH_SMALL;
			charRect.h = FONT_WIDTH_SMALL;
			if (flags & TF_HIGHLIGHT)
			{
				SDL_RenderCopy(mRenderer, mHighlightFont[index], nullptr, &charRect);
			}
			else
			{
				SDL_RenderCopy(mRenderer,mFont[index], nullptr, &charRect);
			}
		}
		else
		{
			if (flags & TF_HIGHLIGHT)
			{
				SDL_QueryTexture(mHighlightFont[index], nullptr, nullptr, &charRect.w, &charRect.h);
				SDL_RenderCopy(mRenderer, mHighlightFont[index], nullptr, &charRect);
			}
			else
			{
				SDL_QueryTexture(mHighlightFont[index], nullptr, nullptr, &charRect.w, &charRect.h);
				SDL_RenderCopy(mRenderer,mFont[index], nullptr, &charRect);
			}
		}

		length += FontSize;
	}
}

void RenderManagerSDL::drawImage(const std::string& filename, Vector2 position, Vector2 size)
{
	BufferedImage* imageBuffer = mImageMap[filename];

	if (!imageBuffer)
	{
		imageBuffer = new BufferedImage;
		SDL_Surface* tmpSurface = loadSurface(filename);
		SDL_SetColorKey(tmpSurface, SDL_TRUE,
				SDL_MapRGB(tmpSurface->format, 0, 0, 0));
		imageBuffer->sdlImage = SDL_CreateTextureFromSurface(mRenderer, tmpSurface);
		imageBuffer->w = tmpSurface->w;
		imageBuffer->h = tmpSurface->h;
		SDL_FreeSurface(tmpSurface);
		mImageMap[filename] = imageBuffer;
	}

	if (size == Vector2(0,0))
	{
		// No scaling
		const SDL_Rect blitRect = {
			(short)lround(position.x - float(imageBuffer->w) / 2.0),
			(short)lround(position.y - float(imageBuffer->h) / 2.0),
			(short)imageBuffer->w,
			(short)imageBuffer->h
		};
		SDL_RenderCopy(mRenderer, imageBuffer->sdlImage, nullptr, &blitRect);
	}
	else
	{
		// Scaling
		const SDL_Rect blitRect = {
			(short)lround(position.x - float(size.x) / 2.0),
			(short)lround(position.y - float(size.y) / 2.0),
			(short)size.x,
			(short)size.y
		};
		SDL_RenderCopy(mRenderer, imageBuffer->sdlImage, nullptr, &blitRect);
	}

}

void RenderManagerSDL::drawOverlay(float opacity, Vector2 pos1, Vector2 pos2, Color col)
{
	SDL_Rect ovRect;
	ovRect.x = (int)lround(pos1.x);
	ovRect.y = (int)lround(pos1.y);
	ovRect.w = (int)lround(pos2.x - pos1.x);
	ovRect.h = (int)lround(pos2.y - pos1.y);
	SDL_SetTextureAlphaMod(mOverlayTexture, lround(opacity * 255));
	SDL_SetTextureColorMod(mOverlayTexture, col.r, col.g, col.b);
	SDL_RenderCopy(mRenderer, mOverlayTexture, nullptr, &ovRect);
}

void RenderManagerSDL::drawBlob(const Vector2& pos, const Color& col)
{
	SDL_Rect position;
	position.x = (int)lround(pos.x);
	position.y = (int)lround(pos.y);

	static int toDraw = 0;

	setBlobColor(toDraw, col);
	/// \todo this recolores the current frame (0)
	/// + shadows; that's not exactly what we want
	colorizeBlobs(toDraw, 0);


	//  Second dirty workaround in the function to have the right position of blobs in the GUI
	position.x = position.x - (int)(75/2);
	position.y = position.y - (int)(89/2);

	if(toDraw == 1)
	{
		SDL_QueryTexture(mRightBlob[0].mSDLsf, nullptr, nullptr, &position.w, &position.h);
		SDL_RenderCopy(mRenderer, mRightBlob[0].mSDLsf, nullptr, &position);
		toDraw = 0;
	}
	else
	{
		SDL_QueryTexture(mLeftBlob[0].mSDLsf, nullptr, nullptr, &position.w, &position.h);
		SDL_RenderCopy(mRenderer, mLeftBlob[0].mSDLsf, nullptr, &position);
		toDraw = 1;
	}
}

void RenderManagerSDL::drawParticle(const Vector2& pos, int player)
{
	SDL_Rect blitRect = {
		(short)lround(pos.x - float(9) / 2.0),
		(short)lround(pos.y - float(9) / 2.0),
		(short)9,
		(short)9,
	};

	DynamicColoredTexture blood = player == LEFT_PLAYER ? mLeftBlobBlood : mRightBlobBlood;

	SDL_RenderCopy(mRenderer, blood.mSDLsf, nullptr, &blitRect);
}

void RenderManagerSDL::refresh()
{
	if (mWhiteFade > 0)
	{
		// whiteIn: over everything drawn this frame
		const float u = (SDL_GetTicks() - mWhiteStart) / 1000.f - mWhiteHold;
		const float a = u < 0 ? 1.f : 1 - u / mWhiteFade;
		if (a > 0)
			drawOverlay(a * a, Vector2(0, 0), Vector2(800, 600), Color(255, 255, 255));
		else
			mWhiteFade = 0;
	}
	SDL_SetRenderTarget(mRenderer, nullptr);

	// We have a resizeable window
	// Resize renderer if needed
	// TODO: We should catch the resize event
	SDL_Rect renderRect;
	int windowX;
	int windowY;
	SDL_RenderGetViewport(mRenderer, &renderRect);
	SDL_GetWindowSize(mWindow, &windowX, &windowY);
	if (renderRect.w != windowX || renderRect.h != windowY)
	{
		renderRect.w = windowX;
		renderRect.h = windowY;
		SDL_RenderSetViewport(mRenderer, &renderRect);
	}

	SDL_RenderCopy(mRenderer, mRenderTarget, nullptr, nullptr);
	SDL_RenderPresent(mRenderer);
	SDL_SetRenderTarget(mRenderer, mRenderTarget);
}

void RenderManagerSDL::setCourtEvents(const std::vector<CourtView::StageEvent>& events)
{
	mCourtEvents = events;
}

void RenderManagerSDL::drawGame(const DuelMatchState& gameState)
{
	// the classic match, drawn as the team games' court (one renderer: every effect there, any width, the dash's
	// trail, the characters, a point's hit)
	CourtView v;
	v.events = mCourtEvents;
	v.width = MatchSettings::courtWidth();
	v.ball = gameState.getBallPosition();
	v.ballRot = gameState.getBallRotation();
	v.blobs = 2;
	for (int i = 0; i < 2; ++i)
	{
		v.blobPos[i] = gameState.getBlobPosition((PlayerSide)i);
		v.blobAnim[i] = gameState.getBlobState((PlayerSide)i);
		v.blobColor[i] = mBlobColor[i];
		v.blobPower[i] = (uint8_t)MatchSettings::power(i);
		v.blobPowerState[i] = gameState.getBlobPower((PlayerSide)i);
		v.blobVel[i] = gameState.getBlobVelocity((PlayerSide)i);
		v.hitstop = gameState.worldState.hitstop;
		// dash trail: positions while dashing, fading out afterwards
		auto& t = mDashTrail[i];
		if (gameState.getBlobDash((PlayerSide)i) != 0)
		{
			t.push_back(v.blobPos[i]);
			if (t.size() > 12) t.erase(t.begin());
		}
		else if (!t.empty())
			t.erase(t.begin(), t.begin() + std::min<size_t>(2, t.size()));
		for (size_t k = 0; k < t.size(); k += 2)
			v.ghosts.push_back({t[k], i, v.blobAnim[i], 0.08f + 0.42f * (k + 1) / t.size()});
	}
	drawCourt(v);

	// on the normal court (screen and court the same): where the mouse steers to, at the bottom
	if (v.width == MatchSettings::DEFAULT_WIDTH)
	{
		SDL_Rect position;
		position.y = 590;
		position.x = (int)lround(mMouseMarkerPosition - 2.5);
		position.w = 5;
		position.h = 5;
		SDL_RenderCopy(mRenderer, mMarker[(int)SDL_GetTicks() % 1000 >= 500], nullptr, &position);
#if !BLOBBY_FEATURE_HAS_BACKBUTTON
		position.x = 400 - 35;
		position.y = 70;
		position.w = 70;
		position.h = 82;
		SDL_RenderCopy(mRenderer, mBackFlag, 0, &position);
#endif
	}
}

SDL_Texture* RenderManagerSDL::blobTexture(int set, int frame, const Color& color, bool shadow, int power)
{
	ColoredSet& cs = mCourtBlob[set];
	SDL_Texture*& tex = shadow ? cs.shadow[frame] : cs.tex[frame];
	Color& have = shadow ? cs.shadowCol[frame] : cs.col[frame];
	if (shadow)
		power = 0;
	if (!tex || have != color || (!shadow && cs.power[frame] != power))
	{
		if (tex)
			SDL_DestroyTexture(tex);
		SDL_Surface* s = colorSurface(shadow ? mStandardBlobShadow[frame] : mStandardBlob[frame], color);
		if (power != team::POWER_NONE)
			decorateBlob(s, frame, power, color);
		tex = SDL_CreateTextureFromSurface(mRenderer, s);
		SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
		SDL_FreeSurface(s);
		have = color;
		if (!shadow)
			cs.power[frame] = power;
	}
	return tex;
}

void RenderManagerSDL::decorateBlob(SDL_Surface* s, int frame, int power, const Color& color)
{
	// the character's look, painted onto the coloured blob (its own pixels, so it squashes and leans with it)
	SDL_LockSurface(s);
	SDL_Color* px = (SDL_Color*)s->pixels;
	const SDL_Color* base = (const SDL_Color*)mStandardBlob[frame]->pixels;
	const int W = s->w, H = s->h;
	auto solid = [&](int x, int y) {
		if (x < 0 || y < 0 || x >= W || y >= H) return false;
		const SDL_Color& c = base[y * W + x];
		return (c.r | c.g | c.b) != 0;
	};
	auto put = [&](int x, int y, int r, int g, int b, float a) {
		if (!solid(x, y) || a <= 0) return;
		SDL_Color& c = px[y * W + x];
		a = std::min(1.f, a);
		// never pure black: that is the colour key
		c.r = (Uint8)std::max(1, std::min(255, (int)lround(c.r + (r - c.r) * a)));
		c.g = (Uint8)std::max(1, std::min(255, (int)lround(c.g + (g - c.g) * a)));
		c.b = (Uint8)std::max(1, std::min(255, (int)lround(c.b + (b - c.b) * a)));
	};
	// the blob's outline, row by row
	int top = -1, bottom = -1;
	std::vector<int> xl(H, -1), xr(H, -1);
	for (int y = 0; y < H; ++y)
		for (int x = 0; x < W; ++x)
			if (solid(x, y))
			{
				if (xl[y] < 0) xl[y] = x;
				xr[y] = x;
				if (top < 0) top = y;
				bottom = y;
			}
	if (top < 0)
	{
		SDL_UnlockSurface(s);
		return;
	}
	if (power == team::POWER_SPRINGER)
	{
		// an athletic headband round the head: white with two blue lines. Round, not a flat strip: it curves
		// with the head (lower in the middle), is thickest in front and thins as it turns away, darker there; a
		// light top edge, a shadow on the head under it, standing off the outline at the sides. A plain loop, as
		// bought: no knot
		auto own = [&](int x, int y, int r, int g, int b) {
			// a pixel outside the blob, for the band's edge and the tails
			if (x < 0 || y < 0 || x >= W || y >= H || solid(x, y)) return;
			SDL_Color& c = px[y * W + x];
			c.r = (Uint8)std::max(1, std::min(255, r)); c.g = (Uint8)std::max(1, std::min(255, g)); c.b = (Uint8)std::max(1, std::min(255, b)); c.a = 255;
		};
		const float MID = top + 19.f, SAG = 5.f, HALF = 6.4f, BULGE = 3.f;
		for (int y = std::max(0, top + 8); y < std::min(H, top + 36); ++y)
		{
			if (xl[y] < 0) continue;
			const float cx = (xl[y] + xr[y]) / 2.f, hw = std::max(1.f, (xr[y] - xl[y]) / 2.f);
			for (int x = xl[y]; x <= xr[y]; ++x)
			{
				const float u = (x - cx) / hw;
				const float front = std::sqrt(std::max(0.f, 1 - u * u));      // 1 facing us, 0 at the sides
				const float half = HALF * (0.7f + 0.3f * front);
				const float d = y - (MID + SAG * front * front);
				const float cover = std::max(0.f, std::min(1.f, half + 0.5f - std::fabs(d)));
				const SDL_Color& o = base[y * W + x];
				const float lit = std::max(0.35f, std::min(1.15f, o.r / 205.f));
				if (cover <= 0)
				{
					// its shadow on the head just under it
					if (d > 0 && d < half + 2.5f)
						put(x, y, 0, 0, 0, 0.35f * (1 - (d - half - 0.5f) / 2.f));
					continue;
				}
				const float across = d / half;                                // -1 top edge .. 1 bottom edge
				float shade = lit * (0.4f + 0.6f * front) * (across < -0.55f ? 1.18f : across > 0.6f ? 0.78f : 1.f);
				const bool stripe = std::fabs(std::fabs(across) - 0.48f) < 0.14f;
				const int r = stripe ? 35 : 244, g = stripe ? 90 : 244, b = stripe ? 225 : 242;
				put(x, y, (int)(r * shade), (int)(g * shade), (int)(b * shade), cover);
				if (cover >= 1 && (x == xl[y] || x == xr[y]))
				{
					// thick: it stands off the head at the sides, rounded, so the outline bulges there
					const int dir = x == xl[y] ? -1 : 1;
					const int out = (int)lround(BULGE * std::sqrt(std::max(0.f, 1 - across * across)));
					for (int k = 1; k <= out; ++k)
					{
						const float side = 0.55f - 0.08f * k;   // turning away: darker
						own(x + dir * k, y, (int)(r * side), (int)(g * side), (int)(b * side));
					}
				}
			}
		}
	}
	else if (power == team::POWER_KOLOSS)
	{
		// cracked at the bottom like stone: dark fissures running up from its foot, branching, an ember deep in
		// them, a lit edge above each
		unsigned seed = 7;
		auto rnd = [&seed](float lo, float hi) {
			seed = seed * 1103515245u + 12345u;
			return lo + (hi - lo) * ((seed >> 16) & 0x7fff) / 32767.f;
		};
		// across its bottom at its widest, each running up from the lowest point of the blob there
		const float reachUp = (bottom - top) * 0.45f;
		int wide = bottom;
		for (int y = (int)(bottom - reachUp); y <= bottom; ++y)
			if (xl[y] >= 0 && xr[y] - xl[y] > xr[wide] - xl[wide]) wide = y;
		const float cx = (xl[wide] + xr[wide]) / 2.f, hw = (xr[wide] - xl[wide]) / 2.f;
		auto lowest = [&](int x) {
			for (int y = bottom; y > top; --y)
				if (solid(x, y)) return y;
			return bottom;
		};
		const Color dark(color.r / 5, color.g / 5, color.b / 5);
		std::function<void(float, float, float, float, int)> crack = [&](float x, float y, float ang, float len, int depth) {
			for (float done = 0; done < len; done += 1)
			{
				const float f = done / len;
				const int ix = (int)lround(x), iy = (int)lround(y);
				if (!solid(ix, iy) || iy < bottom - reachUp) break;
				// glowing deeper down, thinner and darker towards its end
				const float ember = 0.7f * (1 - f);
				const int er = dark.r + (int)((200 - dark.r) * ember), eg = dark.g + (int)((70 - dark.g) * ember), eb = dark.b + (int)((15 - dark.b) * ember);
				put(ix, iy, er, eg, eb, 1.f);
				// wide at the foot, a hairline at its end
				if (f < 0.7f) put(ix + 1, iy, dark.r, dark.g, dark.b, 0.95f);
				if (f < 0.3f) put(ix - 1, iy, dark.r, dark.g, dark.b, 0.8f);
				// the lit edge above it
				put(ix - 1, iy - 1, std::min(255, color.r + 70), std::min(255, color.g + 70), std::min(255, color.b + 70), 0.4f);
				// straight runs, sudden turns: stone
				if (rnd(0, 1) < 0.2f) ang += rnd(-0.7f, 0.7f);
				x += std::cos(ang);
				y += std::sin(ang);
				if (depth > 0 && done > 4 && rnd(0, 1) < 0.08f)
				{
					crack(x, y, ang + (rnd(0, 1) < 0.5f ? -0.8f : 0.8f), (len - done) * 0.55f, depth - 1);
					depth = 0;
				}
			}
		};
		for (float at : {-0.78f, -0.42f, -0.06f, 0.3f, 0.66f})
		{
			const float x = cx + at * hw + rnd(-2, 2);
			crack(x, (float)lowest((int)lround(x)), -1.5708f + at * 0.6f + rnd(-0.2f, 0.2f), rnd(16, 30), 1);
		}
	}
	SDL_UnlockSurface(s);
}

SDL_Texture* RenderManagerSDL::blitzInside(int set, int frame, unsigned tick, bool intense)
{
	// electricity inside the blob: a few jagged bolts in it, new every few frames, never out of its shape
	const SDL_Surface* bs = mStandardBlob[frame];
	const int W = bs->w, H = bs->h;
	std::vector<uint8_t>& depth = mBlobDepth[frame];
	if (depth.empty())
	{
		// how deep inside each pixel is (steps to the outside, up to 6)
		const SDL_Color* base = (const SDL_Color*)bs->pixels;
		depth.assign(W * H, 0);
		for (int p = 0; p < W * H; ++p)
			depth[p] = (base[p].r | base[p].g | base[p].b) ? 6 : 0;
		for (int pass = 0; pass < 6; ++pass)
			for (int y = 0; y < H; ++y)
				for (int x = 0; x < W; ++x)
				{
					uint8_t& d = depth[y * W + x];
					if (!d) continue;
					int m = 6;
					if (x > 0) m = std::min<int>(m, depth[y * W + x - 1]);
					if (x < W - 1) m = std::min<int>(m, depth[y * W + x + 1]);
					if (y > 0) m = std::min<int>(m, depth[(y - 1) * W + x]);
					if (y < H - 1) m = std::min<int>(m, depth[(y + 1) * W + x]);
					d = (uint8_t)std::min<int>(d, m + 1);
				}
	}
	SDL_Texture*& tex = mBlitzTex[set];
	if (!tex)
	{
		tex = SDL_CreateTexture(mRenderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, W, H);
		SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_ADD);
		SDL_SetTextureScaleMode(tex, SDL_ScaleModeLinear);
	}
	// not all the time: in bursts. Time in slots of 9 ticks; a slot crackles at random (about a third), a quiet
	// one is dark. In a burst the bolts are new every 2 or 3 ticks
	auto hash = [](unsigned a) { a ^= a >> 16; a *= 0x7feb352du; a ^= a >> 15; a *= 0x846ca68bu; a ^= a >> 16; return a; };
	const unsigned slot = tick / 9;
	const bool burst = hash(slot * 31u + set * 7919u) % 100 < (intense ? 85u : 34u);
	const unsigned shot = tick / (2 + hash(slot) % 2);
	unsigned seed = shot * 2654435761u + set * 97u + 1;
	auto rnd = [&seed](float lo, float hi) {
		seed = seed * 1103515245u + 12345u;
		return lo + (hi - lo) * ((seed >> 16) & 0x7fff) / 32767.f;
	};
	std::vector<float> light(W * H, 0.f);
	auto inside = [&](int x, int y) { return x >= 0 && y >= 0 && x < W && y < H ? depth[y * W + x] : 0; };
	std::vector<float> core(W * H, 0.f);
	auto dab = [&](float x, float y, float a) {
		// the bolt itself, and a soft glow round it
		const int ix = (int)lround(x), iy = (int)lround(y);
		if (inside(ix, iy)) core[iy * W + ix] = std::max(core[iy * W + ix], a * 0.8f);
		for (int dy = -3; dy <= 3; ++dy)
			for (int dx = -3; dx <= 3; ++dx)
				if (inside(ix + dx, iy + dy))
				{
					const float d2 = (float)(dx * dx + dy * dy);
					light[(iy + dy) * W + ix + dx] = std::max(light[(iy + dy) * W + ix + dx], a * 0.6f * std::exp(-d2 / 5.f));
				}
	};
	const float flick = burst ? (intense ? rnd(0.85f, 1.3f) : rnd(0.5f, 1.f)) : 0.f;
	const int bolts = burst ? (intense ? 3 + (int)rnd(0, 2.99f) : 1 + (int)rnd(0, 2.99f)) : 0;
	for (int b = 0; b < bolts; ++b)
	{
		// from a point deep inside, jagged, turning back where it would leave the blob
		float x = 0, y = 0;
		for (int tries = 0; tries < 40; ++tries)
		{
			x = rnd(4, W - 4); y = rnd(H * 0.15f, H * 0.9f);
			if (inside((int)x, (int)y) >= 4) break;
		}
		float ang = rnd(0, 6.283f);
		const int segs = 5 + (int)rnd(0, 5);
		for (int sgi = 0; sgi < segs; ++sgi)
		{
			// a zigzag: each leg turning sharply against the last
			ang += (sgi % 2 ? 1.f : -1.f) * rnd(0.6f, 1.3f);
			const float len = rnd(5, 11);
			for (float t = 0; t < len; t += 0.5f)
			{
				const float nx = x + std::cos(ang) * 0.5f, ny = y + std::sin(ang) * 0.5f;
				if (inside((int)lround(nx), (int)lround(ny)) < 3) { ang += 2.2f; break; }
				x = nx; y = ny;
				dab(x, y, flick);
			}
		}
	}
	std::vector<Uint32> out(W * H, 0);
	for (int p = 0; p < W * H; ++p)
	{
		const float l = std::max(light[p], core[p]);
		if (l <= 0.01f) continue;
		// seen through the blob: soft, half see-through, its light mixed with the blob's colour; fading out
		// towards the edge
		const float edge = std::min(1.f, depth[p] / 4.f);
		const float a = std::min(1.f, l) * edge * (intense ? 0.85f : 0.6f);
		const float hot = core[p];
		const int r = 255, g = (int)(215 + 40 * hot), b = (int)(110 + 120 * hot);
		out[p] = ((Uint32)(a * 255) << 24) | ((Uint32)b << 16) | ((Uint32)g << 8) | (Uint32)r;
	}
	SDL_UpdateTexture(tex, nullptr, out.data(), W * 4);
	return tex;
}

void RenderManagerSDL::drawCourtLines(int W, int oy)
{
	// the stadium's court lines, measured on the 800 px picture, stretched to the court in use
	auto sx = [&](float x) { return (int)lround(W / 2.f + (x - 400) * W / 800.f); };
	SDL_SetRenderDrawBlendMode(mRenderer, SDL_BLENDMODE_BLEND);
	SDL_SetRenderDrawColor(mRenderer, 190, 180, 222, 200);
	SDL_Rect back = {sx(70), oy + 414, sx(732) - sx(70), 4};
	SDL_Rect front = {sx(0), oy + 585, sx(800) - sx(0), 4};
	SDL_RenderFillRect(mRenderer, &back);
	SDL_RenderFillRect(mRenderer, &front);
	for (int y = 418; y < 585; ++y)
	{
		float t = (y - 416) / 170.f;
		SDL_Rect l = {sx(70 - 70 * t) - 2, oy + y, 5, 1};
		SDL_Rect r = {sx(731 + 68 * t) - 2, oy + y, 5, 1};
		SDL_RenderFillRect(mRenderer, &l);
		SDL_RenderFillRect(mRenderer, &r);
	}
	SDL_SetRenderDrawBlendMode(mRenderer, SDL_BLENDMODE_NONE);
}

SDL_Texture* RenderManagerSDL::wideBackground()
{
	if (!mWideTried)
	{
		mWideTried = true;
		std::string name = mBackgroundName;
		std::size_t dot = name.rfind(".bmp");
		if (dot != std::string::npos)
		{
			name = name.substr(0, dot) + "-wide.bmp";
			try
			{
				SDL_Surface* s = loadSurface(name);
				if (s->w == 1400 && s->h == 1050)
					mWideBackground = SDL_CreateTextureFromSurface(mRenderer, s);
				SDL_FreeSurface(s);
			}
			catch (...)
			{
				mWideBackground = nullptr;
			}
		}
	}
	return mWideBackground;
}

void RenderManagerSDL::drawCourt(const CourtView& view, const SDL_Rect* dest)
{
	// hit-stop: the game stands still, what was hit shakes in it along the hit, back and forth (the ball hard, the
	// hitter a little); the effects run on
	CourtView shaken;
	const CourtView* shown = &view;
	{
		FxChannel& f = mFx[view.fxChannel];
		if (view.hitstop > 0 && view.stage <= 0)
		{
			shaken = view;
			const float lv = f.hitSmash ? (f.smashLevel - 1) / float(team::SMASH_ORBS - 1) : 0.f;
			const float amp = std::min(1.f, view.hitstop / 5.f) * (f.hitSmash ? 4 + 5 * lv : 3.f);
			const float sgn = f.tick % 2 ? 1.f : -1.f;
			const Vector2 perp(-f.hitDir.y, f.hitDir.x);
			shaken.ball = view.ball + f.hitDir * (sgn * amp) + perp * (sgn * amp * 0.3f * ((f.tick / 2) % 2 ? 1 : -1));
			if (f.impactBlob >= 0 && f.impactBlob < view.blobs)
				shaken.blobPos[f.impactBlob] = view.blobPos[f.impactBlob] - f.hitDir * (sgn * amp * 0.35f);
			shown = &shaken;
		}
	}
	const CourtView& v = *shown;
	// the world is drawn 1:1 into a texture as wide as the court (and 3/4 as high),
	// with the ground 100 px above its bottom like on the normal screen,
	// then scaled into dest. Extra sky/sand comes from mirrored copies of the background.
	const int W = (int)lround(v.width);
	const int H = (int)lround(v.width * 0.75f);
	const int oy = H - 600;           // world y -> texture y
	const int bx = W / 2 - 400;       // where the 800 px background sits

	if (!mWorld || mWorldW != W || mWorldH != H)
	{
		if (mWorld)
			SDL_DestroyTexture(mWorld);
		mWorld = SDL_CreateTexture(mRenderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, W, H);
		mWorldW = W; mWorldH = H;
	}
	SDL_Texture* screenTarget = SDL_GetRenderTarget(mRenderer);
	SDL_SetRenderTarget(mRenderer, mWorld);

	// background: sky strip on top, the picture in the middle, mirrored copies at the sides
	// the standard court shows the original picture itself, exactly as the classic game does
	SDL_Texture* wide = W > 800 && v.stage <= 0 ? wideBackground() : nullptr;
	if (v.stage > 0)
		drawStageBack(mFx[v.fxChannel], v, W, H, oy);
	else if (wide)
	{
		// the wide picture has the original at its bottom middle: cut out the part for this court
		SDL_Rect src = {700 - W / 2, 1050 - H, W, H};
		SDL_RenderCopy(mRenderer, wide, &src, nullptr);
		if (mBackgroundName.find("strand1") != std::string::npos)
			drawCourtLines(W, oy);
	}
	else
	{
	// extra sky above the picture: flat, in the color of the open sky at the top middle
	if (oy > 0)
	{
		SDL_Rect src = {370, 1, 1, 1};
		SDL_Rect dst = {0, 0, W, oy};
		SDL_RenderCopy(mRenderer, mBackground, &src, &dst);
	}
	// a picture without a wide version: its outer columns stretched to the sides (never mirrored)
	SDL_Rect bg = {bx, oy, 800, 600};
	SDL_RenderCopy(mRenderer, mBackground, nullptr, &bg);
	if (bx > 0)
	{
		SDL_Rect srcL = {0, 0, 2, 600}, dstL = {0, oy, bx, 600};
		SDL_Rect srcR = {798, 0, 2, 600}, dstR = {bx + 800, oy, W - bx - 800, 600};
		SDL_RenderCopy(mRenderer, mBackground, &srcL, &dstL);
		SDL_RenderCopy(mRenderer, mBackground, &srcR, &dstR);
	}

	}

	auto at = [&](Vector2 p) { return Vector2(p.x, p.y + oy); };

	if (mShowShadow && v.stage <= 0)
	{
		SDL_Rect r = ballShadowRect(ballShadowPosition(v.ball));
		r.y += oy;
		SDL_RenderCopy(mRenderer, mBallShadow, nullptr, &r);
		for (int i = 0; i < v.blobs; ++i)
		{
			SDL_Rect b = blobShadowRect(blobShadowPosition(v.blobPos[i]));
			const float k = team::powerSize(v.blobPower[i]);
			if (k != 1.f)
			{
				const int cx = b.x + b.w / 2;
				b.w = int(b.w * k); b.h = int(b.h * k);
				b.x = cx - b.w / 2;
			}
			b.y += oy;
			SDL_RenderCopy(mRenderer, blobTexture(i, int(v.blobAnim[i]) % 5, v.blobColor[i], true), nullptr, &b);
		}
	}

	// the net pole above the shadows
	SDL_Rect rod = {400 - 7, 300, 14, 300};
	SDL_Rect rodDst = {bx + 400 - 7, oy + 300, 14, 300};
	if (v.stage <= 0)
		SDL_RenderCopy(mRenderer, mBackground, &rod, &rodDst);

	// dash trail: fading copies of the blob, oldest first
	for (const auto& g : v.ghosts)
	{
		if (g.blob < 0 || g.blob >= v.blobs) continue;
		SDL_Texture* t = blobTexture(g.blob, int(g.anim) % 5, v.blobColor[g.blob], false, v.blobPower[g.blob]);
		const float k = team::powerSize(v.blobPower[g.blob]) * v.blobScale[g.blob];
		SDL_Rect b = powerBlobRect(at(g.pos), k, k);
		SDL_SetTextureAlphaMod(t, (Uint8)std::max(0.f, std::min(255.f, g.alpha * 255.f)));
		SDL_RenderCopy(mRenderer, t, nullptr, &b);
		SDL_SetTextureAlphaMod(t, 255);
	}

	// --- blob powers (team/Power.h): everything below is only drawn, the game never sees it
	FxChannel& fx = mFx[v.fxChannel];
	fx.tick++;
	{
		Vector2 bv = view.ball - fx.prevBall;
		if (std::abs(bv.x) > 60 || std::abs(bv.y) > 60) bv = Vector2(0, 0);
		fx.ballVel = bv;
		fx.prevBall = view.ball;
	}
	spawnPowerFx(fx, view);
	// the hit-stop over: the hit lets go, a burst along it
	if (view.hitstop == 0 && fx.lastHitstop > 0 && view.stage <= 0)
	{
		const float lv = fx.hitSmash ? (fx.smashLevel - 1) / float(team::SMASH_ORBS - 1) : 0.f;
		if (fx.hitSmash && fx.pendingBurst > 0)
		{
			// the smash's payoff: its burst, and speed lines streaming back off the ball
			smashBurst(fx, view.ball, fx.hitDir, fx.pendingBurst);
			SpeedLines s; s.pos = view.ball;
			for (int m = 0; m < 28; ++m) { s.ang[m] = std::atan2(fx.hitDir.y, fx.hitDir.x) + 3.14159f + (std::rand() % 1000 / 1000.f - 0.5f) * 1.4f; s.len[m] = 80 + std::rand() % 140; }
			fx.lines.push_back(s);
		}
		else
		{
			Ring r; r.pos = view.ball; r.maxAge = 16; r.radius = 100; r.width = 13;
			r.col = Color(255, 230, 190); r.additive = true;
			fx.rings.push_back(r);
		}
		fx.pendingBurst = 0;
		// the game moves again: everyone has to read the ball now, so the screen is nearly still and clear (the
		// heavy shake, the flash and the push belong to the hit-stop, as in a fighting game; what is left is a
		// short tremor and a nudge along the shot, the ring and the lines behind the ball)
		fx.trauma = std::min(fx.trauma, fx.hitSmash ? 0.3f : 0.22f);
		fx.flash = std::min(fx.flash, 0.25f);
		fx.punch = std::min(fx.punch, 0.004f);
		fx.kick = fx.kick * 0.3f + fx.hitDir * (fx.hitSmash ? 3 + 3 * lv : 2.f);
	}
	// a hit-stop starts: shaking along the ball's new way; another hit than a smash, a swift hit or a heavy receive
	// (a spike, a stomp's lift): only the ball shakes
	if (view.hitstop > 0 && fx.lastHitstop == 0)
	{
		if (fx.hitTick != fx.tick)
		{
			fx.hitSmash = false;
			fx.impactBlob = -1;
		}
		const float sp = fx.ballVel.length();
		if (sp > 1)
			fx.hitDir = fx.ballVel / sp;
	}
	fx.lastHitstop = view.hitstop;
	if (v.stage > 0)
		spawnStageFx(fx, v);
	stageEvents(fx, v);   // on the court too: the finale's touchdown
	introStep(fx, v);
	auto rnd = [](float lo, float hi) { return lo + (hi - lo) * (std::rand() % 1000) / 1000.f; };
	auto lerpCol = [](const Color& a, const Color& b, float t) {
		return Color(Uint8(a.r + (b.r - a.r) * t), Uint8(a.g + (b.g - a.g) * t), Uint8(a.b + (b.b - a.b) * t));
	};

	// ground cracks where a koloss landed
	for (size_t n = 0; n < fx.cracks.size();)
	{
		Crack& c = fx.cracks[n];
		if (++c.age >= c.maxAge) { fx.cracks.erase(fx.cracks.begin() + n); continue; }
		const float a = std::min(1.f, (c.maxAge - c.age) / 40.f);
		if (n % 6 == 0)
			drawShock(at(c.p[0]), 45, 45, true, Color(60, 35, 10), 0.45f * a, false);   // the dent under the feet
		for (int k = 0; k < 5; ++k)
		{
			drawThickLine(at(c.p[k]), at(c.p[k + 1]), 5.f - k * 0.7f, Color(55, 32, 10), 0.85f * a, false);
			drawThickLine(at(c.p[k]) + Vector2(0, 2), at(c.p[k + 1]) + Vector2(0, 2), 2.f, Color(255, 235, 190), 0.35f * a, false);
		}
		++n;
	}

	// the smash trail: a ribbon of fire behind the ball, embers flying off it
	if (fx.trailFrames > 0)
	{
		fx.trailFrames--;
		fx.ballTrail.push_back(v.ball);
		if (fx.ballTrail.size() > 16) fx.ballTrail.erase(fx.ballTrail.begin());
		const float fade = std::min(1.f, fx.trailFrames / 25.f);
		// wider and hotter with the smash's orbs; with all three, lightning crackles round the ball
		const float lv = (fx.smashLevel - 1) / float(team::SMASH_ORBS - 1), wide = 1 + 0.4f * lv;
		drawRibbon(fx.ballTrail, oy, 50 * wide, Color(200, 40, 0), 0.7f * fade, false);
		drawRibbon(fx.ballTrail, oy, 34 * wide, Color(255, 140, 20), 0.9f * fade, true);
		drawRibbon(fx.ballTrail, oy, 14 * wide, Color(255, 250, 210), fade, true);
		if (fx.smashLevel >= team::SMASH_ORBS && fade > 0.3f && fx.tick % 2 == 0)
		{
			const float ea = rnd(0, 6.283f), er = rnd(40, 80);
			drawBolt(at(v.ball), at(v.ball + Vector2(std::cos(ea) * er, std::sin(ea) * er)), Color(220, 240, 255), 1);
		}
		for (int e = 0; e < 3 + 3 * lv && fade > 0.3f; ++e)
		{
			Particle q;
			q.kind = P_STREAK;
			q.pos = v.ball + Vector2(rnd(-12, 12), rnd(-12, 12));
			q.vel = fx.ballVel * -0.25f + Vector2(rnd(-2.5f, 2.5f), rnd(-3.f, 1.f));
			q.maxLife = rnd(12, 24); q.size = rnd(5, 9); q.gravity = -0.08f;
			q.col = Color(255, 240, 150); q.col2 = Color(255, 60, 0); q.additive = true;
			fx.parts.push_back(q);
		}
	}
	else
		fx.ballTrail.clear();

	// afterimages (the air jump of a springer): glowing copies left behind
	for (size_t n = 0; n < fx.after.size();)
	{
		Afterimage& g = fx.after[n];
		if (++g.age >= g.maxAge || g.blob >= v.blobs) { fx.after.erase(fx.after.begin() + n); continue; }
		SDL_Texture* t = blobTexture(g.blob, int(g.anim) % 5, v.blobColor[g.blob], false, v.blobPower[g.blob]);
		drawBlobCopy(t, powerBlobRect(at(g.pos), g.sx, g.sy), g.col, 0.55f * (1 - g.age / g.maxAge));
		++n;
	}

	// a heavy ball (KOLOSS hit): a dark aura, a dark trail, smoke behind it
	bool heavyBall = false;
	for (int i = 0; i < v.blobs && i < 4; ++i)
		heavyBall = heavyBall || v.blobPowerState[i].heavy;
	if (heavyBall)
	{
		fx.heavyTrail.push_back(v.ball);
		if (fx.heavyTrail.size() > 12) fx.heavyTrail.erase(fx.heavyTrail.begin());
		drawRibbon(fx.heavyTrail, oy, 70, Color(35, 20, 30), 0.85f, false);
		drawRibbon(fx.heavyTrail, oy, 26, Color(255, 110, 30), 0.7f, true);
		drawGlow(at(v.ball), 170, Color(25, 10, 20), 0.8f, false);
		drawGlow(at(v.ball), 100, Color(255, 90, 20), 0.35f, true);
		if (fx.tick % 2 == 0)
		{
			Particle q; q.kind = P_SMOKE;
			q.pos = v.ball + Vector2(rnd(-10, 10), rnd(-10, 10));
			q.vel = fx.ballVel * -0.15f + Vector2(rnd(-0.5f, 0.5f), rnd(-1.f, -0.2f));
			q.maxLife = rnd(18, 28); q.size = rnd(26, 38); q.grow = 0.9f;
			q.col = Color(70, 50, 60); q.col2 = Color(160, 150, 150);
			fx.parts.push_back(q);
		}
	}
	else
		fx.heavyTrail.clear();

	SDL_Rect ball = ballRect(at(v.ball));
	SDL_Texture* ballTex = mBall[int(v.ballRot / M_PI / 2 * 16) % 16];
	if (fx.trailFrames > 0)
	{
		const float fade = std::min(1.f, fx.trailFrames / 25.f);
		const float big = 1 + 0.35f * (fx.smashLevel - 1) / float(team::SMASH_ORBS - 1);
		drawGlow(at(v.ball), 150 * big, Color(255, 120, 0), 0.6f * fade, false);
		drawGlow(at(v.ball), 110 * big, Color(255, 220, 120), 0.9f * fade, true);
	}
	if (heavyBall)
		SDL_SetTextureColorMod(ballTex, 150, 115, 100);   // heavy: a ball like stone
	SDL_RenderCopy(mRenderer, ballTex, nullptr, &ball);
	SDL_SetTextureColorMod(ballTex, 255, 255, 255);
	if (fx.trailFrames > 0)
		drawBlobCopy(ballTex, ball, Color(255, 150, 40), 0.7f * std::min(1.f, fx.trailFrames / 25.f));

	for (int i = 0; i < v.blobs; ++i)
	{
		const int p = v.blobPower[i];
		const team::PowerState& ps = v.blobPowerState[i];
		Vector2 pos = at(v.blobPos[i]);
		const float k = team::powerSize(p) * v.blobScale[i];
		const Vector2 mid(pos.x, pos.y + 45 - 44.5f * k);   // middle of the drawn blob
		const bool inAir = v.blobPos[i].y < GROUND_PLANE_HEIGHT - 4;
		float sx = k, sy = k;
		if (p == team::POWER_SPRINGER)
		{
			// a springy shape: a little stretched, more while rising fast, squashed by an air jump
			sx = 0.95f; sy = 1.06f;
			if (v.blobVel[i].y < -7) { sx = 0.88f; sy = 1.16f; }
			if (ps.fx == team::FX_AIRJUMP && ps.fxAge < 5) { sx = 1.18f; sy = 0.86f; }
		}
		if (p == team::POWER_KOLOSS && (ps.fx == team::FX_LAND || ps.fx == team::FX_STOMP) && ps.fxAge < 6)
		{
			// the koloss lands: squashed flat for a moment, more by a stomp
			const float s = (6 - ps.fxAge) / 6.f * (ps.fx == team::FX_STOMP ? 1.f : 0.5f);
			sx = k * (1 + 0.2f * s); sy = k * (1 - 0.18f * s);
		}
		if (p == team::POWER_KOLOSS && ps.stomping)
		{
			// diving down: stretched, speed lines above it
			sx = k * 0.88f; sy = k * 1.14f;
			for (int n = 0; n < 7; ++n)
			{
				const float ox = (n - 3.f) * 13 * k;
				const float len = 120 + 50 * std::sin(fx.tick * 0.9f + n * 1.7f);
				const float top = pos.y - 20 * k - std::abs(n - 3.f) * 10;
				drawStreak(Vector2(pos.x + ox, top), Vector2(0, 1), len, 9, Color(255, 245, 220), 0.85f, true);
			}
			drawGlow(Vector2(pos.x, pos.y - 10), 150 * k, Color(255, 200, 140), 0.35f, true);
			drawGlow(Vector2(pos.x, pos.y + 40), 140, Color(60, 30, 10), 0.35f, false);
		}
		// its character's entrance: each power moves in its own way
		const int ia = i < 4 ? fx.introAge[i] : -1;
		const int ip = i < 4 ? fx.introPower[i] : 0;
		if (ia >= 0)
		{
			float lift = 0;
			const float a = (float)ia;
			switch (ip)
			{
				case team::POWER_SPRINGER:      // crouches, shoots up on a jet of air, springs back
					if (a < 14) { const float f = a / 14; sy *= 1 - 0.35f * f; sx *= 1 + 0.25f * f; }
					else if (a < 34) { const float q = (a - 14) / 20; lift = 70 * std::sin(3.14159f * q); sy *= 1.3f - 0.3f * q; sx *= 0.8f + 0.2f * q; }
					else { const float w = a - 34, sq = 1 - 0.28f * std::exp(-w / 6) * std::cos(w * 0.6f); sy *= sq; sx /= std::sqrt(sq); }
					break;
				case team::POWER_KOLOSS:        // rises and swells, slams down, the floor gives
					if (a < 18) { const float f = a / 18, s = 1 + 0.25f * f; lift = 40 * std::sin(f * 1.5708f); sx *= s; sy *= s; }
					else if (a < 24) { const float f = (a - 18) / 6; lift = 40 * (1 - f); sx *= 1.25f * (1 - 0.08f * f); sy *= 1.25f * (1 + 0.1f * f); }
					else
					{
						const float w = a - 24, s = 1 + 0.25f * std::exp(-w / 6), sq = 1 - 0.3f * std::exp(-w / 7) * std::cos(w * 0.5f);
						sx *= s / std::sqrt(sq); sy *= s * sq;
					}
					break;
				case team::POWER_BLITZ:         // struck by lightning: trembling with it
				{
					const float s = 1 + 0.08f * std::sin(a * 1.3f) * std::exp(-a / 20);
					sy *= s; sx /= s;
					break;
				}
				default:                        // pops in
				{
					const float s = a < 8 ? 0.5f + 0.7f * a / 8 : 1 + 0.2f * std::exp(-(a - 8) / 7) * std::cos((a - 8) * 0.55f);
					sx *= s; sy *= s;
				}
			}
			pos.y -= lift;
			// what goes with it, behind the blob
			const Vector2 m(pos.x, pos.y + 45 - 44.5f * k);
			if (ip == team::POWER_NONE && a < 30)
				drawGlow(m, 170 * k, Color(255, 250, 220), 0.7f * (1 - a / 30), true);
			if (ip == team::POWER_SPRINGER && a >= 14 && a < 32)
			{
				const float q = (a - 14) / 18;
				drawStreak(Vector2(pos.x, pos.y + 48), Vector2(0, 1), 90 * (1 - q), 26 * k, Color(120, 230, 255), 0.8f * (1 - q), true);
				drawGlow(Vector2(pos.x, pos.y + 52), 110 * k, Color(0, 150, 255), 0.6f * (1 - q), true);
			}
			if (ip == team::POWER_KOLOSS && a >= 16 && a < 24)
				for (int n = 0; n < 7; ++n)
					drawStreak(Vector2(pos.x + (n - 3.f) * 13 * k, pos.y - 30 * k - std::abs(n - 3.f) * 8), Vector2(0, 1), 110, 8,
						Color(255, 240, 220), 0.7f, true);
			if (ip == team::POWER_BLITZ && a < 34)
				drawGlow(m, 180 * k, Color(255, 230, 120), 0.5f * (1 - a / 34), true);
			if (ip == team::POWER_BLITZ && a >= 25 && a < 45)
			{
				// the pop: the charge let go in a burst of light
				const float q = (a - 25) / 20;
				drawGlow(m, (220 + 160 * q) * k, Color(130, 190, 255), 0.95f * (1 - q) * (1 - q), true);
				drawGlow(m, 120 * k, Color(255, 255, 255), 0.9f * std::max(0.f, 1 - q * 3), true);
			}
		}
		SDL_Texture* tex = blobTexture(i, int(v.blobAnim[i]) % 5, v.blobColor[i], false, p);
		// BLITZ: the electricity inside it, drawn over the body the same way
		const bool fullOrbs = p == team::POWER_BLITZ && team::powerGlow(ps, p) > 0 && ps.orbs >= team::SMASH_ORBS;
		SDL_Texture* inside = p == team::POWER_BLITZ ? blitzInside(i, int(v.blobAnim[i]) % 5, fx.tick, fullOrbs) : nullptr;
		if (inside)
		{
			// lit through the blob: its light half in the blob's own colour
			const Color& bc = v.blobColor[i];
			SDL_SetTextureColorMod(inside, (Uint8)(128 + bc.r / 2), (Uint8)(128 + bc.g / 2), (Uint8)(128 + bc.b / 2));
		}
		const float squash = v.blobSquash[i];
		if (squash != 1.f)
		{
			sx /= std::sqrt(squash);
			sy *= squash;
		}
		const SDL_Rect b = powerBlobRect(pos, sx, sy);
		const int glowLevel = team::powerGlow(ps, p);
		const float pulse = 0.5f + 0.5f * std::sin(fx.tick * 0.2f + i);

		// under the blob
		if (p == team::POWER_KOLOSS)
			drawGlow(Vector2(pos.x, pos.y + 40), 170, Color(0, 0, 0), 0.3f, false);
		const float hover = team::powerHover(ps, p, v.blobVel[i].y, inAir);
		if (hover > 0)
		{
			// hovering: a cushion of air under the feet, its ripples spreading flat, gusts blown down and out;
			// it thins out as the hover runs out
			const Vector2 feet(pos.x, pos.y + 46);
			const float a = 0.35f + 0.65f * hover;
			drawGlow(Vector2(feet.x, feet.y + 8), 120 + 16 * pulse, Color(90, 200, 255), 0.35f * a, false);
			drawGlow(feet, 70 + 10 * pulse, Color(200, 245, 255), 0.6f * a, true);
			if (fx.tick % 7 == 0)
			{
				Ring r; r.pos = Vector2(v.blobPos[i].x, v.blobPos[i].y + 50); r.maxAge = 18; r.radius = 75 + 25 * hover;
				r.width = 10; r.col = Color(170, 235, 255); r.flat = true; r.additive = true;
				fx.rings.push_back(r);
			}
			if (fx.tick % 2 == 0)
				for (int side = -1; side <= 1; side += 2)
				{
					Particle q; q.kind = P_STREAK;
					q.pos = Vector2(v.blobPos[i].x + side * rnd(6, 22), v.blobPos[i].y + 48);
					q.vel = Vector2(side * rnd(1.5f, 3.5f), rnd(1.5f, 3.f));
					q.maxLife = rnd(10, 16); q.size = rnd(3, 6);
					q.col = Color(235, 250, 255); q.col2 = Color(80, 170, 255); q.additive = true;
					fx.parts.push_back(q);
				}
		}
		if (p == team::POWER_SPRINGER && ps.airJump && inAir)
		{
			// the air jump is ready: a jet of light under the feet
			drawGlow(Vector2(pos.x, pos.y + 50), 90 + 14 * pulse, Color(0, 150, 255), 0.55f, false);
			drawGlow(Vector2(pos.x, pos.y + 48), 55, Color(160, 240, 255), 0.8f, true);
			drawStreak(Vector2(pos.x, pos.y + 44), Vector2(0, 1), 34 + 10 * pulse, 16, Color(120, 230, 255), 0.7f, true);
			if (fx.tick % 2 == 0)
			{
				Particle q; q.kind = P_STREAK;
				q.pos = Vector2(v.blobPos[i].x + rnd(-14, 14), v.blobPos[i].y + 46);
				q.vel = Vector2(rnd(-0.8f, 0.8f), rnd(2.5f, 5.f));
				q.maxLife = rnd(8, 14); q.size = rnd(4, 7);
				q.col = Color(220, 250, 255); q.col2 = Color(0, 120, 255); q.additive = true;
				fx.parts.push_back(q);
			}
		}
		if (glowLevel == 1)
		{
			// charged: a soft golden aura, an outline of light
			drawGlow(mid, 160 * k + 20 * pulse, Color(255, 140, 0), 0.4f + 0.2f * pulse, false);
			SDL_Rect o = b; const int g = 5;
			o.x -= g; o.y -= g; o.w += 2 * g; o.h += 2 * g;
			drawBlobCopy(tex, o, Color(255, 190, 40), 0.55f + 0.3f * pulse, v.blobTilt[i], Vector2(pos.x, pos.y + 45));
		}
		else if (glowLevel == 2)
		{
			// armed: blazing, a thick outline of fire, light on the ground
			drawGlow(Vector2(pos.x, pos.y + 44), 200, Color(255, 160, 0), 0.6f, true);
			drawGlow(mid, 260 * k + 40 * pulse, Color(255, 100, 0), 0.75f, false);
			drawGlow(mid, 180 * k, Color(255, 220, 80), 0.9f, true);
			SDL_Rect o = b; const int g = 9 + int(4 * pulse);
			o.x -= g; o.y -= g; o.w += 2 * g; o.h += 2 * g;
			drawBlobCopy(tex, o, Color(255, 200, 60), 1.f, v.blobTilt[i], Vector2(pos.x, pos.y + 45));
			drawBlobCopy(tex, o, Color(255, 120, 0), 0.8f, v.blobTilt[i], Vector2(pos.x, pos.y + 45));
		}

		if (v.stage > 0 && v.blobCharge[i] > 0)
		{
			// charging up: an aura in the blob's colour that grows and throbs
			const float c = v.blobCharge[i];
			const float throb = 0.75f + 0.25f * std::sin(fx.tick * (0.25f + 0.35f * c));
			drawGlow(mid, (120 + 140 * c) * k * throb, v.blobColor[i], 0.35f + 0.55f * c, true);
			drawGlow(mid, (70 + 60 * c) * k, Color(255, 255, 255), 0.25f * c, true);
		}
		if (squash != 1.f || v.stage > 0)
		{
			// between pixels, filtered: a breath of a few pixels moves smoothly instead of in steps; leaning
			// around the feet
			const float w = 75 * sx, h = 89 * sy;
			const SDL_FRect f = {pos.x - w / 2, pos.y + 45 - h, w, h};
			const SDL_FPoint feet = {w / 2, h};
			const float rev = v.blobReveal[i];
			SDL_SetTextureScaleMode(tex, SDL_ScaleModeLinear);
			if (rev >= 1 && v.blobChest[i] != 0)
			{
				// breathing in the chest: drawn in strips, each wider the higher it is (nothing at the feet), the
				// top raised; leaning around the feet as above
				const float chest = v.blobChest[i];
				const float rad = v.blobTilt[i] * 3.14159f / 180;
				const float cs = std::cos(rad), sn = std::sin(rad);
				const Vector2 foot(pos.x, pos.y + 45);
				const int ROWS = 12;
				std::vector<SDL_Vertex> mv;
				std::vector<int> mi;
				for (int r = 0; r <= ROWS; ++r)
				{
					const float fr = (float)r / ROWS;          // 0 top .. 1 feet
					const float up = 1 - fr;
					const float swell = chest * std::pow(up, 1.4f) * (0.6f + 0.4f * std::sin(3.14159f * std::min(1.f, up * 1.3f)));
					const float halfW = w / 2 * (1 + swell);
					for (int side = 0; side < 2; ++side)
					{
						const float x = side ? halfW : -halfW;
						const float ry = -h + h * fr - h * chest * 0.35f * up * up;   // from the feet; the top rises
						SDL_Vertex q;
						q.position = {foot.x + x * cs - ry * sn, foot.y + x * sn + ry * cs};
						q.color = {255, 255, 255, 255};
						q.tex_coord = {(float)side, fr};
						mv.push_back(q);
					}
					if (r > 0)
					{
						const int a0 = (r - 1) * 2;
						mi.insert(mi.end(), {a0, a0 + 1, a0 + 2, a0 + 1, a0 + 3, a0 + 2});
					}
				}
				SDL_RenderGeometry(mRenderer, tex, mv.data(), (int)mv.size(), mi.data(), (int)mi.size());
				if (inside)
					SDL_RenderGeometry(mRenderer, inside, mv.data(), (int)mv.size(), mi.data(), (int)mi.size());
			}
			else if (rev >= 1)
			{
				SDL_RenderCopyExF(mRenderer, tex, nullptr, &f, v.blobTilt[i], &feet, SDL_FLIP_NONE);
				if (inside)
					SDL_RenderCopyExF(mRenderer, inside, nullptr, &f, v.blobTilt[i], &feet, SDL_FLIP_NONE);
			}
			else
			{
				// booting up: a flickering see-through outline, then a scan line fills it from the top
				const float flicker = (std::rand() % 100 < 70 ? 0.35f : 0.08f) * (rev > 0 ? 0.7f : 1.f);
				SDL_SetTextureAlphaMod(tex, (Uint8)(flicker * 255));
				SDL_SetTextureColorMod(tex, 140, 230, 255);
				SDL_RenderCopyExF(mRenderer, tex, nullptr, &f, v.blobTilt[i], &feet, SDL_FLIP_NONE);
				SDL_SetTextureAlphaMod(tex, 255);
				SDL_SetTextureColorMod(tex, 255, 255, 255);
				if (rev > 0)
				{
					const float scan = f.y + h * rev;
					SDL_Rect clip = {(int)f.x - 4, (int)f.y - 4, (int)w + 8, (int)(scan - f.y) + 4};
					SDL_RenderSetClipRect(mRenderer, &clip);
					SDL_RenderCopyExF(mRenderer, tex, nullptr, &f, v.blobTilt[i], &feet, SDL_FLIP_NONE);
					SDL_RenderSetClipRect(mRenderer, nullptr);
					drawThickLine(Vector2(f.x - 10, scan), Vector2(f.x + w + 10, scan), 7, Color(60, 200, 255), 0.6f, true);
					drawThickLine(Vector2(f.x - 6, scan), Vector2(f.x + w + 6, scan), 2.5f, Color(220, 250, 255), 1.f, true);
				}
			}
			SDL_SetTextureScaleMode(tex, SDL_ScaleModeNearest);
		}
		else
		{
			SDL_RenderCopy(mRenderer, tex, nullptr, &b);
			if (inside)
				SDL_RenderCopy(mRenderer, inside, nullptr, &b);
		}
		if (ia >= 0 && ip == team::POWER_BLITZ && ia < 32 && ia % 4 < 2)
		{
			// lightning from the sky onto its head
			const Vector2 top(pos.x + rnd(-8, 8), pos.y + 45 - 85 * k);
			drawBolt(Vector2(pos.x + rnd(-60, 60), 0), top, Color(255, 245, 170), 2);
			drawGlow(top, 70 * k, Color(255, 255, 220), 0.9f, true);
		}
		if (fx.stageFlash[i] > 0.02f)
		{
			drawBlobCopy(tex, b, fx.stageFlashCol[i], fx.stageFlash[i], v.blobTilt[i], Vector2(pos.x, pos.y + 45));
			drawBlobCopy(tex, b, Color(255, 255, 255), fx.stageFlash[i] * 0.6f, v.blobTilt[i], Vector2(pos.x, pos.y + 45));
			fx.stageFlash[i] *= 0.9f;
		}
		else
			fx.stageFlash[i] = 0;
		if (fx.armFlash[i] > 0)
		{
			drawBlobCopy(tex, b, Color(255, 255, 255), fx.armFlash[i] / 5.f, v.blobTilt[i], Vector2(pos.x, pos.y + 45));
			fx.armFlash[i]--;
		}

		// over the blob
		// BLITZ: its orbs, one for each step of the smash's speed (1 when it is back, up to 3 by its touches)
		const int orbs = p == team::POWER_BLITZ && glowLevel >= 1 ? std::max(1, std::min(team::SMASH_ORBS, (int)ps.orbs)) : 0;
		if (orbs > fx.orbsShown[i])
			fx.orbPop[i] = 0;   // a new one: its entrance below
		fx.orbsShown[i] = orbs;
		fx.orbSpread[i] += (orbs - fx.orbSpread[i]) * 0.18f;
		if (orbs == 0)
			fx.orbSpread[i] = 0;
		if (orbs > 0)
		{
			// electric orbs circling the blob, faster when armed; a new one splits off the one before it (the
			// first from the blob) and glides to its place as they spread out evenly
			const float speed = glowLevel == 2 ? 0.32f : 0.14f;
			const float rad = (glowLevel == 2 ? 58 : 50) * k;
			const float spread = std::max(1.f, fx.orbSpread[i]);
			const int pop = fx.orbPop[i];
			for (int n = 0; n < orbs; ++n)
			{
				const bool newest = n == orbs - 1 && pop < 20;
				const float a = fx.tick * speed + n * 6.2831853f / spread + i;
				// the first one comes out of the blob: from the middle to its circle
				const float r = newest && orbs == 1 ? rad * std::min(1.f, pop / 10.f) : rad;
				const Vector2 c(mid.x + std::cos(a) * r, mid.y + std::sin(a) * r * 0.8f);
				const Vector2 tang(-std::sin(a), std::cos(a) * 0.8f);
				// its entrance: struck in by lightning, white hot, settling to its size
				const float grow = newest ? 1 + 0.9f * (1 - pop / 20.f) * (1 - pop / 20.f) : 1.f;
				drawStreak(c, tang, 26 * grow, 7 * grow, Color(255, 230, 120), 0.9f, true);
				drawGlow(c, 22 * grow, Color(255, 255, 220), 1.f, true);
				if (newest)
				{
					// the bolt that brings it: from the blob into the orb, flickering (on, off, on, forked), a
					// second fork at once for the third orb
					if (pop < 9 && pop != 3 && pop != 6)
					{
						drawBolt(mid, c, Color(255, 255, 235), pop < 3 ? 3 : 2);
						if (orbs >= 3 && pop < 5)
							drawBolt(mid, c, Color(255, 240, 170), 2);
					}
					// the charge crackling out of it: short arcs, fewer as it settles
					const int arcs = pop < 4 ? (orbs >= 3 ? 4 : 3) : pop < 12 && pop % 2 == 0 ? 1 : 0;
					for (int s = 0; s < arcs; ++s)
					{
						const float sa = rnd(0, 6.283f), len = rnd(18, pop < 4 ? 46 : 28) * k;
						drawBolt(c, Vector2(c.x + std::cos(sa) * len, c.y + std::sin(sa) * len), Color(255, 245, 190), 1);
					}
					// a hard white flash, out in a few frames (no bloom)
					if (pop < 4)
						drawGlow(c, (40 - pop * 6) * k, Color(255, 255, 240), 1.f - pop * 0.22f, true);
					if (pop == 0)
					{
						// a few fast sparks: thin, white, gone at once
						for (int s = 0; s < 6; ++s)
						{
							Particle q; q.kind = P_STREAK;
							const float sa = rnd(0, 6.283f), sp = rnd(5, 9);
							q.pos = c;
							q.vel = Vector2(std::cos(sa) * sp, std::sin(sa) * sp);
							q.maxLife = rnd(4, 7); q.size = rnd(2, 3); q.drag = 0.7f;
							q.col = Color(255, 255, 240); q.col2 = Color(255, 230, 130); q.additive = true;
							fx.parts.push_back(q);
						}
						fx.armFlash[i] = std::max(fx.armFlash[i], 3);
					}
				}
			}
			if (fx.orbPop[i] < 99)
				fx.orbPop[i]++;
		}
		if (glowLevel == 2)
		{
			// lightning arcs from the blob outwards, with branches
			for (int n = 0; n < 3; ++n)
			{
				const float a = rnd(0, 6.283f);
				const float r0 = 30 * k, r1 = rnd(75, 110) * k;
				drawBolt(Vector2(mid.x + std::cos(a) * r0, mid.y + std::sin(a) * r0),
					Vector2(mid.x + std::cos(a) * r1, mid.y + std::sin(a) * r1), Color(255, 250, 190), 2);
			}
			if (fx.tick % 2 == 0)
			{
				Particle q; q.kind = P_STREAK;
				q.pos = v.blobPos[i] + Vector2(rnd(-30, 30), rnd(-20, 30));
				q.vel = Vector2(rnd(-1, 1), rnd(-5, -2));
				q.maxLife = rnd(10, 18); q.size = rnd(4, 7);
				q.col = Color(255, 250, 200); q.col2 = Color(255, 80, 0); q.additive = true;
				fx.parts.push_back(q);
			}
		}
		else if (glowLevel == 1 && fx.tick % 17 == (unsigned)(i * 5) % 17)
		{
			const float a = rnd(0, 6.283f);
			drawBolt(Vector2(mid.x + std::cos(a) * 34, mid.y + std::sin(a) * 34),
				Vector2(mid.x + std::cos(a) * 70, mid.y + std::sin(a) * 70), Color(255, 235, 140), 1);
		}
		if (p == team::POWER_KOLOSS && !inAir && std::abs(v.blobVel[i].x) > 2 && fx.tick % 9 == (unsigned)i)
		{
			// heavy steps raise a little dust
			Particle q; q.kind = P_SMOKE;
			q.pos = Vector2(v.blobPos[i].x - (v.blobVel[i].x > 0 ? 25 : -25), v.blobPos[i].y + 42);
			q.vel = Vector2(-v.blobVel[i].x * 0.2f, rnd(-1.2f, -0.4f));
			q.maxLife = rnd(18, 26); q.size = rnd(18, 26); q.grow = 0.7f;
			q.col = Color(235, 215, 170); q.col2 = Color(235, 215, 170);
			fx.parts.push_back(q);
		}
	}

	// particles (slower in slow motion)
	const float ts = v.hitstop > 0 ? 0.f : std::max(0.f, v.timeScale);   // all holds still in a hit-stop
	for (size_t n = 0; n < fx.parts.size();)
	{
		Particle& q = fx.parts[n];
		q.life += ts;
		if (q.life >= q.maxLife)
		{
			fx.parts.erase(fx.parts.begin() + n);
			continue;
		}
		q.pos = q.pos + q.vel * ts;
		q.vel.y += q.gravity * ts;
		q.vel = q.vel * std::pow(q.drag, ts);
		q.size += q.grow * ts;
		if (q.kind == P_CHUNK && q.pos.y > q.floor)
		{
			q.pos.y = q.floor;
			q.vel.y = -q.vel.y * 0.4f;
			q.vel.x *= 0.6f;
		}
		const float t = q.life / q.maxLife;
		const Color c = lerpCol(q.col, q.col2, t);
		switch (q.kind)
		{
			case P_STREAK:
			{
				const float sp = q.vel.length();
				const Vector2 dir = sp > 0.01f ? q.vel / sp : Vector2(0, 1);
				drawStreak(at(q.pos), dir, q.size * 1.5f + sp * 3.f, q.size * (1 - t * 0.5f), c, 1 - t * t, q.additive);
				break;
			}
			case P_CHUNK:
			{
				const float a = std::min(1.f, (1 - t) * 3);
				SDL_SetRenderDrawBlendMode(mRenderer, SDL_BLENDMODE_BLEND);
				const Vector2 w = at(q.pos);
				SDL_SetRenderDrawColor(mRenderer, c.r, c.g, c.b, Uint8(a * 255));
				SDL_Rect r = {int(w.x - q.size / 2), int(w.y - q.size / 2), int(q.size), int(q.size)};
				SDL_RenderFillRect(mRenderer, &r);
				break;
			}
			case P_SMOKE:
				drawGlow(at(q.pos), q.size, c, (1 - t) * 0.75f, false);
				break;
			default:
				drawGlow(at(q.pos), q.size, c, q.additive ? 1 - t : (1 - t) * 0.8f, q.additive);
		}
		++n;
	}
	// shock waves
	for (size_t n = 0; n < fx.rings.size();)
	{
		Ring& r = fx.rings[n];
		if ((r.age += ts) >= r.maxAge) { fx.rings.erase(fx.rings.begin() + n); continue; }
		const float t = r.age / r.maxAge;
		const float ease = 1 - (1 - t) * (1 - t) * (1 - t);
		drawShock(at(r.pos), r.radius * (0.15f + 0.85f * ease), r.width * (1 - t * 0.6f), r.flat, r.col, 1 - t, r.additive);
		++n;
	}

	// the impact frame of a smash: the court goes dark for a moment, the smasher and the ball glow
	// in a smash's hit-stop it goes by the game's frames (whatever the screen's rate): first the impact frame in
	// negative (white, the smasher and the ball black in a jagged hit spark: one frame, two with more orbs), then the
	// court dark while the charge gathers, to the release
	const bool frozenSmash = view.hitstop > 0 && fx.hitSmash && v.stage <= 0;
	if (frozenSmash)
		fx.impact = std::max(fx.impact, 1);
	const int elapsed = fx.hitTotal - view.hitstop;
	const bool negative = frozenSmash && elapsed < (fx.smashLevel >= 2 ? 2 : 1);
	const bool impactNow = fx.impact > 0;
	if (negative)
	{
		SDL_SetRenderDrawBlendMode(mRenderer, SDL_BLENDMODE_BLEND);
		SDL_SetRenderDrawColor(mRenderer, 255, 250, 238, 255);
		SDL_RenderFillRect(mRenderer, nullptr);
		const Vector2 b = at(v.ball);
		// the hit spark: long black spikes from the ball, the longest along the shot
		const float base = std::atan2(fx.hitDir.y, fx.hitDir.x);
		for (int n = 0; n < 9 + 3 * fx.smashLevel; ++n)
		{
			const float a = n < 3 ? base + rnd(-0.25f, 0.25f) : rnd(0, 6.283f);
			const float len = (n < 3 ? rnd(220, 320) : rnd(70, 190)) * (0.8f + 0.2f * fx.smashLevel);
			const Vector2 d(std::cos(a), std::sin(a));
			drawStreak(b + d * len, d, len, rnd(7, 13) + 2 * fx.smashLevel, Color(0, 0, 0), 1.f, false);
		}
		const int i = fx.impactBlob;
		if (i >= 0 && i < v.blobs)
		{
			SDL_Texture* t = blobTexture(i, int(v.blobAnim[i]) % 5, v.blobColor[i], false);
			const float k = team::powerSize(v.blobPower[i]);
			const SDL_Rect r = powerBlobRect(at(v.blobPos[i]), k, k);
			SDL_SetTextureColorMod(t, 0, 0, 0);
			SDL_RenderCopy(mRenderer, t, nullptr, &r);
			SDL_SetTextureColorMod(t, 255, 255, 255);
		}
		SDL_SetTextureColorMod(ballTex, 0, 0, 0);
		const SDL_Rect big = {ball.x - ball.w / 4, ball.y - ball.h / 4, ball.w * 3 / 2, ball.h * 3 / 2};
		SDL_RenderCopy(mRenderer, ballTex, nullptr, &big);
		SDL_SetTextureColorMod(ballTex, 255, 255, 255);
	}
	else if (fx.impact > 0)
	{
		SDL_SetRenderDrawBlendMode(mRenderer, SDL_BLENDMODE_BLEND);
		SDL_SetRenderDrawColor(mRenderer, 20, 6, 30, frozenSmash || fx.impact >= 3 ? 225 : 170);
		SDL_RenderFillRect(mRenderer, nullptr);
		const int i = fx.impactBlob;
		if (i >= 0 && i < v.blobs)
		{
			SDL_Texture* t = blobTexture(i, int(v.blobAnim[i]) % 5, v.blobColor[i], false);
			const float k = team::powerSize(v.blobPower[i]);
			const SDL_Rect r = powerBlobRect(at(v.blobPos[i]), k, k);
			SDL_RenderCopy(mRenderer, t, nullptr, &r);
			drawBlobCopy(t, r, Color(255, 200, 80), 1.f);
			drawBlobCopy(t, r, Color(255, 255, 255), 0.8f);
		}
		drawGlow(at(v.ball), 200, Color(255, 150, 30), 1.f, true);
		SDL_RenderCopy(mRenderer, ballTex, nullptr, &ball);
		drawBlobCopy(ballTex, ball, Color(255, 255, 255), 1.f);
		drawBlobCopy(ballTex, ball, Color(255, 255, 255), 1.f);
		if (!frozenSmash)
			fx.impact--;
	}
	if (!frozenSmash && fx.hitSmash && fx.hitTotal > 0)
		fx.impact = 0;   // the hit-stop over: the court lit again at once
	// a blitz smash's hit-stop: the charge crackles round the ball, more with more orbs; with all three
	// lightning strikes it from the sky
	if (frozenSmash && !negative)
	{
		// the charge gathering: sparks drawn in from all round, the bolts more and more, the glow growing
		const int level = std::max(1, std::min(team::SMASH_ORBS, fx.smashLevel));
		const Vector2 b = at(v.ball);
		const float g = fx.hitTotal > 0 ? std::min(1.f, elapsed / float(fx.hitTotal)) : 1.f;
		for (int n = 0; n < 6 + 6 * level; ++n)
		{
			const float a = rnd(0, 6.283f), r = (60 + rnd(0, 200) * (1 - g)) * (0.8f + 0.2f * level);
			const Vector2 d(std::cos(a), std::sin(a));
			drawStreak(b + d * (r - rnd(20, 50)), d * -1.f, rnd(20, 50), rnd(2, 4), Color(255, 245, 200), 0.9f, true);
		}
		for (int n = 0; n < level + 1 + int(g * 2 * level); ++n)
		{
			const float a = rnd(0, 6.283f), r = rnd(55, 110 + 40 * level);
			drawBolt(b, b + Vector2(std::cos(a) * r, std::sin(a) * r * 0.8f), Color(200, 230, 255), level >= 2 ? 2 : 1);
		}
		drawGlow(b, (90 + 40 * level) * (0.6f + 0.6f * g), Color(140, 200, 255), 0.5f + 0.15f * level, true);
		if (level >= team::SMASH_ORBS)
		{
			drawBolt(Vector2(b.x + rnd(-120, 120), 0), b, Color(255, 250, 220), 3);
			drawGlow(b, 220, Color(255, 255, 255), 0.5f, true);
		}
	}
	// speed lines flying out of the smash
	for (size_t n = 0; n < fx.lines.size();)
	{
		SpeedLines& s = fx.lines[n];
		if ((s.age += ts) >= s.maxAge) { fx.lines.erase(fx.lines.begin() + n); continue; }
		const float t = s.age / s.maxAge;
		for (int m = 0; m < 28; ++m)
		{
			const Vector2 dir(std::cos(s.ang[m]), std::sin(s.ang[m]));
			const float r0 = 50 + t * 260, len = s.len[m] * (1 - t * 0.5f);
			drawStreak(at(s.pos) + dir * (r0 + len), dir, len, 5 * (1 - t), Color(255, 250, 220), 1 - t, true);
		}
		++n;
	}

	if (v.stage > 0)
		drawStageFront(fx, v, W, H, oy);

	SDL_SetRenderTarget(mRenderer, screenTarget);
	SDL_Rect full = {0, 0, 800, 600};
	const SDL_Rect d0 = dest ? *dest : full;
	SDL_Rect d = d0;
	// shaking (trauma: smooth, strong for a smash, gentle for a landing), the push of a hit and a zoom punch;
	// the court is zoomed in as far as it moves, so its edges never show
	const float scale = d.w / 800.f;
	float ox = fx.kick.x * scale, oyy = fx.kick.y * scale;
	if (fx.trauma > 0)
	{
		const float s = fx.trauma * fx.trauma * 20 * scale;
		const float tt = fx.tick * 0.9f;
		ox += s * (std::sin(tt * 1.7f) * 0.6f + std::sin(tt * 3.1f + 1) * 0.4f);
		oyy += s * (std::sin(tt * 2.3f + 2) * 0.6f + std::sin(tt * 3.7f) * 0.4f);
		if (v.hitstop <= 0)
			fx.trauma = std::max(0.f, fx.trauma - 0.035f);
	}
	fx.kick = fx.kick * 0.78f;
	const float grow = std::max(std::abs(ox), std::abs(oyy)) * 2 + fx.punch * d.w;
	fx.punch *= 0.8f;
	if (grow > 0.5f)
	{
		const int gx = int(grow), gy = int(grow * d.h / std::max(1, d.w));
		d.x -= gx; d.y -= gy; d.w += 2 * gx; d.h += 2 * gy;
	}
	d.x += int(ox); d.y += int(oyy);
	SDL_RenderSetClipRect(mRenderer, &d0);
	if (v.camZoom > 1.001f)
	{
		// the camera (the finale): camFocus in the middle of dest, as far as the court reaches; drawn in between
		// pixels, so a slow push in or a pan does not jitter
		const float z = v.camZoom;
		const float vw = W / z, vh = H / z;
		const float cx = std::max(vw / 2, std::min(W - vw / 2, v.camFocus.x));
		const float cy = std::max(vh / 2, std::min(H - vh / 2, v.camFocus.y + oy));
		const float kx = d.w * z / W, ky = d.h * z / H;
		SDL_FRect fd = {d.x + d.w / 2.f - cx * kx, d.y + d.h / 2.f - cy * ky, W * kx, H * ky};
		SDL_RenderCopyF(mRenderer, mWorld, nullptr, &fd);
	}
	else
		SDL_RenderCopy(mRenderer, mWorld, nullptr, &d);
	if (impactNow)
		;   // the white flash follows the dark impact frame
	else if (fx.flash > 0.01f)
	{
		SDL_SetRenderDrawBlendMode(mRenderer, SDL_BLENDMODE_ADD);
		SDL_SetRenderDrawColor(mRenderer, 255, 240, 200, (Uint8)(fx.flash * 120));
		SDL_RenderFillRect(mRenderer, &d0);
		SDL_SetRenderDrawBlendMode(mRenderer, SDL_BLENDMODE_BLEND);
		fx.flash *= 0.7f;
	}
	else
		fx.flash = 0;
	SDL_RenderSetClipRect(mRenderer, nullptr);

	const float sx = d.w / float(W), sy = d.h / float(H);
	if (v.ballMarker && v.ball.y + oy < 0)
	{
		SDL_Rect m = {int(d.x + v.ball.x * sx - 2.5f), d.y + 5, 5, 5};
		SDL_RenderCopy(mRenderer, mMarker[(int)SDL_GetTicks() % 1000 >= 500], nullptr, &m);
	}
	for (int i = 0; i < v.blobs; ++i)
	{
		if (v.label[i].empty())
			continue;
		const float lw = v.label[i].size() * FONT_WIDTH_SMALL;
		float x = d.x + v.blobPos[i].x * sx - lw / 2.f;
		x = std::max(d.x + 2.f, std::min(d.x + d.w - lw - 2, x));   // not off the court's edge
		float y = d.y + (v.blobPos[i].y + oy - 70) * sy;
		drawText(v.label[i], Vector2(x, y), TF_SMALL_FONT);
	}
}

// ---------------------------------------------------------------- blob power effects

SDL_Rect RenderManagerSDL::powerBlobRect(const Vector2& pos, float sx, float sy)
{
	// the feet stay where a normal blob's are (45 px under its position)
	const int w = (int)lround(75 * sx), h = (int)lround(89 * sy);
	return SDL_Rect{(int)lround(pos.x) - w / 2, (int)lround(pos.y + 45) - h, w, h};
}

SDL_Texture* RenderManagerSDL::glow()
{
	if (mGlow)
		return mGlow;
	const int N = 64;
	SDL_Surface* sf = SDL_CreateRGBSurfaceWithFormat(0, N, N, 32, SDL_PIXELFORMAT_ARGB8888);
	if (!sf)
		return nullptr;
	Uint32* px = (Uint32*)sf->pixels;
	for (int y = 0; y < N; ++y)
		for (int x = 0; x < N; ++x)
		{
			const float dx = (x + 0.5f - N / 2.f) / (N / 2.f), dy = (y + 0.5f - N / 2.f) / (N / 2.f);
			const float r = std::sqrt(dx * dx + dy * dy);
			const float a = r >= 1 ? 0 : (1 - r) * (1 - r * 0.5f);
			px[y * (sf->pitch / 4) + x] = SDL_MapRGBA(sf->format, 255, 255, 255, (Uint8)(a * 255));
		}
	mGlow = SDL_CreateTextureFromSurface(mRenderer, sf);
	SDL_FreeSurface(sf);
	return mGlow;
}

void RenderManagerSDL::drawGlow(const Vector2& at, float size, const Color& col, float alpha, bool additive)
{
	SDL_Texture* t = glow();
	if (!t || alpha <= 0)
		return;
	SDL_SetTextureBlendMode(t, additive ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND);
	SDL_SetTextureColorMod(t, col.r, col.g, col.b);
	SDL_SetTextureAlphaMod(t, (Uint8)(std::min(1.f, alpha) * 255));
	SDL_Rect r = {(int)lround(at.x - size / 2), (int)lround(at.y - size / 2), (int)lround(size), (int)lround(size)};
	SDL_RenderCopy(mRenderer, t, nullptr, &r);
}

void RenderManagerSDL::drawBlobCopy(SDL_Texture* t, const SDL_Rect& r, const Color& col, float alpha, float angle, const Vector2& feet)
{
	if (angle == 0)
		return drawBlobCopy(t, r, col, alpha);
	if (!t || alpha <= 0)
		return;
	SDL_SetTextureBlendMode(t, SDL_BLENDMODE_ADD);
	SDL_SetTextureColorMod(t, col.r, col.g, col.b);
	SDL_SetTextureAlphaMod(t, (Uint8)(std::min(1.f, alpha) * 255));
	const SDL_Point pivot = {int(feet.x) - r.x, int(feet.y) - r.y};
	SDL_RenderCopyEx(mRenderer, t, nullptr, &r, angle, &pivot, SDL_FLIP_NONE);
	SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
	SDL_SetTextureColorMod(t, 255, 255, 255);
	SDL_SetTextureAlphaMod(t, 255);
}

void RenderManagerSDL::drawBlobCopy(SDL_Texture* t, const SDL_Rect& r, const Color& col, float alpha)
{
	// a copy of a sprite added on top in one color: an outline of light (drawn bigger, behind), a white flash
	if (!t || alpha <= 0)
		return;
	SDL_SetTextureBlendMode(t, SDL_BLENDMODE_ADD);
	SDL_SetTextureColorMod(t, col.r, col.g, col.b);
	SDL_SetTextureAlphaMod(t, (Uint8)(std::min(1.f, alpha) * 255));
	SDL_RenderCopy(mRenderer, t, nullptr, &r);
	SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
	SDL_SetTextureColorMod(t, 255, 255, 255);
	SDL_SetTextureAlphaMod(t, 255);
}

namespace
{
	SDL_Vertex vtx(float x, float y, const Color& c, float a)
	{
		SDL_Vertex v;
		v.position.x = x; v.position.y = y;
		v.color.r = c.r; v.color.g = c.g; v.color.b = c.b;
		v.color.a = (Uint8)(std::max(0.f, std::min(1.f, a)) * 255);
		v.tex_coord.x = 0; v.tex_coord.y = 0;
		return v;
	}
}

void RenderManagerSDL::drawShock(const Vector2& at, float r, float w, bool flat, const Color& col, float alpha, bool additive)
{
	// a shock wave: a soft band, brightest at its outer edge
	if (alpha <= 0 || r <= 0)
		return;
	const int N = 48;
	const float ry = flat ? 0.28f : 1.f;
	const float rIn = std::max(0.f, r - w), rOut = r + w * 0.35f;
	std::vector<SDL_Vertex> v;
	std::vector<int> idx;
	v.reserve(N * 3);
	idx.reserve(N * 12);
	for (int n = 0; n < N; ++n)
	{
		const float a = n * 6.2831853f / N;
		const float c = std::cos(a), s = std::sin(a) * ry;
		v.push_back(vtx(at.x + c * rIn, at.y + s * rIn, col, 0));
		v.push_back(vtx(at.x + c * r, at.y + s * r, col, alpha));
		v.push_back(vtx(at.x + c * rOut, at.y + s * rOut, col, 0));
	}
	for (int n = 0; n < N; ++n)
	{
		const int a = n * 3, b = ((n + 1) % N) * 3;
		for (int k = 0; k < 2; ++k)
		{
			idx.push_back(a + k); idx.push_back(a + k + 1); idx.push_back(b + k);
			idx.push_back(b + k); idx.push_back(a + k + 1); idx.push_back(b + k + 1);
		}
	}
	SDL_SetRenderDrawBlendMode(mRenderer, additive ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND);
	SDL_RenderGeometry(mRenderer, nullptr, v.data(), (int)v.size(), idx.data(), (int)idx.size());
	SDL_SetRenderDrawBlendMode(mRenderer, SDL_BLENDMODE_BLEND);
}

void RenderManagerSDL::drawStreak(const Vector2& head, const Vector2& dir, float len, float w, const Color& col, float alpha, bool additive)
{
	// a spark stretched along its way: bright at the head, thinning to nothing behind
	if (alpha <= 0)
		return;
	const Vector2 n(-dir.y, dir.x);
	const Vector2 tail = head - dir * len;
	const Vector2 side = head - dir * (w * 0.6f);
	SDL_Vertex v[4] = {
		vtx(head.x + dir.x * w * 0.5f, head.y + dir.y * w * 0.5f, col, alpha),
		vtx(side.x + n.x * w * 0.5f, side.y + n.y * w * 0.5f, col, alpha),
		vtx(side.x - n.x * w * 0.5f, side.y - n.y * w * 0.5f, col, alpha),
		vtx(tail.x, tail.y, col, 0)};
	const int idx[6] = {0, 1, 2, 1, 3, 2};
	SDL_SetRenderDrawBlendMode(mRenderer, additive ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND);
	SDL_RenderGeometry(mRenderer, nullptr, v, 4, idx, 6);
	SDL_SetRenderDrawBlendMode(mRenderer, SDL_BLENDMODE_BLEND);
}

void RenderManagerSDL::drawThickLine(const Vector2& a, const Vector2& b, float w, const Color& col, float alpha, bool additive)
{
	const Vector2 d = b - a;
	const float len = std::max(0.01f, d.length());
	const Vector2 n(-d.y / len * w * 0.5f, d.x / len * w * 0.5f);
	SDL_Vertex v[4] = {vtx(a.x + n.x, a.y + n.y, col, alpha), vtx(a.x - n.x, a.y - n.y, col, alpha),
		vtx(b.x + n.x, b.y + n.y, col, alpha), vtx(b.x - n.x, b.y - n.y, col, alpha)};
	const int idx[6] = {0, 1, 2, 2, 1, 3};
	SDL_SetRenderDrawBlendMode(mRenderer, additive ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND);
	SDL_RenderGeometry(mRenderer, nullptr, v, 4, idx, 6);
	SDL_SetRenderDrawBlendMode(mRenderer, SDL_BLENDMODE_BLEND);
}

void RenderManagerSDL::drawRibbon(const std::vector<Vector2>& pts, float oy, float headW, const Color& col, float alpha, bool additive)
{
	// a band along the points, from nothing at the oldest to headW at the newest
	const int n = (int)pts.size();
	if (n < 2 || alpha <= 0)
		return;
	std::vector<SDL_Vertex> v;
	std::vector<int> idx;
	for (int k = 0; k < n; ++k)
	{
		const Vector2 prev = pts[std::max(0, k - 1)], next = pts[std::min(n - 1, k + 1)];
		Vector2 d = next - prev;
		const float len = d.length();
		d = len > 0.01f ? d / len : Vector2(1, 0);
		const float t = k / float(n - 1);
		const float w = headW * 0.5f * std::pow(t, 0.7f);
		const Vector2 p(pts[k].x, pts[k].y + oy);
		v.push_back(vtx(p.x - d.y * w, p.y + d.x * w, col, alpha * t));
		v.push_back(vtx(p.x + d.y * w, p.y - d.x * w, col, alpha * t));
		if (k > 0)
		{
			const int a = (k - 1) * 2, b = k * 2;
			idx.push_back(a); idx.push_back(a + 1); idx.push_back(b);
			idx.push_back(b); idx.push_back(a + 1); idx.push_back(b + 1);
		}
	}
	SDL_SetRenderDrawBlendMode(mRenderer, additive ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND);
	SDL_RenderGeometry(mRenderer, nullptr, v.data(), (int)v.size(), idx.data(), (int)idx.size());
	SDL_SetRenderDrawBlendMode(mRenderer, SDL_BLENDMODE_BLEND);
}

void RenderManagerSDL::drawBolt(const Vector2& from, const Vector2& to, const Color& col, int depth)
{
	// a jagged line of light with a glow around it, and a branch
	const int N = 7;
	Vector2 pts[N];
	const Vector2 d = to - from;
	const float len = std::max(1.f, d.length());
	const Vector2 n(-d.y / len, d.x / len);
	for (int k = 0; k < N; ++k)
	{
		const float t = k / float(N - 1);
		const float off = (k == 0 || k == N - 1) ? 0 : (std::rand() % 200 - 100) / 100.f * len * 0.13f;
		pts[k] = from + d * t + n * off;
	}
	for (int k = 0; k + 1 < N; ++k)
	{
		drawThickLine(pts[k], pts[k + 1], 7, Color(255, 150, 30), 0.45f, true);
		drawThickLine(pts[k], pts[k + 1], 2.5f, col, 1.f, true);
	}
	drawGlow(to, 26, Color(255, 230, 150), 0.8f, true);
	if (depth > 1)
	{
		const Vector2 s = pts[2 + std::rand() % 3];
		const float a = std::atan2(d.y, d.x) + ((std::rand() % 2) ? 0.7f : -0.7f);
		drawBolt(s, s + Vector2(std::cos(a), std::sin(a)) * (len * 0.45f), col, depth - 1);
	}
}

void RenderManagerSDL::smashBurst(FxChannel& fx, const Vector2& ball, const Vector2& dir, int level)
{
	// a blitz smash let go: shock waves, sparks thrown along the shot, smoke, speed lines (bigger with more orbs)
	auto rnd = [](float lo, float hi) { return lo + (hi - lo) * (std::rand() % 1000) / 1000.f; };
	const float lv = (level - 1) / float(team::SMASH_ORBS - 1);
	const int sparks = (int)(46 * (1 + 1.2f * lv));
	for (int n = 0; n < sparks; ++n)
	{
		Particle q; q.kind = P_STREAK;
		const bool along = n < sparks * 2 / 3;
		const float base = std::atan2(dir.y, dir.x);
		const float a = along ? base + rnd(-0.7f, 0.7f) : rnd(0, 6.283f);
		const float sp = (along ? rnd(8, 18) : rnd(4, 10)) * (1 + 0.3f * lv);
		q.pos = ball;
		q.vel = Vector2(std::cos(a) * sp, std::sin(a) * sp);
		q.maxLife = rnd(14, 28); q.size = rnd(5, 10); q.gravity = 0.18f; q.drag = 0.92f;
		q.col = Color(255, 255, 220); q.col2 = Color(255, 70, 0); q.additive = true;
		fx.parts.push_back(q);
	}
	for (int n = 0; n < 10; ++n)
	{
		Particle q; q.kind = P_SMOKE;
		q.pos = ball + Vector2(rnd(-15, 15), rnd(-15, 15));
		q.vel = Vector2(rnd(-2, 2), rnd(-2, 2));
		q.maxLife = rnd(20, 32); q.size = rnd(40, 60); q.grow = 1.5f;
		q.col = Color(255, 200, 80); q.col2 = Color(120, 60, 40);
		fx.parts.push_back(q);
	}
	const float big = 1 + 0.35f * lv;
	Ring a; a.pos = ball; a.maxAge = 14; a.radius = 140 * big; a.width = 26 * big; a.col = Color(255, 255, 230); a.additive = true;
	Ring b = a; b.maxAge = 26; b.radius = 230 * big; b.width = 34 * big; b.col = Color(255, 130, 20); b.additive = false;
	Ring c = a; c.maxAge = 28; c.radius = 300 * big; c.width = 20 * big; c.col = Color(255, 200, 80);
	fx.rings.push_back(a);
	fx.rings.push_back(b);
	fx.rings.push_back(c);
	if (level >= team::SMASH_ORBS)
	{
		// all three: an electric ring too, and electric sparks thrown off the ball all round
		Ring e = a; e.maxAge = 20; e.radius = 200; e.width = 16; e.col = Color(170, 220, 255);
		fx.rings.push_back(e);
		for (int n = 0; n < 24; ++n)
		{
			Particle q; q.kind = P_STREAK;
			const float ea = rnd(0, 6.283f), sp = rnd(10, 22);
			q.pos = ball;
			q.vel = Vector2(std::cos(ea) * sp, std::sin(ea) * sp);
			q.maxLife = rnd(8, 14); q.size = rnd(3, 6); q.drag = 0.85f;
			q.col = Color(240, 250, 255); q.col2 = Color(90, 170, 255); q.additive = true;
			fx.parts.push_back(q);
		}
	}
	SpeedLines s; s.pos = ball;
	for (int m = 0; m < 28; ++m) { s.ang[m] = rnd(0, 6.283f); s.len[m] = rnd(60, 160); }
	fx.lines.push_back(s);
}

void RenderManagerSDL::spawnPowerFx(FxChannel& fx, const CourtView& v)
{
	auto rnd = [](float lo, float hi) { return lo + (hi - lo) * (std::rand() % 1000) / 1000.f; };
	for (int i = 0; i < v.blobs && i < 4; ++i)
	{
		const team::PowerState& ps = v.blobPowerState[i];
		const bool fresh = ps.fxAge <= 3 && (ps.fxAge < fx.lastAge[i] || ps.fx != fx.lastFx[i]);
		fx.lastAge[i] = ps.fxAge;
		fx.lastFx[i] = ps.fx;
		if (!fresh)
			continue;
		const Vector2 pos = v.blobPos[i];
		const Vector2 feet(pos.x, pos.y + 44);
		const float k = team::powerSize(v.blobPower[i]);
		switch (ps.fx)
		{
			case team::FX_AIRJUMP:
			{
				// a burst of air pushed down, a shock wave under the feet, glowing afterimages
				for (int n = 0; n < 30; ++n)
				{
					Particle q; q.kind = P_STREAK;
					const float a = 1.5708f + rnd(-1.1f, 1.1f), sp = rnd(6, 13);
					q.pos = feet + Vector2(rnd(-10, 10), 0);
					q.vel = Vector2(std::cos(a) * sp, std::sin(a) * sp);
					q.maxLife = rnd(10, 18); q.size = rnd(5, 9); q.drag = 0.88f;
					q.col = Color(230, 250, 255); q.col2 = Color(0, 140, 255); q.additive = true;
					fx.parts.push_back(q);
				}
				for (int n = 0; n < 12; ++n)
				{
					Particle q; q.kind = P_SMOKE;
					q.pos = feet + Vector2(rnd(-25, 25), rnd(0, 8));
					q.vel = Vector2(rnd(-3.5f, 3.5f), rnd(0.5f, 2.5f));
					q.maxLife = rnd(18, 28); q.size = rnd(20, 32); q.grow = 1.2f;
					q.col = Color(240, 250, 255); q.col2 = Color(170, 220, 255);
					fx.parts.push_back(q);
				}
				Ring r; r.pos = feet; r.maxAge = 22; r.radius = 140; r.width = 24; r.col = Color(130, 230, 255);
				r.flat = true; r.additive = true;
				fx.rings.push_back(r);
				Ring r2 = r; r2.maxAge = 12; r2.radius = 60; r2.width = 10; r2.col = Color(255, 255, 255);
				fx.rings.push_back(r2);
				for (int n = 0; n < 4; ++n)
				{
					Afterimage g; g.pos = pos + Vector2(0, n * 9.f); g.blob = i; g.anim = 0; g.sx = 1.18f; g.sy = 0.86f;
					g.col = Color(80, 200, 255); g.maxAge = 10 + n * 3;
					fx.after.push_back(g);
				}
				fx.punch = std::max(fx.punch, 0.012f);
				break;
			}
			case team::FX_ARM:
			{
				// charged up: a burst of electric sparks, a shock wave, the blob flashes white
				for (int n = 0; n < 20; ++n)
				{
					Particle q; q.kind = P_STREAK;
					const float a = rnd(0, 6.283f), sp = rnd(4, 9);
					q.pos = pos + Vector2(std::cos(a) * 25, std::sin(a) * 25);
					q.vel = Vector2(std::cos(a) * sp, std::sin(a) * sp);
					q.maxLife = rnd(8, 14); q.size = rnd(4, 7); q.drag = 0.86f;
					q.col = Color(255, 255, 230); q.col2 = Color(255, 150, 0); q.additive = true;
					fx.parts.push_back(q);
				}
				Ring r; r.pos = pos; r.maxAge = 12; r.radius = 85 * k; r.width = 14; r.col = Color(255, 220, 80); r.additive = true;
				fx.rings.push_back(r);
				fx.armFlash[i] = 5;
				fx.trauma = std::max(fx.trauma, 0.15f);
				break;
			}
			case team::FX_SMASH:
				if (v.blobPower[i] == team::POWER_SPRINGER)
				{
					// a springer's swift hit: a gust of wind along the shot, streaks of air, a ring of it, a nudge
					const Vector2 mid(pos.x, pos.y + 45 - 44.5f * k);
					Vector2 dir = v.ball - mid;
					const float dl = dir.length();
					dir = dl > 0.01f ? dir / dl : Vector2(0, -1);
					const float base = std::atan2(dir.y, dir.x);
					for (int n = 0; n < 28; ++n)
					{
						Particle q; q.kind = P_STREAK;
						const float a = base + rnd(-0.45f, 0.45f), sp = rnd(9, 20);
						q.pos = v.ball - dir * rnd(0, 30);
						q.vel = Vector2(std::cos(a) * sp, std::sin(a) * sp);
						q.maxLife = rnd(10, 20); q.size = rnd(3, 6); q.drag = 0.9f;
						q.col = Color(235, 250, 255); q.col2 = Color(60, 170, 255); q.additive = true;
						fx.parts.push_back(q);
					}
					for (int n = 0; n < 8; ++n)
					{
						Particle q; q.kind = P_SMOKE;
						q.pos = v.ball - dir * rnd(10, 40) + Vector2(rnd(-10, 10), rnd(-10, 10));
						q.vel = dir * rnd(2, 6);
						q.maxLife = rnd(14, 24); q.size = rnd(18, 28); q.grow = 1.2f; q.drag = 0.9f;
						q.col = Color(235, 248, 255); q.col2 = Color(170, 215, 255);
						fx.parts.push_back(q);
					}
					Ring r; r.pos = v.ball; r.maxAge = 14; r.radius = 70; r.width = 10; r.col = Color(160, 230, 255); r.additive = true;
					fx.rings.push_back(r);
					fx.kick = fx.kick + dir * 5.f;
					fx.trauma = std::max(fx.trauma, 0.2f);
					fx.hitDir = dir;
					fx.hitSmash = false;
					fx.impactBlob = i;
					fx.hitTick = fx.tick;
					break;
				}
			{
				// the smash: impact frame, flash, heavy shake and a push along the shot, shock waves,
				// sparks thrown along the shot, speed lines, a fire trail
				const Vector2 mid(pos.x, pos.y + 45 - 44.5f * k);
				Vector2 dir = v.ball - mid;
				const float dl = dir.length();
				dir = dl > 0.01f ? dir / dl : Vector2(0, -1);
				// the more orbs it had, the bigger all of it (1 .. 3: lv 0 .. 1)
				const int level = std::max(1, std::min(team::SMASH_ORBS, (int)ps.orbs));
				const float lv = (level - 1) / float(team::SMASH_ORBS - 1);
				fx.smashLevel = level;
				fx.impact = 2 + 2 * level;   // the court dark (without a hit-stop to go by)
				fx.hitTotal = v.hitstop;
				fx.impactBlob = i;
				fx.hitDir = dir;
				fx.hitSmash = true;
				fx.hitTick = fx.tick;
				fx.flash = 1.f;
				fx.trauma = 0.7f + 0.3f * lv;   // held through the hit-stop: the screen rattles while all stands still
				fx.kick = dir * (14.f + 8 * lv);
				fx.punch = 0.05f + 0.03f * lv;
				fx.trailFrames = 60 + (int)(40 * lv);
				fx.ballTrail.clear();
				// the burst (shock waves, sparks thrown along the shot, smoke, speed lines) waits for the release, as
				// the ball does: the hit-stop is the gathering, the release the payoff
				if (v.hitstop > 0)
					fx.pendingBurst = level;
				else
					smashBurst(fx, v.ball, dir, level);
				break;
			}
			case team::FX_FIZZLE:
			{
				// pressed too early: the charge dies with a few falling sparks and smoke
				for (int n = 0; n < 12; ++n)
				{
					Particle q; q.kind = P_SMOKE;
					q.pos = pos + Vector2(rnd(-22, 22), rnd(-30, 0));
					q.vel = Vector2(rnd(-0.6f, 0.6f), rnd(-2.4f, -0.8f));
					q.maxLife = rnd(25, 40); q.size = rnd(18, 30); q.grow = 0.7f;
					q.col = Color(110, 100, 100); q.col2 = Color(60, 60, 60);
					fx.parts.push_back(q);
				}
				for (int n = 0; n < 8; ++n)
				{
					Particle q; q.kind = P_STREAK;
					q.pos = pos + Vector2(rnd(-25, 25), rnd(-25, 5));
					q.vel = Vector2(rnd(-2, 2), rnd(-3, 0));
					q.maxLife = rnd(14, 22); q.size = rnd(3, 5); q.gravity = 0.35f;
					q.col = Color(255, 200, 80); q.col2 = Color(90, 30, 0); q.additive = true;
					fx.parts.push_back(q);
				}
				break;
			}
			case team::FX_LAND:
			{
				// a plain koloss landing: a puff of sand, nothing shakes
				for (int n = 0; n < 8; ++n)
				{
					Particle q; q.kind = P_SMOKE;
					const float dir = n % 2 ? 1.f : -1.f;
					q.pos = feet + Vector2(dir * rnd(10, 35), rnd(-6, 2));
					q.vel = Vector2(dir * rnd(1.f, 3.f), rnd(-1.f, 0.f));
					q.maxLife = rnd(16, 24); q.size = rnd(18, 28); q.grow = 0.8f; q.drag = 0.92f;
					q.col = Color(200, 165, 115); q.col2 = Color(230, 215, 180);
					fx.parts.push_back(q);
				}
				break;
			}
			case team::FX_HEAVY:
			{
				// a heavy ball received: it slams into the blob, rock and dust burst off the ball
				Vector2 dir = v.ball - pos;
				const float dl = dir.length();
				dir = dl > 0.01f ? dir / dl : Vector2(0, -1);
				fx.trauma = std::max(fx.trauma, 0.35f);
				fx.kick = fx.kick - dir * 6.f;
				fx.hitDir = dir * -1.f;
				fx.hitSmash = false;
				fx.impactBlob = i;
				fx.hitTick = fx.tick;
				for (int n = 0; n < 14; ++n)
				{
					Particle q; q.kind = P_CHUNK;
					const float a = rnd(0, 6.283f), sp = rnd(3, 8);
					q.pos = v.ball;
					q.vel = Vector2(std::cos(a) * sp, std::sin(a) * sp - 2);
					q.maxLife = rnd(22, 36); q.size = rnd(4, 8); q.gravity = 0.45f; q.drag = 0.97f;
					q.floor = GROUND_PLANE_HEIGHT_MAX - 2;
					q.col = n % 2 ? Color(90, 70, 60) : Color(140, 110, 80); q.col2 = q.col;
					fx.parts.push_back(q);
				}
				for (int n = 0; n < 10; ++n)
				{
					Particle q; q.kind = P_SMOKE;
					q.pos = v.ball + Vector2(rnd(-15, 15), rnd(-15, 15));
					q.vel = Vector2(rnd(-2.5f, 2.5f), rnd(-2.5f, 1.f));
					q.maxLife = rnd(20, 30); q.size = rnd(30, 46); q.grow = 1.2f;
					q.col = Color(80, 60, 70); q.col2 = Color(150, 140, 140);
					fx.parts.push_back(q);
				}
				Ring r; r.pos = v.ball; r.maxAge = 18; r.radius = 120; r.width = 22; r.col = Color(70, 40, 60);
				fx.rings.push_back(r);
				Ring r2 = r; r2.maxAge = 12; r2.radius = 80; r2.width = 12; r2.col = Color(255, 190, 120); r2.additive = true;
				fx.rings.push_back(r2);
				break;
			}
			case team::FX_STOMP:
			{
				// the stomp lands: the ground cracks, sand flies, a shock wave runs along the ground; all of it
				// bigger the higher the dive started (as far as it reaches)
				const float reach = team::stompReach(ps);
				fx.trauma = std::max(fx.trauma, std::min(0.5f, 0.4f * reach));   // in play: the ball must stay readable
				fx.kick = fx.kick + Vector2(0, 9);
				fx.punch = std::max(fx.punch, 0.015f);
				for (int n = 0; n < 22; ++n)
				{
					// lumps of sand thrown up, bouncing back
					Particle q; q.kind = P_CHUNK;
					const float dir = n % 2 ? 1.f : -1.f;
					q.pos = feet + Vector2(dir * rnd(5, 40), -2);
					q.vel = Vector2(dir * rnd(1.5f, 7.f), rnd(-11, -5));
					q.maxLife = rnd(30, 46); q.size = rnd(5, 10); q.gravity = 0.6f; q.drag = 0.98f;
					q.floor = feet.y + 2;
					q.col = n % 3 ? Color(170, 130, 70) : Color(110, 80, 40); q.col2 = q.col;
					fx.parts.push_back(q);
				}
				for (int n = 0; n < 26; ++n)
				{
					// dust clouds rolling out to both sides, darker than the sand so they show on it
					Particle q; q.kind = P_SMOKE;
					const float dir = n % 2 ? 1.f : -1.f;
					q.pos = feet + Vector2(dir * rnd(10, 50), rnd(-14, 2));
					q.vel = Vector2(dir * rnd(2.5f, 9.f) * reach, rnd(-3.f, -0.3f));
					q.maxLife = rnd(30, 48); q.size = rnd(34, 56); q.grow = 1.3f; q.drag = 0.92f;
					q.col = Color(190, 150, 95); q.col2 = Color(225, 205, 165);
					fx.parts.push_back(q);
				}
				for (int n = 0; n < 6; ++n)
				{
					// a column of dust straight up
					Particle q; q.kind = P_SMOKE;
					q.pos = feet + Vector2(rnd(-20, 20), -10);
					q.vel = Vector2(rnd(-0.8f, 0.8f), rnd(-4.f, -2.f));
					q.maxLife = rnd(26, 36); q.size = rnd(30, 44); q.grow = 1.1f; q.drag = 0.93f;
					q.col = Color(200, 165, 110); q.col2 = Color(230, 215, 180);
					fx.parts.push_back(q);
				}
				Ring r; r.pos = feet; r.maxAge = 26; r.radius = 190 * reach; r.width = 30; r.col = Color(120, 85, 40); r.flat = true;
				fx.rings.push_back(r);
				Ring r2 = r; r2.maxAge = 18; r2.radius = 150 * reach; r2.width = 14; r2.col = Color(255, 245, 210); r2.additive = true;
				fx.rings.push_back(r2);
				for (int c = 0; c < 6; ++c)
				{
					// cracks in the ground, running out from the feet
					Crack cr;
					const float dir = c % 2 ? 1.f : -1.f;
					Vector2 p = feet + Vector2(dir * rnd(0, 12), rnd(-1, 4));
					const float drift = rnd(-1.5f, 2.5f);
					for (int m = 0; m < 6; ++m)
					{
						cr.p[m] = p;
						p = p + Vector2(dir * rnd(9, 20) * reach, drift + rnd(-2.5f, 2.5f));
					}
					fx.cracks.push_back(cr);
				}
				if (fx.cracks.size() > 18) fx.cracks.erase(fx.cracks.begin(), fx.cracks.begin() + 6);
				break;
			}
			default:
				break;
		}
	}
	if (fx.parts.size() > 700)
		fx.parts.erase(fx.parts.begin(), fx.parts.begin() + (fx.parts.size() - 700));
	if (fx.after.size() > 24)
		fx.after.erase(fx.after.begin(), fx.after.begin() + (fx.after.size() - 24));
}

// ---------------------------------------------------------------- the room's stage

namespace
{
	float stageRnd(float lo, float hi) { return lo + (hi - lo) * (std::rand() % 1000) / 1000.f; }
	Color scaleCol(const Color& c, float k)
	{
		return Color((int)std::min(255.f, c.r * k), (int)std::min(255.f, c.g * k), (int)std::min(255.f, c.b * k));
	}
	Color brighter(const Color& c, float t)
	{
		return Color((int)(c.r + (255 - c.r) * t), (int)(c.g + (255 - c.g) * t), (int)(c.b + (255 - c.b) * t));
	}
}

void RenderManagerSDL::drawPlate(const CourtView::Plate& p)
{
	// a slanted banner, solid in the middle, fading out at both ends, a bright edge on top
	const float hw = p.w / 2, hh = p.h / 2, slant = p.h * 0.45f;
	const SDL_Color mid = {p.col.r, p.col.g, p.col.b, (Uint8)(std::min(1.f, p.alpha) * 255)};
	const SDL_Color none = {p.col.r, p.col.g, p.col.b, 0};
	const float x[4] = {p.center.x - hw, p.center.x - hw * 0.55f, p.center.x + hw * 0.55f, p.center.x + hw};
	SDL_Vertex vtx[8];
	for (int k = 0; k < 4; ++k)
	{
		const SDL_Color c = (k == 0 || k == 3) ? none : mid;
		vtx[k * 2] = {{x[k] + slant, p.center.y - hh}, c, {0, 0}};
		vtx[k * 2 + 1] = {{x[k] - slant, p.center.y + hh}, c, {0, 0}};
	}
	const int ind[18] = {0, 1, 2, 2, 1, 3, 2, 3, 4, 4, 3, 5, 4, 5, 6, 6, 5, 7};
	SDL_SetRenderDrawBlendMode(mRenderer, SDL_BLENDMODE_BLEND);
	SDL_RenderGeometry(mRenderer, nullptr, vtx, 8, ind, 18);
	drawThickLine(Vector2(x[1] + slant, p.center.y - hh), Vector2(x[2] + slant, p.center.y - hh), 2,
		brighter(p.col, 0.5f), p.alpha, true);
}

void RenderManagerSDL::drawStageBack(FxChannel& fx, const CourtView& v, int W, int H, int oy)
{
	// the menu's picture under a dark veil: a stage, lit in the teams' colours
	SDL_Rect all = {0, 0, W, H};
	SDL_RenderCopy(mRenderer, mBackground, nullptr, &all);
	SDL_SetRenderDrawBlendMode(mRenderer, SDL_BLENDMODE_BLEND);
	SDL_SetRenderDrawColor(mRenderer, 0, 0, 0, (Uint8)(std::min(1.f, v.stage) * 255));
	SDL_RenderFillRect(mRenderer, &all);
	SDL_Texture* g = glow();
	if (!g)
		return;
	auto light = [&](float cx, float cy, float w, float h, const Color& c, float a, bool add) {
		SDL_SetTextureBlendMode(g, add ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND);
		SDL_SetTextureColorMod(g, c.r, c.g, c.b);
		SDL_SetTextureAlphaMod(g, (Uint8)(std::max(0.f, std::min(1.f, a)) * 255));
		SDL_FRect r = {cx - w / 2, cy - h / 2, w, h};
		SDL_RenderCopyF(mRenderer, g, nullptr, &r);
	};
	const float t = fx.tick;
	// each half in its team's light, breathing a little; the floor where they stand lit more
	const float breathe = 0.9f + 0.1f * std::sin(t * 0.03f);
	light(W * 0.22f, 330, 760, 720, scaleCol(v.stageLeft, 0.55f * breathe), 1, true);
	light(W * 0.78f, 330, 760, 720, scaleCol(v.stageRight, 0.55f * breathe), 1, true);
	light(W * 0.3f, 430, 560, 170, scaleCol(v.stageLeft, 0.5f), 1, true);
	light(W * 0.7f, 430, 560, 170, scaleCol(v.stageRight, 0.5f), 1, true);
	// where the two lights meet: a hot, flickering seam
	if (v.seam > 0)
	{
		const float fl = 0.75f + 0.25f * stageRnd(0, 1);
		light(W / 2.f, 340, 120, 560, Color(255, 200, 140), 0.35f * v.seam * fl, true);
	}
	// koloss: the cracks it has made in the floor (see spawnStageFx): dark, jagged, flattened onto the floor,
	// thinner towards the tips, a faint light edge where the broken floor catches the light
	for (int i = 0; i < v.blobs && i < 4; ++i)
	{
		auto& net = fx.net[i];
		if (net.alpha <= 0.01f || net.segs.empty())
			continue;
		const Vector2 o(net.anchor.x, net.anchor.y + oy);
		for (const auto& sg : net.segs)
		{
			const float f = std::min(1.f, net.growth - sg.gen);
			if (f <= 0)
				continue;
			const Vector2 a = o + sg.a, b = o + sg.a + (sg.b - sg.a) * f;
			drawThickLine(a, b, sg.width * 2.4f, Color(0, 0, 0), 0.22f * net.alpha, false);       // the sunken edge
			drawThickLine(a + Vector2(0, 1.2f), b + Vector2(0, 1.2f), std::max(1.f, sg.width * 0.6f),
				Color(255, 235, 220), 0.32f * net.alpha, true);                                    // the lit edge
			drawThickLine(a, b, sg.width, Color(10, 6, 5), 0.95f * net.alpha, false);             // the crack
		}
	}
	// under each blob: a pool of light in its colour and a dark contact shadow
	for (int i = 0; i < v.blobs; ++i)
	{
		if (v.blobPos[i].x < -500)
			continue;
		const float k = v.blobScale[i] * team::powerSize(v.blobPower[i]);
		const float fx0 = v.blobPos[i].x, ground = v.blobGround[i] + oy + 45;
		// a blob in the air (a hop, a drop): its shadow smaller and lighter
		const float up = std::max(0.f, ground - (v.blobPos[i].y + oy + 45));
		const float s = std::max(0.35f, 1 - up / 260);
		light(fx0, ground, 240 * k * s, 60 * k * s, v.blobColor[i], 0.45f * s, false);
		light(fx0, ground, 116 * k * s, 24 * k * s, Color(0, 0, 0), s, false);
		light(fx0, ground, 116 * k * s, 24 * k * s, Color(0, 0, 0), s, false);
	}
	SDL_SetTextureColorMod(g, 255, 255, 255);
	SDL_SetTextureAlphaMod(g, 255);
	SDL_SetTextureBlendMode(g, SDL_BLENDMODE_BLEND);
	// slanted banners behind the names, over the floor
	for (const auto& p : v.plates)
		drawPlate(p);
}

void RenderManagerSDL::drawStageFront(FxChannel& fx, const CourtView& v, int W, int H, int oy)
{
	const float t = fx.tick;
	// the seam's core: a thin line of light through the middle
	if (v.seam > 0)
	{
		const float fl = 0.6f + 0.4f * stageRnd(0, 1);
		drawThickLine(Vector2(W / 2.f + stageRnd(-1, 1), 150), Vector2(W / 2.f + stageRnd(-1, 1), 500), 6, Color(255, 160, 80), 0.3f * v.seam * fl, true);
		drawThickLine(Vector2(W / 2.f, 170), Vector2(W / 2.f, 480), 1.8f, Color(255, 245, 230), 0.7f * v.seam * fl, true);
	}
	// the clash behind the VS: the two front blobs' energies, each in its own colour, rushing in from either side
	// and meeting in a white-hot point that shifts as one side gains, spraying sparks of both
	if (v.bolts > 0 && v.boltFrom >= 0 && v.boltTo >= 0 && v.boltFrom < v.blobs && v.boltTo < v.blobs)
	{
		const float I = v.bolts;
		const Vector2 a(v.blobPos[v.boltFrom].x + 30, v.blobPos[v.boltFrom].y + oy - 4);
		const Vector2 b(v.blobPos[v.boltTo].x - 30, v.blobPos[v.boltTo].y + oy - 4);
		// the push: slow swings, now and then a shove
		const float push = 0.5f + 0.16f * std::sin(t * 0.031f) + 0.07f * std::sin(t * 0.113f + 1) + 0.04f * std::sin(t * 0.47f);
		// the push only shifts the clash a little either way of the middle
		const Vector2 m = (a + b) * 0.5f + Vector2((push - 0.5f) * 40, 6 * std::sin(t * 0.07f));
		auto brighten = [](const Color& c) { return Color(std::min(255, c.r + 110), std::min(255, c.g + 110), std::min(255, c.b + 110)); };
		// behind the VS only, linking nobody: tongues of each side's energy rushing in from its side, dying
		// where they meet the other's
		auto tongues = [&](const Color& col, float side) {
			const int N = 7;
			for (int k = 0; k < N; ++k)
			{
				const float ph = std::fmod(t * (0.028f + 0.004f * (k % 3)) + k * 0.37f, 1.f);
				const float reach = 62 * (0.7f + 0.3f * I);   // within the VS: never back over the blobs
				const float y = (k - (N - 1) / 2.f) * 9 + 5 * std::sin(t * 0.09f + k * 1.9f);
				const Vector2 head(m.x + side * reach * (1 - ph) * 0.9f, m.y + y * (1 - 0.6f * ph));
				const float fade = std::sin(3.14159f * ph);
				const float len = 22 + 18 * (1 - ph);
				const Vector2 dir(-side, -y * 0.004f);
				drawStreak(head, dir, len * 1.2f, 16 * fade, col, 0.35f * I * fade, true);
				drawStreak(head, dir, len, 7 * fade, brighten(col), 0.75f * I * fade, true);
				drawStreak(head, dir, len * 0.6f, 2.5f * fade, Color(255, 255, 255), 0.8f * I * fade, true);
			}
		};
		const Color ca = v.blobColor[v.boltFrom], cb = v.blobColor[v.boltTo];
		tongues(ca, -1);
		tongues(cb, 1);
		// the clash itself
		const float beat = 0.8f + 0.2f * std::sin(t * 0.9f) + 0.15f * stageRnd(0, 1);
		drawGlow(m, 260 * I * beat, brighten(ca), 0.45f * I, true);
		drawGlow(m, 260 * I * beat, brighten(cb), 0.45f * I, true);
		drawGlow(m, 120 * I * beat, Color(255, 255, 255), 1.f * I, true);
		for (int n = 0; n < 4; ++n)
		{
			// sparks thrown off it, up and down, in both colours
			const float ang = (stageRnd(0, 1) < 0.5f ? -1.5708f : 1.5708f) + stageRnd(-0.9f, 0.9f);
			const float sp = stageRnd(3, 8) * (0.6f + 0.4f * I);
			Particle q; q.kind = P_STREAK;
			q.pos = m;
			q.vel = Vector2(std::cos(ang) * sp, std::sin(ang) * sp);
			q.gravity = 0.15f; q.drag = 0.93f; q.maxLife = stageRnd(10, 20); q.size = stageRnd(3, 5);
			q.col = Color(255, 255, 255); q.col2 = n % 2 ? cb : ca; q.additive = true;
			fx.parts.push_back(q);
		}
		if (std::rand() % 100 < 4)
		{
			Ring r; r.pos = m; r.radius = 70; r.width = 8; r.maxAge = 12; r.col = Color(255, 250, 235); r.additive = true;
			fx.rings.push_back(r);
		}
	}
	// blitz: little sparks jump over it now and then
	for (int i = 0; i < v.blobs; ++i)
		if (v.blobPower[i] == team::POWER_BLITZ && v.blobPos[i].x > -500 && v.blobReveal[i] >= 1 && std::rand() % 100 < 9)
		{
			const float k = v.blobScale[i];
			const Vector2 c(v.blobPos[i].x, v.blobPos[i].y + oy);
			const float a = stageRnd(0, 6.283f);
			const Vector2 p0 = c + Vector2(std::cos(a) * 26 * k, std::sin(a) * 34 * k);
			drawBolt(p0, p0 + Vector2(stageRnd(-30, 30), stageRnd(-30, 10)) * k, Color(255, 240, 140), 1);
		}
	// fog drifting over the floor, in front of the feet
	SDL_Texture* g = glow();
	if (g)
	{
		SDL_SetTextureBlendMode(g, SDL_BLENDMODE_BLEND);
		SDL_SetTextureColorMod(g, 150, 160, 190);
		for (int k = 0; k < 9; ++k)
		{
			const float speed = 0.25f + 0.08f * (k % 3);
			const float span = W + 500.f;
			const float x = std::fmod(k * 173.f + t * speed * (k % 2 ? 1 : -1) + span * 4, span) - 250;
			const float y = 438 + oy + 16 * std::sin(k * 1.7f) + 6 * std::sin(t * 0.01f + k);
			SDL_SetTextureAlphaMod(g, (Uint8)(38 + 14 * std::sin(t * 0.013f + k * 2.1f)));
			SDL_FRect r = {x - 190, y - 34, 380, 68};
			SDL_RenderCopyF(mRenderer, g, nullptr, &r);
		}
		SDL_SetTextureColorMod(g, 255, 255, 255);
		SDL_SetTextureAlphaMod(g, 255);
	}
}

void RenderManagerSDL::spawnStageFx(FxChannel& fx, const CourtView& v)
{
	const int W = (int)v.width, oyw = 0;
	(void)oyw;
	// embers: sparks rising slowly from the floor, in the colour of their half
	for (float e = v.embers; e > 0; e -= 1)
	{
		if (std::rand() % 100 >= 45 * std::min(1.f, e))
			continue;
		Particle q; q.kind = P_DOT;
		q.pos = Vector2(stageRnd(0, (float)W), stageRnd(430, 560));
		q.vel = Vector2(stageRnd(-0.3f, 0.3f), stageRnd(-1.4f, -0.5f));
		q.gravity = -0.004f; q.drag = 0.998f;
		q.maxLife = stageRnd(140, 260); q.size = stageRnd(4, 9);
		const Color side = q.pos.x < W / 2.f ? v.stageLeft : v.stageRight;
		q.col = brighter(side, 0.55f); q.col2 = scaleCol(side, 0.4f); q.additive = true;
		fx.parts.push_back(q);
	}
	// the seam spits sparks to both sides
	if (v.seam > 0 && std::rand() % 100 < 30 * v.seam)
	{
		Particle q; q.kind = P_STREAK;
		q.pos = Vector2(W / 2.f, stageRnd(180, 480));
		q.vel = Vector2(stageRnd(2.5f, 6) * (std::rand() % 2 ? 1 : -1), stageRnd(-2, 1));
		q.gravity = 0.12f; q.drag = 0.93f;
		q.maxLife = stageRnd(8, 16); q.size = stageRnd(2.5f, 4.5f);
		q.col = Color(255, 245, 200); q.col2 = Color(255, 120, 30); q.additive = true;
		fx.parts.push_back(q);
	}
	// charging up: sparks rising around the blob
	for (int i = 0; i < v.blobs; ++i)
		if (v.blobCharge[i] > 0 && v.blobPos[i].x > -500 && stageRnd(0, 1) < 0.25f + 0.7f * v.blobCharge[i])
		{
			Particle q; q.kind = P_STREAK;
			const float k = v.blobScale[i];
			q.pos = Vector2(v.blobPos[i].x + stageRnd(-40, 40) * k, v.blobPos[i].y + 40 * k);
			q.vel = Vector2(stageRnd(-0.5f, 0.5f), -stageRnd(3, 6 + 5 * v.blobCharge[i]));
			q.drag = 0.97f; q.maxLife = stageRnd(14, 26); q.size = stageRnd(3, 5);
			q.col = brighter(v.blobColor[i], 0.7f); q.col2 = v.blobColor[i]; q.additive = true;
			fx.parts.push_back(q);
		}
	// koloss: every heavy breath the floor gives a little more: the crack network snaps one step further (new
	// branches from the old tips), grit and dust at the new tips; it stays while the koloss stands there
	for (int i = 0; i < v.blobs && i < 4; ++i)
	{
		auto& net = fx.net[i];
		const bool koloss = v.blobPower[i] == team::POWER_KOLOSS && v.blobPos[i].x > -500 && v.blobReveal[i] >= 1;
		const Vector2 feet(v.blobPos[i].x, v.blobGround[i] + 45);
		const float k = v.blobScale[i];
		if (net.live && (!koloss || std::abs(feet.x - net.anchor.x) > 40 || std::abs(feet.y - net.anchor.y) > 20))
			net.live = false;                                  // not a koloss here any more: the cracks go
		if (!net.live)
		{
			net.alpha = std::max(0.f, net.alpha - 0.03f);
			if (net.alpha <= 0)
				net.segs.clear();
			if (!koloss || net.alpha > 0)
			{
				fx.lastCrack[i] = 2;
				continue;
			}
			// a koloss stands here: a fresh floor under it
			net = FxChannel::CrackNet();
			net.live = true;
			net.anchor = feet;
			struct Tip { Vector2 p; float ang, w; int gen; };
			std::vector<Tip> tips;
			const int mains = 4 + std::rand() % 3;
			for (int n = 0; n < mains; ++n)
				tips.push_back({Vector2(stageRnd(-6, 6), 0) * k, n * 6.283f / mains + stageRnd(-0.4f, 0.4f), 4.4f * k, 0});
			// grown ahead of time, one generation per step; the floor is seen from the side: depth squeezed
			while (!tips.empty())
			{
				Tip tp = tips.back();
				tips.pop_back();
				if (tp.gen >= 5 || tp.w < 0.7f)
					continue;
				const float len = stageRnd(9, 20) * k;
				const float ang = tp.ang + stageRnd(-0.45f, 0.45f);
				const Vector2 end = tp.p + Vector2(std::cos(ang) * len, std::sin(ang) * len * 0.32f);
				net.segs.push_back({tp.p, end, tp.gen, tp.w});
				tips.push_back({end, ang, tp.w * 0.8f, tp.gen + 1});
				if (std::rand() % 100 < 38)
					tips.push_back({end, ang + (std::rand() % 2 ? 0.7f : -0.7f) + stageRnd(-0.2f, 0.2f), tp.w * 0.6f, tp.gen + 1});
			}
			fx.lastCrack[i] = 2;
		}
		net.alpha = std::min(1.f, net.alpha + 0.1f);
		// a new heavy breath: one step further
		const float c = v.blobCrack[i];
		if (c >= 0 && c < fx.lastCrack[i] && fx.lastCrack[i] <= 1)
		{
			const bool more = net.target < 5;
			if (more)
				net.target += 1;
			for (const auto& sg : net.segs)
			{
				if (sg.gen != (int)net.target - 1 || !more)
					continue;
				Particle q; q.kind = P_CHUNK;
				q.pos = net.anchor + sg.b;
				q.vel = Vector2(stageRnd(-1.5f, 1.5f), stageRnd(-3.5f, -1.2f));
				q.gravity = 0.4f; q.drag = 0.98f; q.floor = q.pos.y + stageRnd(0, 3);
				q.maxLife = stageRnd(20, 34); q.size = stageRnd(1.5f, 3);
				q.col = Color(150, 130, 120); q.col2 = Color(60, 50, 45);
				fx.parts.push_back(q);
			}
			for (int n = 0; n < (more ? 6 : 2); ++n)
			{
				Particle q; q.kind = P_SMOKE;
				q.pos = feet + Vector2(stageRnd(-40, 40) * k, stageRnd(-3, 2));
				q.vel = Vector2(stageRnd(-1, 1), stageRnd(-0.6f, -0.1f));
				q.drag = 0.95f; q.maxLife = stageRnd(24, 40); q.size = stageRnd(12, 20) * k; q.grow = 0.5f;
				q.col = Color(130, 115, 110); q.col2 = Color(50, 45, 45);
				fx.parts.push_back(q);
			}
		}
		// now and then the breath out steams: puffs blown out of both sides of the upper body, rising, spreading
		const float EXHALE = 0.6f;   // just after the chest is fullest
		if (c >= EXHALE && fx.lastCrack[i] < EXHALE && stageRnd(0, 1) < 0.4f)
		{
			const float kk = k * team::powerSize(v.blobPower[i]);
			for (int s = 0; s < 2; ++s)
			{
				const float dir = s ? 1.f : -1.f;
				for (int n = 0; n < 9; ++n)
				{
					Particle q; q.kind = P_SMOKE;
					q.pos = feet + Vector2(dir * stageRnd(22, 36) * kk, -stageRnd(40, 72) * kk);
					q.vel = Vector2(dir * stageRnd(0.8f, 3.6f), -stageRnd(0.2f, 1.8f));
					q.drag = 0.94f; q.maxLife = stageRnd(28, 52); q.size = stageRnd(7, 15) * kk; q.grow = 1.3f;
					q.col = Color(240, 240, 245); q.col2 = Color(150, 155, 170);
					fx.parts.push_back(q);
				}
			}
		}
		fx.lastCrack[i] = c >= 0 ? c : 2;
		// a crack runs fast: the step opens within a few frames
		net.growth = std::min(net.target, net.growth + 0.2f);
	}
}

void RenderManagerSDL::airHit(FxChannel& fx, const Vector2& pos, const Color& col, bool bright, float size)
{
	// a burst round the ball, the same to every side: nothing of it lies on the ground, no sand
	Ring a; a.pos = pos; a.maxAge = 24; a.radius = 120 * size; a.width = 16; a.col = col; a.additive = bright;
	fx.rings.push_back(a);
	Ring b; b.pos = pos; b.maxAge = 14; b.radius = 70 * size; b.width = 12;
	b.col = bright ? Color(255, 255, 255) : Color(90, 84, 100); b.additive = bright;
	fx.rings.push_back(b);
	const int n = int(26 * size);
	for (int i = 0; i < n; ++i)
	{
		Particle q;
		const float ang = 6.2831853f * (i + stageRnd(0, 0.8f)) / n, sp = stageRnd(4, 10) * std::sqrt(size);
		const Vector2 out(std::cos(ang), std::sin(ang));
		q.pos = pos + out * BALL_RADIUS;
		if (bright)
		{
			q.kind = P_STREAK;
			q.vel = out * sp;
			q.drag = 0.92f; q.maxLife = stageRnd(14, 26); q.size = stageRnd(3, 6);
			q.col = Color(255, 255, 230); q.col2 = col; q.additive = true;
		}
		else
		{
			q.kind = P_SMOKE;
			q.vel = out * (sp * 0.45f);
			q.drag = 0.93f; q.maxLife = stageRnd(24, 42); q.size = stageRnd(10, 20); q.grow = 1.06f;
			q.col = Color(80, 74, 90); q.col2 = Color(40, 36, 48);
		}
		fx.parts.push_back(q);
	}
}

void RenderManagerSDL::stageEvents(FxChannel& fx, const CourtView& v)
{
	unsigned newest = fx.lastEvent;
	for (const auto& e : v.events)
	{
		if (e.id <= fx.lastEvent)
			continue;          // handled already
		newest = std::max(newest, e.id);
		const bool hasBlob = e.blob >= 0 && e.blob < v.blobs && e.blob < 4;
		const Vector2 feet = hasBlob ? Vector2(v.blobPos[e.blob].x, v.blobGround[e.blob] + 45) : e.pos;
		const Vector2 mid = hasBlob ? Vector2(v.blobPos[e.blob].x, v.blobPos[e.blob].y) : e.pos;
		const float k = hasBlob ? v.blobScale[e.blob] * team::powerSize(v.blobPower[e.blob]) : 1.f;
		switch (e.kind)
		{
			case CourtView::SE_LAND:
			{
				// a thud: a ring of dust along the floor, dust clouds, a few bits flying, a shake
				Ring r; r.pos = feet; r.maxAge = 22; r.radius = 120 * k; r.width = 16; r.flat = true;
				r.col = Color(220, 215, 230);
				fx.rings.push_back(r);
				for (int n = 0; n < 16; ++n)
				{
					Particle q; q.kind = P_SMOKE;
					const float dir = n % 2 ? 1.f : -1.f;
					q.pos = feet + Vector2(dir * stageRnd(5, 30) * k, stageRnd(-6, 2));
					q.vel = Vector2(dir * stageRnd(1.5f, 5.5f), stageRnd(-1.6f, -0.2f));
					q.drag = 0.92f; q.maxLife = stageRnd(24, 40); q.size = stageRnd(18, 30) * k; q.grow = 1.0f;
					q.col = Color(200, 195, 210); q.col2 = Color(90, 90, 110);
					fx.parts.push_back(q);
				}
				for (int n = 0; n < 10; ++n)
				{
					Particle q; q.kind = P_CHUNK;
					q.pos = feet + Vector2(stageRnd(-20, 20), -4);
					q.vel = Vector2(stageRnd(-5, 5), stageRnd(-7, -3));
					q.gravity = 0.5f; q.drag = 0.98f; q.floor = feet.y + stageRnd(0, 10);
					q.maxLife = stageRnd(30, 50); q.size = stageRnd(2, 4);
					q.col = Color(170, 170, 190); q.col2 = Color(80, 80, 100);
					fx.parts.push_back(q);
				}
				fx.trauma = std::max(fx.trauma, 0.55f);
				break;
			}
			case CourtView::SE_BOOT:
				// booting: cyan sparks around the outline
				for (int n = 0; n < 18; ++n)
				{
					Particle q; q.kind = P_STREAK;
					const float a = stageRnd(0, 6.283f);
					q.pos = mid + Vector2(std::cos(a) * 30 * k, std::sin(a) * 40 * k);
					q.vel = Vector2(std::cos(a), std::sin(a)) * stageRnd(1.5f, 4);
					q.drag = 0.9f; q.maxLife = stageRnd(10, 18); q.size = stageRnd(2, 4);
					q.col = Color(200, 250, 255); q.col2 = Color(0, 140, 255); q.additive = true;
					fx.parts.push_back(q);
				}
				break;
			case CourtView::SE_BURST:
			{
				// a new power: lit up in its colour, then the character's own entrance (introStep)
				(void)mid; (void)k;
				if (hasBlob)
				{
					fx.stageFlash[e.blob] = 0.8f;
					fx.stageFlashCol[e.blob] = e.col;
					fx.introPending[e.blob] = true;
				}
				break;
			}
			case CourtView::SE_POINT:
			case CourtView::SE_POINT_LOST:
			{
				// a point: smaller than the touchdown. Won: a flash, a shake, a bright ring in the scorers' colour,
				// sparks flying up. Lost: no flash, a dull shake, a dark ring spreading on the sand, dull sand thrown
				const bool won = e.kind == CourtView::SE_POINT;
				const Color sand(236, 214, 165);
				fx.trauma = std::max(fx.trauma, won ? 0.5f : 0.38f);
				fx.punch = std::max(fx.punch, won ? 0.014f : 0.009f);
				if (won)
					fx.flash = std::max(fx.flash, 0.4f);
				if (e.air)
				{
					airHit(fx, e.pos, won ? e.col : Color(15, 12, 22), won, won ? 1.f : 0.85f);
					break;
				}
				Ring a; a.pos = e.pos; a.maxAge = 28; a.radius = 220; a.width = 20; a.flat = true;
				a.col = won ? sand : Color(60, 52, 44);
				fx.rings.push_back(a);
				if (won)
				{
					Ring b; b.pos = e.pos; b.maxAge = 26; b.radius = 280; b.width = 22; b.col = e.col; b.additive = true;
					fx.rings.push_back(b);
					Ring c; c.pos = e.pos; c.maxAge = 16; c.radius = 140; c.width = 16; c.col = Color(255, 255, 255); c.additive = true;
					fx.rings.push_back(c);
				}
				else
				{
					Ring b; b.pos = e.pos; b.maxAge = 34; b.radius = 300; b.width = 26; b.col = Color(15, 12, 22);
					fx.rings.push_back(b);
				}
				for (int n = 0; n < (won ? 34 : 24); ++n)
				{
					Particle q; q.kind = P_CHUNK;
					const float ang = stageRnd(3.4f, 6.0f), sp = stageRnd(2, won ? 10 : 7);
					q.pos = e.pos + Vector2(stageRnd(-12, 12), -2);
					q.vel = Vector2(std::cos(ang) * sp, std::sin(ang) * sp);
					q.gravity = 0.4f; q.drag = 0.985f; q.floor = e.pos.y + stageRnd(-4, 8);
					q.maxLife = stageRnd(40, 80); q.size = stageRnd(2, 4);
					q.col = won ? sand : Color(170, 150, 120); q.col2 = won ? Color(190, 160, 110) : Color(110, 95, 75);
					fx.parts.push_back(q);
				}
				if (won)
					for (int n = 0; n < 30; ++n)
					{
						Particle q; q.kind = P_STREAK;
						const float ang = stageRnd(3.6f, 5.8f), sp = stageRnd(6, 15);
						q.pos = e.pos;
						q.vel = Vector2(std::cos(ang) * sp, std::sin(ang) * sp);
						q.gravity = 0.15f; q.drag = 0.93f; q.maxLife = stageRnd(16, 30); q.size = stageRnd(3, 6);
						q.col = Color(255, 255, 230); q.col2 = e.col; q.additive = true;
						fx.parts.push_back(q);
					}
				else
					for (int n = 0; n < 14; ++n)
					{
						Particle q; q.kind = P_SMOKE;
						const float dir = n % 2 ? 1.f : -1.f;
						q.pos = e.pos + Vector2(dir * stageRnd(0, 20), stageRnd(-6, 0));
						q.vel = Vector2(dir * stageRnd(0.5f, 3.5f), -stageRnd(0.3f, 2.f));
						q.drag = 0.94f; q.maxLife = stageRnd(35, 60); q.size = stageRnd(18, 34); q.grow = 1.08f;
						q.col = Color(150, 135, 110); q.col2 = Color(90, 80, 70);
						fx.parts.push_back(q);
					}
				break;
			}
			case CourtView::SE_TOUCHDOWN:
			{
				// the winning point lands: a dark impact frame (the ball glowing), a flash, the court shaken hard;
				// shock waves along the sand and in the winner's colour, sand blown up and out, sparks
				fx.impact = 4;
				fx.impactBlob = -1;
				fx.flash = 1.f;
				fx.trauma = 1.f;
				fx.punch = std::max(fx.punch, 0.035f);
				const Color sand(236, 214, 165);
				if (e.air)
				{
					airHit(fx, e.pos, e.col, true, 1.7f);
					break;
				}
				Ring a; a.pos = e.pos; a.maxAge = 34; a.radius = 300; a.width = 26; a.flat = true; a.col = sand;
				fx.rings.push_back(a);
				Ring b; b.pos = e.pos; b.maxAge = 22; b.radius = 190; b.width = 22; b.col = Color(255, 255, 255); b.additive = true;
				fx.rings.push_back(b);
				Ring c; c.pos = e.pos; c.maxAge = 40; c.radius = 420; c.width = 30; c.col = e.col; c.additive = true;
				fx.rings.push_back(c);
				for (int n = 0; n < 34; ++n)
				{
					Particle q; q.kind = P_SMOKE;
					const float dir = n % 2 ? 1.f : -1.f;
					q.pos = e.pos + Vector2(dir * stageRnd(0, 30), stageRnd(-8, 0));
					q.vel = Vector2(dir * stageRnd(1.f, 7.f), -stageRnd(0.5f, 4.5f));
					q.drag = 0.94f; q.maxLife = stageRnd(40, 70); q.size = stageRnd(24, 46); q.grow = 1.1f;
					q.col = sand; q.col2 = Color(170, 150, 110);
					fx.parts.push_back(q);
				}
				for (int n = 0; n < 46; ++n)
				{
					Particle q; q.kind = P_CHUNK;
					const float a = stageRnd(3.3f, 6.1f), sp = stageRnd(3, 11);
					q.pos = e.pos + Vector2(stageRnd(-14, 14), -2);
					q.vel = Vector2(std::cos(a) * sp, std::sin(a) * sp);
					q.gravity = 0.4f; q.drag = 0.985f; q.floor = e.pos.y + stageRnd(-4, 8);
					q.maxLife = stageRnd(50, 90); q.size = stageRnd(2, 4);
					q.col = Color(245, 225, 180); q.col2 = Color(190, 160, 110);
					fx.parts.push_back(q);
				}
				for (int n = 0; n < 40; ++n)
				{
					Particle q; q.kind = P_STREAK;
					const float a = stageRnd(3.5f, 5.9f), sp = stageRnd(6, 16);
					q.pos = e.pos;
					q.vel = Vector2(std::cos(a) * sp, std::sin(a) * sp);
					q.gravity = 0.2f; q.drag = 0.93f; q.maxLife = stageRnd(18, 34); q.size = stageRnd(3, 7);
					q.col = Color(255, 255, 230); q.col2 = e.col; q.additive = true;
					fx.parts.push_back(q);
				}
				break;
			}
			case CourtView::SE_SLAM:
			case CourtView::SE_COUNT:
			case CourtView::SE_FIGHT:
			{
				// the VS slams in / a number of the countdown / FIGHT: rings from the middle, sparks, a shake and a flash
				const bool fight = e.kind == CourtView::SE_FIGHT, slam = e.kind == CourtView::SE_SLAM;
				Ring r; r.pos = e.pos; r.maxAge = fight ? 30 : 22; r.radius = fight ? 420 : slam ? 260 : 180;
				r.width = fight ? 30 : 18; r.col = e.col; r.additive = true;
				fx.rings.push_back(r);
				if (fight || slam)
				{
					Ring r2 = r; r2.radius *= 0.6f; r2.maxAge = r.maxAge * 0.8f; r2.col = Color(255, 255, 255);
					fx.rings.push_back(r2);
				}
				const int sparks = fight ? 90 : slam ? 50 : 24;
				for (int n = 0; n < sparks; ++n)
				{
					Particle q; q.kind = P_STREAK;
					const float a = stageRnd(0, 6.283f), sp = stageRnd(5, fight ? 18 : 12);
					q.pos = e.pos;
					q.vel = Vector2(std::cos(a) * sp, std::sin(a) * sp);
					q.gravity = 0.08f; q.drag = 0.92f; q.maxLife = stageRnd(14, 30); q.size = stageRnd(3, 7);
					q.col = Color(255, 250, 220); q.col2 = e.col; q.additive = true;
					fx.parts.push_back(q);
				}
				fx.trauma = std::max(fx.trauma, fight ? 1.f : slam ? 0.9f : 0.45f);
				fx.flash = std::max(fx.flash, fight ? 1.f : slam ? 0.8f : 0.3f);
				// the blobs light up with it: brighter than the light around them
				for (int i = 0; i < v.blobs && i < 4; ++i)
					if (v.blobPos[i].x > -500)
					{
						fx.stageFlash[i] = std::max(fx.stageFlash[i], fight ? 1.f : slam ? 0.7f : 0.45f);
						fx.stageFlashCol[i] = brighter(v.blobColor[i], 0.35f);
					}
				break;
			}
		}
	}
	fx.lastEvent = newest;
}

void RenderManagerSDL::introStep(FxChannel& fx, const CourtView& v)
{
	// start what was asked for (a blob not on screen yet waits), step the running ones, and set off the bursts at
	// their moments
	for (int i = 0; i < 4; ++i)
	{
		if (fx.introAll && i < v.blobs)
			fx.introPending[i] = true;
		if (fx.introPending[i] && i < v.blobs && v.blobPos[i].x > -500)
		{
			fx.introAge[i] = 0;
			fx.introPower[i] = v.blobPower[i];
			fx.introPending[i] = false;
		}
		else if (fx.introAge[i] >= 0 && ++fx.introAge[i] > 90)
			fx.introAge[i] = -1;
	}
	fx.introAll = false;
	for (int i = 0; i < v.blobs && i < 4; ++i)
	{
		const int a = fx.introAge[i];
		if (a < 0)
			continue;
		const float k = v.blobScale[i] * team::powerSize(v.blobPower[i]);
		const float ground = v.stage > 0 ? v.blobGround[i] : v.blobPos[i].y;
		const Vector2 feet(v.blobPos[i].x, ground + 45);
		const Vector2 mid(v.blobPos[i].x, ground + 45 - 44.5f * k);
		auto streaks = [&](int count, Vector2 at, float lo, float hi, float a0, float a1, Color c1, Color c2, float gravity) {
			for (int n = 0; n < count; ++n)
			{
				Particle q; q.kind = P_STREAK;
				const float an = stageRnd(a0, a1), sp = stageRnd(lo, hi);
				q.pos = at;
				q.vel = Vector2(std::cos(an) * sp, std::sin(an) * sp);
				q.gravity = gravity; q.drag = 0.9f; q.maxLife = stageRnd(12, 24); q.size = stageRnd(3, 6);
				q.col = c1; q.col2 = c2; q.additive = true;
				fx.parts.push_back(q);
			}
		};
		auto ring = [&](Vector2 at, float radius, float width, Color c, bool flat, bool add, float age) {
			Ring r; r.pos = at; r.radius = radius; r.width = width; r.col = c; r.flat = flat; r.additive = add; r.maxAge = age;
			fx.rings.push_back(r);
		};
		auto smoke = [&](int count, Color c1, Color c2, float spread, float speed) {
			for (int n = 0; n < count; ++n)
			{
				Particle q; q.kind = P_SMOKE;
				const float dir = n % 2 ? 1.f : -1.f;
				q.pos = feet + Vector2(dir * stageRnd(5, spread) * k, stageRnd(-6, 2));
				q.vel = Vector2(dir * stageRnd(0.5f, speed), stageRnd(-1.4f, -0.2f));
				q.drag = 0.92f; q.maxLife = stageRnd(24, 40); q.size = stageRnd(18, 30) * k; q.grow = 0.9f;
				q.col = c1; q.col2 = c2;
				fx.parts.push_back(q);
			}
		};
		switch (fx.introPower[i])
		{
			case team::POWER_SPRINGER:
				if (a == 14)
				{
					streaks(28, feet, 5, 12, 1.5708f - 0.9f, 1.5708f + 0.9f, Color(230, 250, 255), Color(0, 140, 255), 0);
					ring(feet, 110 * k, 14, Color(140, 230, 255), true, true, 18);
					ring(feet, 70 * k, 10, Color(255, 255, 255), true, true, 14);
					smoke(8, Color(235, 245, 255), Color(150, 200, 255), 25, 3.5f);
				}
				if (a == 34)
				{
					ring(feet, 80 * k, 10, Color(200, 240, 255), true, true, 14);
					smoke(5, Color(220, 230, 240), Color(120, 130, 150), 20, 2.5f);
				}
				break;
			case team::POWER_KOLOSS:
				if (a == 24)
				{
					ring(feet, 240 * k, 22, Color(255, 200, 150), true, true, 26);
					ring(feet, 150 * k, 16, Color(40, 25, 15), true, false, 22);
					for (int n = 0; n < 24; ++n)
					{
						Particle q; q.kind = P_CHUNK;
						q.pos = feet + Vector2(stageRnd(-30, 30) * k, -4);
						q.vel = Vector2(stageRnd(-6, 6), stageRnd(-9, -3));
						q.gravity = 0.5f; q.drag = 0.98f; q.floor = feet.y + stageRnd(0, 8);
						q.maxLife = stageRnd(35, 60); q.size = stageRnd(3, 6);
						q.col = Color(140, 115, 95); q.col2 = Color(60, 45, 35);
						fx.parts.push_back(q);
					}
					smoke(14, Color(170, 145, 125), Color(70, 60, 55), 40, 5.5f);
					fx.trauma = std::max(fx.trauma, 0.9f);
					if (v.stage > 0)
						fx.net[i].target = std::min(5.f, fx.net[i].target + 2);   // the floor gives way
					else
						for (int c = 0; c < 8; ++c)
						{
							Crack cr;
							const float dir = c % 2 ? 1.f : -1.f;
							Vector2 p = feet + Vector2(dir * stageRnd(0, 14), stageRnd(-1, 4));
							const float drift = stageRnd(-1.5f, 2.5f);
							for (int m = 0; m < 6; ++m)
							{
								cr.p[m] = p;
								p = p + Vector2(dir * stageRnd(9, 22), drift + stageRnd(-2.5f, 2.5f));
							}
							fx.cracks.push_back(cr);
						}
				}
				break;
			case team::POWER_BLITZ:
				if (a % 4 == 0 && a < 32)
					fx.armFlash[i] = 3;
				if (a == 12)
				{
					ring(mid, 160 * k, 16, Color(255, 240, 120), false, true, 20);
					streaks(30, mid, 4, 11, 0, 6.283f, Color(255, 255, 220), Color(255, 180, 0), 0.1f);
					fx.flash = std::max(fx.flash, 0.5f);
					fx.trauma = std::max(fx.trauma, 0.35f);
				}
				if (a == 25)
				{
					// the pop at the end of its sound: the charge let go, a shower of sparks
					streaks(48, mid, 7, 19, 0, 6.283f, Color(255, 255, 255), Color(120, 190, 255), 0.35f);
					streaks(26, mid, 4, 10, 3.5f, 5.9f, Color(255, 250, 200), Color(255, 200, 40), 0.3f);
					ring(mid, 230 * k, 18, Color(190, 225, 255), false, true, 16);
					ring(mid, 130 * k, 10, Color(255, 255, 255), false, true, 10);
					fx.flash = std::max(fx.flash, 0.55f);
					fx.trauma = std::max(fx.trauma, 0.4f);
					fx.armFlash[i] = 4;
				}
				break;
			default:
				if (a == 0)
				{
					ring(mid, 90 * k, 12, Color(255, 255, 255), false, true, 16);
					streaks(20, mid, 4, 9, 0, 6.283f, Color(255, 255, 255), Color(255, 210, 80), 0.05f);
				}
				if (a == 6)
					ring(mid, 130 * k, 10, Color(255, 215, 90), false, true, 18);
		}
	}
}

// ---------------------------------------------------------------- the title

namespace
{
	struct V3 { float x, y, z; };
	V3 rotY(V3 p, float a) { const float c = std::cos(a), s = std::sin(a); return {p.x * c + p.z * s, p.y, -p.x * s + p.z * c}; }
	V3 rotX(V3 p, float a) { const float c = std::cos(a), s = std::sin(a); return {p.x, p.y * c - p.z * s, p.y * s + p.z * c}; }
	float clamp01(float x) { return std::max(0.f, std::min(1.f, x)); }
	float easeOut(float x, float p) { return 1 - std::pow(1 - clamp01(x), p); }
	Color mix(const Color& a, const Color& b, float t)
	{
		return Color((int)(a.r + (b.r - a.r) * t), (int)(a.g + (b.g - a.g) * t), (int)(a.b + (b.b - a.b) * t));
	}
	Color scaled(const Color& c, float f)
	{
		return Color((int)std::min(255.f, c.r * f), (int)std::min(255.f, c.g * f), (int)std::min(255.f, c.b * f));
	}
	float frand() { return (float)std::rand() / RAND_MAX; }

	const Color TITLE_BLUE(40, 110, 255), TITLE_RED(255, 50, 30), TITLE_FIRE(255, 120, 20);
	// the title's timeline (seconds from its first frame)
	const float T_SLAM = 0.35f;                 // the 3 lands
	const float T_WORD[2] = {0.6f, 0.78f};      // BLOBBY from the left, VOLLEY from the right, arriving
	const float WORD_RUN = 0.42f;
}

// the menu camera's timing (drawMenuBackground): each shot SHOT seconds, the next fading in over its last FADE
static const float MENU_SHOT = 16.f, MENU_FADE = 3.f;

float RenderManagerSDL::menuStadium() const
{
	if (!mMenuBgTried || !mMenuBg[0])
		return -1.f;
	const int pictures = mMenuBg[1] ? 2 : 1;
	const float STEP = MENU_SHOT - MENU_FADE;
	const float T = (SDL_GetTicks() - mMenuBgStart) / 1000.f;
	const int k = (int)(T / STEP);
	const float into = T - k * STEP;
	const float now = mMenuBgStadium[k % pictures] ? 1.f : 0.f;
	if (k > 0 && into < MENU_FADE)
	{
		const float f = into / MENU_FADE, w = f * f * (3 - 2 * f);
		return (mMenuBgStadium[(k - 1) % pictures] ? 1.f : 0.f) * (1 - w) + now * w;
	}
	return now;
}

void RenderManagerSDL::drawMenuBackground()
{
	// the two wide beaches, one after the other: a slow camera over each (a pan across the beach, drifting
	// a little up and pushing in a little), the next one fading in over it. Never past the beach's sky
	if (!mMenuBgTried)
	{
		mMenuBgTried = true;
		mMenuBgStart = SDL_GetTicks();
		mMenuBgSeed = (unsigned)std::chrono::steady_clock::now().time_since_epoch().count();   // other shots each time
		// which beach first: either, each launch
		const bool second = (mMenuBgSeed >> 7) % 2 == 1;
		const char* names[2] = {"backgrounds/strand1-wide.bmp", "backgrounds/strand2-wide.bmp"};
		for (int k = 0; k < 2; ++k)
		{
			try
			{
				SDL_Surface* s = loadSurface(names[second ? 1 - k : k]);
				if (s->w == 1400 && s->h == 1050)
					mMenuBg[k] = SDL_CreateTextureFromSurface(mRenderer, s);
				mMenuBgStadium[k] = std::string(names[second ? 1 - k : k]).find("strand1") != std::string::npos;
				SDL_FreeSurface(s);
			}
			catch (...)
			{
				mMenuBg[k] = nullptr;
			}
		}
	}
	if (!mMenuBg[0])
	{
		drawImage("background", Vector2(400, 300), Vector2(0, 0));
		return;
	}
	const int pictures = mMenuBg[1] ? 2 : 1;
	const float SHOT = MENU_SHOT, FADE = MENU_FADE, STEP = SHOT - FADE;
	const float T = (SDL_GetTicks() - mMenuBgStart) / 1000.f;
	auto shot = [&](int k, float alpha) {
		SDL_Texture* tex = mMenuBg[k % pictures];
		const float u = std::max(0.f, std::min(1.f, (T - k * STEP) / SHOT));
		// each shot its own way: from a random spot to another nearby, sideways the other way than the last
		auto rnd = [this, k](int salt) {
			unsigned h = (unsigned)k * 2654435761u + (unsigned)salt * 40503u + mMenuBgSeed;
			h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
			return (h & 0xffff) / 65535.f;
		};
		const float dir = k % 2 ? -1.f : 1.f;
		// the part of the 1400 x 1050 picture in view: 760 x 570, pushing in to 720 x 540; its top never
		// above 280 (higher the sky turns into space)
		const float w = 760 - 40 * u, h = w * 0.75f;
		const float TOP = 280, X_LO = w / 2, X_HI = 1400 - w / 2, Y_LO = TOP + h / 2, Y_HI = 1050 - h / 2;
		const float x0 = 380 + rnd(1) * 640, dx = dir * (150 + 110 * rnd(2));
		const float y0 = 590 + rnd(3) * 170, dy = (rnd(4) - 0.5f) * 120;
		const float cx = std::max(X_LO, std::min(X_HI, x0 + dx * (u - 0.5f)));
		const float cy = std::max(Y_LO, std::min(Y_HI, y0 + dy * (u - 0.5f)));
		const float u0 = (cx - w / 2) / 1400, u1 = (cx + w / 2) / 1400, v0 = (cy - h / 2) / 1050, v1 = (cy + h / 2) / 1050;
		SDL_Vertex v[4] = {vtx(0, 0, Color(255, 255, 255), alpha), vtx(800, 0, Color(255, 255, 255), alpha),
			vtx(800, 600, Color(255, 255, 255), alpha), vtx(0, 600, Color(255, 255, 255), alpha)};
		v[0].tex_coord = {u0, v0}; v[1].tex_coord = {u1, v0}; v[2].tex_coord = {u1, v1}; v[3].tex_coord = {u0, v1};
		const int idx[6] = {0, 1, 2, 0, 2, 3};
		SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
		SDL_RenderGeometry(mRenderer, tex, v, 4, idx, 6);
	};
	const int k = (int)(T / STEP);
	const float into = T - k * STEP;
	if (k > 0 && into < FADE)
	{
		shot(k - 1, 1.f);
		const float f = into / FADE;
		shot(k, f * f * (3 - 2 * f));
	}
	else
		shot(k, 1.f);
}

void RenderManagerSDL::drawTitle(Vector2 center)
{
	// BLOBBY VOLLEY in chrome, stacked, lit blue from the left and red from the right like the stage; behind it a
	// big burning 3. Each piece a solid block in perspective (its silhouette stacked behind its front).
	// In: the 3 slams down (flash, shockwave, shake, embers), the words shoot in from both sides and brake hard.
	// Then: a slow heavy drift, the 3 beating like the VS, embers rising off it, a glint over the chrome,
	// lightning over the 3 now and then
	if (!mTitleTex)
	{
		SDL_Surface* s = loadSurface("gfx/title3d.bmp");
		mTitleTex = SDL_CreateTextureFromSurface(mRenderer, s);
		SDL_FreeSurface(s);
		SDL_SetTextureBlendMode(mTitleTex, SDL_BLENDMODE_BLEND);
		mTitleStart = SDL_GetTicks();
		mTitleLast = 0;
	}
	int tw, th;
	SDL_QueryTexture(mTitleTex, nullptr, nullptr, &tw, &th);
	const float t = (SDL_GetTicks() - mTitleStart) / 1000.f;
	const float dt = std::max(0.f, std::min(0.05f, t - mTitleLast));
	const float prev = mTitleLast;
	mTitleLast = t;
	auto crossed = [&](float when) { return prev < when && t >= when; };

	// impacts: the 3's slam, each word's arrival
	const Vector2 threeAt = center + Vector2(TITLE_PIECE[2].x, TITLE_PIECE[2].cy);
	if (crossed(T_SLAM))
	{
		mTitleShake = 1.f;
		for (int k = 0; k < 46; ++k)
		{
			const float a = frand() * 6.283f, sp = 120 + frand() * 380;
			mEmbers.push_back({threeAt + Vector2(std::cos(a), std::sin(a)) * 30.f, Vector2(std::cos(a), std::sin(a)) * sp, 0, 0.5f + frand() * 0.7f, 1.5f + frand() * 2, 0});
		}
	}
	for (int w = 0; w < 2; ++w)
		if (crossed(T_WORD[w]))
		{
			mTitleShake = std::max(mTitleShake, 0.45f);
			const float dir = w == 0 ? 1.f : -1.f;
			const Vector2 tip = center + Vector2(TITLE_PIECE[w].x + dir * 165, TITLE_PIECE[w].cy);
			for (int k = 0; k < 18; ++k)
			{
				const float a = (frand() - 0.5f) * 1.6f;
				const Vector2 d(dir * std::cos(a), std::sin(a));
				mEmbers.push_back({tip, d * (150 + frand() * 300), 0, 0.25f + frand() * 0.35f, 1 + frand() * 1.5f, w == 0 ? 1 : 2});
			}
		}
	mTitleShake = std::max(0.f, mTitleShake - dt * 2.2f);
	const float shake = mTitleShake * mTitleShake;
	center += Vector2(std::sin(t * 91) * 9, std::sin(t * 77 + 1) * 7) * shake;

	const float CAM = 760;
	const float yaw = 0.12f * std::sin(t * 0.37f), pitch = 0.07f * std::sin(t * 0.29f + 1.f) - 0.05f;
	// the 3's heartbeat (like the VS)
	const float ph = std::fmod(t, 1.25f);
	const float beat = t < T_SLAM ? 0.f : std::exp(-ph * ph / 0.003f) + 0.55f * std::exp(-(ph - 0.22f) * (ph - 0.22f) / 0.003f);
	const float flicker = 0.85f + 0.1f * std::sin(t * 23) + 0.06f * std::sin(t * 37 + 2);

	auto project = [&](const V3& p) {
		const float k = CAM / (CAM + p.z);
		return Vector2(center.x + p.x * k, center.y + p.y * k);
	};
	// where each piece is: its middle, its size factor, how visible
	struct Pose { V3 at; float scale, alpha, stretch; bool shown; };
	Pose pose[TITLE_PIECES];
	for (int i = 0; i < TITLE_PIECES; ++i)
	{
		const TitlePiece& P = TITLE_PIECE[i];
		Pose& o = pose[i];
		o.at = {P.x, P.cy, i == 2 ? 70.f : 0.f};
		o.scale = 1; o.alpha = 1; o.stretch = 1; o.shown = true;
		if (i == 2)
		{
			// falling at the camera's face from far up close, faster and faster, then the slam
			const float q = clamp01(t / T_SLAM);
			o.scale = 1 + 3.2f * (1 - q * q);
			o.alpha = clamp01(t / 0.12f);
			const float after = t - T_SLAM;
			if (after > 0)
				o.scale *= 1 - 0.12f * std::exp(-after * 9) * std::cos(after * 26);
			o.scale *= 1 + 0.045f * beat;
		}
		else
		{
			// shooting in from its side: fast, braking hard just before its place
			const float u = (t - (T_WORD[i] - WORD_RUN)) / WORD_RUN;
			o.shown = u > 0;
			const float dir = i == 0 ? -1.f : 1.f;
			o.at.x += dir * 760 * (1 - easeOut(u, 3.2f));
			o.stretch = 1 + 0.5f * (1 - easeOut(u, 2.f)) * (u < 1);
			const float after = t - T_WORD[i];
			if (after > 0)
				o.stretch = 1 - 0.06f * std::exp(-after * 10) * std::cos(after * 30);
		}
	}
	auto corner = [&](int i, float lx, float ly, float z) {
		const Pose& o = pose[i];
		V3 p = {o.at.x + lx * o.scale * o.stretch, o.at.y + ly * o.scale / std::sqrt(o.stretch), o.at.z + z};
		return rotX(rotY(p, yaw), pitch);
	};
	auto quad = [&](int i, float z, float grow, int u0, int v0, int w, int h, float div, const Color& left, const Color& right,
		float alpha) {
		const TitlePiece& P = TITLE_PIECE[i];
		const float hw = w / 2.f / div * grow, hh = h / 2.f / div * grow;
		const float U0 = (float)u0 / tw, V0 = (float)v0 / th, U1 = (float)(u0 + w) / tw, V1 = (float)(v0 + h) / th;
		const V3 c[4] = {corner(i, -hw, -hh, z), corner(i, hw, -hh, z), corner(i, hw, hh, z), corner(i, -hw, hh, z)};
		SDL_Vertex v[4];
		const float uv[4][2] = {{U0, V0}, {U1, V0}, {U1, V1}, {U0, V1}};
		for (int k = 0; k < 4; ++k)
		{
			const Vector2 q = project(c[k]);
			v[k] = vtx(q.x, q.y, k == 0 || k == 3 ? left : right, alpha);
			v[k].tex_coord.x = uv[k][0];
			v[k].tex_coord.y = uv[k][1];
		}
		const int idx[6] = {0, 1, 2, 0, 2, 3};
		SDL_RenderGeometry(mRenderer, mTitleTex, v, 4, idx, 6);
		(void)P;
	};

	// ---- behind it: a band of the four characters' elements, across the screen, fading out above and below.
	// Each its own picture scrolling sideways, strongest in its own part of the band: BLITZ's storm on the left,
	// SPRINGER's wind and NORMAL's gold through the middle, KOLOSS's magma behind the 3. One after the other
	// surges: it flares up and spreads over the whole band
	{
		if (!mTitleBg)
		{
			SDL_Surface* bs = loadSurface("gfx/titlebg.bmp");
			mTitleBg = SDL_CreateTextureFromSurface(mRenderer, bs);
			SDL_FreeSurface(bs);
		}
		int bw, bh;
		SDL_QueryTexture(mTitleBg, nullptr, nullptr, &bw, &bh);
		const float PER = 3.6f, START = 2.2f;
		int surgeOf = -1;
		float surge = 0;
		if (t > START)
		{
			const float c = t - START;
			surgeOf = (int)(c / PER) % 4;
			const float u = std::fmod(c, PER);
			surge = u < 0.25f ? u / 0.25f : std::max(0.f, 1 - (u - 0.25f) / 1.8f);
			if (surgeOf == 1 && crossed(START + std::floor(c / PER) * PER))
				mTitleShake = std::max(mTitleShake, 0.5f);   // the koloss: a jolt
		}
		auto surgeFor = [&](int e) { return surgeOf == e ? surge : 0.f; };
		// the band comes up with the 3's slam
		const float in = clamp01((t - T_SLAM + 0.1f) / 0.5f);
		const float BAND_Y = center.y - 4, BAND_H = 300, SPAN = 800;
		const int LAYERS = 6;   // smoke, storm clouds, magma, wind, gold, lightning
		auto band = [&](int layer, float scroll, float alpha, float mid, float reach, float surgeK, SDL_BlendMode mode, bool flip,
			float wave = 0) {
			const float V0 = (layer * bh / (float)LAYERS + 0.5f) / bh, V1 = ((layer + 1) * bh / (float)LAYERS - 0.5f) / bh;
			const int ROWS = wave > 0 ? 16 : 8;
			// columns every 40 px, split where the picture wraps round
			std::vector<std::pair<float, float>> cols;   // x, u
			for (float x = -20; x <= 820; x += 40)
			{
				const float uu = (x + scroll) / SPAN;
				const float u = uu - std::floor(uu);
				if (!cols.empty())
				{
					const float pu = cols.back().second;
					if (u < pu)
					{
						// the seam between the two: end this strip at u 1, start the next at u 0
						const float xs = x - u * SPAN;
						cols.push_back({xs, 1.f});
						cols.push_back({xs, -1.f});   // marks a new strip
						cols.push_back({xs, 0.f});
					}
				}
				cols.push_back({x, u});
			}
			std::vector<SDL_Vertex> v;
			std::vector<int> idx;
			auto flush = [&]() {
				if (!idx.empty())
				{
					SDL_SetTextureBlendMode(mTitleBg, mode);
					SDL_RenderGeometry(mRenderer, mTitleBg, v.data(), (int)v.size(), idx.data(), (int)idx.size());
				}
				v.clear();
				idx.clear();
			};
			int colsInStrip = 0;
			for (const auto& cu : cols)
			{
				if (cu.second < 0)
				{
					flush();
					colsInStrip = 0;
					continue;
				}
				const float x = cu.first;
				// its own part of the band; on its surge it reaches further
				const float d = (x - mid) / (reach * (1 + 1.2f * surgeK));
				const float w = std::exp(-d * d);
				for (int r = 0; r <= ROWS; ++r)
				{
					const float f = (float)r / ROWS;
					const float fade = std::pow(std::sin(3.14159f * f), 1.6f);
					float y = BAND_Y - BAND_H / 2 + BAND_H * f;
					// flowing: the streams bending and swelling as they go (the picture drawn out of place)
					float sw = 0, swell = 1;
					if (wave > 0)
					{
						// buffeting, not flowing: a small quick shudder, gusts of brightness racing through
						sw = wave * (std::sin(x * 0.004f + t * 3.1f + f * 2.f) + 0.5f * std::sin(t * 9.f + f * 5.f));
						swell = 0.6f + 0.4f * std::pow(0.5f + 0.5f * std::sin(x * 0.008f - t * 7.f + f), 2.f);
					}
					// the wind's band is tilted a little: it blows from top right to bottom left
					if (wave > 0)
						sw -= (x - 400) * 0.07f;
					y += sw;
					SDL_Vertex q = vtx(x, y, Color(255, 255, 255), alpha * fade * w * in * swell);
					q.tex_coord.x = cu.second;
					q.tex_coord.y = flip ? V1 + (V0 - V1) * f : V0 + (V1 - V0) * f;
					v.push_back(q);
				}
				if (colsInStrip > 0)
				{
					const int b = (int)v.size() - 2 * (ROWS + 1);
					for (int r = 0; r < ROWS; ++r)
					{
						const int a0 = b + r, a1 = b + r + 1, c0 = b + ROWS + 1 + r, c1 = c0 + 1;
						idx.push_back(a0); idx.push_back(c0); idx.push_back(a1);
						idx.push_back(a1); idx.push_back(c0); idx.push_back(c1);
					}
				}
				++colsInStrip;
			}
			flush();
			SDL_SetTextureBlendMode(mTitleBg, SDL_BLENDMODE_BLEND);
		};
		// lightning strikes: now and then, in quick succession on blitz's surge; each a sudden flash, a fast
		// fade and a second flicker, each showing other bolts
		if (t >= mStrikeNext && t > T_SLAM)
		{
			mStrikeAt = t;
			mStrikeOff = frand() * SPAN;
			mStrikeNext = t + (surgeFor(0) > 0.15f ? 0.12f + frand() * 0.2f : 1.2f + frand() * 2.4f);
		}
		const float su = t - mStrikeAt;
		const float strike = su < 0 ? 0.f : std::exp(-su * 16) + (su > 0.07f ? 0.7f * std::exp(-(su - 0.07f) * 20) : 0.f);
		const float gust = surgeFor(2);
		// the wind's way so far: its speed changes with the gust, so it is added up, never jumps
		// a storm: fast, never steady, and now and then a blast
		if (t >= mBlastNext)
		{
			mBlastAt = t;
			mBlastNext = t + 1.4f + frand() * 2.2f;
		}
		const float bu = t - mBlastAt;
		const float blast = bu < 0 ? 0.f : std::min(1.f, bu / 0.12f) * std::exp(-std::max(0.f, bu - 0.12f) * 2.5f);
		const float gusty = 1 + 0.3f * std::sin(t * 2.3f) * std::sin(t * 0.9f + 1) + 0.15f * std::sin(t * 5.1f) + 0.8f * blast;
		const float storm = std::min(1.f, gust + 0.6f * blast);
		mWindA += dt * (1700 + 2200 * gust) * gusty;
		mWindB += dt * (1200 + 1600 * gust) * gusty;
		// smoke over the beach, darkest in the middle of the band
		band(0, t * 10, 0.9f, 400, 1e6f, 0, SDL_BLENDMODE_BLEND, false);
		// koloss: the magma's glowing seams behind the 3, flaring with the 3's beat
		band(2, t * 5, 0.22f + 0.22f * beat + 0.6f * surgeFor(1), 610, 170, surgeFor(1), SDL_BLENDMODE_ADD, false);
		// normal: shafts of gold, warm at the heart
		band(4, t * 12, 0.35f + 0.55f * surgeFor(3), 400, 170, surgeFor(3), SDL_BLENDMODE_ADD, false);
		// blitz: the storm on the left, its clouds lit from inside by each strike, and the bolts themselves
		band(1, -t * 22, 0.3f + 0.35f * surgeFor(0) + 0.6f * strike, 150, 170, surgeFor(0), SDL_BLENDMODE_ADD, false);
		band(5, mStrikeOff, 1.3f * strike, 150, 170, surgeFor(0), SDL_BLENDMODE_ADD, false);
		// springer: wind streaming through the lower middle, two layers at different speeds
		band(3, mWindA, 0.22f + 0.3f * storm, 330, 260, storm, SDL_BLENDMODE_ADD, false, 2 + 3 * storm);
		band(3, mWindB + 300, 0.13f + 0.22f * storm, 330, 260, storm, SDL_BLENDMODE_ADD, true, 3 + 3 * storm);
		// what the storm carries: sand, leaves and twigs whipping through, tumbling
		if (t > T_SLAM)
		{
			mDebrisAcc += dt * (14 + 110 * storm);
			while (mDebrisAcc > 1)
			{
				mDebrisAcc -= 1;
				const float sp = (1300 + frand() * 900) * (1 + 0.6f * storm);
				const int kind = frand() < 0.6f ? 0 : frand() < 0.7f ? 1 : 2;   // sand, a leaf, a twig
				mDebris.push_back({Vector2(830 + frand() * 80, BAND_Y - 110 + frand() * 220), Vector2(-sp, sp * 0.07f), 0,
					1.2f, kind == 0 ? 1.5f + frand() * 1.2f : 5.f + frand() * 4, kind});
			}
		}
		for (auto& e : mDebris)
		{
			e.age += dt;
			e.v.y += std::sin(e.age * 13 + e.size * 7) * 900 * dt;   // flung about
			e.pos += e.v * dt;
			const float d = (e.pos.x - 330) / (380 * (1 + storm));
			const float a = std::exp(-d * d) * in;
			const float y = (e.pos.y - BAND_Y) / (BAND_H * 0.5f);
			const float al = a * std::max(0.f, 1 - y * y);
			if (al <= 0.01f)
				continue;
			if (e.kind == 0)
				drawStreak(e.pos, Vector2(-1, 0.07f), 30, e.size, Color(240, 225, 190), 0.85f * al, true);
			else
			{
				const float r = e.age * (e.kind == 1 ? 17 : 23) + e.size;
				const Vector2 q(std::cos(r), std::sin(r) * 0.6f);
				const Color col = e.kind == 1 ? Color(140, 190, 80) : Color(170, 130, 85);
				drawStreak(e.pos, Vector2(-1, 0.07f), 70, e.size * 0.7f, Color(200, 230, 255), 0.3f * al, true);
				drawThickLine(e.pos - q * e.size, e.pos + q * e.size, e.kind == 1 ? e.size * 0.9f : 2.2f, col, al, false);
				drawThickLine(e.pos - q * e.size * 0.6f, e.pos + q * e.size * 0.6f, 1.2f, Color(230, 255, 190), 0.5f * al, true);
			}
		}
		mDebris.erase(std::remove_if(mDebris.begin(), mDebris.end(), [](const TitleEmber& e) { return e.pos.x < -40; }), mDebris.end());
	}

	// the glows first, added light: the 3 burning, the words lit blue and red
	SDL_SetTextureBlendMode(mTitleTex, SDL_BLENDMODE_ADD);
	for (int i = TITLE_PIECES - 1; i >= 0; --i)
	{
		const TitlePiece& P = TITLE_PIECE[i];
		if (!pose[i].shown)
			continue;
		const float div = (float)TITLE_SCALE / TITLE_GLOW_DOWN;
		if (i == 2)
			quad(i, 0, 1.12f + 0.08f * beat, P.glowX, P.glowY, P.glowW, P.glowH, div, TITLE_FIRE, TITLE_FIRE,
				pose[i].alpha * (0.55f + 0.45f * beat) * flicker);
		else
			quad(i, 0, 1.05f, P.glowX, P.glowY, P.glowW, P.glowH, div, TITLE_BLUE, TITLE_RED, 0.5f);
	}
	SDL_SetTextureBlendMode(mTitleTex, SDL_BLENDMODE_BLEND);
	if (t > T_SLAM)
	{
		// the slam: a flash and a shockwave around the 3
		const float u = t - T_SLAM;
		if (u < 0.6f)
		{
			drawShock(threeAt, 60 + 420 * easeOut(u / 0.6f, 2.f), 26 * (1 - u / 0.6f) + 4, false, Color(255, 190, 90), 0.9f * (1 - u / 0.6f), true);
			drawGlow(threeAt, 520 * (1 - u * 0.6f), Color(255, 160, 60), 0.9f * std::exp(-u * 6), true);
		}
	}

	// the blocks: the words, then TEAM over the top of Blobby; per piece its silhouettes from the
	// back, the first one around the front in the edge colour, then the front
	const int DEPTH = 18;
	const float DZ = 1.5f;
	const int order[3] = {1, 0, 2};
	for (int n = 0; n < TITLE_PIECES; ++n)
	{
		const int i = order[n];
		const TitlePiece& P = TITLE_PIECE[i];
		if (!pose[i].shown)
			continue;
		const float a = pose[i].alpha;
		const bool three = i == 2;
		for (int k = DEPTH; k >= 0; --k)
		{
			const float deep = k / (float)DEPTH;
			Color l, r;
			if (three)
			{
				l = r = k <= 1 ? scaled(TITLE_FIRE, 1.1f + 0.3f * beat) : scaled(Color(120, 30, 6), 1 - 0.6f * deep);
			}
			else if (k <= 1)
			{
				l = TITLE_BLUE; r = TITLE_RED;
			}
			else
			{
				// dark steel, with a little of the edge light on it near the front
				const float lit = std::max(0.f, 1 - deep * 2.5f) * 0.45f;
				l = mix(Color(26, 30, 44), TITLE_BLUE, lit);
				r = mix(Color(26, 30, 44), TITLE_RED, lit);
				l = scaled(l, 1 - 0.5f * deep);
				r = scaled(r, 1 - 0.5f * deep);
			}
			quad(i, k * DZ, 1, P.sideX, P.y, P.w, P.h, (float)TITLE_SCALE, l, r, a);
		}
		quad(i, -0.1f, 1, P.frontX, P.y, P.w, P.h, (float)TITLE_SCALE, Color(255, 255, 255), Color(255, 255, 255), a);
		if (P.ballR > 0 && !mBall.empty())
		{
			// the ball for the O, like the original's: turning slowly, rolling in with its word
			const float rolled = (pose[i].at.x - P.x) / P.ballR;
			float rot = t * 1.1f - rolled;
			rot = std::fmod(rot, 6.2831853f);
			if (rot < 0)
				rot += 6.2831853f;
			SDL_Texture* ball = mBall[(int)(rot / 6.2831853f * 16) % 16];
			const float r = P.ballR * 1.02f;
			const V3 c[4] = {corner(i, P.ballX - r, P.ballY - r, -0.3f), corner(i, P.ballX + r, P.ballY - r, -0.3f),
				corner(i, P.ballX + r, P.ballY + r, -0.3f), corner(i, P.ballX - r, P.ballY + r, -0.3f)};
			SDL_Vertex v[4];
			const float uv[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
			for (int k = 0; k < 4; ++k)
			{
				const Vector2 q = project(c[k]);
				v[k] = vtx(q.x, q.y, Color(255, 255, 255), a);
				v[k].tex_coord.x = uv[k][0];
				v[k].tex_coord.y = uv[k][1];
			}
			const int idx[6] = {0, 1, 2, 0, 2, 3};
			SDL_RenderGeometry(mRenderer, ball, v, 4, idx, 6);
		}
		// the glint over the chrome: a band of light passing over each word, now and then
		if (!three)
		{
			const float g = std::fmod(t - 1.6f - i * 0.12f, 4.5f);
			if (t > 1.6f && g < 0.7f)
			{
				const float pos = -1.2f + 2.4f * (g / 0.7f);
				const int S = 10;
				SDL_Vertex sv[(S + 1) * 2];
				int si[S * 6];
				const float hw = P.w / 2.f / TITLE_SCALE, hh = P.h / 2.f / TITLE_SCALE;
				const float U0 = (float)P.frontX / tw, V0 = (float)P.y / th, U1 = (float)(P.frontX + P.w) / tw, V1 = (float)(P.y + P.h) / th;
				for (int k = 0; k <= S; ++k)
				{
					const float f = (float)k / S;
					for (int row = 0; row < 2; ++row)
					{
						// slanted like the letters: the band leans
						const float x = -hw + 2 * hw * f, y = row == 0 ? -hh : hh;
						const float d = (f * 2 - 1 + (row == 0 ? 0.12f : -0.12f) - pos) / 0.16f;
						SDL_Vertex& q = sv[k * 2 + row];
						const Vector2 pp = project(corner(i, x, y, -0.2f));
						q = vtx(pp.x, pp.y, Color(255, 255, 255), 0.85f * std::exp(-d * d));
						q.tex_coord.x = U0 + (U1 - U0) * f;
						q.tex_coord.y = row == 0 ? V0 : V1;
					}
				}
				for (int k = 0; k < S; ++k)
				{
					const int o = k * 2;
					const int q[6] = {o, o + 2, o + 3, o, o + 3, o + 1};
					for (int j = 0; j < 6; ++j)
						si[k * 6 + j] = q[j];
				}
				SDL_SetTextureBlendMode(mTitleTex, SDL_BLENDMODE_ADD);
				SDL_RenderGeometry(mRenderer, mTitleTex, sv, (S + 1) * 2, si, S * 6);
				SDL_SetTextureBlendMode(mTitleTex, SDL_BLENDMODE_BLEND);
			}
		}
		else if (t > T_SLAM + 1.5f)
		{
			// lightning over the 3 now and then, a quick double crackle
			const float c = std::fmod(t - T_SLAM - 1.5f, 5.5f);
			if (c < 0.28f && std::fmod(c, 0.1f) < 0.06f)
			{
				const float s3 = P.h / 2.f / TITLE_SCALE;
				const Vector2 m = project(corner(i, 0, 0, 0));
				for (int b = 0; b < 2; ++b)
				{
					const Vector2 from = m + Vector2((frand() - 0.5f) * 140, -s3 * (0.6f + frand() * 0.4f));
					const Vector2 to = m + Vector2((frand() - 0.5f) * 160, s3 * (0.3f + frand() * 0.6f));
					drawBolt(from, to, Color(200, 220, 255), 1);
				}
			}
		}
	}

	// streaks behind the words as they shoot in
	for (int w = 0; w < 2; ++w)
	{
		const float u = (t - (T_WORD[w] - WORD_RUN)) / WORD_RUN;
		if (u <= 0 || u > 1.25f)
			continue;
		const float fade = u < 1 ? 1.f : 1 - (u - 1) / 0.25f;
		const float dir = w == 0 ? 1.f : -1.f;
		const Vector2 m = project(corner(w, 0, 0, 0));
		const Color col = w == 0 ? TITLE_BLUE : TITLE_RED;
		for (int k = 0; k < 7; ++k)
		{
			const float y = (k - 3) * 11.f;
			const float len = (260 + 60 * std::sin(k * 1.7f)) * (1 - easeOut(u, 2.f)) + 30;
			drawStreak(m + Vector2(-dir * 150, y), Vector2(dir, 0), len, 4, col, 0.8f * fade, true);
		}
	}

	// embers: rising off the 3 all the time, bursting at the impacts
	if (t > T_SLAM)
	{
		mEmberAcc += dt * 16;
		while (mEmberAcc > 1)
		{
			mEmberAcc -= 1;
			const float s3 = TITLE_PIECE[2].h / 2.f / TITLE_SCALE;
			mEmbers.push_back({threeAt + Vector2((frand() - 0.5f) * 150, s3 * (frand() * 1.6f - 0.6f)),
				Vector2((frand() - 0.5f) * 30, -40 - frand() * 60), 0, 1.2f + frand() * 1.6f, 1 + frand() * 1.6f, 0});
		}
	}
	for (auto& e : mEmbers)
	{
		e.age += dt;
		e.v.y -= 30 * dt;
		e.v.x += std::sin(e.age * 5 + e.pos.y * 0.05f) * 25 * dt;
		e.v = e.v * (1 - 1.6f * dt);
		e.pos += e.v * dt;
		const float a = 1 - e.age / e.life;
		if (a <= 0)
			continue;
		const Color col = e.kind == 1 ? Color(140, 190, 255) : e.kind == 2 ? Color(255, 140, 110) : Color(255, 170 - (int)(90 * (1 - a)), 60);
		Vector2 d = e.v;
		const float sp = std::sqrt(d.x * d.x + d.y * d.y);
		d = sp > 1 ? d * (1 / sp) : Vector2(0, -1);
		drawStreak(e.pos, d, std::max(3.f, sp * 0.05f), e.size, col, a, true);
	}
	mEmbers.erase(std::remove_if(mEmbers.begin(), mEmbers.end(), [](const TitleEmber& e) { return e.age >= e.life; }), mEmbers.end());
}
