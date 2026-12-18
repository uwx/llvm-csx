//===-- CSXWriter.h - Library for converting LLVM code to C#/CSX --*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_CSX_CSXWRITER_H
#define LLVM_LIB_TARGET_CSX_CSXWRITER_H

#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/StringMap.h"
#include "llvm/IR/DataLayout.h"
#include "llvm/IR/InstVisitor.h"
#include "llvm/IR/Module.h"
#include "llvm/Pass.h"
#include "llvm/Support/raw_ostream.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace llvm {

class AllocaInst;
class BasicBlock;
class BinaryOperator;
class BranchInst;
class CallInst;
class CastInst;
class Constant;
class FCmpInst;
class FreezeInst;
class Function;
class GetElementPtrInst;
class GlobalVariable;
class ICmpInst;
class IndirectBrInst;
class Instruction;
class LoadInst;
class PHINode;
class ReturnInst;
class SelectInst;
class StoreInst;
class SwitchInst;
class Type;
class UnaryOperator;
class UnreachableInst;
class Value;

/// Options that decide the shape of the emitted program, taken from the driver
/// and immutable once the writer runs.
struct CSXOptions {
  /// End of the globals image: the byte offset where the stack region begins.
  uint64_t MemoryBytes = 1u << 20;
  /// Bytes of the malloc arena, between the globals image and the stack.
  uint64_t HeapBytes = 0;
  /// Bytes of the alloca stack region.
  uint64_t StackBytes = 1u << 16;
  /// Emit the s&box Component wrapper.
  bool EmitComponent = true;
  /// Name of the Component class.
  std::string ComponentName;
  /// Prefix on every generated type name, so two generated scripts in one
  /// s&box project do not collide.
  std::string Prefix;
};

/// The writer options go through a process-wide accessor because the target
/// registry's constructor signature is fixed.
CSXOptions &csxWriterOptions();

/// Emits a whole module as one C# source file.
class CSXWriter : public ModulePass, public InstVisitor<CSXWriter> {
public:
  static char ID;

  CSXWriter(raw_pwrite_stream &Out, const CSXOptions &Opts);

  bool runOnModule(Module &M) override;
  StringRef getPassName() const override { return "CSX writer"; }

  // --- module-wide state ---------------------------------------------------

  raw_pwrite_stream &Out;
  CSXOptions Opts;
  Module *Mod = nullptr;
  const DataLayout *DL = nullptr;

  /// LLVM function -> emitted C# method name.
  DenseMap<const Function *, std::string> FunctionNames;
  /// LLVM global -> emitted C# field name (typed globals only).
  DenseMap<const GlobalVariable *, std::string> GlobalNames;
  StringMap<unsigned> UsedFunctionNames;
  StringMap<unsigned> UsedGlobalNames;

  /// Address-taken functions, index 0 reserved for null.
  DenseMap<const Function *, unsigned> FunctionPointerIndices;
  std::vector<const Function *> FunctionPointerOrder;

  /// Global -> byte offset in `__mem`. Absent for typed globals.
  DenseMap<const GlobalVariable *, uint32_t> GlobalOffsets;
  /// Sparse initialized image.
  struct DataRun {
    uint32_t Start;
    std::vector<uint8_t> Bytes;
  };
  std::vector<DataRun> DataRuns;
  std::vector<uint8_t> DataImage;
  uint32_t GlobalsEnd = 16;

  /// Typed promotion: objects that left `__mem`, and the accesses that resolve
  /// to them. An index of -1 means the object itself is a scalar.
  DenseSet<const GlobalVariable *> TypedGlobals;
  DenseSet<const AllocaInst *> TypedAllocas;
  DenseMap<const Value *, std::string> TypedObjects;
  DenseMap<const Value *, std::pair<std::string, int>> TypedAccess;

  /// Export globals, `csx_export_<name>`.
  struct Export {
    const GlobalVariable *G;
    std::string PropName;
    std::string CSXType;
  };
  std::vector<Export> Exports;

