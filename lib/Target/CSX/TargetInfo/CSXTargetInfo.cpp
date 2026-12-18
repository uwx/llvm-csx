//===-- CSXTargetInfo.cpp - CSX Target Implementation -------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "CSXTargetInfo.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/Compiler.h"
using namespace llvm;

Target &llvm::getTheCSXTarget() {
  static Target TheCSXTarget;
  return TheCSXTarget;
}

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void
LLVMInitializeCSXTargetInfo() {
  // CSX has no architecture of its own; it is selected by name (-march=csx)
  // rather than by target triple, so intentionally match no triple.
  RegisterTarget<> X(getTheCSXTarget(), "csx", "CSX backend", "CSX");
}

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void
LLVMInitializeCSXTargetMC() {}
