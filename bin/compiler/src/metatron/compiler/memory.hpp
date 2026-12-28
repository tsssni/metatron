#pragma once
#include <llvm/IR/PassManager.h>

namespace mttr {

struct Expand_Memory_Pass final : llvm::PassInfoMixin<Expand_Memory_Pass> {
    auto run(llvm::Function& fn, llvm::FunctionAnalysisManager& fam) -> llvm::PreservedAnalyses;
};

}
