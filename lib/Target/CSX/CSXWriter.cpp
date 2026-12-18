//===-- CSXWriter.cpp - Module driver for the C#/CSX writer ---------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "CSXWriter.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/GlobalAlias.h"
#include "llvm/IR/GlobalVariable.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/Operator.h"
#include "llvm/Support/ErrorHandling.h"
#include "llvm/Support/MathExtras.h"

using namespace llvm;

char CSXWriter::ID = 0;

std::string CSXWriter::typeText(Type *Ty) {
  std::string S;
  raw_string_ostream OS(S);
  Ty->print(OS);
  return OS.str();
}

static CSXOptions TheOptions;

CSXOptions &llvm::csxWriterOptions() { return TheOptions; }

CSXWriter::CSXWriter(raw_pwrite_stream &O, const CSXOptions &Options)
    : ModulePass(ID), Out(O), Opts(Options) {}

void CSXWriter::error(const Twine &Msg) const {
  // The driver's fatal-error handler adds the `llvm-csx: error: ` prefix.
  report_fatal_error(Msg);
}

std::string CSXWriter::sanitize(StringRef S) {
  std::string Out;
  for (char C : S)
    Out.push_back((C >= 'A' && C <= 'Z') || (C >= 'a' && C <= 'z') ||
                          (C >= '0' && C <= '9') || C == '_'
                      ? C
                      : '_');
  if (Out.empty())
    Out = "anon";
  if (Out[0] >= '0' && Out[0] <= '9')
    Out.insert(Out.begin(), '_');
  return Out;
}

std::string CSXWriter::functionName(const Function *F) {
  auto It = FunctionNames.find(F);
  if (It != FunctionNames.end())
    return It->second;
  std::string Base = "__f_" + sanitize(F->getName());
  unsigned &N = UsedFunctionNames[Base];
  std::string Name = N ? Base + "__" + std::to_string(N) : Base;
  ++N;
  FunctionNames[F] = Name;
  return Name;
}

std::string CSXWriter::globalName(const GlobalVariable *G) {
  auto It = GlobalNames.find(G);
  if (It != GlobalNames.end())
    return It->second;
  std::string Base = "__g_" + sanitize(G->getName());
  unsigned &N = UsedGlobalNames[Base];
  std::string Name = N ? Base + "__" + std::to_string(N) : Base;
  ++N;
  GlobalNames[G] = Name;
  return Name;
}

std::string CSXWriter::typeName(Type *Ty) const {
  if (Ty->isVoidTy())
    return "void";
  if (Ty->isIntegerTy(1))
    return "bool";
  if (Ty->isIntegerTy(8) || Ty->isIntegerTy(16) || Ty->isIntegerTy(32))
    return "int";
  if (Ty->isIntegerTy(64))
    return "long";
  if (Ty->isIntegerTy(128))
    const_cast<CSXWriter *>(this)->error(
        "i128 is not supported by the s&box script runtime: " +
        (CurFn ? CurFn->getName().str() : std::string("<module>")));
  if (Ty->isFloatTy())
    return "float";
  if (Ty->isDoubleTy())
    return "double";
  if (Ty->isPointerTy())
    return "int";
  std::string Where = CurFn ? CurFn->getName().str() : std::string("<module>");
  if (Ty->isVectorTy())
    const_cast<CSXWriter *>(this)->error(
        "vector type survived scalarization: " + typeText(Ty) + " in " + Where);
  if (Ty->isAggregateType())
    const_cast<CSXWriter *>(this)->error(
        "aggregate value is not supported: " + typeText(Ty) + " in " + Where);
  const_cast<CSXWriter *>(this)->error("unsupported type: " + typeText(Ty) +
                                      " in " + Where);
}

std::string CSXWriter::zeroValue(Type *Ty) const {
  if (Ty->isVoidTy())
    return "";
  if (Ty->isIntegerTy(1))
    return "false";
  if (Ty->isIntegerTy(64) || Ty->isPointerTy())
    return "0";
  if (Ty->isFloatTy())
    return "0.0f";
  if (Ty->isDoubleTy())
    return "0.0";
  if (Ty->isIntegerTy())
    return "0";
  return "0";
}

std::string CSXWriter::declareLocal(Type *Ty, StringRef Hint) {
  (void)Hint;
  std::string Name = "__v" + std::to_string(LocalCounter++);
  LocalDecls.push_back(typeName(Ty) + " " + Name + " = " + zeroValue(Ty) + ";");
  return Name;
}

void CSXWriter::line(const Twine &T) {
  BodyText += "  ";
  BodyText += T.str();
  BodyText += "\n";
}

void CSXWriter::lineNoIndent(const Twine &T) {
  BodyText += T.str();
  BodyText += "\n";
}

