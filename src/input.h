/* zpilot - the game's keys. What is held and what was pressed since the last step, per key code: the keyboard's state as the platform
   reports it at each step, and the presses and injected keys the application latches as they come in. */
#ifndef ZP_INPUT_H
#define ZP_INPUT_H

#include <stdbool.h>
#include <stdint.h>

typedef enum zp_key
{
	/* clang-format off */
	ZP_KEY_LEFT, ZP_KEY_RIGHT, ZP_KEY_UP, ZP_KEY_DOWN,
	ZP_KEY_FIRE, ZP_KEY_TRACTOR, ZP_KEY_SHIELD, ZP_KEY_SLOW,
	ZP_KEY_START, ZP_KEY_PAUSE, ZP_KEY_RESTART, ZP_KEY_QUIT,
	ZP_KEY_HELP, ZP_KEY_MUTE, ZP_KEY_FULLSCREEN, ZP_KEY_SHOT,
	/* clang-format on */
	ZP_KEY_COUNT
} zp_key;

/* Key codes are libdesktop's virtual-key codes, as ui reports them. The two pointer buttons take the codes no keyboard sends,
   so a click is held, pressed and tapped like any key. */
enum
{
	ZP_POINTER_FIRE = 0x01,
	ZP_POINTER_TRACTOR = 0x02,
	ZP_CODE_COUNT = 256
};

typedef struct zp_keys
{
	bool platform[ZP_CODE_COUNT]; /* held on the keyboard, as the platform reported it at the step */
	bool injected[ZP_CODE_COUNT]; /* held by the application: a pointer button, an agent's key, a capture's */
	bool pressed[ZP_CODE_COUNT];  /* went down since the last step */
} zp_keys;

/* A key goes down: it is held, and pressed unless it already was. */
void zp_keys_down(zp_keys* k, uint16_t code);
void zp_keys_up(zp_keys* k, uint16_t code);
/* The step reads the keyboard: code is held now or not. A key that goes down counts as pressed unless chord is set - Alt
   is held, and the window's menus own Alt's chords - and is then only held, so letting Alt go does not press it. */
void zp_keys_sample(zp_keys* k, uint16_t code, bool held, bool chord);
/* The step is over: what was pressed is spent; what is held stays. */
void zp_keys_next_step(zp_keys* k);
/* The keyboard was lost: every key the application holds lets go. */
void zp_keys_release_all(zp_keys* k);

/* A game key answers to every physical key bound to it. */
bool zp_input_down(const zp_keys* k, zp_key key);
bool zp_input_pressed(const zp_keys* k, zp_key key);
/* The code a script holds for a game key: its first binding. 0 for none. */
uint16_t zp_input_code(zp_key key);
/* The game key a code drives, or ZP_KEY_COUNT. */
zp_key zp_input_key_for(uint16_t code);

#endif
