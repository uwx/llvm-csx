//===-- CSXWriterInstructions.cpp - Instruction selection -----------------===//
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

void CSXWriter::emitPhiCopies(BasicBlock *Pred, BasicBlock *Succ) {
  if (Succ->phis().empty())
    return;
  std::vector<std::pair<std::string, std::string>> Copies;
  for (PHINode &Phi : Succ->phis()) {
    Value *In = Phi.getIncomingValueForBlock(Pred);
    std::string T = declareLocal(Phi.getType());
    line(T + " = " + valueName(In) + ";");
    Copies.push_back({valueName(&Phi), T});
  }
  for (auto &C : Copies)
    line(C.first + " = " + C.second + ";");
}

void CSXWriter::visitReturnInst(ReturnInst &I) {
  if (CurFrameSize || CurHasDynamicAlloca)
    line("__S.Sp = __base;");
  if (Value *RV = I.getReturnValue())
    line("return " + valueName(RV) + ";");
  else
    line("return;");
}

void CSXWriter::visitBranchInst(BranchInst &I) {
  BasicBlock *BB = I.getParent();
  if (I.isUnconditional()) {
    BasicBlock *Succ = I.getSuccessor(0);
    emitPhiCopies(BB, Succ);
    line("goto __bb" + std::to_string(BlockIndices[Succ]) + ";");
    return;
  }

  std::string Cond = valueName(I.getCondition());
  BasicBlock *T = I.getSuccessor(0);
  BasicBlock *F = I.getSuccessor(1);
  line("if (" + Cond + ") {");
  emitPhiCopies(BB, T);
  line("goto __bb" + std::to_string(BlockIndices[T]) + ";");
  line("} else {");
  emitPhiCopies(BB, F);
  line("goto __bb" + std::to_string(BlockIndices[F]) + ";");
  line("}");
}

void CSXWriter::visitSwitchInst(SwitchInst &I) {
  llvm_unreachable("switch survived LowerSwitch");
}

void CSXWriter::visitIndirectBrInst(IndirectBrInst &I) {
  error(Twine("indirectbr is not supported: ") + CurFn->getName());
}

void CSXWriter::visitInvokeInst(InvokeInst &I) {
  error(Twine("exception handling is not supported: ") + CurFn->getName());
}

void CSXWriter::visitResumeInst(ResumeInst &I) {
  error(Twine("exception handling is not supported: ") + CurFn->getName());
}

void CSXWriter::visitLandingPadInst(LandingPadInst &I) {
  error(Twine("exception handling is not supported: ") + CurFn->getName());
}

void CSXWriter::visitUnreachableInst(UnreachableInst &I) {
  line("throw new InvalidOperationException(\"unreachable\");");
}

