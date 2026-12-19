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
#include "OptionsState.h"
#include "BotLevels.h"

/* includes */
#include <sstream>
#include <utility>
#include <string>

#include "State.h"
#include "TeamStates.h"
#include "Updater.h"
#include "RenderManager.h"
#include "InputManager.h"
#include "SpeedController.h"
#include "SoundManager.h"
#include "Ambience.h"
#include "BlobbyApp.h"
#include "Blood.h"
#include "IMGUI.h"
#include "FileSystem.h"

/* implementation */
OptionState::OptionState() = default;
OptionState::~OptionState() = default;

void OptionState::init()
{
	mOptionConfig.loadFile("config.xml");
	mPlayerOptions[LEFT_PLAYER] = 0;
	mPlayerOptions[RIGHT_PLAYER] = 0;
	std::string leftScript = mOptionConfig.getString("left_script_name");
	std::string rightScript = mOptionConfig.getString("right_script_name");

	mScriptNames = FileSystem::getSingleton().enumerateFiles("scripts", ".lua");

	// hack. we cant use something like push_front, though
	mScriptNames.emplace_back("Human");
	std::swap(mScriptNames[0], mScriptNames[mScriptNames.size() - 1]);

	for(unsigned int i = 0; i < mScriptNames.size(); ++i)
	{
		if (mScriptNames[i] == leftScript)
			mPlayerOptions[LEFT_PLAYER] = i;
		if (mScriptNames[i] == rightScript)
			mPlayerOptions[RIGHT_PLAYER] = i;
	}

	for (const auto& n : mScriptNames)
		mShownNames.push_back(mShownNames.empty() ? std::string("HUMAN") : "CPU: " + n);

	if (mOptionConfig.getBool("left_player_human"))
		mPlayerOptions[LEFT_PLAYER] = 0;
	if (mOptionConfig.getBool("right_player_human"))
		mPlayerOptions[RIGHT_PLAYER] = 0;

	mPlayerName[LEFT_PLAYER] = mOptionConfig.getString("left_player_name");
	mPlayerName[RIGHT_PLAYER] = mOptionConfig.getString("right_player_name");
	mPlayerNamePosition[RIGHT_PLAYER] = 0;
	mPlayerNamePosition[LEFT_PLAYER] = 0;

	mBotStrength[LEFT_PLAYER] = mOptionConfig.getInteger("left_script_strength");
	mBotStrength[RIGHT_PLAYER] = mOptionConfig.getInteger("right_script_strength");
}

void OptionState::save()
{
	if (mPlayerOptions[LEFT_PLAYER] == 0)
	{
		mOptionConfig.setBool("left_player_human", true);
	}
	else
	{
		mOptionConfig.setBool("left_player_human", false);
		mOptionConfig.setString("left_script_name", mScriptNames[mPlayerOptions[LEFT_PLAYER]]);
	}

	if (mPlayerOptions[RIGHT_PLAYER] == 0)
	{
		mOptionConfig.setBool("right_player_human", true);
	}
	else
	{
		mOptionConfig.setBool("right_player_human", false);
		mOptionConfig.setString("right_script_name", mScriptNames[mPlayerOptions[RIGHT_PLAYER]]);
	}
	mOptionConfig.setString("left_player_name", mPlayerName[LEFT_PLAYER]);
	mOptionConfig.setString("right_player_name", mPlayerName[RIGHT_PLAYER]);
	mOptionConfig.setInteger("left_script_strength", mBotStrength[LEFT_PLAYER]);
	mOptionConfig.setInteger("right_script_strength", mBotStrength[RIGHT_PLAYER]);
	mOptionConfig.saveFile("config.xml");
}

void OptionState::step_impl()
{
	IMGUI& imgui = getIMGUI();
	imgui.doCursor();
	imgui.doImage(GEN_ID, Vector2(400.0, 300.0), "background");
	imgui.doOverlay(GEN_ID, Vector2(0.0, 0.0), Vector2(800.0, 600.0));

	// two columns: the left blob (you) and the right blob (the opponent in a local game).
	// Each is played by a human or by a CPU script; a CPU has a strength.
	const char* title[MAX_PLAYERS] = { "YOU (LEFT)", "OPPONENT (RIGHT)" };
	const char* nameLabel[MAX_PLAYERS] = { "YOUR NAME (ALSO ONLINE)", "NAME OF PLAYER 2" };
	for (int s = 0; s < MAX_PLAYERS; ++s)
	{
		const float x = s == LEFT_PLAYER ? 5.f : 425.f;
		imgui.doText(GEN_ID, Vector2(x, 4.0), title[s]);
		imgui.doText(GEN_ID, Vector2(x, 38.0), nameLabel[s], TF_SMALL_FONT);
		imgui.doEditbox(GEN_ID, Vector2(x, 54.0), 15, mPlayerName[s], mPlayerNamePosition[s]);
		imgui.doText(GEN_ID, Vector2(x, 98.0), "PLAYED BY", TF_SMALL_FONT);
		imgui.doSelectbox(GEN_ID, Vector2(x, 114.0), Vector2(x + 370.f, 300.0), mShownNames, mPlayerOptions[s], TF_SMALL_FONT);
		if (mPlayerOptions[s] != 0)
		{
			imgui.doText(GEN_ID, Vector2(x, 312.0), "CPU STRENGTH", TF_SMALL_FONT);
			int level = botlevel::fromDelay((int)mBotStrength[s]);
			if (imgui.doSlider(GEN_ID, Vector2(x + 10.f, 344.0), 200, level, 0, botlevel::COUNT - 1))
				mBotStrength[s] = botlevel::DELAY[level];
			imgui.doText(GEN_ID, Vector2(x + 225.f, 340.0), botlevel::NAME[level], TF_SMALL_FONT);
		}
	}

	if (imgui.doButton(GEN_ID, Vector2(40.0, 390.0), TextManager::OP_INPUT_OP))
	{
		save();
		switchState(new InputOptionsState());
	}

	if (imgui.doButton(GEN_ID, Vector2(40.0, 430.0), TextManager::OP_GFX_OP))
	{
		save();
		switchState(new GraphicOptionsState());
	}
	if (imgui.doButton(GEN_ID, Vector2(40.0, 470.0), TextManager::OP_MISC))
	{
		save();
		switchState(new MiscOptionsState());
	}

	// team games online: the own input is used this many frames later, so the others and the ball need less
	// prediction (0 to 3, default 1; a device setting, not a rule of the match)
	if (Updater::nightly())
	{
		UserConfig c;
		c.loadFile("config.xml");
		const int delay = std::max(0, std::min(3, c.getInteger("network_input_delay", 1)));
		if (imgui.doButton(GEN_ID, Vector2(440.0, 430.0), "INPUT DELAY " + std::to_string(delay)))
		{
			c.setInteger("network_input_delay", (delay + 1) % 4);
			c.saveFile("config.xml");
		}
	}
	if (Updater::nightly() && imgui.doButton(GEN_ID, Vector2(440.0, 470.0), "GAME RULES"))
	{
		save();
		switchState(new RulesState());
		return;
	}
	if (imgui.doButton(GEN_ID, Vector2(224.0, 530.0), TextManager::LBL_OK))
	{
		save();
		switchState(new MainMenuState());
	}
	if (imgui.doButton(GEN_ID, Vector2(424.0, 530.0), TextManager::LBL_CANCEL))
	{
		switchState(new MainMenuState());
	}
}

