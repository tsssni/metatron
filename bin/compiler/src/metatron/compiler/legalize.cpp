#include <metatron/compiler/legalize.hpp>
#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/PostOrderIterator.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/Analysis/LoopInfo.h>
#include <llvm/Analysis/PostDominators.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DataLayout.h>
#include <llvm/IR/Dominators.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Transforms/Utils/BasicBlockUtils.h>
#include <llvm/Transforms/Utils/Local.h>
#include <algorithm>
#include <cstdint>
#include <optional>
#include <tuple>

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

namespace bitvec {

auto extract(llvm::IRBuilder<>& b, llvm::Value* src, llvm::Value* idx, llvm::DataLayout const& dl) -> llvm::Value* {
    auto* st = src->getType();
    auto* svt = llvm::dyn_cast<llvm::FixedVectorType>(st);
    auto* et = svt ? svt->getElementType() : st;
    auto eb = std::uint32_t(dl.getTypeSizeInBits(et).getFixedValue());
    auto* it = b.getIntNTy(eb);

    auto [iv, bit] = [&]() -> std::tuple<llvm::Value*, llvm::Value*> {
        if (!svt) return {st->isIntegerTy() ? src : b.CreateBitCast(src, it), b.CreateZExtOrTrunc(idx, it)};
        auto* ci = llvm::dyn_cast<llvm::ConstantInt>(idx);
        auto* i32 = ci ? nullptr : b.CreateZExtOrTrunc(idx, b.getInt32Ty());
        auto* lane = ci ? (llvm::Value*)b.getInt32(std::uint32_t(ci->getZExtValue() / eb)) : b.CreateUDiv(i32, b.getInt32(eb));
        auto* rem = ci ? (llvm::Value*)llvm::ConstantInt::get(it, ci->getZExtValue() % eb) : b.CreateZExtOrTrunc(b.CreateURem(i32, b.getInt32(eb)), it);
        auto* elem = b.CreateExtractElement(src, lane);
        return {et->isIntegerTy() ? elem : b.CreateBitCast(elem, it), rem};
    }();

    auto* cbit = llvm::dyn_cast<llvm::ConstantInt>(bit);
    auto* sh = cbit && cbit->isZero() ? iv : b.CreateLShr(iv, bit);
    return b.CreateTrunc(sh, b.getInt1Ty());
}

auto apply(llvm::Function& fn) -> void {
    auto& dl = fn.getDataLayout();
    auto list = llvm::SmallVector<llvm::BitCastInst*, 8>{};
    for (auto& cur : llvm::instructions(fn)) {
        auto* bc = llvm::dyn_cast<llvm::BitCastInst>(&cur);
        auto* vt = bc ? llvm::dyn_cast<llvm::FixedVectorType>(bc->getType()) : nullptr;
        if (vt && vt->getElementType()->isIntegerTy(1)) list.push_back(bc);
    }

    for (auto* bc : list) {
        auto* src = bc->getOperand(0);
        auto* st = src->getType();
        auto* svt = llvm::dyn_cast<llvm::FixedVectorType>(st);
        auto eb = std::uint32_t(dl.getTypeSizeInBits(svt ? svt->getElementType() : st).getFixedValue());
        if (eb != 8u && eb != 16u && eb != 32u && eb != 64u && !st->isIntegerTy()) continue;

        auto uses = llvm::SmallVector<llvm::ExtractElementInst*, 8>{};
        for (auto* u : bc->users())
            if (auto* ex = llvm::dyn_cast<llvm::ExtractElementInst>(u)) uses.push_back(ex);
        for (auto* ex : uses) {
            auto b = llvm::IRBuilder<>{ex};
            ex->replaceAllUsesWith(extract(b, src, ex->getIndexOperand(), dl));
            ex->eraseFromParent();
        }
        if (bc->use_empty()) bc->eraseFromParent();
    }
}

}

