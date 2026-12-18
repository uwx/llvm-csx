if (USE_SYSTEM_LLVM)
  add_library(${CSX_INFO_TARGET} STATIC CSXTargetInfo.cpp)
  set_target_properties(${CSX_INFO_TARGET}
    PROPERTIES OUTPUT_NAME LLVMCSXInfo)
  target_link_libraries(${CSX_INFO_TARGET} PRIVATE LLVMMC LLVMSupport)
else()
  add_llvm_component_library(LLVMCSXInfo
    CSXTargetInfo.cpp

    LINK_COMPONENTS
    MC
    Support

    ADD_TO_COMPONENT
    CSX
    )
endif()
