/* zpilot - persistent pilot record: one row per planet, written atomically so a crash mid-save cannot cost the player their progress.
   The save file is the game's own format: a header of four little-endian 32-bit words (magic, version, generator, planet count),
   then one 12-byte record per planet. */
#ifndef ZP_PROFILE_H
#define ZP_PROFILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "field.h"

enum
{
	ZP_MEDAL_NONE = 0,
	ZP_MEDAL_BRONZE = 1,
	ZP_MEDAL_SILVER = 2,
	ZP_MEDAL_GOLD = 3
};

typedef struct zp_planet_record
{
	uint8_t attempted;
	uint8_t completed;
	uint8_t medal;
	uint8_t relics;     /* best relic count recovered */
	uint8_t best_score; /* percent, 0..100 */
	uint8_t pad[3];     /* zero: the record's padding, as the file has always held it */
	uint32_t attempts;
} zp_planet_record;

typedef struct zp_profile
{
	zp_planet_record rows[ZP_PLANET_COUNT];
} zp_profile;

/* What an attempt bettered in the record, as zp_profile_apply reports it: its score, its relics, or both. */
enum
{
	ZP_IMPROVED_NONE = 0,
	ZP_IMPROVED_SCORE = 1 << 0,
	ZP_IMPROVED_RELICS = 1 << 1
};

/* Keeps the record in folder instead of the shared roaming application-data folder: the one -profile names, or the capture's,
   whose real runs must not land in the player's log. An empty folder restores the default. */
void zp_profile_use_folder(const char* folder);
/* Reads the record but never saves it: an agent's session with no profile of its own keeps what it flies until it ends. */
void zp_profile_read_only(bool read_only);
/* Isolated fixture root for the profile migration suite; production never sets it. */
void zp_profile_use_test_root(const char* root);

void zp_profile_load(zp_profile* p);
/* Counts one attempt in p, in memory alone: the planet's row is marked attempted and keeps the score and relics where
   they beat it. Returns what the attempt improved (ZP_IMPROVED_*). */
uint32_t zp_profile_apply(zp_profile* p, int32_t planet, int32_t percent, int32_t relics, bool completed);
/* Counts into p the attempts recorded in counted, as applying each of them to p would have: the attempts add, and each best score
   and relic count keeps the larger. Used for attempts whose save failed, which the record on disk does not hold. */
void zp_profile_absorb(zp_profile* p, const zp_profile* counted);
/* Applies one attempt to the latest record on disk and saves it, holding the folder's lock from the reload to the
   publish so writers in other processes keep each other's attempts. p is replaced by the record read, and *read says
   whether it was; the attempt is applied to p either way. A read-only profile applies it to p alone and returns true.
   False where the lock, the read or the save fails. The game calls it on the record writer's strand (writer.h). */
bool zp_profile_submit(zp_profile* p, int32_t planet, int32_t percent, int32_t relics, bool completed, bool* read);

zp_planet_record* zp_profile_at(zp_profile* p, int32_t i);
const zp_planet_record* zp_profile_at_c(const zp_profile* p, int32_t i);
int32_t zp_profile_total_percent(const zp_profile* p);
int32_t zp_profile_medal_count(const zp_profile* p, int32_t at_least);
/* Rows unlock once enough of the previous row has been cleared. */
bool zp_profile_row_unlocked(const zp_profile* p, int32_t row);
static inline bool zp_profile_unlocked(const zp_profile* p, int32_t planet)
{
	return zp_profile_row_unlocked(p, planet / ZP_PLANET_COLS);
}

int32_t zp_medal_for(int32_t percent);

#endif
