; `byval` means the callee gets a private copy: writes through it must not be
; visible in the caller's array.
;
; RUN: llvm-csx %s -o %t.csx
; RUN: csx-harness run %t.csx --entry main | FileCheck --check-prefix=OUT %s

target datalayout = "e-m:e-p:32:32-i64:64-i128:128-f32:32-f64:64-n32:64-S128"

define i32 @callee(ptr byval([4 x i32]) align 4 %p) {
entry:
  %old = load i32, ptr %p, align 4
  store i32 99, ptr %p, align 4
  ret i32 %old
}

define i32 @main() {
entry:
  %a = alloca [4 x i32], align 16
  %p = getelementptr [4 x i32], ptr %a, i32 0, i32 0
  store i32 7, ptr %p, align 4
  %r = call i32 @callee(ptr byval([4 x i32]) align 4 %a)
  %after = load i32, ptr %p, align 4
  %ten = mul i32 %after, 10
  %sum = add i32 %r, %ten
  ret i32 %sum
}

; OUT: ret main = 77
