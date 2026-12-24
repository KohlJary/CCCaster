#include <cstdio>

// Upstream refused to build when MINGW_HAS_SECURE_API was set, because the secure CRT
// functions are missing from Windows XP's msvcrt. Modern mingw-w64 always defines it,
// and the targets we run on (Wine/Proton, Windows 7+) all have those functions.
// Set CCCASTER_TARGET_XP to restore the old trap.
#if defined(CCCASTER_TARGET_XP) && defined(MINGW_HAS_SECURE_API)
#error MINGW_HAS_SECURE_API is not supported on Windows XP! Make sure to comment it out in _mingw.h and clean rebuild!
#endif
