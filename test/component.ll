; The s&box surface: an exported global becomes a [Property], and the lifecycle
; overrides wrap the matching functions. The harness runs the component
; offline against the Sandbox stubs.
;
; RUN: llvm-csx %s -o %t.csx -csx-component-name=TestComponent
; RUN: FileCheck --check-prefix=SRC %s < %t.csx
; RUN: csx-harness component %t.csx --type TestComponent --event OnUpdate --set Speed=2.5 | FileCheck --check-prefix=OUT %s

target datalayout = "e-m:e-p:32:32-i64:64-i128:128-f32:32-f64:64-n32:64-S128"

@csx_export_speed = global float 0.0, align 4
@counter = global i32 0, align 4

define void @main() {
entry:
  store i32 1, ptr @counter, align 4
  ret void
}

define void @csx_event_update() {
entry:
  %v = load float, ptr @csx_export_speed, align 4
  %n = fadd float %v, 1.0
  store float %n, ptr @csx_export_speed, align 4
  ret void
}

; SRC: public sealed class TestComponent : Component
; SRC: [Property] public float Speed
; SRC: protected override void OnStart()
; SRC: protected override void OnUpdate()
; OUT: component TestComponent.OnUpdate
; OUT: export Speed = 3.5