void CSXWriter::visitBinaryOperator(BinaryOperator &I) {
  unsigned Bits = I.getType()->isIntegerTy()
                      ? I.getType()->getIntegerBitWidth()
                      : 0;
  std::string L = valueName(&I);
  std::string A = valueName(I.getOperand(0));
  std::string B = valueName(I.getOperand(1));

  auto mask = [Bits](const std::string &E) -> std::string {
    if (Bits == 8)
      return "(" + E + " & 0xFF)";
    if (Bits == 16)
      return "(" + E + " & 0xFFFF)";
    return E;
  };
  auto asInt = [](const std::string &E) {
    return "((" + E + ") ? 1 : 0)";
  };

  switch (I.getOpcode()) {
  case Instruction::Add:
  case Instruction::Sub:
  case Instruction::Mul:
  case Instruction::And:
  case Instruction::Or:
  case Instruction::Xor: {
    const char *Op = I.getOpcode() == Instruction::Add   ? "+"
                     : I.getOpcode() == Instruction::Sub ? "-"
                     : I.getOpcode() == Instruction::Mul ? "*"
                     : I.getOpcode() == Instruction::And ? "&"
                     : I.getOpcode() == Instruction::Or  ? "|"
                                                        : "^";
    if (Bits == 1) {
      line(L + " = ((" + asInt(A) + " " + Op + " " + asInt(B) + ") & 1) != 0;");
    } else {
      line(L + " = " + mask("(" + A + " " + Op + " " + B + ")") + ";");
    }
    return;
  }
  case Instruction::Shl: {
    if (Bits == 1)
      line(L + " = (((" + asInt(A) + " << " + asInt(B) + ") & 1) != 0);");
    else
      line(L + " = " + mask("(" + A + " << " + B + ")") + ";");
    return;
  }
  case Instruction::LShr: {
    std::string UA = unsignedOperand(I.getOperand(0), Bits);
    if (Bits == 1) {
      line(L + " = (((" + asInt(UA) + " >> " + asInt(B) + ") & 1) != 0);");
    } else if (Bits == 32) {
      line(L + " = unchecked((int)(" + UA + " >> " + B + "));");
    } else if (Bits == 64) {
      line(L + " = unchecked((long)(" + UA + " >> " + B + "));");
    } else if (Bits == 128) {
      line(L + " = unchecked((Int128)(" + UA + " >> " + B + "));");
    } else {
      line(L + " = " + mask("((int)(" + UA + " >> " + B + "))") + ";");
    }
    return;
  }
  case Instruction::AShr: {
    std::string SA = signedOperand(I.getOperand(0), Bits);
    if (Bits == 1)
      line(L + " = " + A + ";");
    else
      line(L + " = " + mask("(" + SA + " >> " + B + ")") + ";");
    return;
  }
  case Instruction::UDiv:
  case Instruction::URem: {
    std::string UA = unsignedOperand(I.getOperand(0), Bits);
    std::string UB = unsignedOperand(I.getOperand(1), Bits);
    const char *Op = I.getOpcode() == Instruction::UDiv ? "/" : "%";
    if (Bits == 1) {
      line(L + " = ((" + asInt(UA) + " " + Op + " " + asInt(UB) + ") & 1) != 0;");
    } else if (Bits == 32) {
      line(L + " = unchecked((int)(" + UA + " " + Op + " " + UB + "));");
    } else if (Bits == 64) {
      line(L + " = unchecked((long)(" + UA + " " + Op + " " + UB + "));");
    } else if (Bits == 128) {
      line(L + " = unchecked((Int128)(" + UA + " " + Op + " " + UB + "));");
    } else {
      line(L + " = " + mask("((int)(" + UA + " " + Op + " " + UB + "))") + ";");
    }
    return;
  }
  case Instruction::SDiv:
  case Instruction::SRem: {
    std::string SA = signedOperand(I.getOperand(0), Bits);
    std::string SB = signedOperand(I.getOperand(1), Bits);
    const char *Op = I.getOpcode() == Instruction::SDiv ? "/" : "%";
    if (Bits == 1) {
      line(L + " = ((" + asInt(SA) + " " + Op + " " + asInt(SB) + ") & 1) != 0;");
    } else {
      line(L + " = " + mask("(" + SA + " " + Op + " " + SB + ")") + ";");
    }
    return;
  }
  case Instruction::FAdd:
  case Instruction::FSub:
  case Instruction::FMul:
  case Instruction::FDiv:
  case Instruction::FRem: {
    const char *Op = I.getOpcode() == Instruction::FAdd   ? "+"
                     : I.getOpcode() == Instruction::FSub ? "-"
                     : I.getOpcode() == Instruction::FMul ? "*"
                     : I.getOpcode() == Instruction::FDiv ? "/"
                                                          : "%";
    line(L + " = " + A + " " + Op + " " + B + ";");
    return;
  }
  default:
    error(Twine("unsupported binary operator: ") + I.getOpcodeName() + " in " +
          CurFn->getName());
  }
}

void CSXWriter::visitUnaryOperator(UnaryOperator &I) {
  std::string L = valueName(&I);
  std::string A = valueName(I.getOperand(0));
  if (I.getOpcode() == Instruction::FNeg) {
    line(L + " = -" + A + ";");
    return;
  }
  error(Twine("unsupported unary operator: ") + I.getOpcodeName() + " in " +
        CurFn->getName());
}

void CSXWriter::visitICmpInst(ICmpInst &I) {
  ICmpInst::Predicate P = I.getPredicate();
  Type *OpTy = I.getOperand(0)->getType();
  unsigned Bits = OpTy->isIntegerTy() ? OpTy->getIntegerBitWidth() : 32;
  std::string A, B;
  if (P == ICmpInst::ICMP_EQ || P == ICmpInst::ICMP_NE) {
    A = valueName(I.getOperand(0));
    B = valueName(I.getOperand(1));
  } else if (ICmpInst::isSigned(P)) {
    A = signedOperand(I.getOperand(0), Bits);
    B = signedOperand(I.getOperand(1), Bits);
  } else {
    A = unsignedOperand(I.getOperand(0), Bits);
    B = unsignedOperand(I.getOperand(1), Bits);
  }
  const char *Op = P == ICmpInst::ICMP_EQ    ? "=="
                   : P == ICmpInst::ICMP_NE  ? "!="
                   : P == ICmpInst::ICMP_ULT || P == ICmpInst::ICMP_SLT ? "<"
                   : P == ICmpInst::ICMP_ULE || P == ICmpInst::ICMP_SLE ? "<="
                   : P == ICmpInst::ICMP_UGT || P == ICmpInst::ICMP_SGT ? ">"
                                                                       : ">=";
  line(valueName(&I) + " = " + A + " " + Op + " " + B + ";");
}

