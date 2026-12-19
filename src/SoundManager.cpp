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
#include "SoundManager.h"

#include <cmath>

/* includes */
#include <iostream>
#include <cassert>

#include "FileRead.h"

/* implementation */

namespace {
	struct WavDeleter
	{
		void operator()(Uint8* ptr)
		{
			SDL_FreeWAV(ptr);
		}
	};

	using WavPtr = std::unique_ptr<Uint8, WavDeleter>;

	/// Struct that collects all data from reading a sound file.
	struct WavData {
		WavPtr Buffer;
		unsigned Length;
		SDL_AudioSpec Spec;
	};


	/// Reads in an entire WAV file and returns the audio samples in the original
	/// format.
	WavData readSoundFile(const std::string& filename)
	{
		// read the entire file into memory
		FileRead file(filename);
		int fileLength = file.length();
		auto fileBuffer = file.readRawBytes( fileLength );
		file.close();

		// prepare output variables
		SDL_AudioSpec newSoundSpec;
		Uint32 newSoundLength = 0;
		Uint8* temp = nullptr;

		// Do the actual file decoding.
		// Note: rwops is always closed by this function
		SDL_RWops* rwops = SDL_RWFromMem(fileBuffer.data(), fileLength);
		if (!SDL_LoadWAV_RW(rwops, 1, &newSoundSpec, &temp, &newSoundLength))
			BOOST_THROW_EXCEPTION(FileLoadException(filename));

		return {WavPtr(temp), newSoundLength, newSoundSpec};
	}

	/// Clips the value between 0 and 1, ensuring a valid volume value.
	float clip_volume(float vol) {
		return std::min(1.f, std::max(0.f, vol));
	}
}

const Uint8* Sound::getCurrentSample() const {
	return data + position;
}

int Sound::advance(int amount) {
	if(position + amount > length) {
		amount = length - position;
	}
	position += amount;
	return amount;
}

bool Sound::done() const {
	return position >= length;
}

Sound::Sound(const Uint8* data_, int length_, float volume_) :
	data(data_), length(length_), volume(clip_volume(volume_))
{
}

std::vector<Uint8> SoundManager::loadSound(const std::string& filename) const
{
	auto newSound = readSoundFile(filename);

	// check if current audio format is target format
	if (newSound.Spec.freq == mAudioSpec.freq &&
		newSound.Spec.format == mAudioSpec.format &&
		newSound.Spec.channels == mAudioSpec.channels)
	{
		std::vector<Uint8> result(newSound.Buffer.get(), newSound.Buffer.get() + newSound.Length);
		return result;
	}
	else	// otherwise, convert audio
	{
		SDL_AudioCVT conversionStructure;
		if (!SDL_BuildAudioCVT(&conversionStructure,
			newSound.Spec.format, newSound.Spec.channels, newSound.Spec.freq,
			mAudioSpec.format, mAudioSpec.channels, mAudioSpec.freq))
				BOOST_THROW_EXCEPTION ( FileLoadException(filename) );

		// allocate new sound buffer as a vector, and put the corresponding pointers into
		// the conversion structure
		std::vector<Uint8> result(newSound.Length * conversionStructure.len_mult);
		std::copy(newSound.Buffer.get(), newSound.Buffer.get() + newSound.Length, result.begin());

		conversionStructure.buf = result.data();
		conversionStructure.len = newSound.Length;

		if (SDL_ConvertAudio(&conversionStructure))
			BOOST_THROW_EXCEPTION ( FileLoadException(filename) );

		result.resize(conversionStructure.len_cvt);

		return result;
	}
}

bool SoundManager::playSound(const std::string& filename, float volume, float pan)
{
	return startSound(filename, volume, pan) != 0 || (mAudioDevice != 0 && mMute);
}

void SoundManager::fadeOut(unsigned id, float seconds)
{
	if (mAudioDevice == 0 || id == 0)
		return;
	const int frame = SDL_AUDIO_BITSIZE(mAudioSpec.format) / 8 * mAudioSpec.channels;
	const int bytes = std::max(1, int(seconds * mAudioSpec.freq)) * frame;
	SDL_LockAudioDevice(mAudioDevice);
	for (auto& sound : mPlayingSound)
		if (sound.id == id && sound.fadeTotal == 0)
			sound.fadeTotal = sound.fadeLeft = bytes;
	SDL_UnlockAudioDevice(mAudioDevice);
}

unsigned SoundManager::startSound(const std::string& filename, float volume, float pan)
{
	return start(filename, volume, pan, false, false);
}

