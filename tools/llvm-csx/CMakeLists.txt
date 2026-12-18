if (USE_SYSTEM_LLVM)
  add_executable(${CSX_TOOL_TARGET} llvm-csx.cpp)
  target_include_directories(${CSX_TOOL_TARGET} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../../lib/Target/CSX)
  set_target_properties(${CSX_TOOL_TARGET} PROPERTIES OUTPUT_NAME llvm-csx)
  llvm_update_compile_flags(${CSX_TOOL_TARGET})
  target_link_libraries(${CSX_TOOL_TARGET} PRIVATE
    ${CSX_CODEGEN_TARGET} ${CSX_INFO_TARGET}
    LLVMAnalysis LLVMAsmParser LLVMBitReader LLVMCodeGen LLVMCore
    LLVMIRReader LLVMMC LLVMScalarOpts LLVMSupport LLVMTarget
    LLVMTransformUtils)
else()
  set(LLVM_LINK_COMPONENTS
    Analysis
    AsmParser
    BitReader
    CodeGen
    Core
    IRReader
    Linker
    MC
    ScalarOpts
    Support
    Target
    TransformUtils
    CSXCodeGen
    CSXInfo
    )

  add_llvm_tool(llvm-csx
    llvm-csx.cpp

    DEPENDS
    intrinsics_gen
    )

  target_include_directories(llvm-csx PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../../lib/Target/CSX)
endif()
