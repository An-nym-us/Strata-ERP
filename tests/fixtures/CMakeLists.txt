# Libraries the loader must refuse, or must find built against other code than what is mounted.
set(out "${CMAKE_BINARY_DIR}/fixtures")
function(strata_fixture name source)
  add_library(fx_${name} SHARED ${source})
  target_include_directories(fx_${name} PRIVATE "${CMAKE_SOURCE_DIR}/include" "${CMAKE_SOURCE_DIR}/apps" "${CMAKE_SOURCE_DIR}/src")
  set_target_properties(fx_${name} PROPERTIES OUTPUT_NAME "${name}" PREFIX ""
    RUNTIME_OUTPUT_DIRECTORY "${out}" LIBRARY_OUTPUT_DIRECTORY "${out}")
  strata_target_flags(fx_${name} ${ARGN})
  set_property(GLOBAL APPEND PROPERTY STRATA_FIXTURE_TARGETS fx_${name})
endfunction()
strata_fixture(notanapp NotAnApp.cpp)
strata_fixture(leaves Leaves.cpp)
strata_fixture(takes Takes.cpp)
strata_count_memory(fx_takes) # as strata_add_app does for every app
strata_fixture(takes-uncounted Takes.cpp) # as built before there was that
if(NOT WIN32) # one the system keeps when it is let go of, as it keeps some of gcc's
  strata_fixture(stays NotAnApp.cpp)
  target_link_options(fx_stays PRIVATE -Wl,-z,nodelete)
endif()
strata_fixture(badabi BadAbi.cpp)
strata_fixture(badsig BadSig.cpp)
target_compile_definitions(fx_badsig PRIVATE STRATA_APP_NAME="badsig" STRATA_APP_VERSION="1.0"
  STRATA_APP_DEPENDS="contacts" STRATA_APP_SUMMARY="")
strata_fixture(passedkeys PassedKeys.cpp)
target_compile_definitions(fx_passedkeys PRIVATE STRATA_APP_NAME="passedkeys" STRATA_APP_VERSION="1.0" STRATA_APP_DEPENDS="contacts" STRATA_APP_SUMMARY="")
# Apps that call a method by a wrong key, built as every app is.
set(STRATA_APPS_OUT "${out}") # of this folder alone
foreach(name key_own key_lent key_base key_quiet key_owner key_ahead key_apart)
  add_subdirectory(keys/${name})
  set_property(GLOBAL APPEND PROPERTY STRATA_FIXTURE_TARGETS app_${name})
endforeach()
add_subdirectory(packing) # one whose data file reads files packed with it
set_property(GLOBAL APPEND PROPERTY STRATA_FIXTURE_TARGETS app_packing)
# Built for the interface before the oldest one that is taken: a library that has to be rebuilt.
strata_fixture(oldabi BadAbi.cpp)
target_compile_definitions(fx_oldabi PRIVATE "FIXTURE_ABI=(STRATA_ABI_OLDEST - 1u)" FIXTURE_NAME="oldabi")
# The apps that are kept at each release, as they are now: one that uses what Strata offers, and one that brings views and data
# files. And both for each interface that was released and is taken
# (tests/released/<number>, made by node tools/interface.mjs --release): built with the headers of its day and no others, and once
# more, not a letter of it changed, with today's, as its author builds it again (now-<number>).
set(kept_apps "kept|Kept.cpp|kept|" "kept-files|KeptFiles.cpp|files|")
file(GLOB released CONFIGURE_DEPENDS RELATIVE "${CMAKE_SOURCE_DIR}/tests/released" "${CMAKE_SOURCE_DIR}/tests/released/*")
foreach(number ${released})
  set(headers "${CMAKE_BINARY_DIR}/tests/released/${number}")
  file(ARCHIVE_EXTRACT INPUT "${CMAKE_SOURCE_DIR}/tests/released/${number}/headers.tar.gz" DESTINATION "${headers}")
  set(app "${CMAKE_SOURCE_DIR}/tests/released/${number}/App.cpp")
  list(APPEND kept_apps "released-${number}|${app}|kept|${headers}" "now-${number}|${app}|kept|")
  set(app "${CMAKE_SOURCE_DIR}/tests/released/${number}/Files.cpp")
  list(APPEND kept_apps "released-files-${number}|${app}|files|${headers}" "now-files-${number}|${app}|files|")
  # One that adds to the messages and notes of other apps, built with the headers of that day (tests/apps/NotesTests.cpp).
  strata_fixture(adds-to-notes-${number} AddsToNotes.cpp)
  set_property(TARGET fx_adds-to-notes-${number} PROPERTY INCLUDE_DIRECTORIES "${headers}")
  target_compile_definitions(fx_adds-to-notes-${number} PRIVATE STRATA_APP_NAME="adds_to_notes" STRATA_APP_VERSION="1.0"
    STRATA_APP_DEPENDS="sale" STRATA_APP_SUMMARY="An app that adds to messages")