unsigned SoundManager::startLoop(const std::string& filename, float gain, float pan)
{
	const unsigned id = start(filename, 1.f, pan, true, true);
	setLoopVolume(id, gain);
	return id;
}

unsigned SoundManager::playAmbient(const std::string& filename, float volume, float pan)
{
	return start(filename, volume, pan, false, true);
}

void SoundManager::setLoopVolume(unsigned id, float gain)
{
	if (mAudioDevice == 0 || id == 0)
		return;
	SDL_LockAudioDevice(mAudioDevice);
	for (auto& sound : mPlayingSound)
		if (sound.id == id)
			sound.target = std::max(0.f, gain);
	SDL_UnlockAudioDevice(mAudioDevice);
}

bool SoundManager::playing(unsigned id) const
{
	if (mAudioDevice == 0 || id == 0)
		return false;
	SDL_LockAudioDevice(mAudioDevice);
	bool found = false;
	for (const auto& sound : mPlayingSound)
		if (sound.id == id && !(sound.fadeTotal > 0 && sound.fadeLeft <= 0))
			found = true;
	SDL_UnlockAudioDevice(mAudioDevice);
	return found;
}

unsigned SoundManager::start(const std::string& filename, float volume, float pan, bool loop, bool ambient)
{
	if (mAudioDevice == 0)
		return 0;

	// everything is fine, so we return true,
	// but we don't need to play the sound
	if( mMute )
		return 0;
	unsigned id = 0;
	try
	{
		auto cached_sound = mSoundCache.find(filename);
		if (cached_sound == mSoundCache.end())
		{
			auto inserted = mSoundCache.insert({filename, loadSound(filename)});
			cached_sound = inserted.first;
		}
		const auto& buffer = cached_sound->second;
		SDL_LockAudioDevice(mAudioDevice);
		mPlayingSound.emplace_back(buffer.data(), buffer.size(), volume);
		id = mPlayingSound.back().id = mNextId++;
		mPlayingSound.back().pan = std::max(-1.f, std::min(1.f, pan));
		mPlayingSound.back().loop = loop;
		mPlayingSound.back().ambient = ambient;
		if (loop)
			mPlayingSound.back().gain = mPlayingSound.back().target = 0.f;   // glides in
		if (mNextId == 0)
			mNextId = 1;
		SDL_UnlockAudioDevice(mAudioDevice);
	}
	catch (const FileLoadException& exception)
	{
		std::cerr << "Warning: " << exception.what() << std::endl;
		return 0;
	}
	return id;
}

void SoundManager::playCallback(void* sound_mgr, Uint8* stream, int length)
{
	reinterpret_cast<SoundManager*>(sound_mgr)->handleCallback(stream, length);
}