const char* OptionState::getStateName() const
{
	return "OptionState";
}

GraphicOptionsState::GraphicOptionsState() = default;

void GraphicOptionsState::init()
{
	mOptionConfig.loadFile("config.xml");
	mFullscreen = mOptionConfig.getBool("fullscreen");
	mRenderer = mOptionConfig.getString("device");
	mR1 = mOptionConfig.getInteger("left_blobby_color_r");
	mG1 = mOptionConfig.getInteger("left_blobby_color_g");
	mB1 = mOptionConfig.getInteger("left_blobby_color_b");
	mR2 = mOptionConfig.getInteger("right_blobby_color_r");
	mG2 = mOptionConfig.getInteger("right_blobby_color_g");
	mB2 = mOptionConfig.getInteger("right_blobby_color_b");
	mLeftMorphing = mOptionConfig.getBool("left_blobby_oscillate");
	mRightMorphing = mOptionConfig.getBool("right_blobby_oscillate");
	mShowShadow = mOptionConfig.getBool("show_shadow");
}

GraphicOptionsState::~GraphicOptionsState() = default;

void GraphicOptionsState::save()
{
#if BLOBBY_ON_DESKTOP
	if ((mOptionConfig.getBool("fullscreen") != mFullscreen) ||	(mOptionConfig.getString("device") != mRenderer))
	{
		mOptionConfig.setBool("fullscreen", mFullscreen);
		mOptionConfig.setString("device", mRenderer);
		getApp().setupRenderManager(mOptionConfig);
	}
#endif

	getApp().getRenderManager().showShadow(mShowShadow);
	mOptionConfig.setBool("show_shadow", mShowShadow);

	mOptionConfig.setInteger("left_blobby_color_r", mR1);
	mOptionConfig.setInteger("left_blobby_color_g", mG1);
	mOptionConfig.setInteger("left_blobby_color_b", mB1);
	mOptionConfig.setInteger("right_blobby_color_r", mR2);
	mOptionConfig.setInteger("right_blobby_color_g", mG2);
	mOptionConfig.setInteger("right_blobby_color_b", mB2);
	mOptionConfig.setBool("left_blobby_oscillate", mLeftMorphing);
	mOptionConfig.setBool("right_blobby_oscillate", mRightMorphing);

	mOptionConfig.saveFile("config.xml");
}

void GraphicOptionsState::step_impl()
{
	IMGUI& imgui = getIMGUI();
	imgui.doCursor();
	imgui.doImage(GEN_ID, Vector2(400.0, 300.0), "background");
	imgui.doOverlay(GEN_ID, Vector2(0.0, 0.0), Vector2(800.0, 600.0));

#if BLOBBY_ON_DESKTOP
	imgui.doText(GEN_ID, Vector2(34.0, 10.0), TextManager::OP_VIDEO);

	if (imgui.doButton(GEN_ID, Vector2(34.0, 40.0), TextManager::OP_FULLSCREEN))
		mFullscreen = true;
	if (imgui.doButton(GEN_ID, Vector2(34.0, 70.0), TextManager::OP_WINDOW))
		mFullscreen = false;
	if (mFullscreen)
		imgui.doImage(GEN_ID, Vector2(18.0, 52.0), "gfx/pfeil_rechts.bmp");
	else
		imgui.doImage(GEN_ID, Vector2(18.0, 82.0), "gfx/pfeil_rechts.bmp");
#endif
#if HAVE_LIBGL
	imgui.doText(GEN_ID, Vector2(444.0, 10.0), TextManager::OP_RENDER_DEVICE);
	if (imgui.doButton(GEN_ID, Vector2(444.0, 40.0), "OpenGL"))
		mRenderer = "OpenGL";
	if (imgui.doButton(GEN_ID, Vector2(444.0, 70.0), "SDL"))
		mRenderer = "SDL";
	if (mRenderer == "OpenGL")
		imgui.doImage(GEN_ID, Vector2(428.0, 52.0), "gfx/pfeil_rechts.bmp");
	else
		imgui.doImage(GEN_ID, Vector2(428.0, 82.0), "gfx/pfeil_rechts.bmp");
#endif
	float heightOfElement = 110.0;

#if BLOBBY_ON_MOBILE
	heightOfElement = 10.0;
#endif

	imgui.doText(GEN_ID, Vector2(34.0, heightOfElement), TextManager::OP_SHOW_SHADOW);
	heightOfElement += 30;
	if (imgui.doButton(GEN_ID, Vector2(72.0, heightOfElement), TextManager::LBL_YES))
		mShowShadow = true;
	if (imgui.doButton(GEN_ID, Vector2(220.0, heightOfElement), TextManager::LBL_NO))
		mShowShadow = false;
	if (mShowShadow)
		imgui.doImage(GEN_ID, Vector2(54.0, heightOfElement + 13.0), "gfx/pfeil_rechts.bmp");
	else
		imgui.doImage(GEN_ID, Vector2(204.0, heightOfElement + 13.0), "gfx/pfeil_rechts.bmp");

#if BLOBBY_ON_MOBILE
	float standardLineHeight = 50.0;
#else
	float standardLineHeight = 30.0;
#endif

	heightOfElement += standardLineHeight;

	//Blob colors:
	imgui.doText(GEN_ID, Vector2(400.0, heightOfElement), TextManager::OP_BLOB_COLORS, TF_ALIGN_CENTER);
	heightOfElement += 40.0;

	float playerColorSettingsHeight = heightOfElement;

	//left blob:
	imgui.doText(GEN_ID, Vector2(34.0, heightOfElement), TextManager::OP_LEFT_PLAYER);

	heightOfElement += standardLineHeight;

	{
		imgui.doText(GEN_ID, Vector2(34.0, heightOfElement), TextManager::OP_RED);
		float r1 = (float)mR1/255;
		imgui.doScrollbar(GEN_ID, Vector2(160.0, heightOfElement), r1);
		mR1 = (int)(r1*255);
	}

	heightOfElement += standardLineHeight;

	{
		imgui.doText(GEN_ID, Vector2(34.0, heightOfElement), TextManager::OP_GREEN);
		float g1 = (float)mG1/255;
		imgui.doScrollbar(GEN_ID, Vector2(160.0, heightOfElement), g1);
		mG1 = (int)(g1*255);
	}

	heightOfElement += standardLineHeight;

	{
		imgui.doText(GEN_ID, Vector2(34.0, heightOfElement), TextManager::OP_BLUE);
		float b1 = (float)mB1/255;
		imgui.doScrollbar(GEN_ID, Vector2(160.0, heightOfElement), b1);
		mB1 = (int)(b1*255);
	}
	imgui.doText(GEN_ID, Vector2(34.0, 360), TextManager::OP_MORPHING);
	if (imgui.doButton(GEN_ID, Vector2(72.0, 390), TextManager::LBL_YES))
		mLeftMorphing = true;
	if (imgui.doButton(GEN_ID, Vector2(220.0, 390), TextManager::LBL_NO))
		mLeftMorphing = false;
	if (mLeftMorphing)
		imgui.doImage(GEN_ID, Vector2(54.0, 402.0), "gfx/pfeil_rechts.bmp");
	else
		imgui.doImage(GEN_ID, Vector2(204.0, 402.0), "gfx/pfeil_rechts.bmp");
	//draw left blob:
	{
		float time = float(SDL_GetTicks()) / 1000.0;
		Color ourCol = Color(mR1, mG1, mB1);
		if (mLeftMorphing)
			ourCol = Color(int((sin(time*2) + 1.0) * 128),
							int((sin(time*4) + 1.0) * 128),
							int((sin(time*3) + 1.0) * 128));
		imgui.doBlob(GEN_ID, Vector2(110, 500), ourCol);
	}

	//right blob:
	heightOfElement = playerColorSettingsHeight;

	imgui.doText(GEN_ID, Vector2(434.0, heightOfElement), TextManager::OP_RIGHT_PLAYER);

	heightOfElement += standardLineHeight;

	{
		imgui.doText(GEN_ID, Vector2(434.0, heightOfElement), TextManager::OP_RED);
		float r2 = (float)mR2/255;
		imgui.doScrollbar(GEN_ID, Vector2(560.0, heightOfElement), r2);
		mR2 = (int)(r2*255);
	}

	heightOfElement += standardLineHeight;

	{
		imgui.doText(GEN_ID, Vector2(434.0, heightOfElement), TextManager::OP_GREEN);
		float g2 = (float)mG2/255;
		imgui.doScrollbar(GEN_ID, Vector2(560.0, heightOfElement), g2);
		mG2 = (int)(g2*255);
	}

	heightOfElement += standardLineHeight;

	{
		imgui.doText(GEN_ID, Vector2(434.0, heightOfElement), TextManager::OP_BLUE);
		float b2 = (float)mB2/255;
		imgui.doScrollbar(GEN_ID, Vector2(560.0, heightOfElement), b2);
		mB2 = (int)(b2*255);
	}
	imgui.doText(GEN_ID, Vector2(434.0, 360), TextManager::OP_MORPHING);
	if (imgui.doButton(GEN_ID, Vector2(472.0, 390), TextManager::LBL_YES))
		mRightMorphing = true;
	if (imgui.doButton(GEN_ID, Vector2(620.0, 390), TextManager::LBL_NO))
		mRightMorphing = false;
	if (mRightMorphing)
		imgui.doImage(GEN_ID, Vector2(454.0, 402.0), "gfx/pfeil_rechts.bmp");
	else
		imgui.doImage(GEN_ID, Vector2(604.0, 402.0), "gfx/pfeil_rechts.bmp");
	//draw right blob:
	{
		float time = float(SDL_GetTicks()) / 1000.0;
		Color ourCol = Color(mR2, mG2, mB2);
		if (mRightMorphing)
			ourCol = Color(int((cos(time*2) + 1.0) * 128),
							int((cos(time*4) + 1.0) * 128),
							int((cos(time*3) + 1.0) * 128));
		imgui.doBlob(GEN_ID, Vector2(670, 500), ourCol);
	}

	if (imgui.doButton(GEN_ID, Vector2(224.0, 530.0), TextManager::LBL_OK))
	{
		save();
		switchState(new OptionState());
	}
	if (imgui.doButton(GEN_ID, Vector2(424.0, 530.0), TextManager::LBL_CANCEL))
	{
		switchState(new OptionState());
	}
}

