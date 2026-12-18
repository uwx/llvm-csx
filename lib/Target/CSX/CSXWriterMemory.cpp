//===-- CSXWriterMemory.cpp - Memory, pointers and typed promotion --------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A pointer is a byte offset into `__mem`. Values that provably never escape
// are promoted to ordinary C# locals/arrays instead (the same shape as
// UDONTypedArrays.cpp, whose analysis is Udon-specific but whose idea is not).
//
//===----------------------------------------------------------------------===//

#include "CSXWriter.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/GetElementPtrTypeIterator.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/Operator.h"

using namespace llvm;

/// Element types whose C# representation is exactly their in-memory width, so
/// a typed array can hold them without a conversion.
static bool promotableArrayElement(Type *T) {
  return T->isIntegerTy(1) || T->isIntegerTy(32) || T->isIntegerTy(64) ||
         T->isIntegerTy(128) || T->isFloatTy() || T->isDoubleTy() ||
         T->isPointerTy();
}

static bool promotableScalar(Type *T) {
  return T->isIntegerTy() || T->isFloatingPointTy() || T->isPointerTy();
}

/// True for calls that only annotate a pointer's lifetime or debug info; they
/// must not poison a promotion.
static bool isPointerAnnotation(User *U) {
  auto *CI = dyn_cast<CallInst>(U);
  if (!CI)
    return false;
  Function *Callee = CI->getCalledFunction();
  if (!Callee || !Callee->isIntrinsic())
    return false;
  switch (Callee->getIntrinsicID()) {
  case Intrinsic::lifetime_start:
  case Intrinsic::lifetime_end:
  case Intrinsic::invariant_start:
  case Intrinsic::invariant_end:
  case Intrinsic::dbg_declare:
  case Intrinsic::dbg_value:
  case Intrinsic::dbg_assign:
    return true;
  default:
    return false;
  }
}

void CSXWriter::analyzeTypedMemory(Module &M) {
  auto prove = [this](Value *Base, Type *ElemTy, const std::string &Name,
                      bool IsArray) -> bool {
    DenseMap<const Value *, std::pair<std::string, int>> Acc;
    SmallVector<std::pair<Value *, int>, 8> Work;
    DenseSet<Value *> Seen;
    Work.push_back({Base, 0});
    while (!Work.empty()) {
      auto [P, Idx] = Work.pop_back_val();
      if (!Seen.insert(P).second)
        continue;
      for (User *U : P->users()) {
        if (isPointerAnnotation(U))
          continue;
        if (auto *LI = dyn_cast<LoadInst>(U)) {
          if (LI->getType() != ElemTy)
            return false;
          Acc[P] = {Name, IsArray ? Idx : -1};
          continue;
        }
        if (auto *SI = dyn_cast<StoreInst>(U)) {
          if (SI->getValueOperand()->getType() != ElemTy)
            return false;
          Acc[P] = {Name, IsArray ? Idx : -1};
          continue;
        }
        if (auto *GEP = dyn_cast<GEPOperator>(U)) {
          if (!IsArray)
            return false;
          APInt Off(DL->getIndexTypeSizeInBits(GEP->getType()), 0);
          if (!GEP->accumulateConstantOffset(*DL, Off))
            return false;
          uint64_t ElemSize =
              DL->getTypeAllocSize(ElemTy).getFixedValue();
          int64_t ByteOff = Off.getSExtValue();
          if (ElemSize == 0 || ByteOff % static_cast<int64_t>(ElemSize))
            return false;
          Work.push_back({GEP, Idx + static_cast<int>(ByteOff / ElemSize)});
          continue;
        }
        return false;
      }
    }
    for (auto &Pair : Acc)
      TypedAccess[Pair.first] = Pair.second;
    return true;
  };

  for (GlobalVariable &G : M.globals()) {
    if (G.getName().starts_with("csx_export_"))
      continue;
    Type *VT = G.getValueType();
    if (auto *AT = dyn_cast<ArrayType>(VT)) {
      if (!promotableArrayElement(AT->getElementType()))
        continue;
      std::string Name = globalName(&G);
      if (prove(&G, AT->getElementType(), "__S." + Name, /*IsArray=*/true)) {
        TypedGlobals.insert(&G);
        TypedObjects[&G] = Name;
      }
    } else if (promotableScalar(VT)) {
      std::string Name = globalName(&G);
      if (prove(&G, VT, "__S." + Name, /*IsArray=*/false)) {
        TypedGlobals.insert(&G);
        TypedObjects[&G] = Name;
      }
    }
  }

  unsigned ScalarN = 0, ArrayN = 0;
  for (Function &F : M)
    for (BasicBlock &BB : F)
      for (Instruction &I : BB) {
        auto *A = dyn_cast<AllocaInst>(&I);
        if (!A)
          continue;
        Type *AT = A->getAllocatedType();
        if (auto *Arr = dyn_cast<ArrayType>(AT)) {
          if (!promotableArrayElement(Arr->getElementType()))
            continue;
          std::string Name = "__ta" + std::to_string(ArrayN++);
          if (prove(A, Arr->getElementType(), Name, /*IsArray=*/true)) {
            TypedAllocas.insert(A);
            TypedObjects[A] = Name;
          }
        } else if (promotableScalar(AT)) {
          std::string Name = "__ts" + std::to_string(ScalarN++);
          if (prove(A, AT, Name, /*IsArray=*/false)) {
            TypedAllocas.insert(A);
            TypedObjects[A] = Name;
          }
        }
      }
}

