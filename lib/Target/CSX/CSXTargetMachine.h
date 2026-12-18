//===-- CSXTargetMachine.h - TargetMachine for CSX ---------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_CSX_CSXTARGETMACHINE_H
#define LLVM_LIB_TARGET_CSX_CSXTARGETMACHINE_H

#include "llvm/Pass.h"
#include "llvm/Target/TargetMachine.h"

namespace llvm {

class CSXTargetMachine : public TargetMachine {
public:
  CSXTargetMachine(const Target &T, const Triple &TT, StringRef CPU,
                   StringRef FS, const TargetOptions &Options,
                   std::optional<Reloc::Model> RM,
                   std::optional<CodeModel::Model> CM, CodeGenOptLevel OL,
                   bool JIT);

  bool addPassesToEmitFile(PassManagerBase &PM, raw_pwrite_stream &Out,
                          raw_pwrite_stream *DwoOut, CodeGenFileType FileType,
                          bool DisableVerify = true,
                          MachineModuleInfoWrapperPass *MMIWP = nullptr) override;
};

/// Splits `llvm.*.with.overflow` into the value and the flag, because the
/// writer has no aggregate value type.
FunctionPass *createCSXLowerOverflowPass();

/// Keeps fptosi/fptoui opaque across the optimization pipeline: this target's
/// conversions saturate, so a fold of an out-of-range constant to poison would
/// change the program.
FunctionPass *createCSXProtectFPConvPass();
ModulePass *createCSXRestoreFPConvPass();

} // namespace llvm

#endif // LLVM_LIB_TARGET_CSX_CSXTARGETMACHINE_H