const char* GraphicOptionsState::getStateName() const
{
	return "GraphicOptionsState";
}

InputOptionsState::InputOptionsState() = default;
InputOptionsState::~InputOptionsState() = default;

void InputOptionsState::save()
{
	//left data:
	mOptionConfig.setString("left_blobby_device", mLeftDevice);
	mOptionConfig.setInteger("left_blobby_mouse_jumpbutton", mLeftMouseJumpbutton);
	mOptionConfig.setFloat("left_blobby_mouse_sensitivity", mLeftMouseSensitivity);
	mOptionConfig.setString("left_blobby_keyboard_left", mLeftKeyboard[IA_LEFT]);
	mOptionConfig.setString("left_blobby_keyboard_right", mLeftKeyboard[IA_RIGHT]);
	mOptionConfig.setString("left_blobby_keyboard_jump", mLeftKeyboard[IA_JUMP]);
	mOptionConfig.setString("left_blobby_keyboard_down", mLeftKeyboard[IA_DOWN]);
	mOptionConfig.setString("left_blobby_keyboard_dash", mLeftKeyboard[IA_DASH]);
	mOptionConfig.setString("left_blobby_keyboard_power", mLeftKeyboard[IA_POWER]);
	mOptionConfig.setString("left_blobby_joystick_left", mLeftJoystick[IA_LEFT]);
	mOptionConfig.setString("left_blobby_joystick_right", mLeftJoystick[IA_RIGHT]);
	mOptionConfig.setString("left_blobby_joystick_jump", mLeftJoystick[IA_JUMP]);
	mOptionConfig.setString("left_blobby_joystick_down", mLeftJoystick[IA_DOWN]);
	mOptionConfig.setString("left_blobby_joystick_dash", mLeftJoystick[IA_DASH]);
	mOptionConfig.setString("left_blobby_joystick_power", mLeftJoystick[IA_POWER]);
	//right data:
	mOptionConfig.setString("right_blobby_device", mRightDevice);
	mOptionConfig.setInteger("right_blobby_mouse_jumpbutton", mRightMouseJumpbutton);
	mOptionConfig.setFloat("right_blobby_mouse_sensitivity", mRightMouseSensitivity);
	mOptionConfig.setString("right_blobby_keyboard_left", mRightKeyboard[IA_LEFT]);
	mOptionConfig.setString("right_blobby_keyboard_right", mRightKeyboard[IA_RIGHT]);
	mOptionConfig.setString("right_blobby_keyboard_jump", mRightKeyboard[IA_JUMP]);
	mOptionConfig.setString("right_blobby_keyboard_down", mRightKeyboard[IA_DOWN]);
	mOptionConfig.setString("right_blobby_keyboard_dash", mRightKeyboard[IA_DASH]);
	mOptionConfig.setString("right_blobby_keyboard_power", mRightKeyboard[IA_POWER]);
	mOptionConfig.setString("right_blobby_joystick_left", mRightJoystick[IA_LEFT]);
	mOptionConfig.setString("right_blobby_joystick_right", mRightJoystick[IA_RIGHT]);
	mOptionConfig.setString("right_blobby_joystick_jump", mRightJoystick[IA_JUMP]);
	mOptionConfig.setString("right_blobby_joystick_down", mRightJoystick[IA_DOWN]);
	mOptionConfig.setString("right_blobby_joystick_dash", mRightJoystick[IA_DASH]);
	mOptionConfig.setString("right_blobby_joystick_power", mRightJoystick[IA_POWER]);
	//global data:
	mOptionConfig.setInteger("blobby_touch_type", mBlobbyTouchType);

	mOptionConfig.saveFile("inputconfig.xml");
}