//===----------------------------------------------------------------------===//
// Constant expressions
//===----------------------------------------------------------------------===//

/// Evaluate a constant expression to an integer. Pointer-valued constants
/// evaluate to a byte offset (or a function-pointer index); integer constant
/// expressions wrap at their own bit width.
static int64_t evalInt(CSXWriter &W, Constant *C) {
  if (auto *CI = dyn_cast<ConstantInt>(C)) {
    if (CI->getBitWidth() > 64)
      W.error("128-bit integer in a pointer context");
    return static_cast<int64_t>(CI->getZExtValue());
  }
  if (isa<ConstantPointerNull>(C))
    return 0;
  if (auto *GA = dyn_cast<GlobalAlias>(C))
    return evalInt(W, cast<Constant>(GA->getAliasee()));
  if (auto *G = dyn_cast<GlobalVariable>(C)) {
    auto It = W.GlobalOffsets.find(G);
    if (It == W.GlobalOffsets.end())
      W.error(Twine("address of a typed global was taken: ") + G->getName());
    return It->second;
  }
  if (auto *F = dyn_cast<Function>(C)) {
    auto It = W.FunctionPointerIndices.find(F);
    if (It == W.FunctionPointerIndices.end())
      W.error(Twine("address of an uncalled function was taken: ") +
              F->getName());
    return It->second;
  }
  if (auto *CE = dyn_cast<ConstantExpr>(C)) {
    switch (CE->getOpcode()) {
    case Instruction::GetElementPtr: {
      auto *GEP = cast<GEPOperator>(CE);
      int64_t Base = evalInt(W, cast<Constant>(GEP->getPointerOperand()));
      APInt Offset(64, 0);
      if (!GEP->accumulateConstantOffset(*W.DL, Offset))
        W.error("non-constant GEP in a constant expression");
      return Base + Offset.getSExtValue();
    }
    case Instruction::PtrToInt:
    case Instruction::IntToPtr:
    case Instruction::BitCast:
      return evalInt(W, CE->getOperand(0));
    case Instruction::Add:
    case Instruction::Sub:
    case Instruction::Mul:
    case Instruction::And:
    case Instruction::Or:
    case Instruction::Xor:
    case Instruction::Shl:
    case Instruction::LShr:
    case Instruction::AShr:
    case Instruction::UDiv:
    case Instruction::SDiv:
    case Instruction::URem:
    case Instruction::SRem: {
      int64_t A = evalInt(W, CE->getOperand(0));
      int64_t B = evalInt(W, CE->getOperand(1));
      uint64_t R = 0;
      switch (CE->getOpcode()) {
      case Instruction::Add: R = static_cast<uint64_t>(A) + B; break;
      case Instruction::Sub: R = static_cast<uint64_t>(A) - B; break;
      case Instruction::Mul: R = static_cast<uint64_t>(A) * B; break;
      case Instruction::And: R = static_cast<uint64_t>(A) & B; break;
      case Instruction::Or: R = static_cast<uint64_t>(A) | B; break;
      case Instruction::Xor: R = static_cast<uint64_t>(A) ^ B; break;
      case Instruction::Shl: R = static_cast<uint64_t>(A) << (B & 63); break;
      case Instruction::LShr: R = static_cast<uint64_t>(A) >> (B & 63); break;
      case Instruction::AShr:
        R = static_cast<uint64_t>(A >> (B & 63));
        break;
      case Instruction::UDiv: R = B ? static_cast<uint64_t>(A) / B : 0; break;
      case Instruction::SDiv: R = B ? static_cast<uint64_t>(A / B) : 0; break;
      case Instruction::URem: R = B ? static_cast<uint64_t>(A) % B : 0; break;
      case Instruction::SRem: R = B ? static_cast<uint64_t>(A % B) : 0; break;
      default: break;
      }
      unsigned Bits = CE->getType()->isIntegerTy()
                          ? CE->getType()->getIntegerBitWidth()
                          : 32;
      if (Bits < 64)
        R &= (1ULL << Bits) - 1;
      if (Bits == 32)
        return static_cast<int32_t>(static_cast<uint32_t>(R));
      return static_cast<int64_t>(R);
    }
    case Instruction::Trunc:
    case Instruction::ZExt:
    case Instruction::SExt: {
      int64_t V = evalInt(W, CE->getOperand(0));
      unsigned Bits = CE->getType()->getIntegerBitWidth();
      if (Bits < 64)
        V &= (1LL << Bits) - 1;
      return V;
    }
    case Instruction::Select:
      return evalInt(W, cast<ConstantInt>(CE->getOperand(0))->isOne()
                            ? CE->getOperand(1)
                            : CE->getOperand(2));
    default:
      W.error(Twine("unsupported constant expression: ") + CE->getOpcodeName());
    }
  }
  W.error("unsupported constant: " + CSXWriter::typeText(C->getType()));
}

