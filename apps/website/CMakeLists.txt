cmake_minimum_required(VERSION 3.20)
if(NOT COMMAND strata_add_app) # building this app on its own
  project(strata_app CXX)
  include("${STRATA_ROOT}/cmake/StrataApp.cmake")
endif()
strata_add_app()
target_link_libraries(app_website PRIVATE strata_mailwire) # what the letters to colleagues are written with (MessageNotices.cpp)
include("${CMAKE_CURRENT_SOURCE_DIR}/../studio/EditorFiles.cmake")
studio_pack_editor(app_website "${CMAKE_CURRENT_SOURCE_DIR}/editor" WebsiteEditorFiles)
