; The libc surface the writer maps: the heap, the memory helpers, and C math.
;
; RUN: llvm-csx %s -o %t.csx -csx-heap-bytes=4096
; RUN: csx-harness run %t.csx --entry main | FileCheck --check-prefix=OUT %s

target datalayout = "e-m:e-p:32:32-i64:64-i128:128-f32:32-f64:64-n32:64-S128"

declare ptr @malloc(i32)
declare void @memset(ptr, i32, i32)
declare void @memcpy(ptr, ptr, i32)
declare double @sqrt(double)

define i32 @main() {
entry:
  %p = call ptr @malloc(i32 16)
  call void @memset(ptr %p, i32 0, i32 16)
  %q = call ptr @malloc(i32 16)
  call void @memcpy(ptr %q, ptr %p, i32 16)
  %s = call double @sqrt(double 9.0)
  %si = fptosi double %s to i32
  %v = load i32, ptr %q, align 4
  %r = add i32 %si, %v
  ret i32 %r
}

; OUT: ret main = 3
