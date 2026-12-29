// Patterns that a text is held against (std::regex). It is included in place of <regex>, and before everything else in a file: of gcc's own
// library two things are said without stopping the build, which nothing on our side can mend (cmake/warnings-shown.txt), and what a file has
// included already is not reached. One is a sum in the library's sort, which a pattern and httplib call; our own code sorts by
// stable_sort, where nothing is said (the quick check "warnings"). The other is a list a pattern may ask for with no places.
#pragma once

// What the two parts below include themselves: nothing but them is between a push and its pop.
#include <bitset>
#include <functional>
#include <iterator>
#include <locale>
#include <map>
#include <memory>
#include <stack>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#if defined(__GNUC__) && !defined(__clang__)
#	pragma GCC diagnostic push
#	pragma GCC diagnostic warning "-Wstrict-overflow"
#	pragma GCC diagnostic warning "-Wstrict-overflow=5" // as much is asked as everywhere: the line above alone would ask less from here on
#	include <bits/stl_heap.h>
#	pragma GCC diagnostic pop
#endif
#include <algorithm>
#if defined(__GNUC__) && !defined(__clang__)
#	pragma GCC diagnostic push
#	pragma GCC diagnostic warning "-Walloc-zero"
#endif
#include <regex> // IWYU pragma: export
#if defined(__GNUC__) && !defined(__clang__)
#	pragma GCC diagnostic pop
#endif
