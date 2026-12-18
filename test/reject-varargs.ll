; A variadic LLVM function needs a va_list ABI, and C# has none. Calls to a
; variadic declaration are rejected too, by name.
;
; RUN: not llvm-csx %s -o %t.csx 2>&1 | FileCheck %s

target datalayout = "e-m:e-p:32:32-i64:64-i128:128-f32:32-f64:64-n32:64-S128"

define i32 @f(i32 %n, ...) {
entry:
  %ap = alloca ptr, align 4
  call void @llvm.va_start.p0(ptr %ap)
  %v = va_arg ptr %ap, i32
  call void @llvm.va_end.p0(ptr %ap)
  ret i32 %v
}

declare void @llvm.va_start.p0(ptr)
declare void @llvm.va_end.p0(ptr)

; CHECK: llvm-csx: error: variadic function is not supported: f
