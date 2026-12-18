; IR exception handling has no C#/CSX equivalent: a funclet personality and
; typed catch need a runtime model the script sandbox does not expose.
;
; RUN: not llvm-csx %s -o %t.csx 2>&1 | FileCheck %s

target datalayout = "e-m:e-p:32:32-i64:64-i128:128-f32:32-f64:64-n32:64-S128"

define void @f() {
entry:
  invoke void @g() to label %ok unwind label %lp
ok:
  ret void
lp:
  %e = landingpad { ptr, i32 } cleanup
  resume { ptr, i32 } %e
}

declare void @g()

; CHECK: llvm-csx: error: exception handling is not supported: f
