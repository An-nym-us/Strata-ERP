cmake_minimum_required(VERSION 3.20)
# The version is written once, in the code: a change there configures anew.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/basics/Version.h")
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/src/basics/Version.h" strata_version REGEX "StrataVersion = ")
string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" strata_version "${strata_version}")
project(strata VERSION ${strata_version} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# CMake begins a precompiled header with a line that has gcc and clang take all of it for a library of the system: they say nothing then of
# the tests' Harness.h, of what it includes, or of its macros wherever a test uses them. Without that line they do, in every build (947).
set(CMAKE_PCH_PROLOGUE "")

# Where built app libraries land. The host mounts every library in a folder.
set(STRATA_APPS_OUT "${CMAKE_BINARY_DIR}/apps" CACHE PATH "Output folder for app libraries")
# Warnings, sanitizers and protections come from the same function the apps use (strata_target_flags).
include(cmake/StrataApp.cmake)

# -DSTRATA_FUZZ=ON builds the fuzz programs only (tests/fuzz): everything under AddressSanitizer through
# strata_target_flags, with its warnings and protections, and the host's own code instrumented for
# libFuzzer as well. With cl, configure it as RelWithDebInfo.
option(STRATA_FUZZ "Build the fuzz programs, with AddressSanitizer and libFuzzer" OFF)
if(STRATA_FUZZ)
  if(NOT MSVC)
    message(FATAL_ERROR "STRATA_FUZZ is set up for cl so far")
  endif()
  # A plain variable over the cache setting, for the host, its apps and the fuzz programs alike.
  set(STRATA_SANITIZE address)
  set(STRATA_FUZZ_FLAGS /fsanitize=fuzzer)
endif()
# The fuzz targets, one per reader of outside text. strata_tests replays their saved inputs.
file(GLOB STRATA_FUZZ_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/tests/fuzz/Fuzz*.cpp")
# Writes `file` with Targets() of tests/fuzz/Fuzz.h: the target of each source tests/fuzz/Fuzz<Key>.cpp. One without its target
# is not linked.
function(strata_list_fuzz_targets file)
  set(declared "")
  set(listed "")
  foreach(source ${ARGN})
    get_filename_component(target "${source}" NAME_WE)
    string(APPEND declared "extern const FEntry ${target};\n")
    string(APPEND listed "\t&${target},\n")
  endforeach()
  file(CONFIGURE OUTPUT "${file}" CONTENT "// Written by CMakeLists.txt: the fuzz targets of this program.
#include \"fuzz/Fuzz.h\"

#include <Strata/Sdk.h>

#include <array>

namespace Strata::Fuzz
{
${declared}static constexpr auto All = std::to_array<const FEntry*>({
${listed}});
TListView<const FEntry* const> Targets() noexcept
{
	return All;
}
} // namespace Strata::Fuzz
" @ONLY)
endfunction()

# What an open screen is told of changes (src/live): it knows nothing of the rest.
file(GLOB STRATA_LIVE_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/live/*.cpp")
add_library(strata_live STATIC ${STRATA_LIVE_SOURCES})
target_include_directories(strata_live PUBLIC src)
# The framework itself, a folder for each subject (src/<subject>): a file put into one is built with it.
set(STRATA_CORE_SOURCES "")
foreach(subject basics wire models records storage swarm mounting settings access login views jobs exchange)
  file(GLOB found CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/${subject}/*.cpp")
  list(APPEND STRATA_CORE_SOURCES ${found})
endforeach()
# The base app (apps/base, laid out as Odoo's odoo/addons/base) is always there, so it is built into the host.
file(GLOB_RECURSE STRATA_BASE_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/apps/base/*.cpp")
list(APPEND STRATA_CORE_SOURCES ${STRATA_BASE_SOURCES})
add_library(strata_core STATIC ${STRATA_CORE_SOURCES})
# Data files are Odoo's XML, read with pugixml (third_party/pugixml, MIT licence); Excel workbooks are zip files, opened with miniz
# (third_party/miniz, MIT licence), built as C++ like the rest (two words changed for it). They are a library apart: what the
# compiler is let to say of other people's code without stopping the build is let there alone (cmake/warnings-shown.txt).
add_library(strata_third_party STATIC third_party/pugixml/pugixml.cpp third_party/miniz/miniz.c)
set_source_files_properties(third_party/miniz/miniz.c PROPERTIES LANGUAGE CXX)
target_link_libraries(strata_core PRIVATE strata_third_party)
target_include_directories(strata_core PUBLIC src)
# The base app's data files, pictures and words in other languages travel inside the host, as an app's do inside its library;
# its version and summary are read from its app.json, as an app's are.
set(STRATA_BASE_DIR "${CMAKE_SOURCE_DIR}/apps/base")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${STRATA_BASE_DIR}/app.json")
strata_app_list("${STRATA_BASE_DIR}" data STRATA_BASE_DATA)
file(GLOB STRATA_BASE_TEXTS CONFIGURE_DEPENDS "${STRATA_BASE_DIR}/i18n/*.po")
strata_pack_files("${CMAKE_BINARY_DIR}/base_files.cpp" "${STRATA_BASE_DIR}" "${STRATA_BASE_DATA}" "${STRATA_BASE_TEXTS}" StrataBaseFiles)
target_sources(strata_core PRIVATE "${CMAKE_BINARY_DIR}/base_files.cpp")
strata_app_version("${STRATA_BASE_DIR}" STRATA_BASE_VERSION)
file(READ "${STRATA_BASE_DIR}/app.json" STRATA_BASE_MANIFEST)
string(JSON STRATA_BASE_SUMMARY GET "${STRATA_BASE_MANIFEST}" summary)
set_property(SOURCE "${STRATA_BASE_DIR}/BaseApp.cpp" APPEND PROPERTY COMPILE_DEFINITIONS STRATA_BASE_VERSION="${STRATA_BASE_VERSION}" STRATA_BASE_SUMMARY="${STRATA_BASE_SUMMARY}")
target_include_directories(strata_core SYSTEM PRIVATE third_party third_party/pugixml third_party/miniz)

# PostgreSQL storage uses libpq, PostgreSQL's own client library. Point CMake
# at an installation with -DPostgreSQL_ROOT=<folder> if it is not found.
# PostgreSQL is required: the server has no other storage (the memory storage is for the tests alone).
find_package(PostgreSQL)
if(NOT PostgreSQL_FOUND)
  message(FATAL_ERROR "Strata needs PostgreSQL's client library, libpq: install PostgreSQL (or libpq-dev) and, if CMake does not find it, give -DPostgreSQL_ROOT=<folder>")
endif()
target_link_libraries(strata_core PUBLIC PostgreSQL::PostgreSQL)
message(STATUS "Strata: PostgreSQL storage through libpq ${PostgreSQL_VERSION_STRING}")
# apps/ after include/: the base app's model headers are <base/models/res_partner.h>, as apps include them.
target_include_directories(strata_core PUBLIC include apps)

# Passwords and tokens use OpenSSL 3.2 or newer; cmake/StrataOpenSSL.cmake says where it is looked for.
include(cmake/StrataOpenSSL.cmake)

# What a program finds beside itself on Windows: OpenSSL, libpq and what libpq needs. It looks nowhere else but in Windows' own
# folder (strata_target_flags), so a file of that name in the folder it is started from, or in one PATH names, is not taken (466).
set(STRATA_DLLS_BESIDE ${STRATA_OPENSSL_DLLS})
if(WIN32)
  get_filename_component(libpq_folder "${PostgreSQL_LIBRARY_DIRS}" DIRECTORY)
  execute_process(COMMAND "${CMAKE_COMMAND}" "-Dlibrary=${libpq_folder}/bin/libpq.dll" -P "${CMAKE_SOURCE_DIR}/cmake/LibrariesOf.cmake"
    OUTPUT_VARIABLE libpq_dlls OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
  foreach(dll ${libpq_dlls})
    get_filename_component(name "${dll}" NAME)
    if(NOT "${STRATA_OPENSSL_DLLS}" MATCHES "${name}") # of OpenSSL the one this build uses
      list(APPEND STRATA_DLLS_BESIDE "${dll}")
    endif()
  endforeach()
endif()
target_link_libraries(strata_core PUBLIC strata_live OpenSSL::Crypto strata_openssl_ssl) # ssl: the connections of src/wire
if(WIN32)
  target_link_libraries(strata_core PUBLIC ws2_32 crypt32 iphlpapi) # sockets, the system's trusted certificates and its networks, for src/wire
endif()
# How a language writes numbers and days, and what it calls a country (apps/base/models/ir_wording.cpp and res_country.cpp):
# Windows carries ICU, Linux has it as a package.
if(UNIX)
  find_package(ICU REQUIRED COMPONENTS i18n uc)
  target_link_libraries(strata_core PUBLIC ${CMAKE_DL_LIBS} ICU::i18n ICU::uc)
else()
  target_link_libraries(strata_core PUBLIC icu)
endif()

# Printed documents: a layout kept as a view, filled in and drawn as a PDF (src/documents). The file itself is written by libHaru
# (third_party/libharu, zlib licence), with the Noto fonts (third_party/noto, SIL Open Font License) inside the program.
file(GLOB STRATA_HARU_SOURCES "${CMAKE_SOURCE_DIR}/third_party/libharu/src/*.c")
add_library(strata_haru STATIC ${STRATA_HARU_SOURCES})
target_include_directories(strata_haru PRIVATE third_party/libharu/include)
set(STRATA_FONTS "")
foreach(font NotoSans-Regular NotoSans-Bold NotoSerif-Regular NotoSerif-Bold)
  strata_pack_font("${CMAKE_SOURCE_DIR}/third_party/noto/${font}.ttf" "${CMAKE_BINARY_DIR}/${font}.cpp")
  list(APPEND STRATA_FONTS "${CMAKE_BINARY_DIR}/${font}.cpp")
endforeach()
file(GLOB STRATA_DOCUMENT_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/documents/*.cpp")
# Barcodes are worked out by three writers of ZXing-C++ (third_party/zxing, Apache 2.0 licence).
file(GLOB STRATA_BARCODE_SOURCES "${CMAKE_SOURCE_DIR}/third_party/zxing/*.cpp" "${CMAKE_SOURCE_DIR}/third_party/zxing/oned/*.cpp")
add_library(strata_barcodes STATIC ${STRATA_BARCODE_SOURCES})
target_include_directories(strata_barcodes PRIVATE third_party/zxing)
target_compile_definitions(strata_barcodes PRIVATE ZXING_INTERNAL)
add_library(strata_documents STATIC ${STRATA_DOCUMENT_SOURCES} ${STRATA_FONTS})
target_include_directories(strata_documents SYSTEM PRIVATE third_party/libharu/include third_party/pugixml third_party/miniz third_party/zxing)
target_include_directories(strata_documents PUBLIC src)
target_link_libraries(strata_documents PUBLIC strata_core PRIVATE strata_haru strata_barcodes)
target_link_libraries(strata_haru PRIVATE strata_third_party) # it packs with miniz

# The remote interface (JSON over HTTP). It uses two header-only libraries kept
# in third_party/: cpp-httplib and nlohmann/json.
find_package(Threads REQUIRED)
file(GLOB STRATA_SERVER_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/server/*.cpp")
# Crash reports (src/crashes): catching a crash into a file, the report kept between starts, the address of a Sentry
# server and the envelope of one crash. The server sends them (src/server/CrashSending.cpp).
file(GLOB STRATA_CRASHES_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/crashes/*.cpp")
add_library(strata_crashes STATIC ${STRATA_CRASHES_SOURCES})
target_include_directories(strata_crashes SYSTEM PRIVATE third_party)
target_link_libraries(strata_crashes PRIVATE strata_core ${CMAKE_DL_LIBS})

add_library(strata_server STATIC ${STRATA_SERVER_SOURCES})
target_include_directories(strata_server SYSTEM PRIVATE third_party/httplib third_party third_party/pugixml)
target_link_libraries(strata_server PUBLIC strata_core strata_documents strata_crashes strata_openssl_ssl Threads::Threads)
target_compile_definitions(strata_server PRIVATE CPPHTTPLIB_OPENSSL_SUPPORT CPPHTTPLIB_LISTEN_BACKLOG=SOMAXCONN) # everybody may come at once, after a restart
if(WIN32)
  target_link_libraries(strata_server PUBLIC ws2_32 crypt32)
endif()


# Every folder under apps/ with a CMakeLists.txt is an app built as a library (base has none: it is in the host).
file(GLOB app_dirs LIST_DIRECTORIES true "${CMAKE_SOURCE_DIR}/apps/*")
foreach(dir ${app_dirs})
  if(EXISTS "${dir}/CMakeLists.txt")
    get_filename_component(app_name "${dir}" NAME)
    add_subdirectory("${dir}" "apps_build/${app_name}")
  endif()
endforeach()
get_property(app_targets GLOBAL PROPERTY STRATA_APP_TARGETS)
# An app that left the tree since this folder was made the last time takes its library along: the tests and the server load every
# library there is (651). Only what this build made itself goes, never an app somebody put beside it.
set(apps_built "")
foreach(target ${app_targets})
  get_target_property(app_library ${target} OUTPUT_NAME)
  list(APPEND apps_built "${app_library}")
endforeach()
if(EXISTS "${CMAKE_BINARY_DIR}/apps-built.txt")
  file(STRINGS "${CMAKE_BINARY_DIR}/apps-built.txt" apps_before)
  foreach(app_library ${apps_before})
    if(NOT app_library IN_LIST apps_built)
      message(STATUS "Strata: the app ${app_library} is not built here any more, and its library is taken away")
      file(REMOVE "${STRATA_APPS_OUT}/${app_library}.dll" "${STRATA_APPS_OUT}/${app_library}.pdb" "${STRATA_APPS_OUT}/${app_library}.so" "${STRATA_APPS_OUT}/${app_library}.dylib")
    endif()
  endforeach()
endif()
list(JOIN apps_built "\n" apps_lines)
file(WRITE "${CMAKE_BINARY_DIR}/apps-built.txt" "${apps_lines}\n")
if(STRATA_FUZZ)
  foreach(target strata_live strata_core strata_third_party strata_haru strata_barcodes strata_documents strata_server strata_crashes)
    strata_target_flags(${target})
    target_compile_options(${target} PRIVATE ${STRATA_FUZZ_FLAGS})
  endforeach()
  add_subdirectory(tests/fuzz)
  if(TARGET fuzz_CrashReport)
    target_link_libraries(fuzz_CrashReport PRIVATE strata_crashes)
  endif()
  return()
endif()

# Many databases behind one front door: a server of each in a process of its own (src/databases).
file(GLOB STRATA_DATABASES_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/databases/*.cpp")
add_library(strata_databases STATIC ${STRATA_DATABASES_SOURCES})
target_include_directories(strata_databases SYSTEM PRIVATE third_party/httplib third_party third_party/miniz)
target_link_libraries(strata_databases PUBLIC strata_server)
target_compile_definitions(strata_databases PRIVATE CPPHTTPLIB_OPENSSL_SUPPORT)

file(GLOB STRATA_COMMAND_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/commands/*.cpp")
add_executable(strata src/Cli.cpp ${STRATA_COMMAND_SOURCES})
target_link_libraries(strata PRIVATE strata_databases)
target_include_directories(strata SYSTEM PRIVATE third_party)
strata_copy_beside(strata ${STRATA_DLLS_BESIDE})
strata_looks_beside(strata)

# What the headers offer an app, beside them for whoever builds one: made here, never kept. A build without node goes without.
find_program(STRATA_NODE node)
if(STRATA_NODE)
  file(GLOB_RECURSE reference_headers CONFIGURE_DEPENDS include/Strata/*.h apps/base/models/*.h)
  add_custom_command(OUTPUT "${CMAKE_SOURCE_DIR}/include/Strata/REFERENCE.md" DEPENDS ${reference_headers} tools/reference.mjs tools/lib.mjs
    COMMAND "${STRATA_NODE}" "${CMAKE_SOURCE_DIR}/tools/reference.mjs" "${CMAKE_SOURCE_DIR}/include/Strata/REFERENCE.md" VERBATIM)
  add_custom_target(strata_reference ALL DEPENDS "${CMAKE_SOURCE_DIR}/include/Strata/REFERENCE.md")
endif()

add_subdirectory(tests/fixtures)
get_property(fixture_targets GLOBAL PROPERTY STRATA_FIXTURE_TARGETS)

enable_testing()
# One file per area, in a folder for each subject as in src; tools/tests.mjs runs each test alone, many at a time.
set(STRATA_TEST_SOURCES tests/Harness.cpp)
foreach(subject worlds basics crashes models storage swarm mounting access login server databases documents apps whole)
  file(GLOB found CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/tests/${subject}/*.cpp")
  list(APPEND STRATA_TEST_SOURCES ${found})
endforeach()
# EveryArea (tests/Harness.h): the area each of those files has, by the names of its folder and of itself.
set(declared "")
set(listed "")
foreach(source ${STRATA_TEST_SOURCES})
  if(source MATCHES "/([a-z])([a-z]*)/([A-Za-z]+Tests)\\.cpp$")
    string(TOUPPER "${CMAKE_MATCH_1}" first)
    set(area "${first}${CMAKE_MATCH_2}${CMAKE_MATCH_3}")
    string(APPEND declared "extern const FArea ${area};\n")
    string(APPEND listed "\t&${area},\n")
  endif()
endforeach()
set(STRATA_TEST_AREAS "${CMAKE_BINARY_DIR}/tests/Areas.cpp")
file(CONFIGURE OUTPUT "${STRATA_TEST_AREAS}" CONTENT "// Written by CMakeLists.txt: the area of every file of tests.
#include \"Harness.h\"

#include <Strata/Sdk.h>

#include <array>

${declared}static constexpr auto All = std::to_array<const FArea*>({
${listed}});
Strata::TListView<const FArea* const> EveryArea() noexcept
{
	return All;
}
" @ONLY)
strata_list_fuzz_targets("${CMAKE_BINARY_DIR}/tests/FuzzTargets.cpp" ${STRATA_FUZZ_SOURCES})
add_executable(strata_tests ${STRATA_TEST_SOURCES} "${STRATA_TEST_AREAS}" tests/fuzz/Harness.cpp "${CMAKE_BINARY_DIR}/tests/FuzzTargets.cpp" ${STRATA_FUZZ_SOURCES})
target_precompile_headers(strata_tests PRIVATE tests/Harness.h)
target_link_libraries(strata_tests PRIVATE strata_databases strata_mailwire strata_crashes Threads::Threads)
target_include_directories(strata_tests PRIVATE "${CMAKE_SOURCE_DIR}/apps" "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/tests")
target_include_directories(strata_tests SYSTEM PRIVATE third_party third_party/pugixml third_party/miniz third_party/libharu/include)
target_compile_definitions(strata_tests PRIVATE STRATA_SOURCE_DIR="${CMAKE_SOURCE_DIR}" STRATA_APPS_DIR="${STRATA_APPS_OUT}" STRATA_FIXTURES_DIR="${CMAKE_BINARY_DIR}/fixtures" STRATA_LIB_EXT="${CMAKE_SHARED_LIBRARY_SUFFIX}"
  STRATA_FUZZ_DIR="${CMAKE_SOURCE_DIR}/tests/fuzz")
add_dependencies(strata_tests ${fixture_targets} strata) # strata: tests/databases starts it
if(app_targets)
  add_dependencies(strata_tests ${app_targets})
endif()
add_test(NAME strata_tests COMMAND strata_tests)
strata_copy_beside(strata_tests ${STRATA_DLLS_BESIDE})

add_executable(strata_bench bench/Bench.cpp)
target_link_libraries(strata_bench PRIVATE strata_core)
target_include_directories(strata_bench PRIVATE "${CMAKE_SOURCE_DIR}/src")
strata_copy_beside(strata_bench ${STRATA_DLLS_BESIDE})

# How long things take on a table with millions of rows, in PostgreSQL.
add_executable(strata_bigtable bench/BigTable.cpp)
target_link_libraries(strata_bigtable PRIVATE strata_core)
target_include_directories(strata_bigtable PRIVATE "${CMAKE_SOURCE_DIR}/src")
strata_copy_beside(strata_bigtable ${STRATA_DLLS_BESIDE})
if(WIN32)
  target_link_libraries(strata_bigtable PRIVATE psapi)
endif()

# What an app's own code costs on records already loaded; bench/odoo/bench_ops.py is the same in Odoo.
add_executable(strata_ops bench/Ops.cpp)
target_link_libraries(strata_ops PRIVATE strata_core)
target_include_directories(strata_ops PRIVATE "${CMAKE_SOURCE_DIR}/src")
strata_copy_beside(strata_ops ${STRATA_DLLS_BESIDE})

# A warehouse's day, thousands of times over, in PostgreSQL; bench/odoo/bench_stock.py is the same in Odoo.
add_executable(strata_stockwork bench/StockWork.cpp)
target_link_libraries(strata_stockwork PRIVATE strata_core)
target_include_directories(strata_stockwork PRIVATE "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/apps")
strata_copy_beside(strata_stockwork ${STRATA_DLLS_BESIDE})

foreach(target strata_live strata_core strata_third_party strata_haru strata_barcodes strata_documents strata_server strata_databases strata_crashes strata strata_tests strata_bench strata_bigtable strata_ops strata_stockwork)
  strata_target_flags(${target})
endforeach()
