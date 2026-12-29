#pragma once
#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/IR/BasicBlock.h>
#include <llvm/IR/Function.h>
#include <tuple>

namespace mttr::cfg {

struct Plan final {
    llvm::SmallVector<llvm::BasicBlock*, 64> order{};
    llvm::DenseMap<llvm::BasicBlock*, std::tuple<llvm::BasicBlock*, llvm::BasicBlock*>> loops{};
    llvm::DenseMap<llvm::BasicBlock*, llvm::BasicBlock*> selections{};
};

auto plan(llvm::Function& fn) -> Plan;

}