#if BLOBBY_ON_DESKTOP
void InputOptionsState::step_impl()
{
	IMGUI& imgui = getIMGUI();
	imgui.doCursor();
	imgui.doImage(GEN_ID, Vector2(400.0, 300.0), "background");
	imgui.doOverlay(GEN_ID, Vector2(0.0, 0.0), Vector2(800.0, 600.0));

	std::string lastActionKey = getInputMgr().getLastActionKey();

	// left player side:
	handlePlayerInput(LEFT_PLAYER, lastActionKey, mLeftMouseJumpbutton, mLeftKeyboard, mLeftJoystick);

	//right player side:
	handlePlayerInput(RIGHT_PLAYER, lastActionKey, mRightMouseJumpbutton, mRightKeyboard, mRightJoystick);

	//check if a capture window is open, to set all widgets inactive:
	bool capturing = mLeftMouseJumpbutton == -1 || mRightMouseJumpbutton == -1;
	for (int a = 0; a < IA_COUNT; ++a)
		capturing = capturing || mLeftKeyboard[a].empty() || mRightKeyboard[a].empty() ||
			mLeftJoystick[a].empty() || mRightJoystick[a].empty();
	if (!capturing)
	{
		imgui.doCursor(true);
		imgui.doInactiveMode(false);
	}
	else
	{
		imgui.doInactiveMode(true);
		imgui.doCursor(false);
	}

	//Capture dialogs:
	getMouseInput(mLeftMouseJumpbutton, TextManager::OP_JUMPING);

	getKeyboardInput(mLeftKeyboard[IA_LEFT], TextManager::OP_MOVING_LEFT, lastActionKey);
	getKeyboardInput(mLeftKeyboard[IA_RIGHT], TextManager::OP_MOVING_RIGHT, lastActionKey);
	getKeyboardInput(mLeftKeyboard[IA_JUMP], TextManager::OP_JUMPING, lastActionKey);
	getKeyboardInput(mLeftKeyboard[IA_DOWN], TextManager::OP_MOVING_DOWN, lastActionKey);
	getKeyboardInput(mLeftKeyboard[IA_DASH], TextManager::OP_DASHING, lastActionKey);
	getKeyboardInput(mLeftKeyboard[IA_POWER], TextManager::OP_POWERING, lastActionKey);

	getJoystickInput(mLeftJoystick[IA_LEFT], TextManager::OP_MOVING_LEFT);
	getJoystickInput(mLeftJoystick[IA_RIGHT], TextManager::OP_MOVING_RIGHT);
	getJoystickInput(mLeftJoystick[IA_JUMP], TextManager::OP_JUMPING);
	getJoystickInput(mLeftJoystick[IA_DOWN], TextManager::OP_MOVING_DOWN);
	getJoystickInput(mLeftJoystick[IA_DASH], TextManager::OP_DASHING);
	getJoystickInput(mLeftJoystick[IA_POWER], TextManager::OP_POWERING);

	getMouseInput(mRightMouseJumpbutton, TextManager::OP_JUMPING);

	getKeyboardInput(mRightKeyboard[IA_LEFT], TextManager::OP_MOVING_LEFT, lastActionKey);
	getKeyboardInput(mRightKeyboard[IA_RIGHT], TextManager::OP_MOVING_RIGHT, lastActionKey);
	getKeyboardInput(mRightKeyboard[IA_JUMP], TextManager::OP_JUMPING, lastActionKey);
	getKeyboardInput(mRightKeyboard[IA_DOWN], TextManager::OP_MOVING_DOWN, lastActionKey);
	getKeyboardInput(mRightKeyboard[IA_DASH], TextManager::OP_DASHING, lastActionKey);
	getKeyboardInput(mRightKeyboard[IA_POWER], TextManager::OP_POWERING, lastActionKey);

	getJoystickInput(mRightJoystick[IA_LEFT], TextManager::OP_MOVING_LEFT);
	getJoystickInput(mRightJoystick[IA_RIGHT], TextManager::OP_MOVING_RIGHT);
	getJoystickInput(mRightJoystick[IA_JUMP], TextManager::OP_JUMPING);
	getJoystickInput(mRightJoystick[IA_DOWN], TextManager::OP_MOVING_DOWN);
	getJoystickInput(mRightJoystick[IA_DASH], TextManager::OP_DASHING);
	getJoystickInput(mRightJoystick[IA_POWER], TextManager::OP_POWERING);

	// both on the keyboard: player 1 takes player 2's keys and the other way round (WASD or arrows)
	if (mLeftDevice == "keyboard" && mRightDevice == "keyboard" &&
		imgui.doButton(GEN_ID, Vector2(400.0, 470.0), "SWAP KEYS", TF_ALIGN_CENTER))
	{
		for (int a = 0; a < IA_COUNT; ++a)
			std::swap(mLeftKeyboard[a], mRightKeyboard[a]);
	}

	if (imgui.doButton(GEN_ID, Vector2(224.0, 530.0), TextManager::LBL_OK))
	{
		save();
		switchState(new OptionState());
	}
	if (imgui.doButton(GEN_ID, Vector2(424.0, 530.0), TextManager::LBL_CANCEL))
	{
		switchState(new OptionState());
	}
}

void InputOptionsState::handlePlayerInput(PlayerSide player, std::string& lastActionKey, int& mouse, std::string keyboard[], std::string joystick[])
{
	IMGUI& imgui = getIMGUI();

	TextManager::STRING p_str = (player == LEFT_PLAYER) ? TextManager::OP_LEFT_PLAYER : TextManager::OP_RIGHT_PLAYER;
	std::string& device = (player == LEFT_PLAYER) ? mLeftDevice : mRightDevice;
	int base_x = (player == LEFT_PLAYER) ? 0 : 400;
	imgui.doText(GEN_ID, Vector2(base_x + 34.0, 10.0), p_str);

	if (imgui.doButton(GEN_ID, Vector2(base_x + 80.0, 60.0), getDeviceName(device)))
	{
		if (device == "mouse")
		{
			device = "keyboard";
		}
		else if (device == "keyboard")
		{
			device = "joystick";
		}
		else if (device == "joystick")
		{
			if (mRightDevice != "mouse" && mLeftDevice != "mouse")
			{
				device = "mouse";
			}
			else
			{
				device = "keyboard";
			}
		}
	}
	//if mouse device is selected:
	if (device == "mouse")
	{
		handleMouseInput(base_x, mouse, player == LEFT_PLAYER ? mLeftMouseSensitivity : mRightMouseSensitivity);
	}
	if ((mouse == -2) && (getInputMgr().getLastMouseButton() == -1))
		mouse = -1;
	//if keyboard device is selected:
	if (device == "keyboard")
	{
		handleKeyboardInput(base_x, lastActionKey, keyboard);
	}
	//if joystick device is selected:
	if (device == "joystick")
	{
		handleJoystickInput(base_x, joystick);
	}
}