endforeach()
foreach(kept ${kept_apps})
  string(REPLACE "|" ";" parts "${kept}")
  list(GET parts 0 name)
  list(GET parts 1 source)
  list(GET parts 2 app)
  list(GET parts 3 headers)
  strata_fixture(${name} "${source}")
  if(headers)
    set_property(TARGET fx_${name} PROPERTY INCLUDE_DIRECTORIES "${headers}")
  endif()
  target_compile_definitions(fx_${name} PRIVATE STRATA_APP_NAME="${app}" STRATA_APP_VERSION="1.0"
    STRATA_APP_DEPENDS="" STRATA_APP_SUMMARY="An app that is kept")
endforeach()
# Built against contacts 0.9 (another major version), against contacts 1.0 with other
# headers, and needing a contacts newer than the one there is.
foreach(fixture "stalemajor|contacts @0.9:00000000000000aa" "staleheaders|contacts @1.0:00000000000000bb" "needsnewer|contacts 1.5")
  string(REPLACE "|" ";" parts "${fixture}")
  list(GET parts 0 name)
  list(GET parts 1 depends)
  strata_fixture(${name} Dependent.cpp)
  target_compile_definitions(fx_${name} PRIVATE STRATA_APP_NAME="${name}" STRATA_APP_VERSION="1.0"
    STRATA_APP_DEPENDS="${depends}" STRATA_APP_SUMMARY="")
endforeach()
# One app at five versions, each a file of its own as a new version is put beside an old one: Grown.cpp
# says what each has. One that needs it, at two versions. And one built without protections.
foreach(step 1 2 3 4 5)
  math(EXPR minor "${step} - 1")
  strata_fixture(grown-1.${minor} Grown.cpp)
  target_compile_definitions(fx_grown-1.${minor} PRIVATE FIXTURE_STEP=${step} STRATA_APP_NAME="grown" STRATA_APP_VERSION="1.${minor}"
    STRATA_APP_DEPENDS="" STRATA_APP_SUMMARY="An app that grows")
endforeach()
foreach(minor 0 1)
  strata_fixture(leaf-1.${minor} Dependent.cpp)
  target_compile_definitions(fx_leaf-1.${minor} PRIVATE STRATA_APP_NAME="leaf" STRATA_APP_VERSION="1.${minor}"
    STRATA_APP_DEPENDS="grown" STRATA_APP_SUMMARY="")
endforeach()
# An app whose build changes while its version may stay, and one that needs it (Shifting.cpp): file|step|version|leaf.
foreach(fixture "shifting-1.0|1|1.0|0" "shifting-1.0b|2|1.0|0" "shifting-1.0c|3|1.0|0" "shifting-1.0d|4|1.0|0" "shifting-1.1|2|1.1|0" "shifting-1.2|3|1.2|0" "shifting-1.3|5|1.3|0"
                "shifting-1.0r|6|1.0|0" "shifting-1.0p|7|1.0|0" "shifting-1.0s|8|1.0|0"
                "shiftleaf-1.0|1|1.0|1" "shiftleaf-1.0b|2|1.0|1" "shiftleaf-1.1|2|1.1|1")
  string(REPLACE "|" ";" parts "${fixture}")
  list(GET parts 0 file)
  list(GET parts 1 step)
  list(GET parts 2 version)
  list(GET parts 3 leaf)
  strata_fixture(${file} Shifting.cpp)
  if(leaf)
    target_compile_definitions(fx_${file} PRIVATE STRATA_APP_NAME="shiftleaf" STRATA_APP_DEPENDS="shifting")
  else()
    target_compile_definitions(fx_${file} PRIVATE STRATA_APP_NAME="shifting" STRATA_APP_DEPENDS="")
  endif()
  target_compile_definitions(fx_${file} PRIVATE FIXTURE_STEP=${step} FIXTURE_LEAF=${leaf} STRATA_APP_VERSION="${version}" STRATA_APP_SUMMARY="")