std::string CSXWriter::constantExpr(Constant *C) {
  Type *Ty = C->getType();
  if (auto *CI = dyn_cast<ConstantInt>(C)) {
    unsigned Bits = CI->getBitWidth();
    if (Bits == 1)
      return CI->isOne() ? "true" : "false";
    if (Bits <= 16)
      return std::to_string(CI->getZExtValue());
    if (Bits == 32)
      return std::to_string(static_cast<int32_t>(CI->getZExtValue()));
    if (Bits == 64) {
      int64_t V = static_cast<int64_t>(CI->getZExtValue());
      if (V == INT64_MIN)
        return "long.MinValue";
      return std::to_string(V) + "L";
    }
    APInt V = CI->getValue();
    uint64_t Lo = V.getRawData()[0];
    uint64_t Hi = V.getRawData()[1];
    return "(((Int128)(ulong)0x" + utohexstr(Hi) +
           "UL << 64) | (Int128)(ulong)0x" + utohexstr(Lo) + "UL)";
  }
  if (auto *CF = dyn_cast<ConstantFP>(C)) {
    APInt Bits = CF->getValueAPF().bitcastToAPInt();
    if (Ty->isFloatTy())
      return "BitConverter.Int32BitsToSingle(unchecked((int)0x" +
             utohexstr(static_cast<uint32_t>(Bits.getZExtValue())) + "))";
    if (Ty->isDoubleTy())
      return "BitConverter.Int64BitsToDouble(unchecked((long)0x" +
             utohexstr(Bits.getZExtValue()) + "UL))";
  }
  if (isa<ConstantPointerNull>(C))
    return "0";
  if (isa<UndefValue>(C) || isa<PoisonValue>(C)) {
    if (Ty->isAggregateType() || Ty->isVectorTy())
      error("aggregate value is not supported: " + typeText(Ty));
    return zeroValue(Ty);
  }
  if (auto *G = dyn_cast<GlobalVariable>(C)) {
    auto It = GlobalOffsets.find(G);
    if (It == GlobalOffsets.end())
      error(Twine("address of a typed global was taken: ") + G->getName());
    return std::to_string(It->second);
  }
  if (auto *GA = dyn_cast<GlobalAlias>(C))
    return constantExpr(cast<Constant>(GA->getAliasee()));
  if (auto *F = dyn_cast<Function>(C)) {
    auto It = FunctionPointerIndices.find(F);
    if (It == FunctionPointerIndices.end())
      error(Twine("address of an uncalled function was taken: ") +
            F->getName());
    return std::to_string(It->second);
  }
  if (auto *CE = dyn_cast<ConstantExpr>(C)) {
    if (Ty->isPointerTy() || Ty->isIntegerTy())
      return std::to_string(evalInt(*this, CE));
    if (Ty->isFloatTy())
      return "BitConverter.Int32BitsToSingle(unchecked((int)" +
             std::to_string(static_cast<int32_t>(evalInt(*this, CE->getOperand(0)))) +
             "))";
    if (Ty->isDoubleTy())
      return "BitConverter.Int64BitsToDouble(unchecked((long)" +
             std::to_string(evalInt(*this, CE->getOperand(0))) + "))";
  }
  if (auto *BA = dyn_cast<BlockAddress>(C))
    error(Twine("blockaddress is not supported: ") + BA->getFunction()->getName());
  error("unsupported constant of type " + typeText(Ty));
}

std::string CSXWriter::signedOperand(Value *V, unsigned Bits) {
  std::string E = valueName(V);
  if (Bits == 1)
    return "((" + E + ") ? 1 : 0)";
  if (Bits == 8)
    return "((sbyte)(" + E + "))";
  if (Bits == 16)
    return "((short)(" + E + "))";
  return E;
}

std::string CSXWriter::unsignedOperand(Value *V, unsigned Bits) {
  std::string E = valueName(V);
  if (Bits == 1)
    return "((" + E + ") ? 1u : 0u)";
  if (Bits <= 16)
    return "((" + E + ") & " + (Bits == 8 ? "0xFFu" : "0xFFFFu") + ")";
  if (Bits == 32)
    return "((uint)(" + E + "))";
  if (Bits == 64)
    return "((ulong)(" + E + "))";
  if (Bits == 128)
    return "((UInt128)(" + E + "))";
  return E;
}