bool CSXWriter::resolveTypedAccess(Value *V, std::string &Name,
                                  int &Index) const {
  auto It = TypedAccess.find(V);
  if (It == TypedAccess.end())
    return false;
  Name = It->second.first;
  Index = It->second.second;
  return true;
}

std::string CSXWriter::loadExpr(Type *Ty, const std::string &P) {
  if (Ty->isIntegerTy(1))
    return "__Rt.__LdBool(" + P + ")";
  if (Ty->isIntegerTy(8))
    return "__Rt.__LdI8(" + P + ")";
  if (Ty->isIntegerTy(16))
    return "__Rt.__LdI16(" + P + ")";
  if (Ty->isIntegerTy(32) || Ty->isPointerTy())
    return "__Rt.__LdI32(" + P + ")";
  if (Ty->isIntegerTy(64))
    return "__Rt.__LdI64(" + P + ")";
  if (Ty->isIntegerTy(128))
    return "__Rt.__LdI128(" + P + ")";
  if (Ty->isFloatTy())
    return "__Rt.__LdF32(" + P + ")";
  if (Ty->isDoubleTy())
    return "__Rt.__LdF64(" + P + ")";
  error("unsupported load type: " + typeText(Ty) + " in " +
        CurFn->getName().str());
}

void CSXWriter::storeStmt(Type *Ty, const std::string &P,
                          const std::string &Val) {
  if (Ty->isIntegerTy(1)) {
    line("__Rt.__StBool(" + P + ", " + Val + ");");
    return;
  }
  if (Ty->isIntegerTy(8)) {
    line("__Rt.__StI8(" + P + ", " + Val + ");");
    return;
  }
  if (Ty->isIntegerTy(16)) {
    line("__Rt.__StI16(" + P + ", " + Val + ");");
    return;
  }
  if (Ty->isIntegerTy(32) || Ty->isPointerTy()) {
    line("__Rt.__StI32(" + P + ", " + Val + ");");
    return;
  }
  if (Ty->isIntegerTy(64)) {
    line("__Rt.__StI64(" + P + ", " + Val + ");");
    return;
  }
  if (Ty->isIntegerTy(128)) {
    line("__Rt.__StI128(" + P + ", " + Val + ");");
    return;
  }
  if (Ty->isFloatTy()) {
    line("__Rt.__StF32(" + P + ", " + Val + ");");
    return;
  }
  if (Ty->isDoubleTy()) {
    line("__Rt.__StF64(" + P + ", " + Val + ");");
    return;
  }
  error("unsupported store type: " + typeText(Ty) + " in " +
        CurFn->getName().str());
}

