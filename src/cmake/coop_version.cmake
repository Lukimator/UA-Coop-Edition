# Writes coop_version.h with the git commit of the build: two players with a
# different exe can't join each other (the version goes in the session name).
execute_process(COMMAND git describe --always --dirty=-M --abbrev=7
                WORKING_DIRECTORY ${SRC}
                OUTPUT_VARIABLE VER
                OUTPUT_STRIP_TRAILING_WHITESPACE
                ERROR_QUIET)
if(NOT VER)
  set(VER "unknown")
endif()
# Any branch but coop (the two player release) carries its name: "...-281-g2087ee5-coop4".
# Each branch counts its own commits, so the numbers alone can't be compared.
execute_process(COMMAND git rev-parse --abbrev-ref HEAD
                WORKING_DIRECTORY ${SRC}
                OUTPUT_VARIABLE BRANCH
                OUTPUT_STRIP_TRAILING_WHITESPACE
                ERROR_QUIET)
if(BRANCH AND NOT BRANCH STREQUAL "coop" AND NOT BRANCH STREQUAL "HEAD")
  set(VER "${VER}-${BRANCH}")
endif()
# UA_FORCE_VERSION=<version> (environment of the build): a test exe (bots) that joins a published one
if(DEFINED ENV{UA_FORCE_VERSION} AND NOT "$ENV{UA_FORCE_VERSION}" STREQUAL "")
  set(VER "$ENV{UA_FORCE_VERSION}")
endif()
set(TXT "#define UA_COOP_VERSION \"${VER}\"\n")
if(EXISTS ${OUT})
  file(READ ${OUT} OLD)
endif()
if(NOT "${OLD}" STREQUAL "${TXT}")
  file(WRITE ${OUT} "${TXT}")
endif()
