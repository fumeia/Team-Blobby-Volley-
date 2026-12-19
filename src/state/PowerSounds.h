#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>

#include "Ambience.h"
#include "SoundManager.h"
#include "team/Power.h"

/// a match's power sounds (data/sounds/power_*.wav, tools/powersounds.py): each blob's power moments, found in the
/// states as they are drawn (so the same for local, online and replays). A moment is heard once: when its effect
/// is new (as the renderer's effects: team::PowerState fx and fxAge), or when a flag turns on.
/// Who hears what: what hits the ball or the ground (a smash, arming it, a fizzle, a swift hit, a dive, a stomp, a
/// spike, a heavy receive) everyone, as it is seen; a blob's own moves and what only tells a player about their own
/// power (a springer's air jump and hover, an orb more, the smash back) only that player, on their own device (mine),
/// never a teammate, an opponent or a replay
class PowerSounds
{
public:
	/// how the sounds are played: play a sound; start one that may end early (its id), and fade one out
	struct Audio
	{
		std::function<void(const std::string&, float, float)> play;      // name, volume, pan
		std::function<unsigned(const std::string&, float, float)> start;
		std::function<void(unsigned)> fade;
		std::function<void(float)> moment;   // a big moment for the crowd (Ambience::moment), 0 .. 1
	};
	static Audio of(SoundManager& sm, Ambience& amb)
	{
		return Audio{[&sm](const std::string& s, float v, float pan) { sm.playSound(s, v, pan); },
			[&sm](const std::string& s, float v, float pan) { return sm.startSound(s, v, pan); },
			[&sm](unsigned id) { sm.fadeOut(id, 0.15f); },   // a smooth end, not a cut
			[&amb](float strength) { amb.moment(strength); }};
	}

	/// blob i, its character p, in the state drawn this frame; mine: played on this device by its own player; hover:
	/// a springer's hover this frame (team::powerHover, 0 when it does not hover); pan: where the blob is
	/// (SoundManager::panOf), each of its sounds heard there, its own player's too
	void step(int i, const team::PowerState& s, int p, bool mine, float hover, float pan, const Audio& audio)
	{
		if (i < 0 || i >= 4)
			return;
		auto play = [&](const std::string& name, float v) { audio.play(name, v, pan); };
		Last& l = mLast[i];
		// a springer's hover (its own player only): air held under it as long as it hovers, gone when it lets go
		const bool hovering = mine && p == team::POWER_SPRINGER && hover > 0;
		if (hovering && !l.hovering)
			l.hoverSound = audio.start("sounds/power_hover.wav", 0.55f, pan);
		else if (!hovering && l.hovering)
		{
			audio.fade(l.hoverSound);
			l.hoverSound = 0;
		}
		l.hovering = hovering;
		if (!l.seen)
		{
			l.take(s);
			return;
		}
		// an effect is new when it changes, or starts again (its age back to the start); a heavy ball carried on
		// keeps its effect at the start (Power.h powerRecontact): only a new receive
		const bool fresh = s.fxAge <= 3 && (s.fx != l.fx || (s.fxAge < l.age && (s.fx != team::FX_HEAVY || l.age > team::TOUCH_FRAMES)));
		if (fresh)
			switch (s.fx)
			{
				case team::FX_AIRJUMP:
					if (mine)
						play("sounds/power_airjump.wav", 0.65f);
					break;
				case team::FX_SMASH:
					if (p == team::POWER_BLITZ)
					{
						const int orbs = std::max(1, std::min(team::SMASH_ORBS, (int)s.orbs));
						play("sounds/power_smash" + std::to_string(orbs) + ".wav", 0.85f + 0.05f * orbs);
						if (orbs >= 2)   // the crowd goes up with it
							audio.moment(orbs >= team::SMASH_ORBS ? 1.f : 0.6f);
					}
					else
						play("sounds/power_swift.wav", 0.75f);
					break;
				case team::FX_ARM:
					play("sounds/power_arm.wav", 0.75f);
					break;
				case team::FX_FIZZLE:
					play("sounds/power_fizzle.wav", 0.7f);
					break;
				case team::FX_STOMP:
					// louder the further it reaches (from higher, faster)
				{
					const float reach = std::min(1.f, (team::stompReach(s) - 0.8f) / 1.4f);
					play("sounds/power_stomp.wav", 0.65f + 0.35f * reach);
					if (reach > 0.5f)
						audio.moment(0.6f);
				}
					break;
				case team::FX_HEAVY:
					play("sounds/power_crush.wav", 0.9f);
					audio.moment(0.5f);
					break;
				default:
					break;
			}
		if (p == team::POWER_KOLOSS)
		{
			if (s.stomping && !l.stomping)
				play("sounds/power_dive.wav", 0.5f);
			// a spike: the ball made heavy
			if (s.heavy && !l.heavy)
				play("sounds/power_spike.wav", 0.9f);
		}
		if (p == team::POWER_BLITZ && mine)
		{
			// a touch adds an orb to the smash ...
			if (s.charged && l.charged && s.orbs > l.orbs)
				play(s.orbs >= 3 ? "sounds/power_orb3.wav" : "sounds/power_orb2.wav", 0.7f);
			// ... the smash back after its cooldown (or at the serve)
			if (s.charged && !l.charged && s.armed == 0)
				play("sounds/power_ready.wav", 0.4f);
		}
		l.take(s);
	}

private:
	struct Last
	{
		bool seen = false;
		uint8_t fx = 0, age = 255, orbs = 1;
		bool stomping = false, heavy = false, charged = true;
		bool hovering = false;
		unsigned hoverSound = 0;
		void take(const team::PowerState& s)
		{
			seen = true;
			fx = s.fx;
			age = s.fxAge;
			orbs = s.orbs;
			stomping = s.stomping;
			heavy = s.heavy;
			charged = s.charged;
		}
	};
	Last mLast[4];
};
