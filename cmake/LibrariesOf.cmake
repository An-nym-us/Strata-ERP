# Run as a script (cmake -D library=<file> -P LibrariesOf.cmake): writes the libraries a Windows library needs that lie beside it,
# itself first, a semicolon between them. Windows' own are left out.
if(POLICY CMP0207)
  cmake_policy(SET CMP0207 NEW)
endif()
get_filename_component(folder "${library}" DIRECTORY)
file(GET_RUNTIME_DEPENDENCIES LIBRARIES "${library}" RESOLVED_DEPENDENCIES_VAR found UNRESOLVED_DEPENDENCIES_VAR elsewhere
  DIRECTORIES "${folder}" PRE_EXCLUDE_REGEXES "^api-ms-" "^ext-ms-")
set(beside "${library}")
foreach(one ${found})
  get_filename_component(name "${one}" NAME)
  if(EXISTS "${folder}/${name}") # the C++ runtime may be found in Windows' folder and lie here too
    list(APPEND beside "${folder}/${name}")
  endif()
endforeach()
list(REMOVE_DUPLICATES beside)
execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "${beside}")
