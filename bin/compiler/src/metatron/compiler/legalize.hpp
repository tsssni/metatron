#pragma once
#include <llvm/IR/Function.h>
#include <llvm/IR/PassManager.h>

namespace mttr {

struct Legalize_Pass final : llvm::PassInfoMixin<Legalize_Pass> {
    auto run(llvm::Function& fn, llvm::FunctionAnalysisManager& fam) -> llvm::PreservedAnalyses;
};

}
