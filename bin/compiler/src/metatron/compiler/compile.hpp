#pragma once
#include <llvm/ADT/SmallVector.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/Module.h>
#include <cstdint>

namespace mttr {

enum struct Kind : std::uint8_t {
    kernel,
    raygen,
    anyhit,
    intersection,
    visible,
    builtin,
};

auto compile(int argc, char* argv[]) -> int;
auto link(int argc, char* argv[]) -> int;
auto emit(llvm::Module& mod, llvm::Function& entry, Kind kind) -> llvm::SmallVector<char, 0>;

}
