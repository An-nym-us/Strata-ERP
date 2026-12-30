# strata_add_app(): builds the app in the current folder as a mountable library.
#
# It reads app.json (name, version, summary, depends, after, data) and compiles every
# .cpp in the folder. "depends": ["contacts 1.2"] needs contacts 1.2 or newer, below 2.0;
# "after": ["hr"] sets the app up after hr when hr is installed too. The library also
# carries a fingerprint of its own headers and, for each app it depends on that sits in
# a folder beside it, the version and fingerprint it was built against, so the host
# can tell when it runs next to other code than it was built with. The data files app.json lists and every i18n/<language>.po
# are packed into the library, so an app stays one file to hand around. The same folder also builds on its own, with any compiler:
#   cmake -S apps/<name> -B <build dir> -DSTRATA_ROOT=<path to strata>
set(STRATA_SDK_INCLUDE "${CMAKE_CURRENT_LIST_DIR}/../include" CACHE INTERNAL "")
include(CheckCXXSourceCompiles)
include("${CMAKE_CURRENT_LIST_DIR}/StrataWarnings.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${STRATA_SHOWN_LIST}")

# The switches every Strata build shares, the host's and each app's alike, so the two cannot drift
# apart. Each is set with -D when a build folder is made:
#   STRATA_SANITIZE            the sanitizers to build with, empty for none: address (cl, clang-cl, gcc,
#                              clang), undefined (gcc, clang; clang-cl only as address;undefined), thread
#                              (gcc, clang). A sanitizer build stops at the first report. With cl or
#                              clang-cl use RelWithDebInfo.
#   STRATA_PROTECT             the compiler and linker protections: all (the default), none, or a list
#                              of guard ehcont cet stack sdl aslr stl (what each is: strata_target_flags).
#                              The default keeps all: none costs more than 5% alone on the million-row
#                              benchmark, the owner's rule (README.md, "Sanitizers and protections")
#   STRATA_SPECTRE             ON: the processor may not run ahead past a check with a number the check would refuse, which can give
#                              away what other memory holds: a fence stands behind each such check (/Qspectre, cl's alone). OFF by
#                              the owner's word (2026-12-24): it makes work in memory much slower (README.md, "Sanitizers and protections")
#   STRATA_WARNINGS_AS_ERRORS  ON: a compiler warning stops the build. ON in the host's own build (its
#                              programs and the sample apps built with it). OFF for an app built on
#                              its own, with the owner's yes (2026-12-24): somebody who writes an app
#                              sees every warning, and it stops the build only where they ask for that
#                              (-DSTRATA_WARNINGS_AS_ERRORS=ON, or set above strata_add_app()).
#                              Strata's own stop, with the host and alone (tools/test.ps1 -Cross).
set(STRATA_SANITIZE "" CACHE STRING "Sanitizers: address, undefined, thread (a list), or empty")
set(STRATA_PROTECT "all" CACHE STRING "Protections: all, none, or a list of guard ehcont cet stack sdl aslr stl")
option(STRATA_SPECTRE "The guard against Spectre, slower (cl alone)" OFF)
option(STRATA_ANALYZE "cl's static analyzer reads the code while it is built (tools/test.ps1 -Analyze)" OFF)
if(PROJECT_NAME STREQUAL "strata")
  option(STRATA_WARNINGS_AS_ERRORS "A compiler warning stops the build" ON)
else()
  option(STRATA_WARNINGS_AS_ERRORS "A compiler warning stops the build" OFF)
endif()

# A warning is mended in the code, never switched off around the build (the owner, 2026-12-23): not in the variables cl reads its
# options from, nor in the flags a build folder is made with. The project leaves out none itself, and what is said without stopping
# the build stands by name and place in cmake/warnings-shown.txt.
foreach(around "$ENV{CL}" "$ENV{_CL_}" "$ENV{CXXFLAGS}" "$ENV{CFLAGS}" "${CMAKE_CXX_FLAGS}" "${CMAKE_C_FLAGS}")
  if(" ${around} " MATCHES "[ \"'][/-](wd[0-9]+|w|w[1-4o][0-9]+|W0|WX-|Wno-[^ \"']+)[ \"']")
    message(FATAL_ERROR "Strata: a warning is switched off around this build (${CMAKE_MATCH_1}). Take it away and mend what the compiler says.")
  endif()
endforeach()