void InputOptionsState::handleKeyboardInput(int base_x, std::string& lastActionKey, std::string input[])
{
	auto& imgui = getIMGUI();

	if (imgui.doButton(GEN_ID, Vector2(base_x + 34, 420.0), TextManager::OP_SET_ALL))
		mSetKeyboard = base_x + 1;

	// one name and key per action; SET ALL asks for them in turn (mSetKeyboard: base_x + 2a + 1
	// starts action a, base_x + 2a + 2 waits for its key)
	static const TextManager::STRING NAMES[IA_COUNT] = { TextManager::OP_LEFT_KEY, TextManager::OP_RIGHT_KEY,
		TextManager::OP_JUMP_KEY, TextManager::OP_DOWN_KEY, TextManager::OP_DASH_KEY, TextManager::OP_POWER_KEY };
	for (int a = 0; a < IA_COUNT; ++a)
	{
		const float y = 104 + 52 * a;
		imgui.doText(GEN_ID, Vector2(base_x + 34.0, y), NAMES[a]);
		if (imgui.doButton(GEN_ID, Vector2(base_x + 50, y + 26), std::string("Key ")+input[a]) || mSetKeyboard == base_x + 2 * a + 1)
		{
			lastActionKey = "";
			mOldString = input[a];
			input[a] = "";
		}
		if (mSetKeyboard == base_x + 2 * a + 1)
			mSetKeyboard = base_x + 2 * a + 2;
		if (mSetKeyboard == base_x + 2 * a + 2 && !input[a].empty())
			mSetKeyboard = a + 1 < IA_COUNT ? base_x + 2 * a + 3 : 0;
	}
}

void InputOptionsState::handleJoystickInput(int base_x, std::string input[])
{
	auto& imgui = getIMGUI();

	static const TextManager::STRING NAMES[IA_COUNT] = { TextManager::OP_LEFT_BUTTON, TextManager::OP_RIGHT_BUTTON,
		TextManager::OP_JUMP_BUTTON, TextManager::OP_DOWN_BUTTON, TextManager::OP_DASH_BUTTON, TextManager::OP_POWER_BUTTON };
	for (int a = 0; a < IA_COUNT; ++a)
	{
		const float y = 104 + 52 * a;
		imgui.doText(GEN_ID, Vector2(base_x + 34.0, y), NAMES[a]);
		if (imgui.doButton(GEN_ID, Vector2(base_x + 50, y + 26), input[a]))
		{
			mOldString = input[a];
			input[a] = "";
		}
	}
}

void InputOptionsState::handleMouseInput(int base_x, int& input, float& sens)
{
	auto& imgui = getIMGUI();

	imgui.doText(GEN_ID, Vector2(base_x + 34.0, 120.0), TextManager::OP_JUMP_BUTTON);
	std::ostringstream text;
	if (input >= 0)
		text << "Button " << input;
	else
		text << "Button ";
	if (imgui.doButton(GEN_ID, Vector2(base_x + 50, 150.0), text.str()))
	{
		mOldInteger = input;
		input = -2;
	}

	// sensitivity settings
	imgui.doText(GEN_ID, Vector2(base_x + 34.0, 200), /*TextManager::OP_SENSITIVITY*/"SENSITIVITY");
	imgui.doScrollbar(GEN_ID, Vector2(base_x + 50, 240), sens);

}

void InputOptionsState::getInputPrompt(TextManager::STRING prompt, TextManager::STRING input)
{
	auto& imgui = getIMGUI();

	imgui.doOverlay(GEN_ID, Vector2(100.0, 150.0), Vector2(700.0, 450.0));
	imgui.doText(GEN_ID, Vector2(400.0, 250.0), prompt, TF_ALIGN_CENTER);
	imgui.doText(GEN_ID, Vector2(400.0, 300.0), input, TF_ALIGN_CENTER);
}

void InputOptionsState::getMouseInput(int& action, TextManager::STRING input)
{
	// if already set, do nothing
	if(action != -1)
		return;

	getInputPrompt(TextManager::OP_PRESS_MOUSE_BUTTON, input);
	action = getInputMgr().getLastMouseButton();
	if (is_exiting())
		action = mOldInteger;
}

void InputOptionsState::getKeyboardInput(std::string& action, TextManager::STRING input, std::string lastActionKey)
{
	// if already set, do nothing
	if (!action.empty())
		return;

	getInputPrompt(TextManager::OP_PRESS_KEY_FOR, input);
	action = std::move(lastActionKey);
	if (is_exiting())
		action = mOldString;
}

void InputOptionsState::getJoystickInput(std::string& action, TextManager::STRING input)
{
	// if already set, do nothing
	if (!action.empty())
		return;

	getInputPrompt(TextManager::OP_PRESS_BUTTON_FOR, input);
	action = getInputMgr().getLastJoyAction();
	if (is_exiting())
		action = mOldString;

}


TextManager::STRING InputOptionsState::getDeviceName(const std::string& device) const
{
	// dirty hack for languagesupport
	if (device[0] == 'k')
		return TextManager::OP_KEYBOARD;
	else if (device[0] == 'm')
		return TextManager::OP_MOUSE;
	return TextManager::OP_JOYSTICK;
}

#elif (defined __SWITCH__)
void InputOptionsState::step_impl()
{
	IMGUI& imgui = getIMGUI();
	imgui.doCursor();
	imgui.doImage(GEN_ID, Vector2(400.0, 300.0), "background");
	imgui.doOverlay(GEN_ID, Vector2(0.0, 0.0), Vector2(800.0, 600.0));

	std::string lastActionKey = getInputMgr().getLastActionKey();

	// left player side:
	handlePlayerInput(LEFT_PLAYER, mLeftJoystick);

	//right player side:
	handlePlayerInput(RIGHT_PLAYER, mRightJoystick);

	//check if a capture window is open, to set all widgets inactive:
	if ( mLeftJoystick[IA_LEFT] != "" &&
		 mLeftJoystick[IA_RIGHT] != "" && mLeftJoystick[IA_JUMP] != "" && mRightJoystick[IA_LEFT] != "" && mRightJoystick[IA_RIGHT] != "" &&
		 mRightJoystick[IA_JUMP] != "")
	{
		imgui.doInactiveMode(false);
	}
	else
	{
		imgui.doInactiveMode(true);
	}

	//Capture dialogs:
	getJoystickInput(mLeftJoystick[IA_LEFT], TextManager::OP_MOVING_LEFT);
	getJoystickInput(mLeftJoystick[IA_RIGHT], TextManager::OP_MOVING_RIGHT);
	getJoystickInput(mLeftJoystick[IA_JUMP], TextManager::OP_JUMPING);
	getJoystickInput(mLeftJoystick[IA_DOWN], TextManager::OP_MOVING_DOWN);
	getJoystickInput(mLeftJoystick[IA_DASH], TextManager::OP_DASHING);
	getJoystickInput(mLeftJoystick[IA_POWER], TextManager::OP_POWERING);

	getJoystickInput(mRightJoystick[IA_LEFT], TextManager::OP_MOVING_LEFT);
	getJoystickInput(mRightJoystick[IA_RIGHT], TextManager::OP_MOVING_RIGHT);
	getJoystickInput(mRightJoystick[IA_JUMP], TextManager::OP_JUMPING);
	getJoystickInput(mRightJoystick[IA_DOWN], TextManager::OP_MOVING_DOWN);
	getJoystickInput(mRightJoystick[IA_DASH], TextManager::OP_DASHING);
	getJoystickInput(mRightJoystick[IA_POWER], TextManager::OP_POWERING);

	if (imgui.doButton(GEN_ID, Vector2(224.0, 530.0), TextManager::LBL_OK))
	{
		save();
		switchState(new OptionState());
	}
	if (imgui.doButton(GEN_ID, Vector2(424.0, 530.0), TextManager::LBL_CANCEL))
	{
		switchState(new OptionState());
	}
}

