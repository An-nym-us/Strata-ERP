cmake_minimum_required(VERSION 3.20)
if(NOT COMMAND strata_add_app) # building this app on its own
  project(strata_app CXX)
  include("${STRATA_ROOT}/cmake/StrataApp.cmake")
endif()
if(NOT TARGET strata_openssl_ssl)
  include("${STRATA_ROOT}/cmake/StrataOpenSSL.cmake")
endif()

# What talks to mail servers: it knows letters and connections, and nothing of records. The tests and the fuzz programs use it too.
add_library(strata_mailwire STATIC "${STRATA_SDK_INCLUDE}/../src/wire/ServerConnection.cpp" "${STRATA_SDK_INCLUDE}/../src/wire/OutgoingRule.cpp" "${STRATA_SDK_INCLUDE}/../src/wire/OwnNetworks.cpp" "${STRATA_SDK_INCLUDE}/../src/wire/ServerText.cpp" wire/Smtp.cpp wire/Imap.cpp wire/Mime.cpp wire/MimeRead.cpp wire/HtmlText.cpp wire/Answer.cpp wire/Web.cpp)
target_include_directories(strata_mailwire SYSTEM PRIVATE "${STRATA_SDK_INCLUDE}/../third_party/httplib")
target_include_directories(strata_mailwire PUBLIC "${STRATA_SDK_INCLUDE}" "${STRATA_SDK_INCLUDE}/../src/wire") # what the SDK knows of checked places, letters, bytes and fixed sets (Strata/sdk), the connection, and nothing else of the host
target_include_directories(strata_mailwire PRIVATE "${STRATA_SDK_INCLUDE}/../src") # src/basics/KeptToTheEnd.h, which src/wire has its own rule in
target_compile_definitions(strata_mailwire PRIVATE CPPHTTPLIB_OPENSSL_SUPPORT)
set_target_properties(strata_mailwire PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_VISIBILITY_PRESET hidden)
target_link_libraries(strata_mailwire PUBLIC strata_openssl_ssl)
if(WIN32)
  target_link_libraries(strata_mailwire PUBLIC ws2_32 crypt32 iphlpapi icu) # icu: Windows' own, for the character sets of letters
endif()
strata_target_flags(strata_mailwire)

strata_add_app()
target_link_libraries(app_mail PRIVATE strata_mailwire)
