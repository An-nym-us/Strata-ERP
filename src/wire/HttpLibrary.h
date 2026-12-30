// The HTTP library (cpp-httplib), included the way Windows' own headers and gcc need it. Only the files that speak HTTP include this,
// before everything else, and nothing includes the library itself.
#pragma once
#ifdef _WIN32
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#endif
#include <Strata/TextPatterns.h> // IWYU pragma: export

#include <httplib.h> // IWYU pragma: export