void InputOptionsState::handlePlayerInput(PlayerSide player, std::string joystick[])
{
	IMGUI& imgui = getIMGUI();

	TextManager::STRING p_str = (player == LEFT_PLAYER) ? TextManager::OP_LEFT_PLAYER : TextManager::OP_RIGHT_PLAYER;
	std::string& device = (player == LEFT_PLAYER) ? mLeftDevice : mRightDevice;
	int base_x = (player == LEFT_PLAYER) ? 0 : 400;
	imgui.doText(GEN_ID, Vector2(base_x + 34.0, 10.0), p_str);
	handleJoystickInput(base_x, joystick);
}

void InputOptionsState::handleJoystickInput(int base_x, std::string input[])
{
	auto& imgui = getIMGUI();

	imgui.doText(GEN_ID, Vector2(base_x + 34.0, 120.0), TextManager::OP_LEFT_BUTTON);
	if (imgui.doButton(GEN_ID, Vector2(base_x + 50, 150.0), input[IA_LEFT]))
	{
		mConfirmButtonReleased = false;
		mOldString = input[IA_LEFT];
		input[IA_LEFT] = "";
	}
	imgui.doText(GEN_ID, Vector2(base_x + 34.0, 190.0), TextManager::OP_RIGHT_BUTTON);
	if (imgui.doButton(GEN_ID, Vector2(base_x + 50, 220.0), input[IA_RIGHT]))
	{
		mConfirmButtonReleased = false;
		mOldString = input[IA_RIGHT];
		input[IA_RIGHT] = "";
	}
	imgui.doText(GEN_ID, Vector2(base_x + 34.0, 260.0), TextManager::OP_JUMP_BUTTON);
	if (imgui.doButton(GEN_ID, Vector2(base_x + 50, 290.0), input[IA_JUMP]))
	{
		mConfirmButtonReleased = false;
		mOldString = input[IA_JUMP];
		input[IA_JUMP] = "";
	}
}

void InputOptionsState::getInputPrompt(TextManager::STRING prompt, TextManager::STRING input)
{
	auto& imgui = getIMGUI();

	imgui.doOverlay(GEN_ID, Vector2(100.0, 150.0), Vector2(700.0, 450.0));
	imgui.doText(GEN_ID, Vector2(400.0, 250.0), prompt, TF_ALIGN_CENTER);
	imgui.doText(GEN_ID, Vector2(400.0, 300.0), input, TF_ALIGN_CENTER);
}

void InputOptionsState::getJoystickInput(std::string& action, TextManager::STRING input)
{
	// if already set, do nothing
	if (action != "")
		return;

	action = InputManager::getSingleton()->getLastJoyAction();
	if(action == "") {
		mConfirmButtonReleased = true;
	}

	getInputPrompt(TextManager::OP_PRESS_BUTTON_FOR, input);
	if (!mConfirmButtonReleased) {
		action = "";
	}
	else if (InputManager::getSingleton()->exit()) {
		action = mOldString;
	}

}

#else

void InputOptionsState::step_impl()
{
	IMGUI& imgui = getIMGUI();
	imgui.doCursor();
	imgui.doImage(GEN_ID, Vector2(400.0, 300.0), "background");
	imgui.doOverlay(GEN_ID, Vector2(0.0, 0.0), Vector2(800.0, 600.0));

	imgui.doText(GEN_ID, Vector2(43.0, 10.0), TextManager::OP_TOUCH_TYPE);
	if (imgui.doButton(GEN_ID, Vector2(70.0, 50.0), TextManager::OP_TOUCH_DIRECT))
		mBlobbyTouchType = 0;
	if (imgui.doButton(GEN_ID, Vector2(70.0, 100.0), TextManager::OP_TOUCH_ARROWS))
		mBlobbyTouchType = 1;
	if (mBlobbyTouchType == 0)
		imgui.doImage(GEN_ID, Vector2(52.0, 62.0), "gfx/pfeil_rechts.bmp");
	else
		imgui.doImage(GEN_ID, Vector2(52.0, 112.0), "gfx/pfeil_rechts.bmp");

	imgui.doOverlay(GEN_ID, Vector2(180.0, 150.0), Vector2(620.0, 490.0));
	imgui.doImage(GEN_ID, Vector2(400.0, 320.0), "background", Vector2(400.0, 300.0));

	// We draw the range of the touchsurfaces here
	if (mBlobbyTouchType == 0)
	{
		// Left arrowkey
		imgui.doOverlay(GEN_ID, Vector2(200.0 + 5.0, 170.0 + 100.0 + 5.0), Vector2(200.0 + 95.0 + 100.0, 170.0 + 295));
		imgui.doImage(GEN_ID, Vector2(289.0, 440.0), "gfx/pfeil_links.bmp");
		imgui.doImage(GEN_ID, Vector2(311.0, 440.0), "gfx/pfeil_rechts.bmp");
	}
	else
	{
		// Background is x: 200, y: 170, w: 400, h: 300

		// Left arrowkey
		imgui.doOverlay(GEN_ID, Vector2(200.0 + 5.0, 170.0 + 100.0 + 5.0), Vector2(200.0 + 95.0, 170.0 + 295));
		imgui.doImage(GEN_ID, Vector2(250.0, 440.0), "gfx/pfeil_links.bmp");

		// Right arrowkey
		imgui.doOverlay(GEN_ID, Vector2(200.0 + 5.0 + 100.0, 170.0 + 100.0 + 5.0), Vector2(200.0 + 95.0 + 100.0, 170.0 + 295));
		imgui.doImage(GEN_ID, Vector2(350.0, 440.0), "gfx/pfeil_rechts.bmp");
	}

	imgui.doOverlay(GEN_ID, Vector2(200.0 + 5.0 + 250.0, 170.0 + 100.0 + 5.0), Vector2(200.0 + 95.0 + 300.0, 170.0 + 295));
	imgui.doImage(GEN_ID, Vector2(525.0, 440.0), "gfx/pfeil_oben.bmp");


	if (imgui.doButton(GEN_ID, Vector2(224.0, 530.0), TextManager::LBL_OK))
	{
		save();
		switchState(new OptionState());
	}
	if (imgui.doButton(GEN_ID, Vector2(424.0, 530.0), TextManager::LBL_CANCEL))
	{
		switchState(new OptionState());
	}
}
#endif

const char* InputOptionsState::getStateName() const
{
	return "InputOptionsState";
}

