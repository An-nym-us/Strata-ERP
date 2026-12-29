cmake_minimum_required(VERSION 3.20)
if(NOT COMMAND strata_add_app) # building this app on its own
  project(strata_app CXX)
  include("${STRATA_ROOT}/cmake/StrataApp.cmake")
endif()
strata_add_app()
# Screens are read with pugixml (third_party/pugixml, MIT licence), inside this library: an app is not linked against the host.
target_include_directories(app_studio SYSTEM PRIVATE "${STRATA_SDK_INCLUDE}/../third_party/pugixml")
# Built apart, as what the compiler may say of it without stopping the build it may say there alone (cmake/warnings-shown.txt).
get_filename_component(studio_pugixml "${STRATA_SDK_INCLUDE}/../third_party/pugixml/pugixml.cpp" ABSOLUTE)
add_library(app_studio_pugixml STATIC "${studio_pugixml}")
set_target_properties(app_studio_pugixml PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_VISIBILITY_PRESET hidden POSITION_INDEPENDENT_CODE ON)
strata_target_flags(app_studio_pugixml)
target_link_libraries(app_studio PRIVATE app_studio_pugixml)
include("${CMAKE_CURRENT_SOURCE_DIR}/EditorFiles.cmake")
studio_pack_editor(app_studio "${CMAKE_CURRENT_SOURCE_DIR}/editor" StudioEditorFiles)
