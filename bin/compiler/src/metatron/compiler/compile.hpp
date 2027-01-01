#pragma once
#include <llvm/ADT/SmallString.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/ADT/StringRef.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/Module.h>
#include <cstdint>
#include <span>

namespace mttr {

auto inline constexpr addrspace_callable = 6u;

enum struct Kind : std::uint8_t {
    kernel,
    raygen,
    anyhit,
    intersection,
    visible,
    device,
    builtin,
};

struct Dumper final {
    llvm::SmallString<128> dir{};

    auto static instance() -> Dumper&;
    auto init(llvm::StringRef path) -> void;
    auto manifest(std::span<llvm::StringRef const> keys) const -> void;
    auto write(llvm::StringRef key, llvm::StringRef ext, llvm::StringRef data) const -> void;
    auto write(llvm::StringRef key, llvm::StringRef ext, llvm::Module const& mod) const -> void;
};

auto compile(int argc, char* argv[]) -> int;
auto link(int argc, char* argv[]) -> int;
auto emit(llvm::Module& mod, llvm::Function& entry, Kind kind) -> llvm::SmallVector<char, 0>;

}
