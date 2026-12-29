#pragma once
#include <llvm/ADT/SmallString.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/ADT/StringRef.h>
#include <llvm/ADT/Twine.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/Instruction.h>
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

struct Dumper final {
    llvm::SmallString<128> dir{};

    auto static instance() -> Dumper&;
    auto init(llvm::StringRef path) -> void;
    auto write(llvm::StringRef key, llvm::StringRef ext, llvm::StringRef data) const -> void;
    auto write(llvm::StringRef key, llvm::StringRef ext, llvm::Module const& mod) const -> void;
};

[[noreturn]] auto fatal(llvm::Instruction const* inst, llvm::Twine msg, llvm::StringRef hint = {}) -> void;
auto compile(int argc, char* argv[]) -> int;
auto link(int argc, char* argv[]) -> int;
auto emit(llvm::Module& mod, llvm::Function& entry, Kind kind) -> llvm::SmallVector<char, 0>;

}