  // --- per-function state --------------------------------------------------

  const Function *CurFn = nullptr;
  std::string CurFnCSX;
  DenseMap<const Value *, std::string> Slots;
  DenseMap<const BasicBlock *, unsigned> BlockIndices;
  DenseMap<const AllocaInst *, uint32_t> AllocaOffsets;
  uint32_t CurFrameSize = 0;
  bool CurHasDynamicAlloca = false;
  unsigned LocalCounter = 0;
  std::vector<std::string> LocalDecls;
  std::string BodyText;

  // --- shared helpers ------------------------------------------------------

  [[noreturn]] void error(const Twine &Msg) const;
  static std::string sanitize(StringRef S);
  static std::string typeText(Type *Ty);
  std::string functionName(const Function *F);
  std::string globalName(const GlobalVariable *G);
  std::string typeName(Type *Ty) const;
  std::string zeroValue(Type *Ty) const;
  std::string declareLocal(Type *Ty, StringRef Hint = "");
  std::string valueName(Value *V);
  std::string constantExpr(Constant *C);
  std::string signedOperand(Value *V, unsigned Bits);
  std::string unsignedOperand(Value *V, unsigned Bits);
  void line(const Twine &T);
  void lineNoIndent(const Twine &T);

  // --- module phases -------------------------------------------------------

  void assignNames(Module &M);
  void collectFunctionPointers(Module &M);
  void analyzeTypedMemory(Module &M);
  void layoutGlobals(Module &M);
  void buildDataImage();
  void collectExports(Module &M);
  void emitPreamble();
  void emitRuntime();
  void emitGlobals();
  void emitDataInit();
  void emitFunction(Function &F);
  void emitEntryWrappers();
  void emitComponent();

  // --- memory --------------------------------------------------------------

  std::string loadExpr(Type *Ty, const std::string &Ptr);
  void storeStmt(Type *Ty, const std::string &Ptr, const std::string &Val);
  bool resolveTypedAccess(Value *V, std::string &Name, int &Index) const;
  std::string gepOffsetExpr(GetElementPtrInst &GEP, const std::string &Base);

  // --- calls ---------------------------------------------------------------

  void emitDirectCall(CallInst &I, Function *Callee);
  void emitIndirectCall(CallInst &I);
  void emitExternCall(CallInst &I, Function *Callee);
  std::string byvalTemp(Value *Arg, Type *Ty, std::vector<std::string> &Saved);

  // --- intrinsics ----------------------------------------------------------

  void emitIntrinsic(CallInst &I, Function *Callee);

  // --- instruction visitors ------------------------------------------------

  void visitReturnInst(ReturnInst &I);
  void visitBranchInst(BranchInst &I);
  void visitSwitchInst(SwitchInst &I);
  void visitIndirectBrInst(IndirectBrInst &I);
  void visitInvokeInst(InvokeInst &I);
  void visitResumeInst(ResumeInst &I);
  void visitLandingPadInst(LandingPadInst &I);
  void visitUnreachableInst(UnreachableInst &I);
  void visitBinaryOperator(BinaryOperator &I);
  void visitUnaryOperator(UnaryOperator &I);
  void visitICmpInst(ICmpInst &I);
  void visitFCmpInst(FCmpInst &I);
  void visitSelectInst(SelectInst &I);
  void visitCastInst(CastInst &I);
  void visitPHINode(PHINode &I);
  void visitAllocaInst(AllocaInst &I);
  void visitLoadInst(LoadInst &I);
  void visitStoreInst(StoreInst &I);
  void visitGetElementPtrInst(GetElementPtrInst &I);
  void visitCallInst(CallInst &I);
  void visitFreezeInst(FreezeInst &I);
  void visitInstruction(Instruction &I);

private:
  void emitPhiCopies(BasicBlock *Pred, BasicBlock *Succ);
  std::string fpConstantExpr(Constant *C);
};

} // namespace llvm

#endif // LLVM_LIB_TARGET_CSX_CSXWRITER_H
