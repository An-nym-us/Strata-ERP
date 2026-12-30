cmake_minimum_required(VERSION 3.20)
if(NOT COMMAND strata_add_app) # building this app on its own
  project(strata_app CXX)
  include("${STRATA_ROOT}/cmake/StrataApp.cmake")
endif()
strata_add_app()