std::string CSXWriter::valueName(Value *V) {
  if (auto *C = dyn_cast<Constant>(V))
    return constantExpr(C);
  if (auto *A = dyn_cast<Argument>(V))
    return "__arg" + std::to_string(A->getArgNo());
  if (auto *I = dyn_cast<Instruction>(V)) {
    auto It = Slots.find(I);
    if (It != Slots.end())
      return It->second;
    if (I->getType()->isVoidTy())
      error("void instruction used as a value");
    std::string Name = declareLocal(I->getType());
    Slots[I] = Name;
    return Name;
  }
  if (isa<BasicBlock>(V))
    error("blockaddress is not supported");
  error("value has no C# form");
}

//===----------------------------------------------------------------------===//
// Module phases
//===----------------------------------------------------------------------===//

void CSXWriter::assignNames(Module &M) {
  for (Function &F : M)
    if (!F.isDeclaration())
      functionName(&F);
  for (GlobalVariable &G : M.globals())
    globalName(&G);
}

void CSXWriter::collectFunctionPointers(Module &M) {
  for (Function &F : M) {
    if (F.isIntrinsic())
      continue;
    bool Taken = false;
    for (User *U : F.users()) {
      if (auto *CB = dyn_cast<CallBase>(U))
        if (CB->getCalledOperand()->stripPointerCasts() == &F)
          continue;
      Taken = true;
      break;
    }
    if (Taken) {
      if (F.isDeclaration())
        error(Twine("address of an external function is not supported: ") +
              F.getName());
      FunctionPointerIndices[&F] = FunctionPointerOrder.size() + 1;
      FunctionPointerOrder.push_back(&F);
    }
  }
}

void CSXWriter::layoutGlobals(Module &M) {
  for (GlobalVariable &G : M.globals()) {
    if (TypedGlobals.count(&G))
      continue;
    uint64_t Size = DL->getTypeAllocSize(G.getValueType()).getFixedValue();
    if (Size == 0)
      Size = 1;
    uint64_t Align = G.getAlign().valueOrOne().value();
    GlobalsEnd = alignTo(GlobalsEnd, Align);
    GlobalOffsets[&G] = GlobalsEnd;
    GlobalsEnd += Size;
  }
  if (GlobalsEnd > Opts.MemoryBytes)
    error("globals image does not fit in -csx-memory-bytes");
}

/// Write an integer of `Bytes` bytes little-endian into the image.
static void writeInt(std::vector<uint8_t> &Img, uint32_t Off, uint64_t V,
                     unsigned Bytes) {
  for (unsigned I = 0; I < Bytes; ++I)
    Img[Off + I] = static_cast<uint8_t>(V >> (8 * I));
}

static void writeConstant(CSXWriter &W, Constant *C, uint32_t Off);

static void writeAggregate(CSXWriter &W, Constant *C, uint32_t Off) {
  Type *Ty = C->getType();
  const DataLayout &DL = *W.DL;
  if (auto *AT = dyn_cast<ArrayType>(Ty)) {
    uint64_t ElemSize = DL.getTypeAllocSize(AT->getElementType()).getFixedValue();
    for (unsigned I = 0; I < AT->getNumElements(); ++I)
      writeConstant(W, C->getAggregateElement(I), Off + I * ElemSize);
    return;
  }
  if (auto *ST = dyn_cast<StructType>(Ty)) {
    const StructLayout *SL = DL.getStructLayout(ST);
    for (unsigned I = 0; I < ST->getNumElements(); ++I)
      writeConstant(W, C->getAggregateElement(I),
                    Off + SL->getElementOffset(I));
    return;
  }
  if (auto *VT = dyn_cast<VectorType>(Ty)) {
    uint64_t ElemSize = DL.getTypeAllocSize(VT->getElementType()).getFixedValue();
    for (unsigned I = 0; I < VT->getElementCount().getKnownMinValue(); ++I)
      writeConstant(W, C->getAggregateElement(I), Off + I * ElemSize);
    return;
  }
  W.error("unsupported aggregate constant: " + CSXWriter::typeText(Ty));
}

