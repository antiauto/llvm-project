//===- BogusControlFlow.h - Bogus Control Flow Obfuscation ---------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This pass inserts opaque predicates and bogus basic blocks to obfuscate
// the control flow graph of functions.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_TRANSFORMS_OBFUSCATION_BOGUSCONTROLFLOW_H
#define LLVM_TRANSFORMS_OBFUSCATION_BOGUSCONTROLFLOW_H

#include "llvm/IR/PassManager.h"

namespace llvm {

class BogusControlFlowPass : public PassInfoMixin<BogusControlFlowPass> {
public:
  PreservedAnalyses run(Function &F, FunctionAnalysisManager &AM);
};

} // namespace llvm

#endif // LLVM_TRANSFORMS_OBFUSCATION_BOGUSCONTROLFLOW_H