namespace wide {

using Limbs = llvm::SmallVector<llvm::Value*, 4>;

auto check(llvm::Type* ty) -> bool {
    auto* it = llvm::dyn_cast<llvm::IntegerType>(ty);
    return it && it->getBitWidth() > 64;
}

auto cval(llvm::Value* v) -> std::optional<std::uint32_t> {
    if (auto* ci = llvm::dyn_cast<llvm::ConstantInt>(v)) return std::uint32_t(ci->getZExtValue());
    return std::nullopt;
}

auto mk_bit(llvm::IRBuilder<>& b, unsigned opc, llvm::Value* a, llvm::Value* c) -> llvm::Value* {
    auto ca = cval(a);
    auto cc = cval(c);
    if (opc == llvm::Instruction::And) {
        if ((ca && *ca == 0u) || (cc && *cc == 0u)) return b.getInt32(0u);
        if (ca && *ca == ~0u) return c;
        if (cc && *cc == ~0u) return a;
        return ca && cc ? (llvm::Value*)b.getInt32(*ca & *cc) : b.CreateAnd(a, c);
    }
    if (opc == llvm::Instruction::Or) {
        if ((ca && *ca == ~0u) || (cc && *cc == ~0u)) return b.getInt32(~0u);
        if (ca && *ca == 0u) return c;
        if (cc && *cc == 0u) return a;
        return ca && cc ? (llvm::Value*)b.getInt32(*ca | *cc) : b.CreateOr(a, c);
    }
    if (ca && *ca == 0u) return c;
    if (cc && *cc == 0u) return a;
    return ca && cc ? (llvm::Value*)b.getInt32(*ca ^ *cc) : b.CreateXor(a, c);
}

auto from_vec(llvm::IRBuilder<>& b, llvm::Value* src, llvm::DataLayout const& dl) -> Limbs {
    auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(src->getType());
    if (!vt) llvm::report_fatal_error("unsupported bitcast to wide integer");
    auto m = vt->getNumElements();
    auto* et = vt->getElementType();
    auto eb = std::uint32_t(dl.getTypeSizeInBits(et).getFixedValue());
    auto* i32 = b.getInt32Ty();
    auto* i64 = b.getInt64Ty();
    auto out = Limbs{};

    if (eb == 32u) {
        auto* iv = et == i32 ? src : b.CreateBitCast(src, llvm::FixedVectorType::get(i32, m));
        for (auto i = 0u; i < m; ++i) out.push_back(b.CreateExtractElement(iv, b.getInt32(i)));
        return out;
    }
    if (eb == 64u) {
        auto* iv = et == i64 ? src : b.CreateBitCast(src, llvm::FixedVectorType::get(i64, m));
        for (auto i = 0u; i < m; ++i) {
            auto* e = b.CreateExtractElement(iv, b.getInt32(i));
            out.push_back(b.CreateTrunc(e, i32));
            out.push_back(b.CreateTrunc(b.CreateLShr(e, 32u), i32));
        }
        return out;
    }
    llvm::report_fatal_error("unsupported vector bitcast to wide integer");
}

auto to_vec(llvm::IRBuilder<>& b, Limbs const& a, llvm::Type* dst, llvm::DataLayout const& dl) -> llvm::Value* {
    auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(dst);
    if (!vt) llvm::report_fatal_error("unsupported bitcast from wide integer");
    auto m = vt->getNumElements();
    auto* et = vt->getElementType();
    auto eb = std::uint32_t(dl.getTypeSizeInBits(et).getFixedValue());
    auto* i32 = b.getInt32Ty();
    auto* i64 = b.getInt64Ty();

    if (eb == 32u) {
        auto* v = (llvm::Value*)llvm::PoisonValue::get(llvm::FixedVectorType::get(i32, m));
        for (auto i = 0u; i < m; ++i) v = b.CreateInsertElement(v, a[i], b.getInt32(i));
        return et == i32 ? v : b.CreateBitCast(v, dst);
    }
    if (eb == 64u) {
        auto* v = (llvm::Value*)llvm::PoisonValue::get(llvm::FixedVectorType::get(i64, m));
        for (auto i = 0u; i < m; ++i) {
            auto* lo = b.CreateZExt(a[2u * i], i64);
            auto* hi = b.CreateShl(b.CreateZExt(a[2u * i + 1u], i64), 32u);
            v = b.CreateInsertElement(v, b.CreateOr(lo, hi), b.getInt32(i));
        }
        return et == i64 ? v : b.CreateBitCast(v, dst);
    }
    llvm::report_fatal_error("unsupported vector bitcast from wide integer");
}

auto shift(llvm::IRBuilder<>& b, unsigned opc, Limbs const& a, std::uint64_t sh, std::uint32_t bits) -> Limbs {
    auto n = std::uint32_t(a.size());
    if (sh >= bits) return Limbs(n, llvm::PoisonValue::get(b.getInt32Ty()));
    if (sh == 0u) return a;
    auto ws = std::uint32_t(sh / 32u);
    auto bs = std::uint32_t(sh % 32u);
    auto out = Limbs(n, b.getInt32(0u));
    if (opc == llvm::Instruction::Shl) {
        for (auto i = ws; i < n; ++i) {
            auto* lo = bs ? b.CreateShl(a[i - ws], bs) : a[i - ws];
            auto* hi = bs && i > ws ? b.CreateLShr(a[i - ws - 1u], 32u - bs) : b.getInt32(0u);
            out[i] = mk_bit(b, llvm::Instruction::Or, lo, hi);
        }
    } else {
        for (auto i = 0u; i + ws < n; ++i) {
            auto* lo = bs ? b.CreateLShr(a[i + ws], bs) : a[i + ws];
            auto* hi = bs && i + ws + 1u < n ? b.CreateShl(a[i + ws + 1u], 32u - bs) : b.getInt32(0u);
            out[i] = mk_bit(b, llvm::Instruction::Or, lo, hi);
        }
    }
    return out;
}

auto compare(llvm::IRBuilder<>& b, llvm::ICmpInst* cmp, Limbs const& a, Limbs const& c) -> llvm::Value* {
    auto eq = cmp->getPredicate() == llvm::ICmpInst::ICMP_EQ;
    if (!eq && cmp->getPredicate() != llvm::ICmpInst::ICMP_NE)
        llvm::report_fatal_error("unsupported wide integer comparison");
    auto* id = eq ? b.getTrue() : b.getFalse();
    auto* res = (llvm::Value*)id;
    for (auto i = 0u; i < a.size(); ++i) {
        auto* bit = eq ? b.CreateICmpEQ(a[i], c[i]) : b.CreateICmpNE(a[i], c[i]);
        if (auto* ci = llvm::dyn_cast<llvm::ConstantInt>(bit)) {
            if (ci->isOne() != eq) return eq ? b.getFalse() : b.getTrue();
            continue;
        }
        if (res == id) res = bit;
        else res = eq ? b.CreateAnd(res, bit) : b.CreateOr(res, bit);
    }
    return res;
}

auto apply(llvm::Function& fn) -> void {
    auto found = std::ranges::any_of(llvm::instructions(fn), [](llvm::Instruction& inst) {
        return check(inst.getType()) || std::ranges::any_of(inst.operands(), [](llvm::Use const& u) { return check(u->getType()); });
    });
    if (!found) return;

    auto& dl = fn.getDataLayout();
    auto* i32 = llvm::Type::getInt32Ty(fn.getContext());
    auto* i64 = llvm::Type::getInt64Ty(fn.getContext());
    auto map = llvm::DenseMap<llvm::Value*, Limbs>{};
    auto phis = llvm::SmallVector<llvm::PHINode*, 8>{};
    auto dead = llvm::SmallVector<llvm::Instruction*, 16>{};

    auto get = [&](llvm::Value* v) -> Limbs {
        if (auto it = map.find(v); it != map.end()) return it->second;
        auto bits = v->getType()->getIntegerBitWidth();
        auto n = (bits + 31u) / 32u;
        if (auto* ci = llvm::dyn_cast<llvm::ConstantInt>(v)) {
            auto out = Limbs{};
            for (auto i = 0u; i < n; ++i)
                out.push_back(llvm::ConstantInt::get(i32, ci->getValue().extractBitsAsZExtValue(std::min(32u, bits - i * 32u), i * 32u)));
            return out;
        }
        if (llvm::isa<llvm::PoisonValue>(v)) return Limbs(n, llvm::PoisonValue::get(i32));
        if (llvm::isa<llvm::UndefValue>(v)) return Limbs(n, llvm::UndefValue::get(i32));
        llvm::report_fatal_error("unsupported wide integer value");
    };

    auto rpot = llvm::ReversePostOrderTraversal<llvm::Function*>{&fn};
    for (auto* bb : rpot)
        for (auto& phi : bb->phis())
            if (check(phi.getType())) phis.push_back(&phi);
    for (auto* phi : phis) {
        auto n = (phi->getType()->getIntegerBitWidth() + 31u) / 32u;
        auto b = llvm::IRBuilder<>{phi};
        auto dst = Limbs{};
        for (auto i = 0u; i < n; ++i) dst.push_back(b.CreatePHI(i32, phi->getNumIncomingValues()));
        map[phi] = std::move(dst);
        dead.push_back(phi);
    }

    auto lower = [&](llvm::Instruction& inst) {
        auto b = llvm::IRBuilder<>{&inst};
        if (auto* bc = llvm::dyn_cast<llvm::BitCastInst>(&inst)) {
            if (check(bc->getType())) map[&inst] = from_vec(b, bc->getOperand(0), dl);
            else inst.replaceAllUsesWith(to_vec(b, get(bc->getOperand(0)), bc->getType(), dl));
        } else if (auto* z = llvm::dyn_cast<llvm::ZExtInst>(&inst)) {
            auto* src = z->getOperand(0);
            auto sb = src->getType()->getIntegerBitWidth();
            auto out = Limbs{};
            if (sb > 64u) out = get(src);
            else if (sb == 64u) out = {b.CreateTrunc(src, i32), b.CreateTrunc(b.CreateLShr(src, 32u), i32)};
            else out = {sb == 32u ? src : b.CreateZExt(src, i32)};
            out.resize((z->getType()->getIntegerBitWidth() + 31u) / 32u, b.getInt32(0u));
            map[&inst] = std::move(out);
        } else if (auto* t = llvm::dyn_cast<llvm::TruncInst>(&inst)) {
            auto a = get(t->getOperand(0));
            auto db = t->getType()->getIntegerBitWidth();
            if (db > 64u) {
                a.resize((db + 31u) / 32u);
                map[&inst] = std::move(a);
            } else if (db == 64u) {
                inst.replaceAllUsesWith(b.CreateOr(b.CreateZExt(a[0], i64), b.CreateShl(b.CreateZExt(a[1], i64), 32u)));
            } else {
                inst.replaceAllUsesWith(db == 32u ? a[0] : b.CreateTrunc(a[0], t->getType()));
            }
        } else if (auto* sel = llvm::dyn_cast<llvm::SelectInst>(&inst)) {
            auto a = get(sel->getTrueValue());
            auto c = get(sel->getFalseValue());
            auto out = Limbs{};
            for (auto i = 0u; i < a.size(); ++i) out.push_back(b.CreateSelect(sel->getCondition(), a[i], c[i]));
            map[&inst] = std::move(out);
        } else if (auto* bo = llvm::dyn_cast<llvm::BinaryOperator>(&inst)) {
            auto a = get(bo->getOperand(0));
            auto opc = bo->getOpcode();
            if (opc == llvm::Instruction::Shl || opc == llvm::Instruction::LShr) {
                auto* sc = llvm::dyn_cast<llvm::ConstantInt>(bo->getOperand(1));
                if (!sc) llvm::report_fatal_error("unsupported dynamic shift on wide integer");
                map[&inst] = shift(b, opc, a, sc->getZExtValue(), bo->getType()->getIntegerBitWidth());
            } else if (opc == llvm::Instruction::And || opc == llvm::Instruction::Or || opc == llvm::Instruction::Xor) {
                auto c = get(bo->getOperand(1));
                auto out = Limbs{};
                for (auto i = 0u; i < a.size(); ++i) out.push_back(mk_bit(b, opc, a[i], c[i]));
                map[&inst] = std::move(out);
            } else {
                llvm::report_fatal_error(llvm::Twine{"unsupported wide integer op: "} + inst.getOpcodeName());
            }
        } else if (auto* cmp = llvm::dyn_cast<llvm::ICmpInst>(&inst)) {
            inst.replaceAllUsesWith(compare(b, cmp, get(cmp->getOperand(0)), get(cmp->getOperand(1))));
        } else {
            llvm::report_fatal_error(llvm::Twine{"unsupported wide integer inst: "} + inst.getOpcodeName());
        }
        dead.push_back(&inst);
    };

    for (auto* bb : rpot)
        for (auto& inst : *bb) {
            if (llvm::isa<llvm::PHINode>(&inst)) continue;
            if (!check(inst.getType()) && std::ranges::none_of(inst.operands(), [](llvm::Use const& u) { return check(u->getType()); })) continue;
            lower(inst);
        }

    for (auto* phi : phis) {
        auto& dst = map[phi];
        for (auto i = 0u; i < phi->getNumIncomingValues(); ++i) {
            auto src = get(phi->getIncomingValue(i));
            for (auto k = 0u; k < dst.size(); ++k)
                llvm::cast<llvm::PHINode>(dst[k])->addIncoming(src[k], phi->getIncomingBlock(i));
        }
    }
    for (auto* inst : dead) inst->dropAllReferences();
    for (auto* inst : dead) inst->eraseFromParent();

    auto changed = true;
    while (changed) {
        changed = false;
        for (auto& bb : fn)
            for (auto it = bb.rbegin(); it != bb.rend();)
                if (auto& cur = *it++; llvm::isInstructionTriviallyDead(&cur)) {
                    cur.eraseFromParent();
                    changed = true;
                }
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

namespace sink {

auto apply(llvm::Function& fn) -> void {
    auto work = llvm::SmallVector<llvm::GetElementPtrInst*, 32>{};
    auto queued = llvm::SmallPtrSet<llvm::GetElementPtrInst*, 32>{};
    auto push = [&](llvm::GetElementPtrInst* gep) {
        if (gep->getAddressSpace() != 4 || !gep->hasAllConstantIndices()) return;
        if (queued.insert(gep).second) work.push_back(gep);
    };

    auto lower = [&](llvm::GetElementPtrInst* gep) {
        auto* home = gep->getParent();
        auto first = llvm::DenseMap<llvm::BasicBlock*, llvm::Instruction*>{};
        auto same_bb = (llvm::Instruction*)nullptr;
        auto has_phi = false;
        for (auto* u : gep->users()) {
            auto* inst = llvm::dyn_cast<llvm::Instruction>(u);
            if (!inst || llvm::isa<llvm::PHINode>(inst)) {
                has_phi = true;
                continue;
            }
            auto* bb = inst->getParent();
            if (bb == home) {
                if (!same_bb || inst->comesBefore(same_bb)) same_bb = inst;
                continue;
            }
            auto& slot = first[bb];
            if (!slot || inst->comesBefore(slot)) slot = inst;
        }

        if (first.empty()) {
            if (same_bb && !has_phi) gep->moveBefore(same_bb->getIterator());
            return;
        }

        auto clones = llvm::DenseMap<llvm::BasicBlock*, llvm::GetElementPtrInst*>{};
        for (auto [bb, pos] : first) {
            auto* clone = llvm::cast<llvm::GetElementPtrInst>(gep->clone());
            clone->insertBefore(pos->getIterator());
            clones[bb] = clone;
        }

        auto uses = llvm::SmallVector<llvm::Use*, 8>{};
        for (auto& use : gep->uses()) uses.push_back(&use);
        for (auto* use : uses) {
            auto* inst = llvm::dyn_cast<llvm::Instruction>(use->getUser());
            if (!inst || llvm::isa<llvm::PHINode>(inst)) continue;
            if (auto it = clones.find(inst->getParent()); it != clones.end())
                use->set(it->second);
        }

        if (gep->use_empty()) {
            auto* base = llvm::dyn_cast<llvm::GetElementPtrInst>(gep->getPointerOperand());
            gep->eraseFromParent();
            if (base) push(base);
        } else if (same_bb && !has_phi) {
            gep->moveBefore(same_bb->getIterator());
        }
    };

    for (auto& inst : llvm::instructions(fn))
        if (auto* gep = llvm::dyn_cast<llvm::GetElementPtrInst>(&inst)) push(gep);

    while (!work.empty()) {
        auto* gep = work.pop_back_val();
        queued.erase(gep);
        lower(gep);
    }
}

}

}

auto Legalize_Pass::run(llvm::Function& fn, llvm::FunctionAnalysisManager&) -> llvm::PreservedAnalyses {
    freeze::apply(fn);
    bitvec::apply(fn);
    wide::apply(fn);
    cfg::normalize(fn);
    sink::apply(fn);
    return llvm::PreservedAnalyses::none();
}

}
