#include <metatron/compiler/shader.hpp>

namespace mttr {

auto Shader_Pass::run(llvm::Function&, llvm::FunctionAnalysisManager&) -> llvm::PreservedAnalyses {
    return llvm::PreservedAnalyses::all();
}

}