static void writeConstant(CSXWriter &W, Constant *C, uint32_t Off) {
  Type *Ty = C->getType();
  const DataLayout &DL = *W.DL;
  if (isa<ConstantAggregateZero>(C) || isa<UndefValue>(C) ||
      isa<PoisonValue>(C))
    return;
  if (auto *CI = dyn_cast<ConstantInt>(C)) {
    APInt V = CI->getValue();
    unsigned Bytes = static_cast<unsigned>(DL.getTypeStoreSize(Ty).getFixedValue());
    for (unsigned I = 0; I < Bytes; ++I) {
      unsigned Bit = I * 8;
      uint8_t B = Bit < V.getBitWidth()
                      ? static_cast<uint8_t>(V.getRawData()[Bit / 64] >>
                                             (Bit % 64))
                      : 0;
      W.DataImage[Off + I] = B;
    }
    return;
  }
  if (auto *CF = dyn_cast<ConstantFP>(C)) {
    APInt V = CF->getValueAPF().bitcastToAPInt();
    unsigned Bytes = static_cast<unsigned>(DL.getTypeStoreSize(Ty).getFixedValue());
    for (unsigned I = 0; I < Bytes; ++I) {
      unsigned Bit = I * 8;
      W.DataImage[Off + I] = static_cast<uint8_t>(V.getRawData()[Bit / 64] >>
                                                  (Bit % 64));
    }
    return;
  }
  if (isa<ConstantPointerNull>(C))
    return;
  if (auto *G = dyn_cast<GlobalVariable>(C)) {
    auto It = W.GlobalOffsets.find(G);
    if (It == W.GlobalOffsets.end())
      W.error(Twine("address of a typed global was taken: ") + G->getName());
    writeInt(W.DataImage, Off, It->second, DL.getPointerSize());
    return;
  }
  if (auto *GA = dyn_cast<GlobalAlias>(C)) {
    writeConstant(W, cast<Constant>(GA->getAliasee()), Off);
    return;
  }
  if (isa<Function>(C) || isa<ConstantExpr>(C)) {
    int64_t V = evalInt(W, C);
    unsigned Bytes = static_cast<unsigned>(DL.getTypeStoreSize(Ty).getFixedValue());
    writeInt(W.DataImage, Off, static_cast<uint64_t>(V), Bytes);
    return;
  }
  if (auto *BA = dyn_cast<BlockAddress>(C))
    W.error(Twine("blockaddress is not supported: ") +
            BA->getFunction()->getName());
  writeAggregate(W, C, Off);
}

void CSXWriter::buildDataImage() {
  DataImage.assign(GlobalsEnd, 0);
  for (GlobalVariable &G : Mod->globals()) {
    if (TypedGlobals.count(&G) || !G.hasInitializer())
      continue;
    auto It = GlobalOffsets.find(&G);
    if (It == GlobalOffsets.end())
      continue;
    writeConstant(*this, G.getInitializer(), It->second);
  }

  // Sparse runs: merge non-zero bytes separated by at most 16 zeros.
  uint32_t Start = 0;
  bool InRun = false;
  uint32_t LastNonZero = 0;
  for (uint32_t I = 0; I < DataImage.size(); ++I) {
    if (DataImage[I] == 0)
      continue;
    if (!InRun || I - LastNonZero > 16) {
      if (InRun)
        DataRuns.back().Bytes.resize(LastNonZero + 1 - DataRuns.back().Start);
      DataRuns.push_back({I, {}});
      Start = I;
      InRun = true;
    }
    LastNonZero = I;
  }
  if (InRun) {
    auto &Run = DataRuns.back();
    Run.Bytes.assign(DataImage.begin() + Run.Start,
                     DataImage.begin() + LastNonZero + 1);
    (void)Start;
  }
}

void CSXWriter::collectExports(Module &M) {
  for (GlobalVariable &G : M.globals()) {
    StringRef Name = G.getName();
    if (!Name.starts_with("csx_export_"))
      continue;
    if (G.isConstant())
      error(Twine("exported global is constant: ") + Name);
    Type *Ty = G.getValueType();
    std::string CS;
    unsigned Width = 0;
    bool IsBool = false;
    if (Ty->isIntegerTy(1)) {
      CS = "bool";
      Width = 1;
      IsBool = true;
    } else if (Ty->isIntegerTy(8)) {
      CS = "int";
      Width = 1;
    } else if (Ty->isIntegerTy(16)) {
      CS = "int";
      Width = 2;
    } else if (Ty->isIntegerTy(32)) {
      CS = "int";
      Width = 4;
    } else if (Ty->isIntegerTy(64)) {
      CS = "long";
      Width = 8;
    } else if (Ty->isFloatTy()) {
      CS = "float";
      Width = 4;
    } else if (Ty->isDoubleTy()) {
      CS = "double";
      Width = 8;
    } else {
      error(Twine("exported global has an unsupported type: ") + Name);
    }
    StringRef Suffix = Name.drop_front(strlen("csx_export_"));
    std::string Prop;
    bool Upper = true;
    for (char C : Suffix) {
      if (C == '_' || C == '-') {
        Upper = true;
        continue;
      }
      Prop.push_back(Upper ? toUpper(C) : C);
      Upper = false;
    }
    if (Prop.empty())
      Prop = "Value";
    if (Prop[0] >= '0' && Prop[0] <= '9')
      Prop.insert(Prop.begin(), '_');
    std::string Base = Prop;
    unsigned N = 1;
    for (const Export &E : Exports)
      if (E.PropName == Prop)
        Prop = Base + "_" + std::to_string(++N);
    Exports.push_back({&G, Prop, CS});
  }
}

