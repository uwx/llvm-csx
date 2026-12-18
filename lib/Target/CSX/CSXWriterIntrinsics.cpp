//===-- CSXWriterIntrinsics.cpp - Intrinsic expansion ---------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "CSXWriter.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/Intrinsics.h"

using namespace llvm;

void CSXWriter::emitIntrinsic(CallInst &I, Function *Callee) {
  Intrinsic::ID ID = Callee->getIntrinsicID();
  auto arg = [&](unsigned N) { return valueName(I.getArgOperand(N)); };
  auto assign = [&](const std::string &E) {
    line(valueName(&I) + " = " + E + ";");
  };
  Type *RT = I.getType();
  bool IsFloat = RT->isFloatTy();
  std::string M = IsFloat ? "MathF." : "Math.";

  switch (ID) {
  case Intrinsic::memcpy:
  case Intrinsic::memcpy_inline:
    line("__Rt.__MemCpy(" + arg(0) + ", " + arg(1) + ", " + arg(2) + ");");
    return;
  case Intrinsic::memmove:
    line("__Rt.__MemMove(" + arg(0) + ", " + arg(1) + ", " + arg(2) + ");");
    return;
  case Intrinsic::memset:
  case Intrinsic::memset_inline:
    line("__Rt.__MemSet(" + arg(0) + ", " + arg(1) + ", " + arg(2) + ");");
    return;

  case Intrinsic::fabs: assign(M + "Abs(" + arg(0) + ")"); return;
  case Intrinsic::sqrt: assign(M + "Sqrt(" + arg(0) + ")"); return;
  case Intrinsic::floor: assign(M + "Floor(" + arg(0) + ")"); return;
  case Intrinsic::ceil: assign(M + "Ceiling(" + arg(0) + ")"); return;
  case Intrinsic::trunc: assign(M + "Truncate(" + arg(0) + ")"); return;
  case Intrinsic::rint:
  case Intrinsic::nearbyint:
    assign(M + "Round(" + arg(0) + ")");
    return;
  case Intrinsic::round:
    assign(M + "Round(" + arg(0) + ", MidpointRounding.AwayFromZero)");
    return;
  case Intrinsic::sin: assign(M + "Sin(" + arg(0) + ")"); return;
  case Intrinsic::cos: assign(M + "Cos(" + arg(0) + ")"); return;
  case Intrinsic::tan: assign(M + "Tan(" + arg(0) + ")"); return;
  case Intrinsic::asin: assign(M + "Asin(" + arg(0) + ")"); return;
  case Intrinsic::acos: assign(M + "Acos(" + arg(0) + ")"); return;
  case Intrinsic::atan: assign(M + "Atan(" + arg(0) + ")"); return;
  case Intrinsic::atan2:
    assign(M + "Atan2(" + arg(0) + ", " + arg(1) + ")");
    return;
  case Intrinsic::exp: assign(M + "Exp(" + arg(0) + ")"); return;
  case Intrinsic::exp2:
    assign(M + "Pow(2" + std::string(IsFloat ? "f" : "") + ", " + arg(0) + ")");
    return;
  case Intrinsic::log: assign(M + "Log(" + arg(0) + ")"); return;
  case Intrinsic::log2: assign(M + "Log2(" + arg(0) + ")"); return;
  case Intrinsic::log10: assign(M + "Log10(" + arg(0) + ")"); return;
  case Intrinsic::pow:
    assign(M + "Pow(" + arg(0) + ", " + arg(1) + ")");
    return;
  case Intrinsic::fma:
    assign(M + "FusedMultiplyAdd(" + arg(0) + ", " + arg(1) + ", " +
           arg(2) + ")");
    return;
  case Intrinsic::copysign:
    assign(M + "CopySign(" + arg(0) + ", " + arg(1) + ")");
    return;

  case Intrinsic::minnum: {
    std::string FT = IsFloat ? "float" : "double";
    std::string MM = IsFloat ? "MathF" : "Math";
    assign("(" + FT + ".IsNaN(" + arg(0) + ") ? " + arg(1) + " : " + FT +
           ".IsNaN(" + arg(1) + ") ? " + arg(0) + " : " + MM + ".Min(" +
           arg(0) + ", " + arg(1) + "))");
    return;
  }
  case Intrinsic::maxnum: {
    std::string FT = IsFloat ? "float" : "double";
    std::string MM = IsFloat ? "MathF" : "Math";
    assign("(" + FT + ".IsNaN(" + arg(0) + ") ? " + arg(1) + " : " + FT +
           ".IsNaN(" + arg(1) + ") ? " + arg(0) + " : " + MM + ".Max(" +
           arg(0) + ", " + arg(1) + "))");
    return;
  }
  case Intrinsic::minimum:
    assign(M + "Min(" + arg(0) + ", " + arg(1) + ")");
    return;
  case Intrinsic::maximum:
    assign(M + "Max(" + arg(0) + ", " + arg(1) + ")");
    return;

  case Intrinsic::smax: assign(arg(0) + " > " + arg(1) + " ? " + arg(0) + " : " + arg(1)); return;
  case Intrinsic::smin: assign(arg(0) + " < " + arg(1) + " ? " + arg(0) + " : " + arg(1)); return;
  case Intrinsic::umax:
    assign("((uint)" + arg(0) + " > (uint)" + arg(1) + " ? " + arg(0) + " : " + arg(1) + ")");
    return;
  case Intrinsic::umin:
    assign("((uint)" + arg(0) + " < (uint)" + arg(1) + " ? " + arg(0) + " : " + arg(1) + ")");
    return;
  case Intrinsic::abs: {
    unsigned Bits = I.getArgOperand(0)->getType()->getIntegerBitWidth();
    std::string E = "(" + arg(0) + " < 0 ? -" + arg(0) + " : " + arg(0) + ")";
    if (Bits == 8)
      E = "(" + E + " & 0xFF)";
    else if (Bits == 16)
      E = "(" + E + " & 0xFFFF)";
    assign(E);
    return;
  }

  case Intrinsic::ctlz:
  case Intrinsic::cttz: {
    unsigned Bits = I.getArgOperand(0)->getType()->getIntegerBitWidth();
    bool IsZeroPoison = cast<ConstantInt>(I.getArgOperand(1))->isOne();
    std::string V = arg(0);
    bool IsCtlz = ID == Intrinsic::ctlz;
    if (Bits == 128) {
      assign(std::string("__Rt.__") + (IsCtlz ? "Ctlz128" : "Cttz128") +
             "(" + V + ", " + (IsZeroPoison ? "true" : "false") + ")");
      return;
    }
    if (Bits == 64) {
      std::string U = "(ulong)(" + V + ")";
      assign(std::string("BitOperations.") +
             (IsCtlz ? "LeadingZeroCount" : "TrailingZeroCount") + "(" + U + ")");
      return;
    }
    std::string U = "(uint)(" + V + ")";
    std::string E = std::string("BitOperations.") +
                    (IsCtlz ? "LeadingZeroCount" : "TrailingZeroCount") + "(" +
                    U + ")";
    if (IsCtlz)
      E = "(" + E + " - " + std::to_string(32 - Bits) + ")";
    else
      E = "(" + V + " == 0 ? " + std::to_string(Bits) + " : " + E + ")";
    assign(E);
    return;
  }
  case Intrinsic::ctpop: {
    unsigned Bits = I.getArgOperand(0)->getType()->getIntegerBitWidth();
    if (Bits == 128)
      assign("__Rt.__CtPop128(" + arg(0) + ")");
    else if (Bits == 64)
      assign("BitOperations.PopCount((ulong)(" + arg(0) + "))");
    else
      assign("BitOperations.PopCount((uint)(" + arg(0) + "))");
    return;
  }
  case Intrinsic::bswap: {
    unsigned Bits = I.getArgOperand(0)->getType()->getIntegerBitWidth();
    if (Bits == 8) {
      assign(arg(0));
    } else if (Bits == 16) {
      assign("((int)(ushort)BinaryPrimitives.ReverseEndianness((ushort)(" +
             arg(0) + ")))");
    } else if (Bits == 32) {
      assign("unchecked((int)BinaryPrimitives.ReverseEndianness((uint)(" +
             arg(0) + ")))");
    } else if (Bits == 64) {
      assign("unchecked((long)BinaryPrimitives.ReverseEndianness((ulong)(" +
             arg(0) + ")))");
    } else {
      assign("__Rt.__BSwap128(" + arg(0) + ")");
    }
    return;
  }
  case Intrinsic::fshl:
    assign("__Rt.__FShl(" + arg(0) + ", " + arg(1) + ", " + arg(2) + ")");
    return;
  case Intrinsic::fshr:
    assign("__Rt.__FShr(" + arg(0) + ", " + arg(1) + ", " + arg(2) + ")");
    return;

  case Intrinsic::fptosi_sat:
  case Intrinsic::fptoui_sat: {
    bool IsSigned = ID == Intrinsic::fptosi_sat;
    unsigned Bits = RT->getIntegerBitWidth();
    std::string Fn = std::string(IsSigned ? "__Rt.__FpToSi" : "__Rt.__FpToUi") +
                     (Bits <= 32 ? "32" : Bits <= 64 ? "64" : "128");
    std::string E = Fn + "(" + arg(0) + ")";
    if (Bits == 1)
      E = "((" + E + " & 1) != 0)";
    else if (Bits == 8)
      E = "(" + E + " & 0xFF)";
    else if (Bits == 16)
      E = "(" + E + " & 0xFFFF)";
    assign(E);
    return;
  }

  case Intrinsic::expect:
    assign(arg(0));
    return;
  case Intrinsic::assume:
  case Intrinsic::lifetime_start:
  case Intrinsic::lifetime_end:
  case Intrinsic::invariant_start:
  case Intrinsic::invariant_end:
  case Intrinsic::dbg_declare:
  case Intrinsic::dbg_value:
  case Intrinsic::dbg_assign:
  case Intrinsic::prefetch:
    return;
  case Intrinsic::trap:
  case Intrinsic::debugtrap:
    line("throw new InvalidOperationException(\"trap\");");
    return;
  case Intrinsic::stacksave:
    assign("__S.Sp");
    return;
  case Intrinsic::stackrestore:
    line("__S.Sp = " + arg(0) + ";");
    return;

  default:
    error(Twine("unknown intrinsic: ") + Callee->getName());
  }
}
