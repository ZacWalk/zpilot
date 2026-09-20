/* zpilot's test fixtures: the files the tests make lie in a folder of the run's own in the system's temporary folder,
   zpilot-test-<time>-<process>, made when a test first asks for it and removed, with all it holds, after the last test.
   A run that is killed leaves its folder, so making one first removes those that runs left a day ago or more. */
#ifndef ZP_TESTS_FIXTURE_H
#define ZP_TESTS_FIXTURE_H

#include <stdbool.h>
#include <stddef.h>

#include "dd_test.h"

enum
{
	ZP_TEST_PATH_CAP = 4096
};

/* base, the separator and name, written NUL-terminated into out: the length, or 0 where it does not fit. */
size_t zp_test_join(char* out, size_t cap, const char* base, size_t base_len, const char* name);

/* A new, empty folder of the test's own in the run's folder, <name>-<n>, written NUL-terminated into out. False, with
   the test failed, when it cannot be made. */
bool zp_test_dir(dd_test* t, const char* name, char* out, size_t cap, size_t* len);

/* Removes the run's folder and all it holds; true when it is gone, or was never made. Called once the tests end. */
bool zp_test_folder_end(void);

#endif
