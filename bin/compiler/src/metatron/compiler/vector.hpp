#pragma once
#include <llvm/IR/PassManager.h>

namespace mttr {

struct Legalize_Vector_Pass final : llvm::PassInfoMixin<Legalize_Vector_Pass> {
    auto run(llvm::Function& fn, llvm::FunctionAnalysisManager& fam) -> llvm::PreservedAnalyses;
};

}
