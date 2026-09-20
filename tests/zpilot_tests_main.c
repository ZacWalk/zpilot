/* zpilot's tests: the suites, run headless, and the run's folder removed after the last of them. */
#include <stdio.h>

#include "dd_test.h"
#include "fixture.h"
#include "zpilot_tests.h"

int main(int argc, char** argv)
{
	static const dd_test_suite* const kSuites[] = {&zp_record_suite,     &zp_switch_suite, &zp_input_suite,
	                                               &zp_simulation_suite, &zp_pcm_suite,    &zp_writer_suite};
	const int result = dd_test_main(argc, argv, kSuites, sizeof kSuites / sizeof kSuites[0]);
	if (!zp_test_folder_end())
	{
		(void)printf("the run's folder could not be removed\n");
		return 1;
	}
	return result;
}

/* The crash handlers, which need the system's headers. */
#define DD_TEST_MAIN 1
#include "dd_test.h"