# A compiler that makes wrong programs builds nothing here (996): cl 19.51 and 19.52 lose what an object holds. The program is run once for
# each build folder and compiler. A folder also keeps the toolset it was made with: another one's headers beside it would be a mix.
if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" AND NOT CMAKE_CROSSCOMPILING)
  string(REGEX MATCH "^19\\.[0-9]+" of_compiler "${CMAKE_CXX_COMPILER_VERSION}")
  string(REGEX REPLACE "^14(\\.[0-9][0-9]).*" "19\\1" of_toolset "$ENV{VCToolsVersion}")
  if(of_toolset AND NOT of_toolset STREQUAL of_compiler)
    message(FATAL_ERROR "Strata: this build folder was made with cl ${CMAKE_CXX_COMPILER_VERSION}, and the toolset at work is $ENV{VCToolsVersion}. Make a new build folder for it.")
  endif()
  string(MAKE_C_IDENTIFIER "STRATA_COMPILER_RIGHT_${CMAKE_CXX_COMPILER_VERSION}" trust)
  if(NOT DEFINED ${trust})
    set(CMAKE_TRY_COMPILE_CONFIGURATION Release)
    try_run(answers compiles "${CMAKE_BINARY_DIR}/CompilerTrust" "${CMAKE_CURRENT_LIST_DIR}/CompilerTrust.cpp" COMPILE_DEFINITIONS /O2 /sdl)
    unset(CMAKE_TRY_COMPILE_CONFIGURATION)
    if(compiles AND answers EQUAL 0)
      set(${trust} TRUE CACHE INTERNAL "cmake/CompilerTrust.cpp gave the right answers")
    endif()
    unset(answers CACHE)
    unset(compiles CACHE)
  endif()
  if(NOT ${trust})
    message(FATAL_ERROR "Strata: this compiler (cl ${CMAKE_CXX_COMPILER_VERSION}) makes wrong programs: it loses what an object holds (cmake/CompilerTrust.cpp). "
                        "Use another toolset in a new build folder: vcvars64.bat -vcvars_ver=14.50, or 14.44; the Visual Studio Installer has them under \"Individual components\".")
  endif()
endif()

