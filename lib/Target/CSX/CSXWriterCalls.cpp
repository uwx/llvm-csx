//===-- CSXWriterCalls.cpp - Direct, indirect and extern calls ------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "CSXWriter.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/Instructions.h"

using namespace llvm;

std::string CSXWriter::byvalTemp(Value *Arg, Type *Ty,
                                std::vector<std::string> &Saved) {
  uint64_t Size = DL->getTypeAllocSize(Ty).getFixedValue();
  std::string SavedSp = declareLocal(Type::getInt32Ty(Arg->getContext()));
  line(SavedSp + " = __S.Sp;");
  std::string T = declareLocal(Type::getInt32Ty(Arg->getContext()));
  line(T + " = (__S.Sp + 15) & ~15;");
  line("__S.Sp = " + T + " + " + std::to_string(Size) + ";");
  line("if (__S.Sp > __StackEnd) throw new __CsxHaltException(2);");
  line("__Rt.__MemCpy(" + T + ", " + valueName(Arg) + ", " +
       std::to_string(Size) + ");");
  Saved.push_back(SavedSp);
  return T;
}

/// Render the argument list, copying every `byval` pointee onto the stack
/// first (the callee is allowed to write through it, and the caller must not
/// see those writes).
static std::string buildArgs(CSXWriter &W, CallInst &I,
                             std::vector<std::string> &Saved) {
  std::string Args;
  for (unsigned A = 0; A < I.arg_size(); ++A) {
    if (A)
      Args += ", ";
    Value *V = I.getArgOperand(A);
    if (I.paramHasAttr(A, Attribute::ByVal))
      Args += W.byvalTemp(V, I.getParamByValType(A), Saved);
    else
      Args += W.valueName(V);
  }
  return Args;
}

void CSXWriter::emitDirectCall(CallInst &I, Function *Callee) {
  if (I.getFunctionType()->isVarArg())
    error(Twine("variadic function is not supported: ") + Callee->getName());
  std::vector<std::string> Saved;
  std::string Args = buildArgs(*this, I, Saved);
  if (I.getType()->isVoidTy()) {
    line(functionName(Callee) + "(" + Args + ");");
  } else {
    std::string L = valueName(&I);
    line(L + " = " + functionName(Callee) + "(" + Args + ");");
  }
  for (auto It = Saved.rbegin(); It != Saved.rend(); ++It)
    line("__S.Sp = " + *It + ";");
}

void CSXWriter::emitIndirectCall(CallInst &I) {
  if (I.getFunctionType()->isVarArg())
    error("variadic function is not supported: an indirect call");
  std::vector<std::string> Saved;
  std::string Args = buildArgs(*this, I, Saved);
  std::string Fp = valueName(I.getCalledOperand());
  std::string L = I.getType()->isVoidTy() ? "" : valueName(&I);

  line("switch (" + Fp + ") {");
  for (const Function *F : FunctionPointerOrder) {
    if (F->getFunctionType() != I.getFunctionType())
      continue;
    line("case " + std::to_string(FunctionPointerIndices[F]) + ":");
    if (I.getType()->isVoidTy())
      line("  " + functionName(F) + "(" + Args + ");");
    else
      line("  " + L + " = " + functionName(F) + "(" + Args + ");");
    line("  break;");
  }
  line("default: throw new __CsxHaltException(3);");
  line("}");
  for (auto It = Saved.rbegin(); It != Saved.rend(); ++It)
    line("__S.Sp = " + *It + ";");
}

/// Map a libc name to a C# expression, or emit a statement for the ones that
/// are statements. Returns "" when the name is not mapped.
static std::string externExpr(CSXWriter &W, Function *Callee, CallInst &I,
                              bool &Handled) {
  Handled = false;
  StringRef Name = Callee->getName();
  auto arg = [&](unsigned N) { return W.valueName(I.getArgOperand(N)); };

  if (Name == "memcpy" || Name == "memmove") {
    W.line("__Rt.__Mem" + std::string(Name == "memcpy" ? "Cpy" : "Move") +
           "(" + arg(0) + ", " + arg(1) + ", " + arg(2) + ");");
    Handled = true;
    return "";
  }
  if (Name == "memset") {
    W.line("__Rt.__MemSet(" + arg(0) + ", " + arg(1) + ", " + arg(2) + ");");
    Handled = true;
    return "";
  }
  if (Name == "memcmp")
    return "__Rt.__MemCmp(" + arg(0) + ", " + arg(1) + ", " + arg(2) + ")";
  if (Name == "malloc")
    return "__Rt.__Malloc((int)(" + arg(0) + "))";
  if (Name == "calloc")
    return "__Rt.__Calloc((int)(" + arg(0) + "), (int)(" + arg(1) + "))";
  if (Name == "realloc")
    return "__Rt.__Realloc(" + arg(0) + ", (int)(" + arg(1) + "))";
  if (Name == "free") {
    W.line("__Rt.__Free(" + arg(0) + ");");
    Handled = true;
    return "";
  }
  if (Name == "abort") {
    W.line("throw new InvalidOperationException(\"abort\");");
    Handled = true;
    return "";
  }
  if (Name == "puts") {
    W.line("__Rt.__Log(__Rt.__ReadCString(" + arg(0) + "));");
    if (!I.getType()->isVoidTy())
      W.line(W.valueName(&I) + " = 0;");
    Handled = true;
    return "";
  }

  bool IsFloat = Callee->getReturnType()->isFloatTy();
  std::string M = IsFloat ? "MathF." : "Math.";
  static const StringMap<std::string> MathNames = {
      {"sqrt", "Sqrt"},   {"sin", "Sin"},     {"cos", "Cos"},
      {"tan", "Tan"},     {"asin", "Asin"},   {"acos", "Acos"},
      {"atan", "Atan"},   {"atan2", "Atan2"}, {"exp", "Exp"},
      {"exp2", "Exp2"},   {"log", "Log"},     {"log2", "Log2"},
      {"log10", "Log10"}, {"pow", "Pow"},     {"floor", "Floor"},
      {"ceil", "Ceiling"}, {"round", "Round"}, {"trunc", "Truncate"},
      {"fabs", "Abs"},    {"copysign", "CopySign"}, {"fma", "FusedMultiplyAdd"},
  };
  StringRef Base = Name;
  Base.consume_back("f");
  auto It = MathNames.find(Base);
  if (It != MathNames.end())
    return M + It->second + "(" + arg(0) +
           (I.arg_size() > 1 ? ", " + arg(1) : "") +
           (I.arg_size() > 2 ? ", " + arg(2) : "") + ")";
  if (Base == "fmod")
    return "(" + arg(0) + " % " + arg(1) + ")";
  return "";
}

void CSXWriter::emitExternCall(CallInst &I, Function *Callee) {
  bool Handled = false;
  std::string E = externExpr(*this, Callee, I, Handled);
  if (Handled)
    return;
  if (E.empty())
    error(Twine("undefined function is not supported: ") + Callee->getName());
  if (I.getType()->isVoidTy())
    line(E + ";");
  else
    line(valueName(&I) + " = " + E + ";");
}

void CSXWriter::visitCallInst(CallInst &I) {
  if (I.isInlineAsm())
    error(Twine("inline asm is not supported: ") + CurFn->getName());
  Function *Callee = I.getCalledFunction();
  if (Callee && Callee->isIntrinsic()) {
    emitIntrinsic(I, Callee);
    return;
  }
  if (Callee && Callee->isDeclaration()) {
    emitExternCall(I, Callee);
    return;
  }
  if (Callee) {
    emitDirectCall(I, Callee);
    return;
  }
  emitIndirectCall(I);
}
