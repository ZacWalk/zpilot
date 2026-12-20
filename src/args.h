/* zpilot - the command line's switches: -profile:<folder> names the folder the pilot's record and settings are kept in, and
   -capture and -capture-headless run the scripted capture. A switch is matched without regard to case; a slash also starts
   one where paths are Windows'. */
#ifndef ZP_ARGS_H
#define ZP_ARGS_H

#include <stdbool.h>
#include <stddef.h>

/* Whether argument is a -profile switch. Its folder is what follows the ':' or '=' - empty where none is given - and is
   written to folder, of folder_len bytes, which is a view of the argument. */
bool zp_profile_switch(const char* argument, const char** folder, size_t* folder_len);

/* Whether one of the arguments after the program's own is name, without regard to case. */
bool zp_has_switch(int argc, char** argv, const char* name);

#endif
