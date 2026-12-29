# Run as a script (cmake -D library=<file> -D host=<LibraryFile.h> -P LibrarySize.cmake), after each app is linked: stops the build where
# the library is larger than any the host takes (MostLibraryBytes in that header), which only the server would say otherwise.
file(STRINGS "${host}" most REGEX "MostLibraryBytes = uint64_t{[0-9]+} \\* 1024 \\* 1024;")
if(NOT most MATCHES "uint64_t{([0-9]+)}")
  message(FATAL_ERROR "${host} does not say MostLibraryBytes the way ${CMAKE_CURRENT_LIST_FILE} reads it")
endif()
math(EXPR most "${CMAKE_MATCH_1} * 1024 * 1024")
file(SIZE "${library}" bytes)
if(bytes GREATER most)
  message(FATAL_ERROR "${library} is ${bytes} bytes: the host takes no library of more than ${most} (MostLibraryBytes)")
endif()
