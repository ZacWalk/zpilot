#include "input.h"

#include <string.h>

typedef struct zp_binding
{
	uint16_t codes[3];
	int32_t count;
} zp_binding;

/* The virtual-key codes: the arrows and WASD steer, Space and the left button fire, and so on. */
static zp_binding binding_for(zp_key key)
{
	zp_binding b;
	memset(&b, 0, sizeof b);
	switch (key)
	{
	case ZP_KEY_LEFT:
		b.codes[0] = 0x25;
		b.codes[1] = 'A';
		b.count = 2;
		break;
	case ZP_KEY_RIGHT:
		b.codes[0] = 0x27;
		b.codes[1] = 'D';
		b.count = 2;
		break;
	case ZP_KEY_UP:
		b.codes[0] = 0x26;
		b.codes[1] = 'W';
		b.count = 2;
		break;
	case ZP_KEY_DOWN:
		b.codes[0] = 0x28;
		b.codes[1] = 'S';
		b.count = 2;
		break;
	case ZP_KEY_FIRE:
		b.codes[0] = 0x20;
		b.codes[1] = ZP_POINTER_FIRE;
		b.count = 2;
		break;
	case ZP_KEY_TRACTOR:
		b.codes[0] = 0x10;
		b.codes[1] = 'E';
		b.codes[2] = ZP_POINTER_TRACTOR;
		b.count = 3;
		break;
	case ZP_KEY_SHIELD:
		b.codes[0] = 0x11;
		b.codes[1] = 'Q';
		b.count = 2;
		break;
	case ZP_KEY_SLOW:
		b.codes[0] = 0x09;
		b.codes[1] = 'F';
		b.count = 2;
		break;
	case ZP_KEY_START:
		b.codes[0] = 0x0D;
		b.count = 1;
		break;
	case ZP_KEY_PAUSE:
		b.codes[0] = 'P';
		b.count = 1;
		break;
	case ZP_KEY_RESTART:
		b.codes[0] = 'R';
		b.count = 1;
		break;
	case ZP_KEY_QUIT:
		b.codes[0] = 0x1B;
		b.count = 1;
		break;
	case ZP_KEY_HELP:
		b.codes[0] = 0x70;
		b.count = 1;
		break;
	case ZP_KEY_MUTE:
		b.codes[0] = 0x72;
		b.count = 1;
		break;
	case ZP_KEY_FULLSCREEN:
		b.codes[0] = 0x7A;
		b.count = 1;
		break;
	case ZP_KEY_SHOT:
		b.codes[0] = 0x7B;
		b.count = 1;
		break;
	case ZP_KEY_COUNT: break;
	}
	return b;
}

void zp_keys_down(zp_keys* k, uint16_t code)
{
	if (code == 0 || code >= ZP_CODE_COUNT)
	{
		return;
	}
	const bool held = k->platform[code] || k->injected[code];
	if (!held)
	{
		k->pressed[code] = true;
	}
	k->injected[code] = true;
}

void zp_keys_up(zp_keys* k, uint16_t code)
{
	if (code == 0 || code >= ZP_CODE_COUNT)
	{
		return;
	}
	k->injected[code] = false;
}

void zp_keys_sample(zp_keys* k, uint16_t code, bool held, bool chord)
{
	if (code == 0 || code >= ZP_CODE_COUNT)
	{
		return;
	}
	if (held && !chord && !k->platform[code])
	{
		k->pressed[code] = true;
	}
	k->platform[code] = held;
}

void zp_keys_next_step(zp_keys* k)
{
	memset(k->pressed, 0, sizeof k->pressed);
}

/* Losing the keyboard lets every key and button go: the keys the platform held and the ones the application did. */
void zp_keys_release_all(zp_keys* k)
{
	memset(k->platform, 0, sizeof k->platform);
	memset(k->injected, 0, sizeof k->injected);
}

bool zp_input_down(const zp_keys* k, zp_key key)
{
	const zp_binding b = binding_for(key);
	for (int32_t i = 0; i < b.count; ++i)
	{
		if (k->platform[b.codes[i]] || k->injected[b.codes[i]])
		{
			return true;
		}
	}
	return false;
}

bool zp_input_pressed(const zp_keys* k, zp_key key)
{
	const zp_binding b = binding_for(key);
	for (int32_t i = 0; i < b.count; ++i)
	{
		if (k->pressed[b.codes[i]])
		{
			return true;
		}
	}
	return false;
}

uint16_t zp_input_code(zp_key key)
{
	const zp_binding b = binding_for(key);
	return b.count > 0 ? b.codes[0] : 0;
}

zp_key zp_input_key_for(uint16_t code)
{
	for (int32_t k = 0; k < ZP_KEY_COUNT; ++k)
	{
		const zp_binding b = binding_for((zp_key)k);
		for (int32_t i = 0; i < b.count; ++i)
		{
			if (b.codes[i] == code)
			{
				return (zp_key)k;
			}
		}
	}
	return ZP_KEY_COUNT;
}
