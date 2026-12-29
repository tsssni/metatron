#pragma once
#include <llvm/IR/Function.h>
#include <llvm/IR/PassManager.h>

namespace mttr {

struct Alloca_Pass final : llvm::PassInfoMixin<Alloca_Pass> {
    auto run(llvm::Function& fn, llvm::FunctionAnalysisManager& fam) -> llvm::PreservedAnalyses;
};

}
