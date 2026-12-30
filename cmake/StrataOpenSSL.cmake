# Finds the OpenSSL the host links (3.2 or newer for Argon2id; its libcrypto, and libssl for encrypted connections) and records which one it used.
#
# Included by CMakeLists.txt. It is looked for in the first place of these that is given (an
# environment variable that is set but empty is not given):
#   1. -DOPENSSL_ROOT_DIR=<folder>, or the environment variable OPENSSL_ROOT_DIR
#   2. -DPostgreSQL_ROOT=<folder>: the PostgreSQL package for Windows carries one
#   3. the environment variable STRATA_PG_ROOT (the same folder, as tools/test.ps1 names it; Windows only: on Linux
#      PostgreSQL's folder holds its programs, which the tests need named, and OpenSSL is the system's)
#   4. the system's own OpenSSL (Linux)
# None found stops the configure step: there is no build without it, so no password test is
# ever skipped. The search runs again at every configure, so a build folder never keeps an
# OpenSSL found earlier once another is named (a security update, ROADMAP problem 9).
# Afterwards: OpenSSL::Crypto, strata_openssl_ssl (libssl), STRATA_OPENSSL (the one used, which tools/test.ps1 prints) and
# STRATA_OPENSSL_DLLS (its library files, copied beside a program with strata_copy_beside). tests/cmake/OpenSslLookup.cmake holds it to this order.
set(strata_openssl_ways "Name one in one of these ways (the first given is used):\n  1. -DOPENSSL_ROOT_DIR=<folder>, or the environment variable OPENSSL_ROOT_DIR\n  2. -DPostgreSQL_ROOT=<folder> (the PostgreSQL package for Windows carries one)\n  3. the environment variable STRATA_PG_ROOT (Windows only)\n  4. the system's OpenSSL (Linux only)")
if(OPENSSL_ROOT_DIR)
  set(strata_openssl_way "-DOPENSSL_ROOT_DIR")
elseif(NOT "$ENV{OPENSSL_ROOT_DIR}" STREQUAL "")
  set(OPENSSL_ROOT_DIR "$ENV{OPENSSL_ROOT_DIR}")
  set(strata_openssl_way "the environment variable OPENSSL_ROOT_DIR")
elseif(PostgreSQL_ROOT)
  set(OPENSSL_ROOT_DIR "${PostgreSQL_ROOT}")
  set(strata_openssl_way "-DPostgreSQL_ROOT")
elseif(WIN32 AND NOT "$ENV{STRATA_PG_ROOT}" STREQUAL "")
  set(OPENSSL_ROOT_DIR "$ENV{STRATA_PG_ROOT}")
  set(strata_openssl_way "the environment variable STRATA_PG_ROOT")
elseif(NOT WIN32)
  set(strata_openssl_way "the system's OpenSSL")
else()
  message(FATAL_ERROR "Strata: no OpenSSL was named, and Strata needs OpenSSL 3.2 or newer for passwords.\n${strata_openssl_ways}")
endif()
if(OPENSSL_ROOT_DIR)
  file(TO_CMAKE_PATH "${OPENSSL_ROOT_DIR}" OPENSSL_ROOT_DIR)
  string(APPEND strata_openssl_way " (${OPENSSL_ROOT_DIR})")
endif()
# What FindOpenSSL keeps in the cache (the names differ between compilers): forgotten, so it looks again.
foreach(kept OPENSSL_INCLUDE_DIR OPENSSL_CRYPTO_LIBRARY OPENSSL_SSL_LIBRARY LIB_EAY LIB_EAY_DEBUG LIB_EAY_RELEASE SSL_EAY SSL_EAY_DEBUG SSL_EAY_RELEASE)
  unset(${kept} CACHE)
endforeach()
find_package(OpenSSL 3.2 COMPONENTS Crypto)
if(NOT OPENSSL_FOUND OR NOT OPENSSL_CRYPTO_LIBRARY)
  set(strata_openssl_seen "")
  if(OPENSSL_VERSION)
    set(strata_openssl_seen ": the one there is ${OPENSSL_VERSION}")
  endif()
  message(FATAL_ERROR "Strata: no OpenSSL 3.2 or newer with libcrypto was found through ${strata_openssl_way}${strata_openssl_seen}.\n${strata_openssl_ways}")
endif()
get_filename_component(openssl_root "${OPENSSL_INCLUDE_DIR}" DIRECTORY)
set(STRATA_OPENSSL "OpenSSL ${OPENSSL_VERSION} in ${openssl_root}, found through ${strata_openssl_way}" CACHE INTERNAL "The OpenSSL this build uses")
message(STATUS "Strata: ${STRATA_OPENSSL}")

# Programs find OpenSSL's library next to them on Windows, and on Linux one that is not the system's: it is copied there.
set(STRATA_OPENSSL_DLLS "")
if(WIN32)
  file(GLOB STRATA_OPENSSL_DLLS "${openssl_root}/bin/libcrypto-3*.dll" "${openssl_root}/bin/libssl-3*.dll")
elseif(OPENSSL_ROOT_DIR)
  get_filename_component(openssl_libraries "${OPENSSL_CRYPTO_LIBRARY}" DIRECTORY)
  file(GLOB STRATA_OPENSSL_DLLS "${openssl_libraries}/libcrypto.so.3" "${openssl_libraries}/libssl.so.3")
endif()

# libssl, for encrypted connections. The PostgreSQL package for Windows has the library itself but not the small
# file a linker needs to find it (libssl.lib): that file is then made here, from the names the library gives out.
add_library(strata_openssl_ssl INTERFACE)
find_library(strata_openssl_ssl_library NAMES libssl ssl HINTS "${openssl_root}/lib" "${openssl_root}/lib64" "${openssl_root}/lib/VC/x64/MD" NO_CACHE)
if(NOT strata_openssl_ssl_library AND WIN32)
  file(GLOB openssl_ssl_dll "${openssl_root}/bin/libssl-3*.dll")
  find_program(strata_dumpbin dumpbin REQUIRED)
  execute_process(COMMAND "${strata_dumpbin}" /nologo /exports "${openssl_ssl_dll}" OUTPUT_VARIABLE exports COMMAND_ERROR_IS_FATAL ANY)
  string(REGEX MATCHALL "\n +[0-9]+ +[0-9A-F]+ [0-9A-F]+ [A-Za-z0-9_]+" exports "${exports}")
  list(TRANSFORM exports REPLACE "^.* " "  ")
  list(JOIN exports "\n" exports)
  get_filename_component(openssl_ssl_name "${openssl_ssl_dll}" NAME)
  file(WRITE "${CMAKE_BINARY_DIR}/openssl/libssl.def" "LIBRARY ${openssl_ssl_name}\nEXPORTS\n${exports}\n")
  set(strata_openssl_ssl_library "${CMAKE_BINARY_DIR}/openssl/libssl.lib")
  find_program(strata_lib NAMES lib llvm-lib REQUIRED)
  execute_process(COMMAND "${strata_lib}" /nologo /machine:x64 "/def:${CMAKE_BINARY_DIR}/openssl/libssl.def" "/out:${strata_openssl_ssl_library}" OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY)
endif()
if(NOT strata_openssl_ssl_library)
  message(FATAL_ERROR "Strata: ${openssl_root} has libcrypto but no libssl, which encrypted connections need.\n${strata_openssl_ways}")
endif()
target_link_libraries(strata_openssl_ssl INTERFACE "${strata_openssl_ssl_library}" OpenSSL::Crypto)

