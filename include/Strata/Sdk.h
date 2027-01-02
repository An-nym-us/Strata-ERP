// Strata/Sdk.h
//
// The app author's C++ layer. Header-only and compiled into each app, so none
// of these types ever cross a binary boundary: everything is translated to the
// plain C contract in Abi.h at the edge.
//
// It is kept in parts by subject; this header brings them all in, in the order they build on each other.
#pragma once

// Microsoft's compiler 14.51 and 14.52 make wrong programs: an object that a function gives back can lose what it holds
// (cmake/CompilerTrust.cpp shows it). CMake tries a compiler before it builds; this stops an app that is built any other way.
#if defined(_MSC_VER) && !defined(__clang__) && _MSC_VER >= 1951 && _MSC_FULL_VER <= 195237032
#	error "Strata: Microsoft's compiler 14.51 and 14.52 make wrong programs. Use MSVC v14.50 or v14.44 (Visual Studio Installer, Individual components), then vcvars64.bat -vcvars_ver=14.50"
#endif

#include "Abi.h"               // IWYU pragma: export
#include "sdk/SdkBoundary.h"   // IWYU pragma: export
#include "sdk/SdkChecks.h"     // IWYU pragma: export
#include "sdk/SdkDates.h"      // IWYU pragma: export
#include "sdk/SdkDeclare.h"    // IWYU pragma: export
#include "sdk/SdkDeclared.h"   // IWYU pragma: export
#include "sdk/SdkEnv.h"        // IWYU pragma: export
#include "sdk/SdkFixed.h"      // IWYU pragma: export
#include "sdk/SdkLetters.h"    // IWYU pragma: export
#include "sdk/SdkMemory.h"     // IWYU pragma: export
#include "sdk/SdkNumbers.h"    // IWYU pragma: export
#include "sdk/SdkRecords.h"    // IWYU pragma: export
#include "sdk/SdkRoutes.h"     // IWYU pragma: export
#include "sdk/SdkText.h"       // IWYU pragma: export
#include "sdk/SdkTools.h"      // IWYU pragma: export
#include "sdk/SdkValue.h"      // IWYU pragma: export
#include "sdk/SdkValueParts.h" // IWYU pragma: export
