include_directories(${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR})

# The component group has to exist before TargetInfo adds a library to it.
if (NOT USE_SYSTEM_LLVM)
  add_llvm_component_group(CSX)
endif()

add_subdirectory(TargetInfo)

set(CSX_WRITER_SOURCES
  CSXProtectFPConv.cpp
  CSXLowerOverflow.cpp
  CSXWriter.cpp
  CSXWriterInstructions.cpp
  CSXWriterMemory.cpp
  CSXWriterCalls.cpp
  CSXWriterIntrinsics.cpp
  CSXWriterRuntime.cpp)

# A standalone build links against an LLVM whose export file may already define
# LLVMCSXCodeGen (when that LLVM was itself built with this project in-tree),
# so the target gets a suffix while the artifact keeps its name.
if (USE_SYSTEM_LLVM)
  add_library(${CSX_CODEGEN_TARGET} STATIC CSXTargetMachine.cpp
              ${CSX_WRITER_SOURCES})
  set_target_properties(${CSX_CODEGEN_TARGET}
    PROPERTIES OUTPUT_NAME LLVMCSXCodeGen)
  # add_library does not apply LLVM's -fno-rtti/-fno-exceptions the way
  # add_llvm_* does; without them the vtables reference typeinfo that an
  # RTTI-off LLVM does not export.
  llvm_update_compile_flags(${CSX_CODEGEN_TARGET})
  target_link_libraries(${CSX_CODEGEN_TARGET} PRIVATE
    LLVMAsmParser LLVMCodeGen LLVMCore LLVMDemangle LLVMIRReader
    LLVMLinker ${CSX_INFO_TARGET} LLVMScalarOpts LLVMSupport LLVMTarget
    LLVMTransformUtils)
else()
  add_llvm_component_library(LLVMCSXCodeGen
    CSXTargetMachine.cpp
    ${CSX_WRITER_SOURCES}

    LINK_COMPONENTS
    AsmParser
    CodeGen
    Core
    Demangle
    IRReader
    Linker
    CSXInfo
    ScalarOpts
    Support
    Target
    TransformUtils

    ADD_TO_COMPONENT
    CSX
    )
endif()
