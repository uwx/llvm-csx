; The smallest useful module: the writer emits the program shell and the
; component wrapper, and the harness compiles it.
;
; RUN: llvm-csx %s -o - | FileCheck %s
; RUN: llvm-csx %s -o %t.csx
; RUN: csx-harness compile %t.csx
target datalayout = "e-m:e-p:32:32-i64:64-i128:128-f32:32-f64:64-n32:64-S128"
target triple = "wasm32-unknown-unknown"
define void @nothing() {
entry:
  ret void
}
; CHECK: public static class __Csx_Empty_Program
; CHECK: public static void __Entry_nothing()
; CHECK: public sealed class EmptyComponent : Component
