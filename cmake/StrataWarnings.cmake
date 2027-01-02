# Every warning of every compiler, each stopping the build, but for the names cmake/warnings-shown.txt lets be said, where it lets
# them be. strata_target_flags (cmake/StrataApp.cmake) gives what is asked here to every target.
set(STRATA_SHOWN_LIST "${CMAKE_CURRENT_LIST_DIR}/warnings-shown.txt" CACHE INTERNAL "")

# The place of the list a target's code stands in: one of its places when every source file of the target is among the files that
# place names, or else "everywhere". A target says nothing of it itself, so none can take what is another's.
function(strata_place_of target out)
  set(${out} everywhere PARENT_SCOPE)
  get_target_property(sources ${target} SOURCES)
  get_target_property(folder ${target} SOURCE_DIR)
  get_filename_component(project "${STRATA_SHOWN_LIST}" DIRECTORY)
  get_filename_component(project "${project}" DIRECTORY)
  file(STRINGS "${STRATA_SHOWN_LIST}" places REGEX "^place ")
  foreach(line ${places})
    string(REPLACE " " ";" words "${line}")
    list(POP_FRONT words word place)
    set(all TRUE)
    foreach(source ${sources})
      get_filename_component(source "${source}" ABSOLUTE BASE_DIR "${folder}")
      set(there FALSE)
      foreach(one ${words})
        string(FIND "${source}" "${project}/${one}" at)
        if(at EQUAL 0)
          set(there TRUE)
        endif()
      endforeach()
      if(NOT there)
        set(all FALSE)
      endif()
    endforeach()
    if(sources AND all)
      set(${out} ${place} PARENT_SCOPE)
    endif()
  endforeach()
endfunction()

# The names of `compiler` that are said without stopping the build in `place`: those of everywhere and the place's own.
function(strata_shown_names compiler place out)
  file(STRINGS "${STRATA_SHOWN_LIST}" names REGEX "^(everywhere|${place}) ${compiler} ")
  list(TRANSFORM names REPLACE "^[^ ]+ [^ ]+ ([^ ]+) .*$" "\\1")
  set(${out} ${names} PARENT_SCOPE)
endfunction()

# What clang counts to a name of the list and nobody agreed to: each is made to stop again behind it. That none is missing here is asked of
# clang itself (tools/tests/warnings.test.mjs), as a newer one may count more.
set(STRATA_COMES_ALONG
  unsafe-buffer-usage-in-container unsafe-buffer-usage-in-format-attr-call unsafe-buffer-usage-in-unique-ptr-array-access
  reserved-attribute-identifier reserved-module-identifier user-defined-literals empty-init-stmt unneeded-member-function
  implicit-int-conversion-on-negation objc-signed-char-bool-implicit-int-conversion implicit-const-int-float-conversion
  float-overflow-conversion float-zero-conversion vla-extension vla-cxx-extension vla-extension-static-assert
  shadow-ivar shadow-field-in-constructor-modified CACHE INTERNAL "")

# "-Werror=<name>" for each of the names this clang has: an older one knows fewer, and stops at a name it does not know.
function(strata_known_to_clang out)
  list(TRANSFORM ARGN PREPEND "-Werror=" OUTPUT_VARIABLE options)
  file(WRITE "${CMAKE_BINARY_DIR}/strata-nothing.cpp" "")
  execute_process(COMMAND "${CMAKE_CXX_COMPILER}" ${options} -fsyntax-only "${CMAKE_BINARY_DIR}/strata-nothing.cpp" OUTPUT_VARIABLE said ERROR_VARIABLE said_too COMMAND_ERROR_IS_FATAL ANY)
  string(REGEX MATCHALL "unknown warning option '[^']+'" unknown "${said}${said_too}")
  foreach(one ${unknown})
    string(REGEX REPLACE ".*'(.*)'" "\\1" one "${one}")
    list(REMOVE_ITEM options "${one}")
  endforeach()
  set(${out} ${options} PARENT_SCOPE)
endfunction()

# The names shown in a place as options of clang or gcc.
function(strata_shown_options compiler place out)
  strata_shown_names(${compiler} ${place} names)
  set(options "")
  foreach(name ${names})
    list(APPEND options "-Wno-error=${name}")
  endforeach()
  if(compiler STREQUAL "clang")
    strata_known_to_clang(along ${STRATA_COMES_ALONG})
    list(APPEND options ${along})
    list(APPEND options "-Werror=#pragma-messages" -Werror=invalid-command-line-argument) # these two are only said, whatever is asked, unless by name
  endif()
  set(${out} ${options} PARENT_SCOPE)
endfunction()

# Visual Studio's list of every rule its static analyzer has: without it cl asks only the few it recommends. It stands beside the
# compiler, and a Visual Studio without it cannot analyze: that is an error, never a build that asks less.
function(strata_cl_rules out)
  get_filename_component(studio "${CMAKE_CXX_COMPILER}" DIRECTORY)
  get_filename_component(studio "${studio}/../../../../../../.." ABSOLUTE) # VC/Tools/MSVC/<number>/bin/Hostx64/x64
  set(rules "${studio}/Team Tools/Static Analysis Tools/Rule Sets/AllRules.ruleset")
  if(NOT EXISTS "${rules}")
    message(FATAL_ERROR "Strata: STRATA_ANALYZE needs Visual Studio's list of all rules, and there is no ${rules}")
  endif()
  set(${out} "${rules}" PARENT_SCOPE)
endfunction()

