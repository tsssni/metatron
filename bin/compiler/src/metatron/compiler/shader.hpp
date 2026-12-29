#pragma once
#include <llvm/IR/Function.h>
#include <llvm/IR/PassManager.h>

namespace mttr {

struct Shader_Pass final : llvm::PassInfoMixin<Shader_Pass> {
    auto run(llvm::Function& fn, llvm::FunctionAnalysisManager& fam) -> llvm::PreservedAnalyses;
};

}
