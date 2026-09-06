#include "../src/Game.h"

#include <algorithm>
#include <stdexcept>

int RunSimulationChecks()
{
	int checks = 0;
	const auto check = [&](const bool ok, const char* message)
	{
		++checks;
		if (!ok) throw std::runtime_error(message);
	};

	ui::key_input keys;
	const zp::Input input(keys);
	zp::Game game;
	check(game.Init(&input), "game initialises with no audio engine");
	check(game.CurrentMode() == zp::Mode::Title, "game starts on the title screen");
	check(game.Audio().musicIntensity == 0 && game.Audio().thrust == 0.0f && !game.Muted(),
	      "initial audio state is menu music, idle channels and unmuted");
	check(game.TakeAudioEvents().empty(), "initialisation emits no one-shot audio events");

	const auto hasSfx = [](const std::vector<zp::AudioEvent>& events, const zp::SfxId id)
	{
		return std::ranges::any_of(events, [id](const zp::AudioEvent& e) { return e.id == id; });
	};
	constexpr float kStep = 1.0f / 60.0f;
	const auto tap = [&](const zp::Key key)
	{
		const platform::key code = zp::Input::Code(key);
		keys.down(code);
		keys.up(code);
		game.Step(kStep);
		keys.next_step();
	};

	tap(zp::KEY_MUTE);
	check(game.Muted() && game.Audio().muted, "KEY_MUTE toggles the simulation mute state");
	check(hasSfx(game.TakeAudioEvents(), zp::SFX_UI), "toggling mute emits a UI sound event");
	check(game.TakeAudioEvents().empty(), "draining audio events empties the buffer");
	tap(zp::KEY_MUTE);
	check(!game.Muted() && !game.Audio().muted, "a second KEY_MUTE unmutes the simulation");
	(void)game.TakeAudioEvents();

	tap(zp::KEY_START);
	check(game.CurrentMode() == zp::Mode::Grid, "KEY_START moves from title to star map");
	check(hasSfx(game.TakeAudioEvents(), zp::SFX_UI), "entering the star map emits a UI sound event");

	tap(zp::KEY_START);
	check(game.CurrentMode() == zp::Mode::Briefing, "KEY_START launches an unlocked planet into briefing");
	check(hasSfx(game.TakeAudioEvents(), zp::SFX_LAUNCH), "launching a planet emits a launch sound event");

	// Briefing holds input for 0.7s before accepting KEY_START.
	for (int i = 0; i < 45; ++i)
	{
		game.Step(kStep);
		keys.next_step();
	}
	tap(zp::KEY_START);
	check(game.CurrentMode() == zp::Mode::Playing, "KEY_START starts flight after briefing");
	check(game.Audio().musicIntensity >= 1, "flight raises music intensity above menu level");
	(void)game.TakeAudioEvents();

	// Fly and fire with no audio sink attached: thrust rises and shots emit SFX_SHOT.
	keys.down(zp::Input::Code(zp::KEY_UP));
	keys.down(zp::Input::Code(zp::KEY_FIRE));
	bool heardShot = false;
	for (int i = 0; i < 20; ++i)
	{
		game.Step(kStep);
		keys.next_step();
		if (hasSfx(game.TakeAudioEvents(), zp::SFX_SHOT)) heardShot = true;
	}
	check(game.Audio().thrust > 0.0f, "holding thrust raises the continuous thrust audio channel");
	check(heardShot, "firing during flight emits SFX_SHOT events without an audio engine");

	// Stepping without draining events stays bounded when no audio consumer exists.
	for (int i = 0; i < 400; ++i)
	{
		game.Step(kStep);
		keys.next_step();
	}
	keys.release_all();
	const auto undrained = game.TakeAudioEvents();
	check(undrained.size() <= 128, "undrained audio events stay bounded during headless simulation");

	return checks;
}