endforeach()
# An app whose fields change what they hold, or go, from version to version (Keeping.cpp): file|step|version.
foreach(fixture "keeping-1.0|1|1.0" "keeping-1.1|2|1.1" "keeping-1.2|3|1.2" "keeping-1.3|4|1.3" "keeping-1.1p|5|1.1" "keeping-1.1h|6|1.1" "keeping-1.4|7|1.4" "keeping-1.5|8|1.5")
  string(REPLACE "|" ";" parts "${fixture}")
  list(GET parts 0 file)
  list(GET parts 1 step)
  list(GET parts 2 version)
  strata_fixture(${file} Keeping.cpp)
  target_compile_definitions(fx_${file} PRIVATE FIXTURE_STEP=${step} STRATA_APP_NAME="keeping" STRATA_APP_DEPENDS="" STRATA_APP_VERSION="${version}" STRATA_APP_SUMMARY="")
endforeach()
strata_fixture(widening Widening.cpp)
target_compile_definitions(fx_widening PRIVATE STRATA_APP_NAME="widening" STRATA_APP_DEPENDS="keeping" STRATA_APP_VERSION="1.0" STRATA_APP_SUMMARY="")
strata_fixture(weak Dependent.cpp PROTECT none)
target_compile_definitions(fx_weak PRIVATE STRATA_APP_NAME="weak" STRATA_APP_VERSION="1.0" STRATA_APP_DEPENDS="contacts" STRATA_APP_SUMMARY="")

# A library with model classes, and the program that loads it and lets go of it many times to count what is lost.
strata_fixture(classes Classes.cpp)
strata_fixture(noclasses Classes.cpp)
target_compile_definitions(fx_noclasses PRIVATE FIXTURE_PLAIN)
add_executable(strata_letgo LetGo.cpp)
target_include_directories(strata_letgo PRIVATE "${CMAKE_SOURCE_DIR}/include" "${CMAKE_SOURCE_DIR}/src")
set_target_properties(strata_letgo PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${out}")
strata_target_flags(strata_letgo)
target_link_libraries(strata_letgo PRIVATE ${CMAKE_DL_LIBS})
set_property(GLOBAL APPEND PROPERTY STRATA_FIXTURE_TARGETS strata_letgo)

# A program that breaks one safety rule on purpose, so the checks can see the protections and the
# sanitizers stop it (tools/check.mjs: protect, sanitize). Its twin is built with no protection at
# all: every mark the check looks for must be missing there and every rule must go through, or the
# mark or the probe does not tell a protected build from an unprotected one.
foreach(probe strata_probe strata_probe_bare)
  add_executable(${probe} Probe.cpp)
  target_include_directories(${probe} PRIVATE "${CMAKE_SOURCE_DIR}/src")
  set_target_properties(${probe} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${out}")
  set_property(GLOBAL APPEND PROPERTY STRATA_FIXTURE_TARGETS ${probe})
endforeach()
strata_target_flags(strata_probe)
strata_target_flags(strata_probe_bare PROTECT none)
# What apps built against another are told by, its headers' fingerprint, sees the headers in its subfolders: with another
# one there it is another. Tried here, where the function is, and nothing is built if it does not hold.
set(nested "${CMAKE_CURRENT_BINARY_DIR}/nested")
file(WRITE "${nested}/app.json" "{\"name\": \"nested\"}")
foreach(text first second)
  file(WRITE "${nested}/models/Thing.h" "${text}")
  strata_app_interface("${nested}" fingerprint_${text})
endforeach()
if(fingerprint_first STREQUAL fingerprint_second)
  message(FATAL_ERROR "an app's fingerprint does not see the headers in its subfolders")
endif()
