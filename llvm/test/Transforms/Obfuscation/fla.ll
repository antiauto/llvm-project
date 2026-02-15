; RUN: opt -passes=fla -S < %s | FileCheck %s

; CHECK-LABEL: define i32 @test_fla
; Check for the dispatcher switch
; CHECK: dispatcher:
; CHECK: %state = load i32, i32* %switchVar
; CHECK: switch i32 %state
; Check for the dispatch end loop-back
; CHECK: dispatchEnd:
; CHECK: br label %dispatcher
; Check that the default case exists
; CHECK: defaultCase:
define i32 @test_fla(i32 %n) {
entry:
  %cmp = icmp sgt i32 %n, 0
  br i1 %cmp, label %if.then, label %if.else

if.then:
  %mul = mul i32 %n, 2
  br label %if.end

if.else:
  %add = add i32 %n, 1
  br label %if.end

if.end:
  %result = phi i32 [ %mul, %if.then ], [ %add, %if.else ]
  ret i32 %result
}

; CHECK-LABEL: define i32 @test_fla_loop
; Loops should also be flattened
; CHECK: dispatcher:
; CHECK: switch i32 %state
; CHECK: dispatchEnd:
define i32 @test_fla_loop(i32 %n) {
entry:
  br label %loop

loop:
  %i = phi i32 [ 0, %entry ], [ %inc, %loop ]
  %sum = phi i32 [ 0, %entry ], [ %add, %loop ]
  %add = add i32 %sum, %i
  %inc = add i32 %i, 1
  %cmp = icmp slt i32 %inc, %n
  br i1 %cmp, label %loop, label %exit

exit:
  ret i32 %sum
}

; Single-block functions should be left unchanged
; CHECK-LABEL: define i32 @test_single_block
; CHECK-NOT: dispatcher
; CHECK: ret i32
define i32 @test_single_block(i32 %n) {
entry:
  %result = mul i32 %n, 2
  ret i32 %result
}
