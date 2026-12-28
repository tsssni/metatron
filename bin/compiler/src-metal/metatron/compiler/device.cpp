#include <metatron/compiler/compile.hpp>

namespace mttr {

auto emit(llvm::Module&, llvm::Function&, Kind) -> llvm::SmallVector<char, 0> {
    return {};
}

}