void CSXWriter::visitFCmpInst(FCmpInst &I) {
  std::string A = valueName(I.getOperand(0));
  std::string B = valueName(I.getOperand(1));
  bool IsFloat = I.getOperand(0)->getType()->isFloatTy();
  auto nan = [&](const std::string &X) {
    return std::string(IsFloat ? "float.IsNaN(" : "double.IsNaN(") + X + ")";
  };
  std::string E;
  switch (I.getPredicate()) {
  case CmpInst::FCMP_FALSE: E = "false"; break;
  case CmpInst::FCMP_TRUE: E = "true"; break;
  case CmpInst::FCMP_OEQ: E = A + " == " + B; break;
  case CmpInst::FCMP_ONE:
    E = "!" + nan(A) + " && !" + nan(B) + " && " + A + " != " + B;
    break;
  case CmpInst::FCMP_OLT: E = A + " < " + B; break;
  case CmpInst::FCMP_OLE: E = A + " <= " + B; break;
  case CmpInst::FCMP_OGT: E = A + " > " + B; break;
  case CmpInst::FCMP_OGE: E = A + " >= " + B; break;
  case CmpInst::FCMP_ORD: E = "!" + nan(A) + " && !" + nan(B); break;
  case CmpInst::FCMP_UEQ: E = "!(" + A + " < " + B + ") && !(" + A + " > " + B + ")"; break;
  case CmpInst::FCMP_UNE: E = A + " != " + B; break;
  case CmpInst::FCMP_ULT: E = "!(" + A + " >= " + B + ")"; break;
  case CmpInst::FCMP_ULE: E = "!(" + A + " > " + B + ")"; break;
  case CmpInst::FCMP_UGT: E = "!(" + A + " <= " + B + ")"; break;
  case CmpInst::FCMP_UGE: E = "!(" + A + " < " + B + ")"; break;
  case CmpInst::FCMP_UNO: E = nan(A) + " || " + nan(B); break;
  default: llvm_unreachable("bad fcmp predicate");
  }
  line(valueName(&I) + " = " + E + ";");
}

void CSXWriter::visitSelectInst(SelectInst &I) {
  line(valueName(&I) + " = " + valueName(I.getCondition()) + " ? " +
       valueName(I.getTrueValue()) + " : " + valueName(I.getFalseValue()) +
       ";");
}