# Writes the options that stop a build of cl at every warning it has but those shown in `place`. /WX knows no exception, but
# /we<number> makes one warning an error, and cl takes a number it has no warning for: so every number there can be is named, those
# of the static analyzer (6000, 26000 and 28000) too, in a file, as they are too many for a command line. The file is named after
# what it holds: when the list changes, everything is compiled again.
function(strata_cl_stops place out)
  strata_shown_names(cl ${place} shown)
  set(numbers "/options:strict\n") # a switch cl does not know is an error too, not a line about it (D9002)
  foreach(range "4001 5999" "6001 6999" "26100 26999" "28001 28999")
    separate_arguments(range)
    list(GET range 0 first)
    list(GET range 1 last)
    foreach(number RANGE ${first} ${last})
      if(NOT number IN_LIST shown)
        string(APPEND numbers "/we${number}\n")
      endif()
    endforeach()
  endforeach()
  string(SHA256 content "${numbers}")
  string(SUBSTRING "${content}" 0 12 content)
  set(file "${CMAKE_BINARY_DIR}/strata-cl-stops-${place}-${content}.rsp")
  file(CONFIGURE OUTPUT "${file}" CONTENT "${numbers}" @ONLY)
  set(${out} "${file}" PARENT_SCOPE)
endfunction()

# Every warning gcc has for C++, each stopping the build as with the other compilers. It has no switch for all (clang: -Weverything,
# cl: /Wall), so it is asked for its own list: all but what is on already is turned on, and what has levels at the one that says the
# most. A name whose state is empty is off, or on by another one: named, it is on. Not turned on, as they need a choice nobody has
# made, or warn of nothing: STRATA_GCC_OFF, which tools/tests/warnings.test.mjs holds against gcc's list.
set(STRATA_GCC_OFF
  -Wsystem-headers # no warning of its own: it asks for those inside the headers of the compiler and of other libraries
  -Wabi= # compares with an older gcc, and nothing here meets a library one built: all of Strata is built at once, and apps speak to it in C (Abi.h)
  -Wlarger-than= -Wframe-larger-than= -Wstack-usage= # ask for a size: STRATA_GCC_SIZES
  -Wleading-whitespace= # off in base 1.6 too, by the owner's word (2027-01-01, "Yes, 1.6 too"; ROADMAP 860), and asked again for the one after: it asks which of tabs, spaces and a mix is right, and each forbids .clang-format's
  -Wchkp) # nothing since gcc 9, which still takes the name
# Not asked for yet in third_party, known since 2026-12-24: the owner's word for each by name is that the next release takes them up
# (ROADMAP 860). The only C here is libharu, and it gets the options of C++, as it always did, so what gcc has for C alone is off
# there: traditional, traditional-conversion, c++-compat, unsuffixed-float-constants, missing-prototypes, bad-function-cast,
# missing-variable-declarations, declaration-after-statement, and write-strings, which says discarded-qualifiers and which gcc has on by
# itself in C++ alone. These four are off in all of third_party, and on in all that is Strata's:
set(STRATA_GCC_NOT_YET_IN_THIRD_PARTY -Wlong-long -Wsuggest-attribute=returns_nonnull -Wtrailing-whitespace=any -Wvla)
# From which size in bytes on something is too large, in Strata's own code: one thing, and what one function takes of the stack. A stack
# that runs out ends the server, whatever the request was: large blocks belong on the heap.
set(STRATA_GCC_SIZES -Wlarger-than=1048576 -Wframe-larger-than=65536 -Wstack-usage=65536)
# In third_party one function takes 128 KB, for a table of all 65,536 letters (libharu, hpdf_font_cid.c, as a font is written): the
# least that lets it be. Nothing else there takes more than 14 KB.
set(STRATA_GCC_SIZES_IN_THIRD_PARTY -Wlarger-than=1048576 -Wframe-larger-than=132000 -Wstack-usage=132000)
function(strata_gcc_warnings place out)
  execute_process(COMMAND "${CMAKE_CXX_COMPILER}" -std=c++20 -Q --help=warnings -fsyntax-only -x c++ /dev/null OUTPUT_VARIABLE known COMMAND_ERROR_IS_FATAL ANY)
  string(REGEX REPLACE "\\[(available|ignored)[^\n]*" "elsewhere" known "${known}") # [available in ...] another language, [ignored] by gcc itself
  string(REGEX REPLACE "[][;]" " " known "${known}") # no list of cmake's
  string(REGEX MATCHALL "[^\n]+" lines "${known}")
  set(flags -Wall -Wextra -Wpedantic)
  foreach(line ${lines})
    if(line MATCHES "^ +(-W[A-Za-z0-9_+-]+=)<[0-9]+,([0-9]+)>[ \t]+-?[0-9]+$")
      list(APPEND flags "${CMAKE_MATCH_1}${CMAKE_MATCH_2}")
    elseif(line MATCHES "^ +(-W[a-z][A-Za-z0-9_+-]+(=[a-z_]+)?)[ \t]*( disabled )?$")
      list(APPEND flags "${CMAKE_MATCH_1}")
    endif()
  endforeach()
  list(REMOVE_ITEM flags ${STRATA_GCC_OFF} -Wlarger-than-) # the last: an older spelling of -Wlarger-than=
  # Choices that are no numbers: the one that says the most.
  list(APPEND flags -Wbidi-chars=any,ucn -Wnormalized=nfkc -Waligned-new=all -Wtrailing-whitespace=any)
  if(place STREQUAL "third_party")
    list(REMOVE_ITEM flags ${STRATA_GCC_NOT_YET_IN_THIRD_PARTY})
    list(APPEND flags ${STRATA_GCC_SIZES_IN_THIRD_PARTY})
  else()
    list(APPEND flags ${STRATA_GCC_SIZES})
  endif()
  set(${out} ${flags} PARENT_SCOPE)
endfunction()
