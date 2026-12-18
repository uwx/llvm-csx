; A float-array global whose pointers are only constant element indices leaves
; `__mem` and becomes a real `float[]`.
;
; RUN: llvm-csx %s -o %t.csx
; RUN: FileCheck --check-prefix=SRC %s < %t.csx
; RUN: csx-harness run %t.csx --entry main | FileCheck --check-prefix=OUT %s

target datalayout = "e-m:e-p:32:32-i64:64-i128:128-f32:32-f64:64-n32:64-S128"

@g = internal global [4 x float] [float 1.0, float 2.0, float 3.0, float 4.0], align 4

define i32 @main() {
entry:
  %p0 = getelementptr [4 x float], ptr @g, i32 0, i32 0
  %v0 = load float, ptr %p0, align 4
  %p1 = getelementptr [4 x float], ptr @g, i32 0, i32 1
  %v1 = load float, ptr %p1, align 4
  %p2 = getelementptr [4 x float], ptr @g, i32 0, i32 2
  %v2 = load float, ptr %p2, align 4
  %p3 = getelementptr [4 x float], ptr @g, i32 0, i32 3
  %v3 = load float, ptr %p3, align 4
  %s01 = fadd float %v0, %v1
  %s012 = fadd float %s01, %v2
  %s = fadd float %s012, %v3
  %r = fptosi float %s to i32
  ret i32 %r
}

; SRC: public float[] __g_g = new float[4]
; OUT: ret main = 10