void CSXWriter::emitPreamble() {
  Out << "// <auto-generated> by llvm-csx. Do not edit.\n";
  Out << "using System;\n";
  Out << "using System.Buffers.Binary;\n";
  Out << "using System.Numerics;\n\n";
}

void CSXWriter::emitGlobals() {
  // Typed globals first: they are ordinary C# fields, not __mem objects.
  for (GlobalVariable &G : Mod->globals()) {
    if (!TypedGlobals.count(&G))
      continue;
    std::string Name = TypedObjects[&G];
    Type *VT = G.getValueType();
    if (auto *AT = dyn_cast<ArrayType>(VT)) {
      Type *Elem = AT->getElementType();
      Out << "  public " << typeName(Elem) << "[] " << Name << " = ";
      Constant *Init = G.getInitializer();
      if (!Init || isa<ConstantAggregateZero>(Init)) {
        Out << "new " << typeName(Elem) << "[" << AT->getNumElements()
            << "];\n";
      } else {
        Out << "new " << typeName(Elem) << "[" << AT->getNumElements()
            << "] { ";
        for (unsigned I = 0; I < AT->getNumElements(); ++I) {
          if (I)
            Out << ", ";
          Out << constantExpr(Init->getAggregateElement(I));
        }
        Out << " };\n";
      }
    } else {
      Out << "  public " << typeName(VT) << " " << Name << " = ";
      Out << (G.hasInitializer() ? constantExpr(G.getInitializer())
                                : zeroValue(VT));
      Out << ";\n";
    }
  }

}

void CSXWriter::emitDataInit() {
  for (unsigned I = 0; I < DataRuns.size(); ++I) {
    const DataRun &Run = DataRuns[I];
    Out << "  private static readonly byte[] __d" << I << " = new byte[] {";
    for (unsigned J = 0; J < Run.Bytes.size(); ++J) {
      if (J)
        Out << ",";
      if (J % 16 == 0)
        Out << "\n    ";
      Out << unsigned(Run.Bytes[J]);
    }
    Out << "\n  };\n";
  }

  Out << "\n  public static void __Init()\n  {\n";
  Out << "    if (__S.Inited) return;\n";
  for (unsigned I = 0; I < DataRuns.size(); ++I)
    Out << "    Buffer.BlockCopy(__d" << I << ", 0, __S.Mem, "
        << DataRuns[I].Start << ", " << DataRuns[I].Bytes.size() << ");\n";
  Out << "    __S.Inited = true;\n  }\n\n";
}

void CSXWriter::emitFunction(Function &F) {
  if (F.isVarArg())
    error(Twine("variadic function is not supported: ") + F.getName());
  CurFn = &F;
  CurFnCSX = functionName(&F);
  Slots.clear();
  BlockIndices.clear();
  AllocaOffsets.clear();
  LocalDecls.clear();
  BodyText.clear();
  LocalCounter = 0;
  CurFrameSize = 0;
  CurHasDynamicAlloca = false;

  unsigned Idx = 0;
  for (BasicBlock &BB : F)
    BlockIndices[&BB] = Idx++;

  // Frame layout: every static alloca gets a fixed offset; a dynamic alloca
  // only forces the frame base to exist.
  for (BasicBlock &BB : F)
    for (Instruction &I : BB)
      if (auto *A = dyn_cast<AllocaInst>(&I)) {
        if (TypedAllocas.count(A))
          continue;
        if (A->isArrayAllocation() && !isa<ConstantInt>(A->getArraySize())) {
          CurHasDynamicAlloca = true;
          continue;
        }
        uint64_t Size =
            DL->getTypeAllocSize(A->getAllocatedType()).getFixedValue();
        if (Size == 0)
          Size = 1;
        uint64_t Align = A->getAlign().value();
        uint64_t Off = alignTo(CurFrameSize, Align);
        AllocaOffsets[A] = Off;
        CurFrameSize = Off + Size;
      }
  CurFrameSize = alignTo(CurFrameSize, 16);

  if (CurFrameSize || CurHasDynamicAlloca)
    LocalDecls.push_back("int __base = 0;");

  // Typed allocas are C# locals, declared before the body.
  for (BasicBlock &BB : F)
    for (Instruction &I : BB)
      if (auto *A = dyn_cast<AllocaInst>(&I)) {
        if (!TypedAllocas.count(A))
          continue;
        std::string Name = TypedObjects[A];
        if (auto *AT = dyn_cast<ArrayType>(A->getAllocatedType())) {
          Type *Elem = AT->getElementType();
          LocalDecls.push_back(typeName(Elem) + "[] " + Name + " = new " +
                               typeName(Elem) + "[" +
                               std::to_string(AT->getNumElements()) + "];");
        } else {
          LocalDecls.push_back(typeName(A->getAllocatedType()) + " " + Name +
                               " = " + zeroValue(A->getAllocatedType()) + ";");
        }
      }

  unsigned ArgNo = 0;
  for (Argument &A : F.args())
    Slots[&A] = "__arg" + std::to_string(ArgNo++);

  for (BasicBlock &BB : F) {
    // A label nothing jumps to is a CS0164 warning; the entry block and
    // unreachable blocks have no predecessors.
    if (BB.hasNPredecessorsOrMore(1))
      lineNoIndent("__bb" + std::to_string(BlockIndices[&BB]) + ":");
    if (&BB == &F.getEntryBlock() && (CurFrameSize || CurHasDynamicAlloca)) {
      line("__base = __S.Sp;");
      if (CurFrameSize)
        line("__S.Sp += " + std::to_string(CurFrameSize) + ";");
      line("if (__S.Sp > __StackEnd) throw new __CsxHaltException(2);");
    }
    for (Instruction &I : BB) {
      if (auto *Phi = dyn_cast<PHINode>(&I)) {
        valueName(Phi);
        continue;
      }
      visit(I);
    }
  }

  Out << "  public static " << typeName(F.getReturnType()) << " " << CurFnCSX
      << "(";
  bool First = true;
  for (Argument &A : F.args()) {
    if (!First)
      Out << ", ";
    First = false;
    Out << typeName(A.getType()) << " __arg" << A.getArgNo();
  }
  Out << ")\n  {\n";
  for (const std::string &Decl : LocalDecls)
    Out << "    " << Decl << "\n";
  Out << BodyText;
  Out << "  }\n\n";

  CurFn = nullptr;
}

