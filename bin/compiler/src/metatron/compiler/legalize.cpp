#include <metatron/compiler/legalize.hpp>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/Analysis/LoopInfo.h>
#include <llvm/Analysis/PostDominators.h>
#include <llvm/IR/Dominators.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Transforms/Utils/BasicBlockUtils.h>
#include <algorithm>

namespace mttr {

namespace {

namespace freeze {

auto apply(llvm::Function& fn) -> void {
    auto list = llvm::SmallVector<llvm::FreezeInst*, 16>{};
    for (auto& cur : llvm::instructions(fn))
        if (auto* inst = llvm::dyn_cast<llvm::FreezeInst>(&cur)) list.push_back(inst);
    for (auto* inst : list) {
        inst->replaceAllUsesWith(inst->getOperand(0));
        inst->eraseFromParent();
    }
}

}

namespace cfg {

auto exit(llvm::Loop* loop, llvm::DominatorTree const& dt) -> bool {
    auto* hdr = loop->getHeader();
    auto* ex = loop->getUniqueExitBlock();
    if (!ex) llvm::report_fatal_error("loop must have a single exit block");
    auto* pe = loop->getParentLoop() ? loop->getParentLoop()->getUniqueExitBlock() : nullptr;
    if (!loop->hasDedicatedExits() || (pe && (ex == pe || dt.dominates(pe, ex)))) {
        auto in_preds = llvm::SmallVector<llvm::BasicBlock*, 8>{};
        for (auto* pred : llvm::predecessors(ex))
            if (loop->contains(pred)) in_preds.push_back(pred);
        llvm::SplitBlockPredecessors(ex, in_preds, ".loop.merge");
        return true;
    }

    auto* la = loop->getLoopLatch();
    if (!la) llvm::report_fatal_error("loop must have a single latch");
    if (auto* br = llvm::dyn_cast<llvm::CondBrInst>(hdr->getTerminator()); br && la != hdr && br->getSuccessor(0) != ex && br->getSuccessor(1) != ex) {
        hdr->splitBasicBlock(br, hdr->getName() + ".body");
        return true;
    }
    return false;
}

auto latch(llvm::Loop* loop, llvm::SmallPtrSetImpl<llvm::BasicBlock*> const& all_exits) -> bool {
    auto* hdr = loop->getHeader();
    auto* ex = loop->getUniqueExitBlock();
    auto* la = loop->getLoopLatch();
    if (la == hdr) return false;

    auto* term = la->getTerminator();
    if (auto* br = llvm::dyn_cast<llvm::CondBrInst>(term)) {
        if (auto* other = br->getSuccessor(0) == hdr ? br->getSuccessor(1) : br->getSuccessor(0); other != ex)
            llvm::report_fatal_error("unsupported loop latch branch");
    } else if (!llvm::isa<llvm::UncondBrInst>(term)) {
        llvm::report_fatal_error("unsupported loop latch terminator");
    }

    if (la->getSinglePredecessor() && !all_exits.contains(la)) return false;
    la->splitBasicBlock(term, ".loop.cont");
    return true;
}

auto select(llvm::BasicBlock& bb, llvm::DominatorTree const& dt, llvm::LoopInfo const& li, llvm::PostDominatorTree const& pdt) -> bool {
    if (!llvm::isa<llvm::CondBrInst>(bb.getTerminator()) || li.isLoopHeader(&bb)) return false;
    auto* loop = li.getLoopFor(&bb);
    if (loop && loop->getLoopLatch() == &bb) return false;

    auto* node = pdt.getNode(&bb);
    auto* m = node && node->getIDom() ? node->getIDom()->getBlock() : nullptr;
    if (!m || m == &bb) return false;

    auto* mloop = li.getLoopFor(m);
    if (li.isLoopHeader(m)) {
        if (mloop->getParentLoop() != loop) return false;
        auto preds = llvm::SmallVector<llvm::BasicBlock*, 8>{};
        for (auto* p : llvm::predecessors(m))
            if (dt.dominates(&bb, p) && !mloop->contains(p)) preds.push_back(p);
        if (preds.size() < 2) return false;
        llvm::SplitBlockPredecessors(m, preds, ".sel.merge");
        return true;
    }
    if (mloop != loop || (loop && loop->getLoopLatch() == m)) return false;

    auto preds = llvm::SmallVector<llvm::BasicBlock*, 8>{};
    auto total = 0u;
    for (auto* p : llvm::predecessors(m)) {
        ++total;
        if (dt.dominates(&bb, p)) preds.push_back(p);
    }
    if (preds.size() < 2 || preds.size() == total) return false;
    llvm::SplitBlockPredecessors(m, preds, ".sel.merge");
    return true;
}

auto normalize(llvm::Function& fn) -> void {
    while (true) {
        auto dt = llvm::DominatorTree{fn};
        auto li = llvm::LoopInfo{dt};
        auto all_loops = li.getLoopsInPreorder();
        auto all_exits = llvm::SmallPtrSet<llvm::BasicBlock*, 32>{};
        for (auto* l : all_loops)
            if (auto* e = l->getUniqueExitBlock()) all_exits.insert(e);
        auto step = [&](auto* loop) { return exit(loop, dt) || latch(loop, all_exits); };
        if (!std::ranges::any_of(llvm::reverse(all_loops), step)) break;
    }
    while (true) {
        auto dt = llvm::DominatorTree{fn};
        auto li = llvm::LoopInfo{dt};
        auto pdt = llvm::PostDominatorTree{fn};
        if (!std::ranges::any_of(fn, [&](auto& bb) { return select(bb, dt, li, pdt); })) break;
    }
}

}

}

auto Legalize_Pass::run(llvm::Function& fn, llvm::FunctionAnalysisManager&) -> llvm::PreservedAnalyses {
    freeze::apply(fn);
    cfg::normalize(fn);
    return llvm::PreservedAnalyses::none();
}

}
