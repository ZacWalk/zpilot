// zpilot - audio cues and continuous channel state emitted by the simulation
// and consumed by the synthesiser.
#pragma once
#include <cstdint>

namespace zp
{

	enum SfxId
	{
		SFX_SHOT,
		SFX_ENEMY_SHOT,
		SFX_EXPLODE_SMALL,
		SFX_EXPLODE_BIG,
		SFX_PICKUP,
		SFX_LATCH,
		SFX_UNLATCH,
		SFX_HULL_HIT,
		SFX_SHIELD_HIT,
		SFX_REACTOR_HIT,
		SFX_ALARM,
		SFX_TICK,
		SFX_UI,
		SFX_LAUNCH,
		SFX_COUNT
	};

	struct AudioEvent
	{
		SfxId id = SFX_UI;
		float pitch = 1.0f;
		float gain = 1.0f;
		float delay = 0.0f;
	};

	struct AudioState
	{
		float thrust = 0.0f;
		float tractor = 0.0f;
		float tractorTension = 0.0f;
		int musicIntensity = 0; // 0 menu, 1 calm, 2 alert, 3 meltdown
		uint32_t musicSeed = 1;
		bool muted = false;
	};

} // namespace zp
