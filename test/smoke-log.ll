; Manual in-editor smoke: OnUpdate logs once per frame.
; RUN: llvm-csx %s -o %t.csx
; RUN: csx-harness run %t.csx --entry main | FileCheck --check-prefix=OUT %s

target datalayout = "e-m:e-p:32:32-i64:64-i128:128-f32:32-f64:64-n32:64-S128"

@msg = internal global [5 x i8] c"tick\00", align 1

declare i32 @puts(ptr)

define void @csx_event_update() {
entry:
  %r = call i32 @puts(ptr @msg)
  ret void
}

define i32 @main() {
entry:
  call void @csx_event_update()
  ret i32 0
}

; OUT: LOG: tick
; OUT: ret main = 0
