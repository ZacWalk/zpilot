/* zpilot's input tests: a game key is held while any of its bindings is, a press counts once however long it is held, a
   tap between two steps still presses, the pointer's buttons are keys, and every game key's code drives that key. */
#include <stdint.h>
#include <string.h>

#include "dd_test.h"
#include "input.h"
#include "zpilot_tests.h"

enum
{
	kRightArrow = 0x27,
	kUpArrow = 0x26
};

static void held_key_presses_once(dd_test* t)
{
	zp_keys keys;
	memset(&keys, 0, sizeof keys);
	zp_keys_down(&keys, kRightArrow);
	DD_EXPECT(t, zp_input_down(&keys, ZP_KEY_RIGHT) && zp_input_pressed(&keys, ZP_KEY_RIGHT));
	zp_keys_next_step(&keys);
	zp_keys_down(&keys, kRightArrow);
	DD_EXPECT(t, zp_input_down(&keys, ZP_KEY_RIGHT) && !zp_input_pressed(&keys, ZP_KEY_RIGHT));
	zp_keys_up(&keys, kRightArrow);
	DD_EXPECT(t, !zp_input_down(&keys, ZP_KEY_RIGHT));
}

static void tap_between_steps_presses(dd_test* t)
{
	zp_keys keys;
	memset(&keys, 0, sizeof keys);
	zp_keys_down(&keys, 'A');
	zp_keys_up(&keys, 'A');
	DD_EXPECT(t, !zp_input_down(&keys, ZP_KEY_LEFT) && zp_input_pressed(&keys, ZP_KEY_LEFT));
	zp_keys_next_step(&keys);
	DD_EXPECT(t, !zp_input_pressed(&keys, ZP_KEY_LEFT));
}

static void key_held_while_any_binding_is(dd_test* t)
{
	zp_keys keys;
	memset(&keys, 0, sizeof keys);
	zp_keys_down(&keys, kUpArrow);
	zp_keys_down(&keys, 'W');
	zp_keys_up(&keys, kUpArrow);
	DD_EXPECT(t, zp_input_down(&keys, ZP_KEY_UP));
}

static void pointer_buttons_are_keys(dd_test* t)
{
	zp_keys keys;
	memset(&keys, 0, sizeof keys);
	zp_keys_down(&keys, ZP_POINTER_FIRE);
	DD_EXPECT(t, zp_input_pressed(&keys, ZP_KEY_FIRE) && zp_input_down(&keys, ZP_KEY_FIRE));
	zp_keys_down(&keys, ZP_POINTER_TRACTOR);
	DD_EXPECT(t, zp_input_down(&keys, ZP_KEY_TRACTOR));
}

static void release_all_lets_every_key_go(dd_test* t)
{
	zp_keys keys;
	memset(&keys, 0, sizeof keys);
	zp_keys_down(&keys, 'W');
	zp_keys_down(&keys, ZP_POINTER_FIRE);
	zp_keys_down(&keys, ZP_POINTER_TRACTOR);
	zp_keys_release_all(&keys);
	DD_EXPECT(t, !zp_input_down(&keys, ZP_KEY_FIRE));
	DD_EXPECT(t, !zp_input_down(&keys, ZP_KEY_TRACTOR));
	DD_EXPECT(t, !zp_input_down(&keys, ZP_KEY_UP));
}

/* A code bound to two game keys would leave one of them unreachable. */
static void each_code_drives_its_key(dd_test* t)
{
	for (int32_t k = 0; k < (int32_t)ZP_KEY_COUNT; ++k)
	{
		const zp_key key = (zp_key)k;
		DD_EXPECT(t, zp_input_key_for(zp_input_code(key)) == key);
	}
	DD_EXPECT(t, zp_input_key_for('Z') == ZP_KEY_COUNT);
}

/* A key that goes down while Alt is held is the window's chord: held, never pressed - not even once Alt lets go. */
static void alt_chord_does_not_press(dd_test* t)
{
	zp_keys keys;
	memset(&keys, 0, sizeof keys);
	zp_keys_sample(&keys, 'R', true, true);
	DD_EXPECT(t, !zp_input_pressed(&keys, ZP_KEY_RESTART));
	zp_keys_next_step(&keys);
	zp_keys_sample(&keys, 'R', true, false);
	DD_EXPECT(t, !zp_input_pressed(&keys, ZP_KEY_RESTART) && zp_input_down(&keys, ZP_KEY_RESTART));
	zp_keys_sample(&keys, 'R', false, false);
	zp_keys_next_step(&keys);
	zp_keys_sample(&keys, 'R', true, false);
	DD_EXPECT(t, zp_input_pressed(&keys, ZP_KEY_RESTART));
}

static const dd_test_case kInputCases[] = {
	{"held_key_presses_once", held_key_presses_once},
	{"tap_between_steps_presses", tap_between_steps_presses},
	{"key_held_while_any_binding_is", key_held_while_any_binding_is},
	{"pointer_buttons_are_keys", pointer_buttons_are_keys},
	{"release_all_lets_every_key_go", release_all_lets_every_key_go},
	{"each_code_drives_its_key", each_code_drives_its_key},
	{"alt_chord_does_not_press", alt_chord_does_not_press},
};

const dd_test_suite zp_input_suite = {"input", kInputCases, sizeof kInputCases / sizeof kInputCases[0]};