void CSXWriter::visitAllocaInst(AllocaInst &I) {
  if (TypedAllocas.count(&I))
    return;
  std::string L = valueName(&I);
  if (I.isArrayAllocation() && !isa<ConstantInt>(I.getArraySize())) {
    std::string Count = valueName(I.getArraySize());
    uint64_t Size = DL->getTypeAllocSize(I.getAllocatedType()).getFixedValue();
    std::string Tmp = declareLocal(Type::getInt32Ty(I.getContext()));
    line(Tmp + " = (__S.Sp + 15) & ~15;");
    line("__S.Sp = " + Tmp + " + " + Count + " * " + std::to_string(Size) + ";");
    line("if (__S.Sp > __StackEnd) throw new __CsxHaltException(2);");
    line(L + " = " + Tmp + ";");
    return;
  }
  auto It = AllocaOffsets.find(&I);
  line(L + " = __base + " + std::to_string(It->second) + ";");
}

void CSXWriter::visitLoadInst(LoadInst &I) {
  std::string Name;
  int Index = 0;
  if (resolveTypedAccess(I.getPointerOperand(), Name, Index)) {
    std::string L = valueName(&I);
    line(L + " = " + Name +
         (Index >= 0 ? "[" + std::to_string(Index) + "]" : "") + ";");
    return;
  }
  std::string P = valueName(I.getPointerOperand());
  std::string L = valueName(&I);
  line(L + " = " + loadExpr(I.getType(), P) + ";");
}

void CSXWriter::visitStoreInst(StoreInst &I) {
  std::string Name;
  int Index = 0;
  if (resolveTypedAccess(I.getPointerOperand(), Name, Index)) {
    line(Name + (Index >= 0 ? "[" + std::to_string(Index) + "]" : "") + " = " +
         valueName(I.getValueOperand()) + ";");
    return;
  }
  std::string P = valueName(I.getPointerOperand());
  storeStmt(I.getValueOperand()->getType(), P,
            valueName(I.getValueOperand()));
}

std::string CSXWriter::gepOffsetExpr(GetElementPtrInst &GEP,
                                    const std::string &Base) {
  std::string Cur = Base;
  auto addConst = [this](const std::string &E, int64_t V) -> std::string {
    if (V == 0)
      return E;
    int64_t Existing = 0;
    if (!StringRef(E).getAsInteger(10, Existing))
      return std::to_string(Existing + V);
    std::string T = declareLocal(Type::getInt32Ty(CurFn->getContext()));
    line(T + " = " + E + " + " + std::to_string(V) + ";");
    return T;
  };

  for (gep_type_iterator GTI = gep_type_begin(GEP), E = gep_type_end(GEP);
       GTI != E; ++GTI) {
    Value *Idx = GTI.getOperand();
    if (StructType *ST = GTI.getStructTypeOrNull()) {
      unsigned Field = cast<ConstantInt>(Idx)->getZExtValue();
      Cur = addConst(Cur, DL->getStructLayout(ST)->getElementOffset(Field));
      continue;
    }
    Type *Ty = GTI.getIndexedType();
    uint64_t Size = DL->getTypeAllocSize(Ty).getFixedValue();
    if (Size == 0)
      continue;
    if (auto *CI = dyn_cast<ConstantInt>(Idx)) {
      Cur = addConst(Cur, CI->getSExtValue() * static_cast<int64_t>(Size));
    } else {
      std::string IdxS = valueName(Idx);
      std::string T = declareLocal(Type::getInt32Ty(CurFn->getContext()));
      line(T + " = " + IdxS + " * " + std::to_string(Size) + ";");
      std::string U = declareLocal(Type::getInt32Ty(CurFn->getContext()));
      line(U + " = " + Cur + " + " + T + ";");
      Cur = U;
    }
  }
  return Cur;
}

void CSXWriter::visitGetElementPtrInst(GetElementPtrInst &I) {
  if (TypedAccess.count(&I))
    return;
  std::string L = valueName(&I);
  std::string Base = valueName(I.getPointerOperand());
  line(L + " = " + gepOffsetExpr(I, Base) + ";");
}
