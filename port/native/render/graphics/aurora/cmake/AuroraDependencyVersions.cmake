include_guard(GLOBAL)

# Specifies a cache string and previous values to forcibly migrate from
macro(_aurora_dependency_version name value doc)
  set(_aurora_old_defaults ${ARGN})
  if (DEFINED CACHE{${name}} AND ${name} IN_LIST _aurora_old_defaults)
    message(STATUS "aurora: Migrating ${name} from old default ${${name}} to ${value}")
    set(${name} "${value}" CACHE STRING "${doc}" FORCE)
  else ()
    set(${name} "${value}" CACHE STRING "${doc}")
  endif ()
  unset(_aurora_old_defaults)
endmacro()

# Dependency versions
_aurora_dependency_version(AURORA_SDL3_VERSION "3.4.20" "SDL3 prebuilt version tag (https://github.com/libsdl-org/SDL/releases)"
        "3.4.10") # Previous versions
_aurora_dependency_version(AURORA_SDL3_REF "refs/tags/release-3.4.20" "SDL3 commit ref (https://github.com/libsdl-org/SDL)"
        "refs/tags/release-3.4.10") # Previous versions