void CSXWriter::visitCastInst(CastInst &I) {
  Type *SrcTy = I.getSrcTy();
  Type *DstTy = I.getDestTy();
  std::string E = valueName(I.getOperand(0));
  std::string L = valueName(&I);
  unsigned SrcBits = SrcTy->isIntegerTy() ? SrcTy->getIntegerBitWidth() : 0;
  unsigned DstBits = DstTy->isIntegerTy() ? DstTy->getIntegerBitWidth() : 0;

  switch (I.getOpcode()) {
  case Instruction::ZExt: {
    if (DstBits == 128)
      E = "(Int128)(" +
          (SrcBits == 1 ? "(" + E + " ? 1 : 0)"
                        : SrcBits <= 32 ? "(uint)(" + E + ")"
                                        : "(ulong)(" + E + ")") +
          ")";
    else if (DstBits == 64)
      E = "(long)(" +
          (SrcBits == 1 ? "(" + E + " ? 1 : 0)" : "(uint)(" + E + ")") + ")";
    else if (SrcBits == 1)
      E = "(" + E + " ? 1 : 0)";
    break;
  }
  case Instruction::SExt: {
    if (SrcBits == 1)
      E = "((" + E + ") ? -1 : 0)";
    else if (SrcBits == 8)
      E = "((sbyte)(" + E + "))";
    else if (SrcBits == 16)
      E = "((short)(" + E + "))";
    else if (SrcBits == 32 && DstBits == 64)
      E = "(long)(" + E + ")";
    else if (DstBits == 128)
      E = "(Int128)(" + E + ")";
    break;
  }
  case Instruction::Trunc: {
    if (SrcBits == 128 && DstBits == 64)
      E = "unchecked((long)(" + E + "))";
    else if ((SrcBits == 64 || SrcBits == 128) && DstBits <= 32)
      E = "unchecked((int)(" + E + "))";
    if (DstBits == 1)
      E = "((" + E + " & 1) != 0)";
    else if (DstBits == 8)
      E = "(" + E + " & 0xFF)";
    else if (DstBits == 16)
      E = "(" + E + " & 0xFFFF)";
    break;
  }
  case Instruction::BitCast: {
    if (SrcTy == DstTy)
      break;
    if ((SrcTy->isPointerTy() || SrcTy->isIntegerTy(32) ||
         SrcTy->isIntegerTy(64)) &&
        (DstTy->isPointerTy() || DstTy->isIntegerTy(32) ||
         DstTy->isIntegerTy(64)))
      break;
    if (SrcTy->isIntegerTy(32) && DstTy->isFloatTy())
      E = "BitConverter.Int32BitsToSingle(" + E + ")";
    else if (SrcTy->isFloatTy() && DstTy->isIntegerTy(32))
      E = "BitConverter.SingleToInt32Bits(" + E + ")";
    else if (SrcTy->isIntegerTy(64) && DstTy->isDoubleTy())
      E = "BitConverter.Int64BitsToDouble(" + E + ")";
    else if (SrcTy->isDoubleTy() && DstTy->isIntegerTy(64))
      E = "BitConverter.DoubleToInt64Bits(" + E + ")";
    else
      error("unsupported bitcast in " + CurFn->getName().str());
    break;
  }
  case Instruction::FPTrunc:
    E = "(float)(" + E + ")";
    break;
  case Instruction::FPExt:
    E = "(double)(" + E + ")";
    break;
  case Instruction::SIToFP: {
    std::string S = signedOperand(I.getOperand(0), SrcBits);
    E = "(" + typeName(DstTy) + ")(" + S + ")";
    break;
  }
  case Instruction::UIToFP: {
    std::string U = unsignedOperand(I.getOperand(0), SrcBits);
    E = "(" + typeName(DstTy) + ")(" + U + ")";
    break;
  }
  case Instruction::FPToSI: {
    std::string Fn = DstBits <= 32   ? "__Rt.__FpToSi32"
                     : DstBits <= 64 ? "__Rt.__FpToSi64"
                                     : "__Rt.__FpToSi128";
    E = Fn + "(" + E + ")";
    if (DstBits == 1)
      E = "((" + E + " & 1) != 0)";
    else if (DstBits == 8)
      E = "(" + E + " & 0xFF)";
    else if (DstBits == 16)
      E = "(" + E + " & 0xFFFF)";
    break;
  }
  case Instruction::FPToUI: {
    std::string Fn = DstBits <= 32   ? "__Rt.__FpToUi32"
                     : DstBits <= 64 ? "__Rt.__FpToUi64"
                                     : "__Rt.__FpToUi128";
    E = Fn + "(" + E + ")";
    if (DstBits == 1)
      E = "((" + E + " & 1) != 0)";
    else if (DstBits == 8)
      E = "(" + E + " & 0xFF)";
    else if (DstBits == 16)
      E = "(" + E + " & 0xFFFF)";
    break;
  }
  case Instruction::PtrToInt: {
    if (DstBits == 64)
      E = "(long)(uint)(" + E + ")";
    else if (DstBits == 128)
      E = "(Int128)(uint)(" + E + ")";
    else if (DstBits < 32) {
      if (DstBits == 1)
        E = "((" + E + " & 1) != 0)";
      else if (DstBits == 8)
        E = "(" + E + " & 0xFF)";
      else if (DstBits == 16)
        E = "(" + E + " & 0xFFFF)";
    }
    break;
  }
  case Instruction::IntToPtr: {
    if (DstBits == 32) {
      if (SrcBits == 64)
        E = "unchecked((int)(" + E + "))";
      else if (SrcBits == 128)
        E = "unchecked((int)(" + E + "))";
    }
    break;
  }
  case Instruction::AddrSpaceCast:
    break;
  default:
    error(Twine("unsupported cast: ") + I.getOpcodeName() + " in " +
          CurFn->getName());
  }
  line(L + " = " + E + ";");
}

void CSXWriter::visitPHINode(PHINode &I) {}

void CSXWriter::visitFreezeInst(FreezeInst &I) {
  line(valueName(&I) + " = " + valueName(I.getOperand(0)) + ";");
}

void CSXWriter::visitInstruction(Instruction &I) {
  error(Twine("unsupported instruction: ") + I.getOpcodeName() + " in " +
        CurFn->getName());
}