void CSXWriter::emitEntryWrappers() {
  for (Function &F : Mod->functions()) {
    if (F.isDeclaration() || F.isIntrinsic() || F.arg_size() != 0)
      continue;
    Type *RT = F.getReturnType();
    if (!RT->isVoidTy() && (RT->isAggregateType() || RT->isVectorTy()))
      continue;
    std::string Wrapper =
        "__Entry_" + functionName(&F).substr(strlen("__f_"));
    Out << "  public static " << typeName(RT) << " " << Wrapper << "()\n";
    Out << "  {\n    int __savedSp = __S.Sp;\n    try\n    {\n";
    Out << "      __Init();\n";
    if (RT->isVoidTy())
      Out << "      " << functionName(&F) << "();\n";
    else
      Out << "      return " << functionName(&F) << "();\n";
    Out << "    }\n    finally\n    {\n      __S.Sp = __savedSp;\n    }\n";
    Out << "  }\n\n";
  }
}

void CSXWriter::emitComponent() {
  struct Event {
    const char *CSXName;
    const char *Override;
  };
  static const Event Events[] = {
      {"main", "OnStart"},          {"csx_event_awake", "OnAwake"},
      {"csx_event_enabled", "OnEnabled"},
      {"csx_event_start", "OnStart"}, {"csx_event_update", "OnUpdate"},
      {"csx_event_fixedupdate", "OnFixedUpdate"},
      {"csx_event_disabled", "OnDisabled"},
      {"csx_event_destroy", "OnDestroy"},
  };

  StringMap<const Function *> ByOverride;
  for (Function &F : Mod->functions()) {
    if (F.isDeclaration())
      continue;
    for (const Event &E : Events) {
      if (F.getName() != E.CSXName)
        continue;
      auto It = ByOverride.find(E.Override);
      if (It != ByOverride.end())
        error(Twine("two functions claim the ") + E.Override +
              " entry point: " + It->second->getName() + ", " + F.getName());
      if (F.arg_size() != 0)
        error(Twine("entry point has parameters: ") + F.getName());
      ByOverride[E.Override] = &F;
    }
  }

  Out << "\npublic sealed class " << Opts.ComponentName
      << " : Component\n{\n";
  for (const Export &E : Exports)
    Out << "  [Property] public " << E.CSXType << " " << E.PropName
        << " { get; set; }\n";

  auto memLoad = [](Type *Ty, const std::string &Off) {
    if (Ty->isIntegerTy(1))
      return "__Rt.__LdBool(" + Off + ")";
    if (Ty->isIntegerTy(8))
      return "__Rt.__LdI8(" + Off + ")";
    if (Ty->isIntegerTy(16))
      return "__Rt.__LdI16(" + Off + ")";
    if (Ty->isIntegerTy(32))
      return "__Rt.__LdI32(" + Off + ")";
    if (Ty->isIntegerTy(64))
      return "__Rt.__LdI64(" + Off + ")";
    if (Ty->isFloatTy())
      return "__Rt.__LdF32(" + Off + ")";
    return "__Rt.__LdF64(" + Off + ")";
  };
  auto memStore = [](Type *Ty, const std::string &Off,
                     const std::string &Val) {
    if (Ty->isIntegerTy(1))
      return "__Rt.__StBool(" + Off + ", " + Val + ")";
    if (Ty->isIntegerTy(8))
      return "__Rt.__StI8(" + Off + ", " + Val + ")";
    if (Ty->isIntegerTy(16))
      return "__Rt.__StI16(" + Off + ", " + Val + ")";
    if (Ty->isIntegerTy(32))
      return "__Rt.__StI32(" + Off + ", " + Val + ")";
    if (Ty->isIntegerTy(64))
      return "__Rt.__StI64(" + Off + ", " + Val + ")";
    if (Ty->isFloatTy())
      return "__Rt.__StF32(" + Off + ", " + Val + ")";
    return "__Rt.__StF64(" + Off + ", " + Val + ")";
  };

  if (!Exports.empty()) {
    Out << "\n  private void __ReadExports()\n  {\n";
    for (const Export &E : Exports) {
      auto It = GlobalOffsets.find(E.G);
      Out << "    "
          << memStore(E.G->getValueType(), std::to_string(It->second),
                      E.PropName)
          << ";\n";
    }
    Out << "  }\n\n  private void __WriteExports()\n  {\n";
    for (const Export &E : Exports) {
      auto It = GlobalOffsets.find(E.G);
      Out << "    " << E.PropName << " = "
          << memLoad(E.G->getValueType(), std::to_string(It->second)) << ";\n";
    }
    Out << "  }\n";
  }

  StringMap<bool> Emitted;
  for (const Event &E : Events) {
    auto It = ByOverride.find(E.Override);
    // OnStart has two source names (main and csx_event_start); emit it once.
    if (It == ByOverride.end() || Emitted.count(E.Override))
      continue;
    Emitted[E.Override] = true;
    Out << "\n  protected override void " << E.Override << "()\n  {\n";
    if (!Exports.empty())
      Out << "    __ReadExports();\n";
    Out << "    __Program.__Entry_"
        << functionName(It->second).substr(strlen("__f_")) << "();\n";
    if (!Exports.empty())
      Out << "    __WriteExports();\n";
    Out << "  }\n";
  }
  Out << "}\n";
}