void InputOptionsState::init()
{
	mSetKeyboard = 0;
	mOptionConfig.loadFile("inputconfig.xml");
	//left data:
#ifdef __SWITCH__
	mLeftDevice = "joystick";
#else
	mLeftDevice = mOptionConfig.getString("left_blobby_device");
#endif
	mLeftMouseJumpbutton = mOptionConfig.getInteger("left_blobby_mouse_jumpbutton");
	mLeftMouseSensitivity = mOptionConfig.getFloat("left_blobby_mouse_sensitivity");
	mLeftKeyboard[IA_LEFT] = mOptionConfig.getString("left_blobby_keyboard_left");
	mLeftKeyboard[IA_RIGHT] = mOptionConfig.getString("left_blobby_keyboard_right");
	mLeftKeyboard[IA_JUMP] = mOptionConfig.getString("left_blobby_keyboard_jump");
	mLeftKeyboard[IA_DOWN] = InputManager::actionBinding(mOptionConfig, LEFT_PLAYER, "keyboard", "down");
	mLeftKeyboard[IA_DASH] = InputManager::actionBinding(mOptionConfig, LEFT_PLAYER, "keyboard", "dash");
	mLeftKeyboard[IA_POWER] = InputManager::actionBinding(mOptionConfig, LEFT_PLAYER, "keyboard", "power");
	mLeftJoystick[IA_LEFT] = mOptionConfig.getString("left_blobby_joystick_left");
	mLeftJoystick[IA_RIGHT] = mOptionConfig.getString("left_blobby_joystick_right");
	mLeftJoystick[IA_JUMP] = mOptionConfig.getString("left_blobby_joystick_jump");
	mLeftJoystick[IA_DOWN] = InputManager::actionBinding(mOptionConfig, LEFT_PLAYER, "joystick", "down");
	mLeftJoystick[IA_DASH] = InputManager::actionBinding(mOptionConfig, LEFT_PLAYER, "joystick", "dash");
	mLeftJoystick[IA_POWER] = InputManager::actionBinding(mOptionConfig, LEFT_PLAYER, "joystick", "power");
	//right data:
#ifdef __SWITCH__
	mRightDevice = "joystick";
#else
	mRightDevice = mOptionConfig.getString("right_blobby_device");
#endif
	mRightMouseJumpbutton = mOptionConfig.getInteger("right_blobby_mouse_jumpbutton");
	mRightMouseSensitivity = mOptionConfig.getFloat("right_blobby_mouse_sensitivity");
	mRightKeyboard[IA_LEFT] = mOptionConfig.getString("right_blobby_keyboard_left");
	mRightKeyboard[IA_RIGHT] = mOptionConfig.getString("right_blobby_keyboard_right");
	mRightKeyboard[IA_JUMP] = mOptionConfig.getString("right_blobby_keyboard_jump");
	mRightKeyboard[IA_DOWN] = InputManager::actionBinding(mOptionConfig, RIGHT_PLAYER, "keyboard", "down");
	mRightKeyboard[IA_DASH] = InputManager::actionBinding(mOptionConfig, RIGHT_PLAYER, "keyboard", "dash");
	mRightKeyboard[IA_POWER] = InputManager::actionBinding(mOptionConfig, RIGHT_PLAYER, "keyboard", "power");
	mRightJoystick[IA_LEFT] = mOptionConfig.getString("right_blobby_joystick_left");
	mRightJoystick[IA_RIGHT] = mOptionConfig.getString("right_blobby_joystick_right");
	mRightJoystick[IA_JUMP] = mOptionConfig.getString("right_blobby_joystick_jump");
	mRightJoystick[IA_DOWN] = InputManager::actionBinding(mOptionConfig, RIGHT_PLAYER, "joystick", "down");
	mRightJoystick[IA_DASH] = InputManager::actionBinding(mOptionConfig, RIGHT_PLAYER, "joystick", "dash");
	mRightJoystick[IA_POWER] = InputManager::actionBinding(mOptionConfig, RIGHT_PLAYER, "joystick", "power");
	//global data:
	mBlobbyTouchType = mOptionConfig.getInteger("blobby_touch_type");
}

MiscOptionsState::MiscOptionsState() = default;
MiscOptionsState::~MiscOptionsState() = default;

void MiscOptionsState::save()
{
	mOptionConfig.setBool("showfps", mShowFPS);
	mOptionConfig.setBool("blood", mShowBlood);
	mOptionConfig.setFloat("global_volume", mVolume);
	mOptionConfig.setBool("mute", mMute);
	mOptionConfig.setBool("stereo_sound", mStereo);
	mOptionConfig.setFloat("ambience_volume", mAmbienceVolume);
	mOptionConfig.setInteger("gamefps", mGameFPS);
	mOptionConfig.setInteger("network_side", mNetworkSide);
	mOptionConfig.setString("language", mLanguage);
	mOptionConfig.setString("background", mBackgrounds[mBackground]);
	if (!Updater::nightly() && mRule < mRules.size())
		mOptionConfig.setString("rules", mRules[mRule] + ".lua");
	mOptionConfig.saveFile("config.xml");

	SpeedController::getMainInstance()->setDrawFPS(mOptionConfig.getBool("showfps"));
	getApp().getRenderManager().getBlood().enable(mOptionConfig.getBool("blood"));
	getApp().getSoundManager().setVolume(mOptionConfig.getFloat("global_volume"));
	getApp().getSoundManager().setMute(mOptionConfig.getBool("mute"));
	getApp().getSoundManager().setStereo(mOptionConfig.getBool("stereo_sound", true));
	getApp().getSoundManager().setAmbience(mOptionConfig.getFloat("ambience_volume", 1.f));
	getApp().getRenderManager().setBackground(std::string("backgrounds/") + mOptionConfig.getString("background"));
	getApp().getAmbience().setBackground(mOptionConfig.getString("background"));
	getIMGUI().setTextMgr(mOptionConfig.getString("language"));
}

