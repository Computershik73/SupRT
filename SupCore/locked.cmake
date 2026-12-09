# cmake -DLOCK=<file> -P locked.cmake -- <command> [args...]
#
# Runs <command> holding an OS lock on <file>, so two builds of one tree
# (Visual Studio and a command line, say) take turns. Two ninjas in one build
# directory interleave their records in .ninja_deps; ninja 1.13 then stops
# reading the log at the first foreign record, and its recovery truncates just
# after that record instead of before it, so every later build finds the same
# broken record and rebuilds the whole tree. cmd's `9>file` idiom is no lock
# here: cmd opens the file shared for writing. The lock goes with the process.
set(_cmd)
set(_take OFF)
math(EXPR _last "${CMAKE_ARGC} - 1")
foreach(_i RANGE ${_last})
  if(_take)
    list(APPEND _cmd "${CMAKE_ARGV${_i}}")
  elseif(CMAKE_ARGV${_i} STREQUAL "--")
    set(_take ON)
  endif()
endforeach()
if(NOT LOCK OR NOT _cmd)
  message(FATAL_ERROR "usage: cmake -DLOCK=<file> -P locked.cmake -- <command> [args...]")
endif()

file(LOCK "${LOCK}" GUARD PROCESS TIMEOUT 0 RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
  message(STATUS "Waiting for another build of this tree (${LOCK})")
  file(LOCK "${LOCK}" GUARD PROCESS)
endif()
execute_process(COMMAND ${_cmd} RESULT_VARIABLE _rc)
if(NOT _rc MATCHES "^[0-9]+$")
  message(FATAL_ERROR "${_cmd}: ${_rc}")   # did not start, or died on a signal
endif()
cmake_language(EXIT ${_rc})
