# Copies the files FILES into the folder INTO, each only where it is not there yet as it is, and one program's build at a time:
# many programs that share a folder are linked at once, and two copies of one file at the same moment got in each other's
# way ("Permission denied", ROADMAP 1005). Run with cmake -P by strata_copy_beside (StrataApp.cmake); LOCK is the file they wait at.
file(LOCK "${LOCK}" GUARD PROCESS TIMEOUT 600)
foreach(file IN LISTS FILES)
  file(COPY "${file}" DESTINATION "${INTO}")
endforeach()
