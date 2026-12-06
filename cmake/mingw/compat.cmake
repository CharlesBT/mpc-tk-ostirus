# Gearmulator 2.2.28 uses MSVC structured exceptions for its legacy debugger
# thread-name notification. Skip that notification in the build copy and keep
# the native SetThreadDescription path together with all scheduling code.
get_target_property(base_source dsp56kBase SOURCE_DIR)
get_target_property(base_sources dsp56kBase SOURCES)
file(READ "${base_source}/threadtools.cpp" threadtools)
string(FIND "${threadtools}" "\tconstexpr DWORD MS_VC_EXCEPTION" first)
string(FIND "${threadtools}" "\t// SetThreadDescription" last)
if(first LESS 0 OR last LESS first)
  message(FATAL_ERROR "Unsupported Gearmulator threadtools.cpp for the MinGW probe build.")
endif()
string(SUBSTRING "${threadtools}" 0 ${first} prefix)
string(SUBSTRING "${threadtools}" ${last} -1 suffix)
string(REPLACE "\t\tSetThreadName(-1, _name.c_str());" "" suffix "${suffix}")
set(thread_source "${CMAKE_BINARY_DIR}/threadtools-mingw.cpp")
file(CONFIGURE OUTPUT "${thread_source}" CONTENT "${prefix}${suffix}" @ONLY)
set(absolute_sources)
foreach(source IN LISTS base_sources)
  if(source STREQUAL "threadtools.cpp")
    list(APPEND absolute_sources "${thread_source}")
  else()
    list(APPEND absolute_sources "${base_source}/${source}")
  endif()
endforeach()
set_target_properties(dsp56kBase PROPERTIES SOURCES "${absolute_sources}")
set_source_files_properties("${thread_source}" TARGET_DIRECTORY dsp56kBase
  PROPERTIES INCLUDE_DIRECTORIES "${base_source}")

# Older MinGW headers omit Windows declarations used by these translation units.
set_source_files_properties("${base_source}/mmuhelper.cpp" TARGET_DIRECTORY dsp56kBase
  PROPERTIES COMPILE_OPTIONS "-include;${CMAKE_CURRENT_LIST_DIR}/memory_api.h")
get_target_property(filesystem_source baseLib SOURCE_DIR)
set_source_files_properties("${filesystem_source}/filesystem.cpp" TARGET_DIRECTORY baseLib
  PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_CURRENT_LIST_DIR}")
get_target_property(synth_source synthLib SOURCE_DIR)
set_source_files_properties("${synth_source}/os.cpp" TARGET_DIRECTORY synthLib
  PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_CURRENT_LIST_DIR}")
target_link_libraries(baseLib PUBLIC shell32)
target_compile_options(dsp56kEmu PRIVATE -fconstexpr-loop-limit=10000000)
target_compile_options(virusLib PRIVATE -include cassert)
