// Strata/Sdk.h
//
// The app author's C++ layer. Header-only and compiled into each app, so none
// of these types ever cross a binary boundary: everything is translated to the
// plain C contract in Abi.h at the edge.
//
// It is kept in parts by subject; this header brings them all in, in the order they build on each other.
#pragma once

#include "sdk/SdkText.h"
#include "sdk/SdkDates.h"
#include "sdk/SdkValue.h"
#include "sdk/SdkRecords.h"
#include "sdk/SdkEnv.h"
#include "sdk/SdkBoundary.h"
#include "sdk/SdkRoutes.h"
#include "sdk/SdkTools.h"
#include "sdk/SdkDeclare.h"
