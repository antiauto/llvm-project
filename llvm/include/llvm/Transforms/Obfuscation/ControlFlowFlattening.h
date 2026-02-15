//===- ControlFlowFlattening.h - Control Flow Flattening Obfuscation -----===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This pass replaces structured control flow with a switch-based dispatcher
// to flatten the control flow graph.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_TRANSFORMS_OBFUSCATION_CONTROLFLOWFLATTENING_H
#define LLVM_TRANSFORMS_OBFUSCATION_CONTROLFLOWFLATTENING_H

#include "llvm/IR/PassManager.h"

namespace llvm {

class ControlFlowFlatteningPass
    : public PassInfoMixin<ControlFlowFlatteningPass> {
public:
  PreservedAnalyses run(Function &F, FunctionAnalysisManager &AM);
};

} // namespace llvm

#endif // LLVM_TRANSFORMS_OBFUSCATION_CONTROLFLOWFLATTENING_H
