; `puts` is the one C output function mapped: its NUL-terminated string is read
; out of `__mem` and handed to the host log. The printf family is not mapped.
;
; RUN: llvm-csx %s -o %t.csx
; RUN: csx-harness run %t.csx --entry main | FileCheck --check-prefix=OUT %s

target datalayout = "e-m:e-p:32:32-i64:64-i128:128-f32:32-f64:64-n32:64-S128"

@msg = internal global [3 x i8] c"hi\00", align 1

declare i32 @puts(ptr)

define i32 @main() {
entry:
  %r = call i32 @puts(ptr @msg)
  ret i32 %r
}

; OUT: LOG: hi
; OUT: ret main = 0
