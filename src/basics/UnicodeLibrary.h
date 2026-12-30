// ICU, which knows letters, languages and countries: Windows has it, and Linux as a package.
#pragma once

#ifdef _WIN32
#	include <icu.h>
#else
// The package adds its version to every name, by macros that stand for themselves (u_errorName for "u_errorName and _78"), which
// clang warns of. ICU leaves it to whoever includes it how the two are joined: here the name never stands alone, so none does.
#	define STRATA_JOINED_NAME(Name, Version) Name##Version
#	define STRATA_VERSIONED_NAME(Name, Version) STRATA_JOINED_NAME(Name, Version)
#	define U_ICU_ENTRY_POINT_RENAME(Name) STRATA_VERSIONED_NAME(Name##_, U_ICU_VERSION_MAJOR_NUM)
#	include <unicode/udat.h>
#	include <unicode/uloc.h>
#	include <unicode/ulocdata.h>
#	include <unicode/unum.h>
#	include <unicode/ustring.h>
#endif
