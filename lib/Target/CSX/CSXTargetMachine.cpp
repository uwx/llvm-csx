//===-- CSXTargetMachine.cpp - TargetMachine for CSX ---------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "CSXTargetMachine.h"
#include "CSXWriter.h"
#include "TargetInfo/CSXTargetInfo.h"
#include "llvm/CodeGen/Passes.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/LegacyPassManager.h"
#include "llvm/IR/Module.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Transforms/IPO.h"
#include "llvm/Transforms/Scalar.h"
#include "llvm/Transforms/Scalar/GVN.h"
#include "llvm/Transforms/Scalar/Scalarizer.h"
#include "llvm/Transforms/Utils.h"

using namespace llvm;

namespace {

// The writer needs a canonical CFG -- in particular, every critical edge split
// so a phi copy has somewhere to live -- and it gets that from the passes, not
// from its own analysis. `optnone` makes the legacy pass manager skip a
// function entirely, so a function compiled at -O0 would reach the writer with
// critical edges intact and be miscompiled.
class CSXStripOptNone : public ModulePass {
public:
  static char ID;
  CSXStripOptNone() : ModulePass(ID) {}

  bool runOnModule(Module &M) override {
    bool Changed = false;
    for (Function &F : M)
      if (F.hasOptNone()) {
        F.removeFnAttr(Attribute::OptimizeNone);
        Changed = true;
      }
    return Changed;
  }
  StringRef getPassName() const override { return "CSX: strip optnone"; }
};

// `optsize`/`minsize` hints make the CFG passes conservative for a native
// backend where a call is cheap. A call here is a C# method call, but the
// hints also block the normalization this backend depends on, so strip them.
class CSXStripSizeHints : public ModulePass {
public:
  static char ID;
  CSXStripSizeHints() : ModulePass(ID) {}

  bool runOnModule(Module &M) override {
    bool Changed = false;
    for (Function &F : M) {
      if (F.hasFnAttribute(Attribute::OptimizeForSize)) {
        F.removeFnAttr(Attribute::OptimizeForSize);
        Changed = true;
      }
      if (F.hasFnAttribute(Attribute::MinSize)) {
        F.removeFnAttr(Attribute::MinSize);
        Changed = true;
      }
    }
    return Changed;
  }
  StringRef getPassName() const override { return "CSX: strip size hints"; }
};

char CSXStripOptNone::ID = 0;
char CSXStripSizeHints::ID = 0;

} // namespace

// A pointer is a byte offset into one flat address space, so pointers are
// 32-bit and i64 is the widest native integer. i8 and i16 are not native
// (n32:64): sub-word values are canonicalized in 32-bit C# locals, so declaring
// them native would let a pass assume an aligned byte load exists.
static const char *const CSXDataLayout =
    "e-m:e-p:32:32-i64:64-i128:128-f32:32-f64:64-n32:64-S128";

CSXTargetMachine::CSXTargetMachine(const Target &T, const Triple &TT,
                                   StringRef CPU, StringRef FS,
                                   const TargetOptions &Options,
                                   std::optional<Reloc::Model> RM,
                                   std::optional<CodeModel::Model> CM,
                                   CodeGenOptLevel OL, bool JIT)
    : TargetMachine(T, CSXDataLayout, TT, CPU, FS, Options) {}

bool CSXTargetMachine::addPassesToEmitFile(
    PassManagerBase &PM, raw_pwrite_stream &Out, raw_pwrite_stream *DwoOut,
    CodeGenFileType FileType, bool DisableVerify,
    MachineModuleInfoWrapperPass *MMIWP) {
  if (FileType != CodeGenFileType::AssemblyFile)
    return true;

  // Prepare the IR for the constructs C# can express directly: no switch, no
  // atomics, no reduction intrinsics, no vectors, SSA locals, and a CFG whose
  // every edge is a suitable home for a phi copy.
  PM.add(new CSXStripOptNone());
  PM.add(new CSXStripSizeHints());
  PM.add(createUnreachableBlockEliminationPass());

  // fptosi/fptoui are hidden behind opaque calls for the duration of the
  // cleanup: this target saturates where LLVM says out-of-range is poison, so
  // a scalar optimizer would fold `fptosi double 1.0e30 to i32` to poison.
  PM.add(createCSXProtectFPConvPass());
  PM.add(createEarlyCSEPass());
  PM.add(createGVNPass());
  PM.add(createLICMPass());
  PM.add(createCSXRestoreFPConvPass());

  // SROA after the cleanup: it splits aggregates whose address no longer
  // escapes into scalar locals, which is what keeps most values out of the
  // byte-addressed memory.
  PM.add(createSROAPass(/*PreserveCFG=*/false));
  PM.add(createLowerSwitchPass());
  // CFGSimplify can fold LowerSwitch's comparison tree back into a switch, and
  // the writer cannot emit a switch at all. Lower again; idempotent when no
  // switch remains.
  PM.add(createLowerSwitchPass());
  PM.add(createLowerAtomicPass());
  PM.add(createExpandReductionsPass());

  // The writer has no vector type. The Scalarizer splits every vector
  // instruction into its elements, and load/store are split only when asked.
  ScalarizerPassOptions ScalarizeMemory;
  ScalarizeMemory.ScalarizeLoadStore = true;
  PM.add(createScalarizerPass(ScalarizeMemory));
  PM.add(createScalarizerPass(ScalarizeMemory));

  // `*.with.overflow` yields `{ T, i1 }` and the writer has no aggregate value
  // type, so it is split into the value and the flag here.
  PM.add(createCSXLowerOverflowPass());
  PM.add(createPromoteMemoryToRegisterPass());
  // BreakCriticalEdges must be last: the CFG passes above merge and create
  // edges, so an earlier run is undone.
  PM.add(createBreakCriticalEdgesPass());

  PM.add(new CSXWriter(Out, csxWriterOptions()));
  return false;
}

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void LLVMInitializeCSXTarget() {
  RegisterTargetMachine<CSXTargetMachine> X(getTheCSXTarget());
}
