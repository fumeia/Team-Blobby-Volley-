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

/**
 * @file SoundManager.h
 * @brief Contains a class which loads and plays sound
 */

#pragma once

#include <SDL.h>
#include <algorithm>
#include <string>
#include <map>
#include <vector>
#include "BlobbyDebug.h"

/// \brief struct for holding sound data
struct Sound : public ObjectCounter<Sound>
{
	Sound(const Uint8* data_, int length_, float volume_);

	const Uint8* getCurrentSample() const;
	int advance(int amount);
	bool done() const;

	const Uint8* data = nullptr;
	int length = 0;
	int position = 0;
	float volume = 1.f;
	unsigned id = 0;                  // to fade it out (SoundManager::fadeOut)
	float pan = 0.f;                  // -1 left .. 1 right (SoundManager::panOf), 0 the middle
	bool loop = false;                // starts again at its end (an ambience bed) until faded out
	bool ambient = false;             // under the ambience volume (SoundManager::setAmbience)
	float gain = 1.f, target = 1.f;   // a loop's volume, gliding to target (SoundManager::setLoopVolume)
	int fadeTotal = 0, fadeLeft = 0;  // fading out: bytes, 0 when not
};

/*! \class SoundManager
	\brief class managing game sound.
	\details Managing loading, converting to target format, muting, setting volume
			and, of couse, playing of sounds.
*/
class SoundManager : public ObjectCounter<SoundManager>
{
	public:
		explicit SoundManager();
		~SoundManager();

		/// pan: where it is heard, -1 left .. 1 right (panOf), 0 the middle
		bool playSound(const std::string& filename, float volume, float pan = 0.f);
		/// a sound that may have to stop early (a hover, as long as a key is held): its id, 0 if it does not play
		unsigned startSound(const std::string& filename, float volume, float pan = 0.f);
		/// the pan for something at x on a court width wide: left to right, gently (PAN_WIDTH: at the far edge the
		/// other ear is about 4.5 dB quieter, the side clear but never one-sided, also on headphones)
		static float panOf(float x, float width)
		{
			const float u = width > 0 ? x / width * 2 - 1 : 0.f;
			return std::max(-1.f, std::min(1.f, u)) * PAN_WIDTH;
		}
		static constexpr float PAN_WIDTH = 0.3f;
		/// the ambience (Ambience.h): a loop (volume 1 times gain, gliding: setLoopVolume) and one-off sounds, all
		/// under the ambience volume
		unsigned startLoop(const std::string& filename, float gain, float pan = 0.f);
		void setLoopVolume(unsigned id, float gain);
		unsigned playAmbient(const std::string& filename, float volume, float pan = 0.f);
		/// still playing (a loop not started while muted, or one faded out, is not)
		bool playing(unsigned id) const;
		void setAmbience(float volume) { mAmbience = std::max(0.f, std::min(1.f, volume)); }
		/// stereo sound (config stereo_sound): off, every sound is in the middle
		void setStereo(bool stereo) { mStereo = stereo; }
		/// ends a sound from startSound with a short fade (no click); nothing if it is over
		void fadeOut(unsigned id, float seconds = 0.04f);
		void setVolume(float volume);
		void setMute(bool mute);

		// Known Sounds
		static constexpr const char* IMPACT  = "sounds/bums.wav";
		static constexpr const char* WHISTLE = "sounds/pfiff.wav";
		static constexpr const char* CHAT    = "sounds/chat.wav";

	private:

		SDL_AudioDeviceID mAudioDevice = 0;

		/// This maps filenames to sound buffers, which are always in
		/// target format
		std::map<std::string, std::vector<Uint8>> mSoundCache;
		std::vector<Sound> mPlayingSound;
		unsigned mNextId = 1;
		SDL_AudioSpec mAudioSpec;

		float mVolume;
		bool mMute;
		bool mStereo = true;
		float mAmbience = 1.f;
		unsigned start(const std::string& filename, float volume, float pan, bool loop, bool ambient);
		std::vector<float> mMix;   // the mixing buffer (16 bit stereo: each sound's own left and right gain)

		void handleCallback(Uint8* stream, int length);

		std::vector<Uint8> loadSound(const std::string& filename) const;
		static void playCallback(void* sound_mgr, Uint8* stream, int length);
};
