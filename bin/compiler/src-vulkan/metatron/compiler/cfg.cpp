#include <metatron/compiler/cfg.hpp>
#include <llvm/ADT/ArrayRef.h>
#include <llvm/ADT/PostOrderIterator.h>
#include <llvm/ADT/STLFunctionalExtras.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/Analysis/LoopInfo.h>
#include <llvm/Analysis/PostDominators.h>
#include <llvm/IR/Dominators.h>
#include <llvm/IR/Instructions.h>
#include <llvm/Support/ErrorHandling.h>
#include <cstdint>

namespace mttr::cfg {

namespace {

using Loop_Entry = std::tuple<llvm::BasicBlock*, llvm::BasicBlock*, llvm::BasicBlock*>;

auto contains(llvm::DominatorTree const& dt, llvm::BasicBlock* hdr, llvm::BasicBlock* ex, llvm::BasicBlock* bb) -> bool {
    return bb != ex && dt.dominates(hdr, bb) && !dt.dominates(ex, bb);
}

auto enclosing(llvm::DominatorTree const& dt, llvm::ArrayRef<Loop_Entry> loops, llvm::BasicBlock* bb) -> Loop_Entry {
    auto best = Loop_Entry{nullptr, nullptr, nullptr};
    for (auto [hdr, ex, la] : loops) {
        if (bb == hdr || !contains(dt, hdr, ex, bb)) continue;
        if (auto [bh, be, bl] = best; !bh || dt.dominates(bh, hdr)) best = {hdr, ex, la};
    }
    return best;
}

auto reach(llvm::BasicBlock* start, llvm::function_ref<bool(llvm::BasicBlock*)> in_body) -> llvm::SmallPtrSet<llvm::BasicBlock*, 32> {
    auto seen = llvm::SmallPtrSet<llvm::BasicBlock*, 32>{};
    auto work = llvm::SmallVector<llvm::BasicBlock*, 16>{};
    if (in_body(start)) {
        seen.insert(start);
        work.push_back(start);
    }
    for (auto i = 0uz; i < work.size(); ++i)
        for (auto* succ : llvm::successors(work[i]))
            if (in_body(succ) && seen.insert(succ).second) work.push_back(succ);
    return seen;
}

auto merge(
    llvm::CondBrInst* br,
    llvm::DenseMap<llvm::BasicBlock*, std::uint32_t> const& rpo_idx,
    llvm::function_ref<bool(llvm::BasicBlock*)> in_body
) -> llvm::BasicBlock* {
    auto* t = br->getSuccessor(0);
    auto* f = br->getSuccessor(1);
    auto rt = reach(t, in_body);
    auto rf = reach(f, in_body);
    auto* common = (llvm::BasicBlock*)nullptr;
    for (auto* cand : rt)
        if (rf.contains(cand) && (!common || rpo_idx.lookup(cand) < rpo_idx.lookup(common))) common = cand;
    if (common) return common;
    if (!in_body(t) && in_body(f)) return f;
    if (!in_body(f) && in_body(t)) return t;
    llvm::report_fatal_error("selection header has no in-loop merge block");
}

}

auto plan(llvm::Function& fn) -> Plan {
    auto dt = llvm::DominatorTree{fn};
    auto li = llvm::LoopInfo{dt};
    auto pdt = llvm::PostDominatorTree{fn};

    auto res = Plan{};
    auto backedge_blocks = llvm::SmallPtrSet<llvm::BasicBlock*, 32>{};
    auto loop_list = llvm::SmallVector<Loop_Entry, 16>{};
    for (auto* loop : li.getLoopsInPreorder()) {
        auto* hdr = loop->getHeader();
        auto* ex = loop->getUniqueExitBlock();
        auto* la = loop->getLoopLatch();
        if (!ex || !la) llvm::report_fatal_error("failed to normalize loop structure");
        res.loops[hdr] = {ex, la};
        loop_list.push_back({hdr, ex, la});
        if (auto* br = llvm::dyn_cast<llvm::CondBrInst>(la->getTerminator())) {
            if (auto [t, f] = std::tuple{br->getSuccessor(0), br->getSuccessor(1)}; (t == hdr && f == ex) || (f == hdr && t == ex))
                backedge_blocks.insert(la);
        }
    }

    auto rpo_idx = llvm::DenseMap<llvm::BasicBlock*, std::uint32_t>{};
    for (auto* bb : llvm::ReversePostOrderTraversal<llvm::Function*>{&fn}) {
        rpo_idx[bb] = std::uint32_t(res.order.size());
        res.order.push_back(bb);
    }

    for (auto* bb : res.order) {
        auto* br = llvm::dyn_cast<llvm::CondBrInst>(bb->getTerminator());
        if (!br || res.loops.contains(bb) || backedge_blocks.contains(bb)) continue;

        auto [lhdr, lexit, llatch] = enclosing(dt, loop_list, bb);
        auto in_body = [&](llvm::BasicBlock* x) -> bool {
            return !lhdr || (x != lhdr && x != llatch && contains(dt, lhdr, lexit, x));
        };

        auto* node = pdt.getNode(bb);
        auto* m = node && node->getIDom() ? node->getIDom()->getBlock() : nullptr;
        if (!m || !in_body(m)) m = merge(br, rpo_idx, in_body);
        res.selections[bb] = m;
    }

    return res;
}

}