void MiscOptionsState::step_impl()
{
	IMGUI& imgui = getIMGUI();
	imgui.doCursor();
	imgui.doImage(GEN_ID, Vector2(400.0, 300.0), "background");
	imgui.doOverlay(GEN_ID, Vector2(0.0, 0.0), Vector2(800.0, 600.0));

	imgui.doText(GEN_ID, Vector2(34.0, 10.0), TextManager::OP_BACKGROUND);
	unsigned tmp = mBackground;
	// stable: the rule set below the backgrounds (the nightly has it in GAME RULES)
	const bool ruleList = !Updater::nightly() && !mRules.empty();
	imgui.doSelectbox(GEN_ID, Vector2(34.0, 40.0), Vector2(400.0, ruleList ? 175.0 : 354.0), mBackgrounds, tmp);

	if (tmp != mBackground)
	{
		mBackground = tmp;
		getApp().getRenderManager().setBackground(std::string("backgrounds/") + mBackgrounds[mBackground]);
		getApp().getAmbience().setBackground(mBackgrounds[mBackground]);
	}
	if (ruleList)
	{
		imgui.doText(GEN_ID, Vector2(34.0, 190.0), TextManager::OP_RULES);
		imgui.doSelectbox(GEN_ID, Vector2(34.0, 220.0), Vector2(400.0, 354.0), mRules, mRule);
	}

	imgui.doText(GEN_ID, Vector2(484.0, 10.0), TextManager::OP_VOLUME);
	if (imgui.doScrollbar(GEN_ID, Vector2(484.0, 50.0), mVolume))
	{
		getApp().getSoundManager().setVolume(mVolume);
		playSound(SoundManager::IMPACT, 1.0);
	}
	if (imgui.doButton(GEN_ID, Vector2(484.0, 78.0), TextManager::OP_MUTE))
	{
		mMute = !mMute;
		getApp().getSoundManager().setMute(mMute);
		if (!mMute)
			playSound(SoundManager::IMPACT, 1.0);
	}
	if (mMute)
	{
		imgui.doImage(GEN_ID, Vector2(466.0, 90.0), "gfx/pfeil_rechts.bmp");
	}
	// stereo: each sound heard where it happens on the court (SoundManager::panOf); a hit on the right to try it
	if (imgui.doButton(GEN_ID, Vector2(650.0, 78.0), "stereo"))
	{
		mStereo = !mStereo;
		getApp().getSoundManager().setStereo(mStereo);
		getApp().getSoundManager().playSound(SoundManager::IMPACT, 1.0, SoundManager::PAN_WIDTH);
	}
	if (mStereo)
	{
		imgui.doImage(GEN_ID, Vector2(632.0, 90.0), "gfx/pfeil_rechts.bmp");
	}
	// the ambience (the beach, the crowd: Ambience.h), its own volume: a click steps it down, off, back to full
	{
		const int pct = int(mAmbienceVolume * 100 + 0.5f);
		if (imgui.doButton(GEN_ID, Vector2(484.0, 113.0), pct == 0 ? std::string("ambience off") : "ambience " + std::to_string(pct) + "%"))
		{
			mAmbienceVolume = pct <= 0 ? 1.f : std::max(0.f, mAmbienceVolume - 0.25f);
			getApp().getSoundManager().setAmbience(mAmbienceVolume);
		}
	}

#if BLOBBY_ON_DESKTOP
	if (imgui.doButton(GEN_ID, Vector2(484.0, 148.0), TextManager::OP_FPS))
	{
		mShowFPS = !mShowFPS;
		SpeedController::getMainInstance()->setDrawFPS(mShowFPS);
	}
	if (mShowFPS)
	{
		imgui.doImage(GEN_ID, Vector2(466.0, 160.0), "gfx/pfeil_rechts.bmp");
	}
#endif
	if (imgui.doButton(GEN_ID, Vector2(484.0, 183.0), TextManager::OP_BLOOD))
	{
		mShowBlood = !mShowBlood;
		getApp().getRenderManager().getBlood().enable(mShowBlood);
		getApp().getRenderManager().getBlood().spillBlood(Vector2(484.0, 183.0), 1.5, 2);
	}
	if (mShowBlood)
	{
		imgui.doImage(GEN_ID, Vector2(466.0 ,195.0), "gfx/pfeil_rechts.bmp");
	}

	imgui.doText(GEN_ID, Vector2(434.0, 218.0), TextManager::OP_NETWORK_SIDE);
	if (imgui.doButton(GEN_ID, Vector2(450.0, 252.0), TextManager::OP_LEFT))
		mNetworkSide = 0;
	if (imgui.doButton(GEN_ID, Vector2(630.0, 252.0), TextManager::OP_RIGHT))
		mNetworkSide = 1;
	if (mNetworkSide == 0)
		imgui.doImage(GEN_ID, Vector2(432.0, 264.0), "gfx/pfeil_rechts.bmp");
	else
		imgui.doImage(GEN_ID, Vector2(612.0, 264.0), "gfx/pfeil_rechts.bmp");

	imgui.doText(GEN_ID, Vector2(484.0, 290.0), TextManager::OP_SPEED);
	float gamefps = (mGameFPS - 30) / 90.0;
	if (gamefps < 0.0)
		gamefps = 0.0;
	imgui.doScrollbar(GEN_ID, Vector2(440.0, 330.0), gamefps);
		mGameFPS = (int)(gamefps*90.0+30);
	if (imgui.doButton(GEN_ID, Vector2(155.0, 380.0), TextManager::OP_VSLOW))
		mGameFPS = 30;
	if (imgui.doButton(GEN_ID, Vector2(450.0, 380.0), TextManager::OP_SLOW))
		mGameFPS = 60;
	if (imgui.doButton(GEN_ID, Vector2(319.0, 415.0), TextManager::OP_DEFAULT))
		mGameFPS = 75;
	if (imgui.doButton(GEN_ID, Vector2(155.0, 450.0), TextManager::OP_FAST))
		mGameFPS = 90;
	if (imgui.doButton(GEN_ID, Vector2(410.0, 450.0), TextManager::OP_VFAST))
		mGameFPS = 120;

	std::stringstream FPSInPercent;
	FPSInPercent << int((float)mGameFPS/75*100);
	FPSInPercent << "%";
	imgui.doText(GEN_ID, Vector2(660.0, 330.0), FPSInPercent.str());

	//! \todo this must be reworked
	auto olang = TextManager::languageNames().find(imgui.textMgr().getLang());
	if(++olang == TextManager::languageNames().end()){
		olang = TextManager::languageNames().begin();
	}
	if (imgui.doButton(GEN_ID, Vector2(300.0, 490.0), (*olang).second)){
		//! \todo autogenerierte liste mit allen lang_ dateien, namen auslesen
		mLanguage = (*olang).first;
		imgui.setTextMgr(mLanguage);
	}

	if (imgui.doButton(GEN_ID, Vector2(224.0, 530.0), TextManager::LBL_OK))
	{
		save();
		switchState(new OptionState());
	}
	if (imgui.doButton(GEN_ID, Vector2(424.0, 530.0), TextManager::LBL_CANCEL))
	{
		switchState(new OptionState());
	}
}

const char* MiscOptionsState::getStateName() const
{
	return "MiscOptionsState";
}

void MiscOptionsState::init()
{
	mOptionConfig.loadFile("config.xml");

	std::string currentBackground = mOptionConfig.getString("background");
	mBackground = -1;

	mBackgrounds = FileSystem::getSingleton().enumerateFiles("backgrounds", ".bmp", true);

	for(unsigned int i = 0; i < mBackgrounds.size(); ++i)
	{
		if (mBackgrounds[i] == currentBackground)
		{
			mBackground = i;
			break;
		}
	}

	{
		std::string current = mOptionConfig.getString("rules");
		if (current.size() > 4)
			current.resize(current.size() - 4);
		mRules = FileSystem::getSingleton().enumerateFiles("rules", ".lua", false);
		mRule = 0;
		for (unsigned i = 0; i < mRules.size(); ++i)
			if (mRules[i] == current || (mRules[i] == "default" && mRules[mRule] != current))
				mRule = i;
	}

	mShowFPS = mOptionConfig.getBool("showfps");
	mShowBlood = mOptionConfig.getBool("blood");
	mVolume = mOptionConfig.getFloat("global_volume");
	mMute = mOptionConfig.getBool("mute");
	mStereo = mOptionConfig.getBool("stereo_sound", true);
	mAmbienceVolume = mOptionConfig.getFloat("ambience_volume", 1.f);
	mGameFPS = mOptionConfig.getInteger("gamefps");
	mNetworkSide = mOptionConfig.getInteger("network_side");
	mLanguage = mOptionConfig.getString("language");
}