void SoundManager::handleCallback(Uint8* stream, int length) {
	SDL_memset(stream, 0, length);
	const bool s16 = mAudioSpec.format == AUDIO_S16SYS && mAudioSpec.channels == 2;
	if (!s16)
	{
		// another format than asked for: SDL mixes, no stereo placing
		int volume = int(SDL_MIX_MAXVOLUME * mVolume);
		const int frame = SDL_AUDIO_BITSIZE(mAudioSpec.format) / 8 * mAudioSpec.channels;
		for (auto& sound : mPlayingSound)
		{
			const float v = sound.volume * (sound.ambient ? mAmbience : 1.f) * (sound.loop ? sound.target : 1.f);
			if (sound.fadeTotal == 0)
			{
				auto start = sound.getCurrentSample();
				auto avail = sound.advance(length);
				SDL_MixAudioFormat(stream, start, mAudioSpec.format, avail, int(volume * v));
				if (sound.loop && sound.done())
				{
					sound.position = 0;
					auto more = sound.advance(length - avail);
					SDL_MixAudioFormat(stream + avail, sound.data, mAudioSpec.format, more, int(volume * v));
				}
				continue;
			}
			// fading out: mixed in small pieces, each a little quieter, then it is over
			int off = 0;
			while (off < length && !sound.done() && sound.fadeLeft > 0)
			{
				const int piece = std::min({64 * frame, length - off, sound.fadeLeft});
				auto start = sound.getCurrentSample();
				const int avail = sound.advance(piece);
				if (avail <= 0)
					break;
				const float g = sound.fadeLeft / float(sound.fadeTotal);
				SDL_MixAudioFormat(stream + off, start, mAudioSpec.format, avail, int(volume * sound.volume * g));
				off += avail;
				sound.fadeLeft -= avail;
			}
			if (sound.fadeLeft <= 0)
				sound.position = sound.length;
		}
	}
	else
	{
		// 16 bit stereo: each sound with its own gain for each ear (its pan: equal power, as loud wherever it is;
		// the middle as before), a fade per sample; all summed, then clipped once
		const int frames = length / 4;
		mMix.assign(size_t(frames) * 2, 0.f);
		for (auto& sound : mPlayingSound)
		{
			const float pan = mStereo ? sound.pan : 0.f;
			const float a = (pan + 1) * 0.78539816f;   // 0 .. pi/2
			const float gl = std::cos(a) * 1.41421356f, gr = std::sin(a) * 1.41421356f;
			const float v = mVolume * sound.volume * (sound.ambient ? mAmbience : 1.f);
			// a loop's gain glides to its target (a second from silence to full), linear over this buffer
			const float g0 = sound.gain;
			const float step = frames / float(mAudioSpec.freq) * 1.f;
			sound.gain = sound.target > g0 ? std::min(sound.target, g0 + step) : std::max(sound.target, g0 - step);
			const float dg = (sound.gain - g0) / std::max(1, frames);
			// through the buffer; a loop starts again from its beginning when it runs out
			int k0 = 0;
			while (k0 < frames)
			{
				const Sint16* src = reinterpret_cast<const Sint16*>(sound.getCurrentSample()) - 2 * k0;
				const int avail = sound.advance((frames - k0) * 4) / 4;
				for (int k = k0; k < k0 + avail; ++k)
				{
					float g = v * (g0 + dg * k);
					if (sound.fadeTotal > 0)
					{
						if (sound.fadeLeft <= 0)
							break;
						g *= sound.fadeLeft / float(sound.fadeTotal);
						sound.fadeLeft -= 4;
					}
					mMix[2 * k] += src[2 * k] * g * gl;
					mMix[2 * k + 1] += src[2 * k + 1] * g * gr;
				}
				k0 += avail;
				if (sound.fadeTotal > 0 && sound.fadeLeft <= 0)
				{
					sound.position = sound.length;   // faded out: over
					break;
				}
				if (!sound.loop || !sound.done() || sound.length == 0)
					break;
				sound.position = 0;
			}
		}
		Sint16* out = reinterpret_cast<Sint16*>(stream);
		for (int k = 0; k < frames * 2; ++k)
			out[k] = (Sint16)std::max(-32768.f, std::min(32767.f, mMix[k]));
	}
	auto new_end = std::remove_if(begin(mPlayingSound), end(mPlayingSound), [](const Sound& sound) {
		return sound.done();
	});
	mPlayingSound.erase(new_end, mPlayingSound.end());
}

SoundManager::SoundManager()
{
	mMute = false;

	SDL_AudioSpec desiredSpec;
	desiredSpec.freq = 44100;
	desiredSpec.format = AUDIO_S16LSB;
	desiredSpec.channels = 2;
	desiredSpec.samples = 1024;
	desiredSpec.callback = playCallback;
	desiredSpec.userdata = this;

	mAudioDevice = SDL_OpenAudioDevice(nullptr, 0, &desiredSpec, &mAudioSpec, SDL_AUDIO_ALLOW_FORMAT_CHANGE);

	if (mAudioDevice == 0)
	{
		std::cerr << "Warning: Couldn't open audio Device!" << std::endl;
		std::cerr << "Reason: " << SDL_GetError() << std::endl;
		return;
	}

	if (desiredSpec.format != mAudioSpec.format)
	{
		std::cerr << "Warning: Can't create device with desired audio spec!" << std::endl;
		std::cerr << "Reason: " << SDL_GetError() << std::endl;
	}

	SDL_PauseAudioDevice(mAudioDevice, 0);
	mVolume = 1.0;
}

SoundManager::~SoundManager()
{
	if (mAudioDevice != 0)
	{
		SDL_UnlockAudioDevice(mAudioDevice);
		SDL_CloseAudioDevice(mAudioDevice);
	}
}

void SoundManager::setVolume(float volume)
{
	mVolume = clip_volume(volume);
}

void SoundManager::setMute(bool mute)
{
	// don't do anything if mute is set.
	// this prevents the crash under xp when mute is set to false, as the second call to SDL_PauseAudio(false)
	// never returns in that case.
	if( mute == mMute )
		return;

	static bool locked = false;
	if (mute)
	{
		if (!locked)  //locking audio twice leads to a bug(??)
		{
			locked = true;
			SDL_LockAudioDevice(mAudioDevice);
		}
	}
	else
	{
		mPlayingSound.clear();
		SDL_UnlockAudioDevice(mAudioDevice);
		locked = false;
	}
	mMute = mute;
	SDL_PauseAudioDevice(mAudioDevice, (int)mute);
}
