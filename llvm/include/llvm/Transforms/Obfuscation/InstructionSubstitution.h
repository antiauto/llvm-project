//===- InstructionSubstitution.h - Instruction Substitution Obfuscation ---===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This pass replaces simple arithmetic and logic operations with equivalent
// but more complex expressions to obfuscate the code.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_TRANSFORMS_OBFUSCATION_INSTRUCTIONSUBSTITUTION_H
#define LLVM_TRANSFORMS_OBFUSCATION_INSTRUCTIONSUBSTITUTION_H

#include "llvm/IR/PassManager.h"

namespace llvm {

class InstructionSubstitutionPass
    : public PassInfoMixin<InstructionSubstitutionPass> {
public:
  PreservedAnalyses run(Function &F, FunctionAnalysisManager &AM);
};

} // namespace llvm

#endif // LLVM_TRANSFORMS_OBFUSCATION_INSTRUCTIONSUBSTITUTION_H