bool CSXWriter::runOnModule(Module &M) {
  Mod = &M;
  DL = &M.getDataLayout();

  assignNames(M);
  collectFunctionPointers(M);
  analyzeTypedMemory(M);
  layoutGlobals(M);
  buildDataImage();
  collectExports(M);

  emitPreamble();

  // The script system loads every .csx into one context, so two generated
  // scripts must not declare the same top-level type. Everything internal is
  // nested in one module-derived outer class, where the short names still
  // resolve against each other.
  Out << "public sealed class __CsxHaltException : Exception\n{\n";
  Out << "  public readonly int Reason;\n";
  // The base argument must be a literal under the Breen rules; the reason
  // itself is carried in the field.
  Out << "  public __CsxHaltException(int reason) : base(\"csx halt\") { "
         "Reason = reason; }\n}\n\n";
  emitRuntime();

  // A Breen script class may carry only instance, readonly, const or static
  // readonly fields, so all mutable state lives on one instance held by a
  // static readonly field.
  Out << "public sealed class __State\n{\n";
  Out << "  public byte[] Mem = new byte["
      << (Opts.MemoryBytes + Opts.HeapBytes + Opts.StackBytes + 16) << "];\n";
  Out << "  public int Sp = " << (Opts.MemoryBytes + Opts.HeapBytes) << ";\n";
  Out << "  public int HeapTop = " << Opts.MemoryBytes << ";\n";
  Out << "  public int HeapEnd = "
      << (Opts.MemoryBytes + Opts.HeapBytes) << ";\n";
  Out << "  public bool Inited;\n";
  emitGlobals();
  Out << "}\n\n";

  Out << "public static class __Program\n{\n";
  Out << "  public static readonly __State __S = new __State();\n";
  Out << "  public const int __StackEnd = "
      << (Opts.MemoryBytes + Opts.HeapBytes + Opts.StackBytes) << ";\n\n";
  emitDataInit();

  for (Function &F : M)
    if (!F.isDeclaration())
      emitFunction(F);

  emitEntryWrappers();
  Out << "}\n";

  if (Opts.EmitComponent)
    emitComponent();

  return false;
}