# Copies files next to a target's output after it is built: what a program loads at start
# (OpenSSL's library, a sanitizer's runtime) is found there on Windows.
function(strata_copy_beside target)
  if(ARGN)
    add_custom_command(TARGET ${target} POST_BUILD VERBATIM
      COMMAND ${CMAKE_COMMAND} "-DFILES=${ARGN}" "-DINTO=$<TARGET_FILE_DIR:${target}>" "-DLOCK=${CMAKE_BINARY_DIR}/copy-beside.lock" -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/CopyBeside.cmake")
  endif()
endfunction()

# Has a program look for its libraries in its own folder first and then where the system does, and nowhere else: the build
# folder itself is what a release is made of (tools/release.mjs), and a path of the computer that built it would be one on
# the server where others might put a library. Windows looks beside the program by itself.
function(strata_looks_beside target)
  set_target_properties(${target} PROPERTIES BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "$ORIGIN")
endfunction()

# Gives a target the warning level, sanitizers and protections the switches above ask for;
# `PROTECT <list>` replaces STRATA_PROTECT for this target alone (the checks' unprotected probe).
# Windows (cl and clang-cl), each protection by its name in STRATA_PROTECT:
#   guard   control-flow guard: a call through a pointer must land on a function start (/guard:cf; needs aslr)
#   ehcont  only listed places may be returned to from an exception (/guard:ehcont; needs guard)
#   cet     the processor's shadow stack checks every return (/CETCOMPAT)
#   stack   a stack buffer overrun is caught before the function returns (/GS)
#   sdl     unsafe C functions and uninitialised reads refused; with cl also a deleted pointer
#           spoiled, and stack turned on with it (/sdl). clang-cl ignores /sdl without a word, so
#           it gets the refusals as errors and has nothing for the pointer.
#   aslr    loaded at a random address, data never run as code (/DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT)
#   stl     the standard library checks indexes and sizes (_MSVC_STL_HARDENING, or
#           _CONTAINER_DEBUG_LEVEL on toolsets before 14.44)
# On Windows a name left out is switched off, also where the compiler would have it on by itself
# (/GS-, /DYNAMICBASE:NO ...), so `none` is really none and each protection can be measured alone.
# Linux (gcc and clang), the same names: guard and cet -fcf-protection (on ARM -mbranch-protection); stack
# -fstack-protector-strong -fstack-clash-protection; sdl -D_FORTIFY_SOURCE=3 and -ftrivial-auto-var-init=zero
# (clang-cl has the second too): a local variable read before it is set is zero, not what the stack held before; aslr PIE,
# full RELRO, no executable stack; stl _GLIBCXX_ASSERTIONS and libc++'s fast hardening mode. ehcont is Windows' alone:
# `all` leaves it out here. A protection asked for that has no switch for the processor or the system stops the build: it is
# never left out without a word (474). One not asked for is switched off here too, but for the stack that never runs as code.
function(strata_target_flags target)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "PROTECT")
  get_target_property(type ${target} TYPE)
  set(linked FALSE)
  if(type STREQUAL "EXECUTABLE" OR type STREQUAL "SHARED_LIBRARY" OR type STREQUAL "MODULE_LIBRARY")
    set(linked TRUE)
  endif()
  set(protect ${STRATA_PROTECT})
  if(DEFINED arg_PROTECT)
    set(protect ${arg_PROTECT})
  endif()
  if(protect STREQUAL "all")
    set(protect guard cet stack sdl aslr stl)
    if(MSVC)
      list(APPEND protect ehcont)
    endif()
  elseif(protect STREQUAL "none")
    set(protect "")
  endif()
  set(compile "")
  set(link "")
  set(defines "")
  if(STRATA_SPECTRE AND (NOT MSVC OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang"))
    message(FATAL_ERROR "Strata: STRATA_SPECTRE is cl's alone: this compiler has no such guard")
  endif()
  strata_place_of(${target} place) # whose code it is, for the warnings that are only said there

  if(MSVC)
    list(APPEND compile /utf-8 /permissive- /bigobj) # bigobj: room for as many sections as a file needs, no other code
    if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
      # What a precompiled header throws loses its copy constructor with clang on Windows (22.1.3): an error that is kept and
      # the one it was caught as then own one text, and it is freed twice (828; tests/basics/ExceptionTests.cpp).
      set_target_properties(${target} PROPERTIES DISABLE_PRECOMPILE_HEADERS ON)
      strata_shown_options(clang ${place} shown)
      list(APPEND compile /external:W0 -Weverything ${shown})
    else()
      if(CMAKE_CXX_COMPILER_VERSION VERSION_LESS 19.50)
        # 14.44 stops with a fault of its own (C1001) at more than half of the files that begin with the tests' precompiled header (996).
        set_target_properties(${target} PROPERTIES DISABLE_PRECOMPILE_HEADERS ON)
      endif()
      # Every warning cl has, in every header of ours too. Those of the compiler and of Windows (the folders in INCLUDE) and of
      # other libraries (CMake's SYSTEM folders) are not ours to mend.
      list(APPEND compile /Wall /external:env:INCLUDE /external:W0)
      if(STRATA_ANALYZE)
        strata_cl_rules(rules)
        foreach(option /analyze /analyze:external- "/analyze:plugin" "EspXEngine.dll" "/analyze:ruleset${rules}")
          list(APPEND compile $<$<COMPILE_LANGUAGE:CXX>:${option}>) # the C here is third_party's
        endforeach()
      endif()
    endif()
    if(STRATA_WARNINGS_AS_ERRORS)
      if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        list(APPEND compile /WX)
      else()
        strata_cl_stops(${place} stops)
        list(APPEND compile "@${stops}")
      endif()
      list(APPEND link /WX) # the linker's own
      if(type STREQUAL "STATIC_LIBRARY")
        set_property(TARGET ${target} APPEND PROPERTY STATIC_LIBRARY_OPTIONS /WX)
      endif()
    endif()
    if("guard" IN_LIST protect)
      # Windows checks the calls only in a file it may load at a random address: built without
      # aslr, strata_probe's call into the middle of a function went through (2026-12-10).
      if(NOT "aslr" IN_LIST protect)
        message(FATAL_ERROR "Strata: the protection guard needs aslr beside it")
      endif()
      list(APPEND compile /guard:cf)
      list(APPEND link /guard:cf)
    endif()
    if("ehcont" IN_LIST protect)
      # Alone it marks the file as guarded without guarding the calls, and strata_tests and
      # strata_bench were stopped (0xC0000409) before main when built that way (2026-12-10).
      if(NOT "guard" IN_LIST protect)
        message(FATAL_ERROR "Strata: the protection ehcont needs guard beside it")
      endif()
      list(APPEND compile /guard:ehcont)
      list(APPEND link /guard:ehcont)
    endif()
    if("cet" IN_LIST protect)
      list(APPEND link /CETCOMPAT)
    endif()
    if(STRATA_SPECTRE)
      list(APPEND compile /Qspectre)
    endif()
    # What it is linked with is looked for beside the program and in Windows' folder, never in the folder it is started from or in
    # PATH (466): LOAD_LIBRARY_SEARCH_APPLICATION_DIR and LOAD_LIBRARY_SEARCH_SYSTEM32. No switch leaves it out.
    # review: which folders Windows searches on an installed server, for the program and for each app's library, and who may write there
    list(APPEND link /DEPENDENTLOADFLAG:0xA00)
    if("stack" IN_LIST protect)
      list(APPEND compile /GS)
    elseif(NOT "sdl" IN_LIST protect OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
      # cl's /sdl brings /GS with it and overrides /GS- (warning D9025).
      list(APPEND compile /GS-)
    endif()
    if("sdl" IN_LIST protect)
      if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        set(sdl -Werror=deprecated-declarations -Werror=uninitialized /clang:-ftrivial-auto-var-init=zero)
      else()
        set(sdl /sdl)
      endif()
      # Proven when the build folder is made: an unsafe C function must be refused, or the
      # switch does nothing with this compiler (clang-cl takes /sdl and drops it).
      list(JOIN sdl " " CMAKE_REQUIRED_FLAGS)
      check_cxx_source_compiles("#include <cstring>\nint main() { char Buffer[4]; std::strcpy(Buffer, \"a\"); return Buffer[0]; }" STRATA_SDL_LETS_STRCPY_THROUGH)
      unset(CMAKE_REQUIRED_FLAGS)
      if(STRATA_SDL_LETS_STRCPY_THROUGH)
        message(FATAL_ERROR "Strata: the protection sdl (${sdl}) does not refuse strcpy with ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
      endif()
      list(APPEND compile ${sdl})
    endif()
    if("aslr" IN_LIST protect)
      list(APPEND link /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT)
    else()
      list(APPEND link /DYNAMICBASE:NO /HIGHENTROPYVA:NO /NXCOMPAT:NO)
    endif()
    if("stl" IN_LIST protect)
      # Toolset 14.44 renamed the switch and refuses the old name; 14.38 knows only the old one.
      check_cxx_source_compiles("#include <yvals.h>\n#ifndef _MSVC_STL_HARDENING\n#error before 14.44\n#endif\nint main() { return 0; }" STRATA_STL_HAS_HARDENING)
      if(STRATA_STL_HAS_HARDENING)
        list(APPEND defines _MSVC_STL_HARDENING=1)
      else()
        list(APPEND defines _CONTAINER_DEBUG_LEVEL=1)
      endif()
    endif()
  else()
    if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
      strata_shown_options(clang ${place} shown)
      list(APPEND compile -Weverything ${shown})
    else()
      strata_gcc_warnings(${place} warnings)
      # gcc reads -Wstrict-flex-arrays only beside -fstrict-flex-arrays, which also changes what it makes of an array at the end of
      # a structure. At 1 such an array of one, of none and without a size may all still be longer than it says, as st_blob's is, where
      # every text lives (Abi.h): never 2 or 3 here. gcc 15 heeds both in C alone; a later one may do so in C++, and take such a text for one letter.
      # review: that st_blob and every structure ending in an array mean the same with each gcc in use, and for apps built apart
      strata_shown_options(gcc ${place} shown)
      list(APPEND compile ${warnings} ${shown} -fstrict-flex-arrays=1)
      # gcc marks what an inline function or a template keeps once for the whole program, and the system lets go of no library with such
      # a mark: an app let go of would stay (tests/fixtures/LetGo.cpp). Clang and Microsoft's compiler never made such marks, so nothing
      # of ours can lean on them.
      list(APPEND compile -fno-gnu-unique)
    endif()
    if(STRATA_WARNINGS_AS_ERRORS)
      list(APPEND compile -Werror)
      list(APPEND link -Wl,--fatal-warnings) # the linker's own; ar, which makes the static libraries, has no such switch
    endif()
    # What a debugger reads is most of a library here (stock.so with gcc: 118 MB, and 4 without it), and the host takes no library of more
    # than 64 MB (MostLibraryBytes). Pressed together it is a third of that, and debuggers read it as it is.
    if(type STREQUAL "SHARED_LIBRARY") # a program has no such limit, and pressing the tests' takes minutes
      list(APPEND link -gz)
    endif()
    if("ehcont" IN_LIST protect)
      message(FATAL_ERROR "Strata: the protection ehcont is Windows' alone: leave it out of STRATA_PROTECT here")
    endif()
    # The processor's own checks of where a call lands (guard) and of returns (cet).
    set(branches none)
    if("guard" IN_LIST protect AND "cet" IN_LIST protect)
      set(branches both)
    elseif("guard" IN_LIST protect)
      set(branches guard)
    elseif("cet" IN_LIST protect)
      set(branches cet)
    endif()
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
      set(words "both=full" "guard=branch" "cet=return" "none=none")
      set(switch -fcf-protection)
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
      set(words "both=standard" "guard=bti" "cet=pac-ret" "none=none")
      set(switch -mbranch-protection)
    elseif(NOT branches STREQUAL "none")
      message(FATAL_ERROR "Strata: the protections guard and cet have no switch for the processor ${CMAKE_SYSTEM_PROCESSOR}: name the others in STRATA_PROTECT to build without these two")
    endif()
    if(switch)
      list(FILTER words INCLUDE REGEX "^${branches}=")
      string(REGEX REPLACE "^.*=" "=" word "${words}")
      list(APPEND compile ${switch}${word})
    endif()
    if("stack" IN_LIST protect)
      list(APPEND compile -fstack-protector-strong -fstack-clash-protection)
    else()
      list(APPEND compile -fno-stack-protector -fno-stack-clash-protection)
    endif()
    if("sdl" IN_LIST protect)
      # The C library's checked functions need the optimizer; without it the compiler warns.
      list(APPEND compile -ftrivial-auto-var-init=zero $<$<NOT:$<CONFIG:Debug>>:-U_FORTIFY_SOURCE> $<$<NOT:$<CONFIG:Debug>>:-D_FORTIFY_SOURCE=3>)
    else()
      list(APPEND compile -U_FORTIFY_SOURCE)
    endif()
    if("aslr" IN_LIST protect)
      set_target_properties(${target} PROPERTIES POSITION_INDEPENDENT_CODE ON)
      if(type STREQUAL "EXECUTABLE")
        list(APPEND link -pie)
      endif()
      list(APPEND link -Wl,-z,relro -Wl,-z,now -Wl,-z,noexecstack)
    else()
      list(APPEND link -Wl,-z,norelro -Wl,-z,lazy)
    endif()
    if("stl" IN_LIST protect)
      list(APPEND defines _GLIBCXX_ASSERTIONS _LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST)
    endif()
  endif()

  if(STRATA_SANITIZE)
    set(clang_cl FALSE)
    if(MSVC AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
      set(clang_cl TRUE)
    endif()
    if(MSVC AND CMAKE_BUILD_TYPE STREQUAL "Debug")
      message(FATAL_ERROR "Strata: a sanitizer build with ${CMAKE_CXX_COMPILER_ID} needs RelWithDebInfo (AddressSanitizer does not mix with /RTC1)")
    endif()
    if(MSVC AND NOT clang_cl)
      if(NOT STRATA_SANITIZE STREQUAL "address")
        message(FATAL_ERROR "Strata: cl has only the address sanitizer; '${STRATA_SANITIZE}' needs clang-cl")
      endif()
      # cl names the runtime in every object file; the linker finds it by itself.
      list(APPEND compile /fsanitize=address)
    else()
      list(JOIN STRATA_SANITIZE "," kinds)
      list(APPEND compile -fsanitize=${kinds} -fno-sanitize-recover=all)
      if(NOT MSVC)
        list(APPEND compile -fno-omit-frame-pointer)
        list(APPEND link -fsanitize=${kinds})
      endif()
    endif()
    if(WIN32)
      if(NOT "address" IN_LIST STRATA_SANITIZE)
        # clang-cl's undefined-behaviour runtime on its own is built for the static C runtime only.
        message(FATAL_ERROR "Strata: on Windows a sanitizer build needs address (with clang-cl: address;undefined)")
      endif()
      # The runtime: cl keeps it beside itself, clang-cl in its resource folder.
      get_filename_component(bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
      file(GLOB libs LIST_DIRECTORIES true "${bin}/../lib/clang/*/lib/windows")
      file(GLOB runtime "${bin}/clang_rt.asan_dynamic-x86_64.dll" "${libs}/clang_rt.asan_dynamic-x86_64.dll")
      if(NOT runtime)
        message(FATAL_ERROR "Strata: the address sanitizer's runtime was not found beside ${CMAKE_CXX_COMPILER}")
      endif()
      list(GET runtime 0 runtime)
      list(APPEND link /INCREMENTAL:NO)
      if(clang_cl)
        # CMake calls the linker itself for clang-cl, so the runtime is named here the way the clang-cl
        # driver names it, for programs and libraries alike (the undefined-behaviour checks are inside it).
        list(APPEND link "${libs}/clang_rt.asan_dynamic-x86_64.lib" /include:__asan_seh_interceptor "/wholearchive:${libs}/clang_rt.asan_dynamic_runtime_thunk-x86_64.lib")
        # clang-cl 22 at /O2 breaks C++'s `throw;` inside `catch (...)` when it prepares the
        # use-after-return check (a plain program that rethrows crashes in VCRUNTIME140). That check
        # is off at run time on Windows unless asked for, so nothing is lost by leaving it out.
        list(APPEND compile -fsanitize-address-use-after-return=never)
      endif()
      if(type STREQUAL "EXECUTABLE")
        strata_copy_beside(${target} "${runtime}")
      endif()
    endif()
  endif()

  target_compile_options(${target} PRIVATE ${compile})
  target_compile_definitions(${target} PRIVATE ${defines})
  if(linked)
    target_link_options(${target} PRIVATE ${link})
  endif()
endfunction()

# A version as the host reads it: numbers joined by dots ("1", "1.2", "19.0.1.3").
set(STRATA_VERSION_PATTERN "[0-9]+(\\.[0-9]+)*" CACHE INTERNAL "")

# An app's version from its app.json ("1.0" when it has none), checked: the host refuses any other.
function(strata_app_version dir out)
  file(READ "${dir}/app.json" json)
  string(JSON version ERROR_VARIABLE err GET "${json}" version)
  if(err)
    set(version "1.0")
  endif()
  if(NOT version MATCHES "^${STRATA_VERSION_PATTERN}$")
    message(FATAL_ERROR "${dir}/app.json: version \"${version}\" should be numbers joined by dots (\"1.2\")")
  endif()
  set(${out} "${version}" PARENT_SCOPE)
endfunction()

# Writes the source file that holds an app's data and language files, with a function that hands them to it:
# StrataAppFiles, or the name given as a fifth argument (the base app is inside the host, beside others in the tests).
function(strata_pack_files out dir data texts)
  set(function StrataAppFiles ${ARGN})
  list(GET function -1 function)
  # Its pictures (static/icon.svg) travel with the data files, and so do the files of static/ and its folders that app.json
  # lists under "files", which data files read with file="..."; the host knows both by their folder.
  strata_app_list("${dir}" files files)
  file(GLOB pictures CONFIGURE_DEPENDS RELATIVE "${dir}" "${dir}/static/*")
  foreach(picture ${pictures})
    if(IS_DIRECTORY "${dir}/${picture}" OR picture IN_LIST files)
      list(REMOVE_ITEM pictures "${picture}")
      continue()
    endif()
    file(SIZE "${dir}/${picture}" bytes)
    if(bytes GREATER 65536)
      message(FATAL_ERROR "${dir}/${picture} is ${bytes} bytes: an app's pictures are sent with every menu, so each may take 64 KB at most. One that only a data file reads (file=\"...\") is listed under \"files\" in app.json and may take 1 MB")
    endif()
  endforeach()
  foreach(file ${files})
    if(NOT EXISTS "${dir}/${file}" OR IS_DIRECTORY "${dir}/${file}")
      message(FATAL_ERROR "app.json lists \"${file}\" under files, which is no file in ${dir}")
    endif()
    file(SIZE "${dir}/${file}" bytes)
    if(bytes GREATER 1048576) # LargestPackedFile (src/mounting/DataLoad.h)
      message(FATAL_ERROR "${dir}/${file} is ${bytes} bytes: a file that a data file reads may take 1 MB at most")
    endif()
  endforeach()
  list(APPEND data ${pictures} ${files})
  set(arrays "")
  set(calls "")
  set(index 0)
  foreach(kind data texts)
    foreach(item ${${kind}})
      if(kind STREQUAL "data")
        set(path "${dir}/${item}")
        set(label "${item}")
        set(call "Data")
      else()
        set(path "${item}")
        get_filename_component(label "${item}" NAME_WE)
        set(call "Texts")
      endif()
      if(NOT EXISTS "${path}")
        message(FATAL_ERROR "app.json lists the data file '${item}', which is not in ${dir}")
      endif()
      set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${path}")
      file(READ "${path}" hex HEX)
      string(LENGTH "${hex}" size)
      math(EXPR size "${size} / 2")
      string(REGEX REPLACE "(................................................................)" "\\1\n" hex "${hex}")
      string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
      string(APPEND arrays "constexpr std::array<unsigned char, ${size}> File${index} = {{\n${bytes}}};\n")
      string(APPEND calls "\tApp.${call}(\"${label}\", ::Strata::Detail::TextFrom(File${index}.data(), File${index}.size()));\n")
      math(EXPR index "${index} + 1")
    endforeach()
  endforeach()
  set(text "// Written by the build (cmake/StrataApp.cmake): the files that travel inside this app.\n#include <Strata/Sdk.h>\n\n#include <array>\n\nnamespace\n{\n${arrays}} // namespace\n\nvoid ${function}(::Strata::FApp& App);\nvoid ${function}([[maybe_unused]] ::Strata::FApp& App) noexcept(false)\n{\n${calls}}\n")
  if(EXISTS "${out}")
    file(READ "${out}" had)
  else()
    set(had "")
  endif()
  if(NOT had STREQUAL text)
    file(WRITE "${out}" "${text}")
  endif()
endfunction()

# Writes a font as a source file, eight bytes to a number (a small computer's order, as every one Strata runs on has): the
# compiler reads it eight times as fast as single bytes. The array is named after the file, with _ for -, and its size beside it.
function(strata_pack_font from out)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${from}")
  if(EXISTS "${out}" AND NOT "${from}" IS_NEWER_THAN "${out}" AND NOT "${CMAKE_CURRENT_FUNCTION_LIST_FILE}" IS_NEWER_THAN "${out}")
    return()
  endif()
  get_filename_component(name "${from}" NAME_WE)
  string(MAKE_C_IDENTIFIER "${name}" name)
  file(SIZE "${from}" size)
  file(READ "${from}" hex HEX)
  math(EXPR missing "(8 - ${size} % 8) % 8")
  string(REPEAT "00" ${missing} zeros)
  string(REGEX REPLACE "(..)(..)(..)(..)(..)(..)(..)(..)" "0x\\8\\7\\6\\5\\4\\3\\2\\1,\n" numbers "${hex}${zeros}")
  file(WRITE "${out}" "// Written by the build (cmake/StrataApp.cmake) from ${name}.ttf.\n#include <cstddef>\n#include <cstdint>\nnamespace Strata::Documents\n{\nextern const uint64_t ${name}[];\nextern const size_t ${name}Size;\nconst uint64_t ${name}[] = {\n${numbers}};\nconstexpr size_t ${name}Size = ${size};\n} // namespace Strata::Documents\n")
endfunction()

# The fingerprint of an app's interface: its headers, and the interfaces of the apps
# it depends on that sit beside it (their headers are included through its own).
function(strata_app_interface dir out)
  set(seen ${ARGN})
  get_filename_component(dir "${dir}" ABSOLUTE)
  if(dir IN_LIST seen)
    set(${out} "" PARENT_SCOPE) # a circle: the host says so when the apps meet
    return()
  endif()
  list(APPEND seen "${dir}")
  file(GLOB_RECURSE headers RELATIVE "${dir}" "${dir}/*.h") # those in its subfolders too, each by its path in the app
  list(SORT headers)
  set(text "")
  foreach(header ${headers})
    file(SHA256 "${dir}/${header}" hash)
    string(APPEND text "${header}:${hash};")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${dir}/${header}")
  endforeach()
  strata_app_needs("${dir}" needs)
  foreach(need ${needs})
    string(REGEX MATCH "^[^ ]+" dep "${need}")
    if(EXISTS "${dir}/../${dep}/app.json")
      strata_app_interface("${dir}/../${dep}" inner ${seen})
      string(APPEND text "${dep}:${inner};")
    endif()
  endforeach()
  string(SHA256 hash "${text}")
  string(SUBSTRING "${hash}" 0 16 hash)
  set(${out} "${hash}" PARENT_SCOPE)
endfunction()

# The entries of a list in app.json ("depends", "after", "data", "files"), checked: a dependency
# is a name and maybe a version, a file lies under static/.
function(strata_app_list dir key out)
  file(READ "${dir}/app.json" json)
  set(items "")
  string(JSON count ERROR_VARIABLE err LENGTH "${json}" ${key})
  if(NOT err AND count GREATER 0)
    math(EXPR last "${count} - 1")
    foreach(i RANGE ${last})
      string(JSON item GET "${json}" ${key} ${i})
      if(key STREQUAL "depends" AND NOT item MATCHES "^[a-z][a-z0-9_]*( ${STRATA_VERSION_PATTERN})?$")
        message(FATAL_ERROR "${dir}/app.json: \"${item}\" in depends should be an app name, maybe followed by a version (\"contacts 1.2\")")
      endif()
      if(key STREQUAL "after" AND NOT item MATCHES "^[a-z][a-z0-9_]*$")
        message(FATAL_ERROR "${dir}/app.json: \"${item}\" in after should be an app name")
      endif()
      if(key STREQUAL "files" AND NOT item MATCHES "^static(/[A-Za-z0-9_-][A-Za-z0-9_.-]*)+$")
        message(FATAL_ERROR "${dir}/app.json: \"${item}\" in files should be a file under static/ (\"static/img/logo.png\")")
      endif()
      list(APPEND items "${item}")
    endforeach()
  endif()
  set(${out} "${items}" PARENT_SCOPE)
endfunction()
function(strata_app_needs dir out)
  strata_app_list("${dir}" depends items)
  set(${out} "${items}" PARENT_SCOPE)
endfunction()

# What a library of an app takes of the memory is on the account of the work it does for the host (src/basics/HeldMemory.h). On
# Windows each library has a new and delete of its own: these are built into it and tell the host. On Linux it uses the host's.
function(strata_count_memory target)
  if(WIN32)
    target_sources(${target} PRIVATE "${STRATA_SDK_INCLUDE}/../cmake/AppMemory.cpp" "${STRATA_SDK_INCLUDE}/../src/basics/MemoryOperators.cpp")
    # This one file finds the host's headers, and no other of the app does.
    set_source_files_properties("${STRATA_SDK_INCLUDE}/../cmake/AppMemory.cpp" TARGET_DIRECTORY ${target} PROPERTIES INCLUDE_DIRECTORIES "${STRATA_SDK_INCLUDE}/../src")
  endif()
endfunction()

function(strata_add_app)
  set(dir "${CMAKE_CURRENT_SOURCE_DIR}")
  file(READ "${dir}/app.json" json)
  string(JSON name GET "${json}" name)
  strata_app_version("${dir}" version)
  string(JSON summary ERROR_VARIABLE err GET "${json}" summary)
  if(err)
    set(summary "")
  endif()
  # What the host reads from the library: see st_app_info.depends in Strata/Abi.h.
  set(deps "")
  strata_app_needs("${dir}" needs)
  foreach(need ${needs})
    string(REGEX MATCH "^[^ ]+" dep "${need}")
    get_filename_component(sibling "${dir}/../${dep}" ABSOLUTE)
    if(EXISTS "${sibling}/app.json")
      set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${sibling}/app.json")
      strata_app_version("${sibling}" dep_version)
      strata_app_interface("${sibling}" dep_interface)
      set(need "${need} @${dep_version}:${dep_interface}")
    endif()
    list(APPEND deps "${need}")
  endforeach()
  strata_app_list("${dir}" after after)
  foreach(item ${after})
    list(APPEND deps "after ${item}")
  endforeach()
  strata_app_interface("${dir}" own_interface)
  list(APPEND deps "=${own_interface}")
  list(JOIN deps "," deps_csv)

  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${dir}/app.json")
  strata_app_list("${dir}" data data)
  file(GLOB texts CONFIGURE_DEPENDS "${dir}/i18n/*.po")
  set(packed "${CMAKE_CURRENT_BINARY_DIR}/${name}_files.cpp")
  strata_pack_files("${packed}" "${dir}" "${data}" "${texts}")

  file(GLOB sources CONFIGURE_DEPENDS "${dir}/*.cpp")
  set(target "app_${name}")
  add_library(${target} SHARED ${sources} "${packed}")
  strata_count_memory(${target})
  if(NOT STRATA_APPS_OUT)
    set(STRATA_APPS_OUT "${CMAKE_BINARY_DIR}/apps")
  endif()
  set_target_properties(${target} PROPERTIES
    OUTPUT_NAME "${name}" PREFIX ""
    CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_VISIBILITY_PRESET hidden
    RUNTIME_OUTPUT_DIRECTORY "${STRATA_APPS_OUT}"
    LIBRARY_OUTPUT_DIRECTORY "${STRATA_APPS_OUT}")
  foreach(cfg DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set_target_properties(${target} PROPERTIES
      RUNTIME_OUTPUT_DIRECTORY_${cfg} "${STRATA_APPS_OUT}"
      LIBRARY_OUTPUT_DIRECTORY_${cfg} "${STRATA_APPS_OUT}")
  endforeach()
  # An app needs only the SDK headers: it does not link against the host.
  # Other apps' headers (<contacts/Contacts.h>) are found beside this one, and for an app built on its own among Strata's.
  target_include_directories(${target} PRIVATE "${STRATA_SDK_INCLUDE}" "${dir}/.." "${STRATA_SDK_INCLUDE}/../apps")
  # Connections to other servers (src/wire) are built into an app that needs them (mail), and nothing else of the host is seen.
  target_include_directories(${target} PRIVATE "${STRATA_SDK_INCLUDE}/../src/wire")
  target_include_directories(${target} SYSTEM PRIVATE "${STRATA_SDK_INCLUDE}/../third_party") # <json.hpp>, for an app that reads or writes JSON
  target_compile_definitions(${target} PRIVATE
    STRATA_APP_NAME="${name}" STRATA_APP_VERSION="${version}"
    STRATA_APP_DEPENDS="${deps_csv}" STRATA_APP_SUMMARY="${summary}")
  strata_target_flags(${target})
  set(host "${STRATA_SDK_INCLUDE}/../src/mounting/LibraryFile.h")
  if(EXISTS "${host}") # not for an app built on its own with the headers alone: there the server says it
    add_custom_command(TARGET ${target} POST_BUILD VERBATIM
      COMMAND ${CMAKE_COMMAND} -D "library=$<TARGET_FILE:${target}>" -D "host=${host}" -P "${STRATA_SDK_INCLUDE}/../cmake/LibrarySize.cmake")
  endif()
  set_property(GLOBAL APPEND PROPERTY STRATA_APP_TARGETS ${target})
endfunction()
