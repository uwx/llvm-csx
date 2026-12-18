llvm_canonicalize_cmake_booleans(BUILD_SHARED_LIBS)

set(CSX_TOOL "${CMAKE_BINARY_DIR}/tools/llvm-csx/llvm-csx${CMAKE_EXECUTABLE_SUFFIX}")

find_program(CSX_DOTNET NAMES dotnet dotnet.exe)
if (CSX_DOTNET)
  # `dotnet` by name: an absolute SDK path contains spaces, and the lit
  # internal shell does not split a bare substitution into words.
  set(CSX_HARNESS "dotnet ${CMAKE_CURRENT_SOURCE_DIR}/../tools/Csx.Harness/bin/Debug/net9.0/Csx.Harness.dll")
else()
  set(CSX_HARNESS "csx-harness")
endif()

find_program(CSX_FILECHECK NAMES FileCheck FileCheck.exe
             HINTS "$ENV{LLVM_TOOLS_DIR}" "${LLVM_TOOLS_BINARY_DIR}")
if (NOT CSX_FILECHECK)
  set(CSX_FILECHECK "FileCheck")
endif()

configure_lit_site_cfg(
  ${CMAKE_CURRENT_SOURCE_DIR}/lit.site.cfg.py.in
  ${CMAKE_CURRENT_BINARY_DIR}/lit.site.cfg.py
  MAIN_CONFIG
  ${CMAKE_CURRENT_SOURCE_DIR}/lit.cfg.py
  )

add_lit_testsuite(check-csx "Running the llvm-csx regression tests"
  ${CMAKE_CURRENT_BINARY_DIR}
  DEPENDS ${CSX_TOOL_TARGET}
  )
set_target_properties(check-csx PROPERTIES FOLDER "CSX/Meta")
