; The Breen script compiler reports Int128 as an unavailable type, even
; though it is allowlisted in the engine's access rules, so i128 is rejected
; by name instead of emitting code the target cannot load.
;
; RUN: not llvm-csx %s -o %t.csx 2>&1 | FileCheck %s

target datalayout = "e-m:e-p:32:32-i64:64-i128:128-f32:32-f64:64-n32:64-S128"

define i128 @f(i128 %a) {
entry:
  %b = add i128 %a, 1
  ret i128 %b
}

; CHECK: llvm-csx: error: i128 is not supported by the s&box script runtime: f
