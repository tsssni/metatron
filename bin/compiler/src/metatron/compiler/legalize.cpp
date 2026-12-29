#include <metatron/compiler/legalize.hpp>
#include <metatron/compiler/compile.hpp>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/Twine.h>
#include <llvm/Analysis/LoopInfo.h>
#include <llvm/Analysis/PostDominators.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DataLayout.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/Dominators.h>
#include <llvm/IR/GetElementPtrTypeIterator.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/Support/Alignment.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Transforms/Utils/BasicBlockUtils.h>
#include <llvm/Transforms/Utils/PromoteMemToReg.h>
#include <algorithm>
#include <cstdint>
#include <optional>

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

namespace alloca {

struct Uses final {
    llvm::SmallVector<llvm::GetElementPtrInst*, 32> geps{};
    llvm::SmallVector<llvm::LoadInst*, 32> loads{};
    llvm::SmallVector<llvm::StoreInst*, 32> stores{};
    llvm::SmallVector<llvm::IntrinsicInst*, 8> lifetimes{};
};

auto as_i32(llvm::IRBuilder<>& b, llvm::Value* v) -> llvm::Value* {
    auto bits = v->getType()->getIntegerBitWidth();
    if (bits == 32) return v;
    return bits > 32 ? b.CreateTrunc(v, b.getInt32Ty()) : b.CreateZExt(v, b.getInt32Ty());
}

auto is_zero(llvm::Value* v) -> bool {
    auto* ci = llvm::dyn_cast<llvm::ConstantInt>(v);
    return ci && ci->isZero();
}

auto word_index(llvm::IRBuilder<>& b, llvm::Value* ptr, llvm::AllocaInst* root, llvm::DataLayout const& dl) -> std::tuple<llvm::Value*, llvm::Value*> {
    auto const_bytes = std::int64_t{0};
    auto* dyn_words = (llvm::Value*)nullptr;
    auto* dyn_bytes = (llvm::Value*)nullptr;
    auto add_term = [&](llvm::Value*& acc, llvm::Value* term) { acc = acc ? b.CreateAdd(acc, term) : term; };

    auto chain = llvm::SmallVector<llvm::GEPOperator*, 8>{};
    for (auto* p = ptr; p != root;) {
        auto* gep = llvm::dyn_cast<llvm::GEPOperator>(p);
        if (!gep) llvm::report_fatal_error("unexpected pointer derivation from local alloca");
        chain.push_back(gep);
        p = gep->getPointerOperand();
    }

    auto step = [&](llvm::gep_type_iterator const& gti) {
        auto* idx = gti.getOperand();
        if (auto* st = gti.getStructTypeOrNull()) {
            auto field = std::uint32_t(llvm::cast<llvm::ConstantInt>(idx)->getZExtValue());
            const_bytes += std::int64_t(dl.getStructLayout(st)->getElementOffset(field));
            return;
        }
        auto stride = std::int64_t(dl.getTypeAllocSize(gti.getIndexedType()).getFixedValue());
        if (auto* ci = llvm::dyn_cast<llvm::ConstantInt>(idx)) {
            const_bytes += ci->getSExtValue() * stride;
            return;
        }
        auto* v = as_i32(b, idx);
        if (stride % 4 == 0) {
            auto words = stride / 4;
            add_term(dyn_words, words == 1 ? v : b.CreateMul(v, b.getInt32(std::uint32_t(words))));
        } else {
            add_term(dyn_bytes, stride == 1 ? v : b.CreateMul(v, b.getInt32(std::uint32_t(stride))));
        }
    };
    for (auto* gep : llvm::reverse(chain))
        for (auto gti = llvm::gep_type_begin(gep), end = llvm::gep_type_end(gep); gti != end; ++gti)
            step(gti);

    if (!dyn_bytes) {
        auto cwords = std::int32_t(const_bytes >> 2);
        auto* wi = dyn_words;
        if (!wi) wi = b.getInt32(std::uint32_t(cwords));
        else if (cwords) wi = b.CreateAdd(wi, b.getInt32(std::uint32_t(cwords)));
        return {wi, b.getInt32(std::uint32_t(const_bytes & 3))};
    }
    auto* total = dyn_bytes;
    if (dyn_words) total = b.CreateAdd(total, b.CreateShl(dyn_words, 2));
    if (const_bytes) total = b.CreateAdd(total, b.getInt32(std::uint32_t(const_bytes)));
    return {b.CreateLShr(total, 2), b.CreateAnd(total, 3)};
}

auto collect_uses(llvm::AllocaInst* ai) -> std::optional<Uses> {
    auto uses = Uses{};
    auto visited = llvm::SmallPtrSet<llvm::Instruction*, 32>{};
    auto ptrs = llvm::SmallPtrSet<llvm::Value*, 32>{ai};
    auto queue = llvm::SmallVector<llvm::Instruction*, 32>{};
    auto escaped = false;

    auto push_users = [&](llvm::Value* v) {
        for (auto* u : v->users())
            if (auto* inst = llvm::dyn_cast<llvm::Instruction>(u))
                if (visited.insert(inst).second) queue.push_back(inst);
    };
    push_users(ai);

    for (auto qi = 0uz; qi < queue.size(); ++qi) {
        auto* inst = queue[qi];
        if (auto* gep = llvm::dyn_cast<llvm::GetElementPtrInst>(inst)) {
            uses.geps.push_back(gep);
            ptrs.insert(gep);
            push_users(gep);
        } else if (auto* ld = llvm::dyn_cast<llvm::LoadInst>(inst)) {
            uses.loads.push_back(ld);
        } else if (auto* st = llvm::dyn_cast<llvm::StoreInst>(inst)) {
            if (ptrs.contains(st->getValueOperand()))
                fatal(st, "storing address of local variable is not supported", "do not store pointers/references to local variables into memory");
            uses.stores.push_back(st);
        } else if (auto* ii = llvm::dyn_cast<llvm::IntrinsicInst>(inst); ii && ii->isLifetimeStartOrEnd()) {
            uses.lifetimes.push_back(ii);
        } else if (llvm::isa<llvm::AddrSpaceCastInst>(inst)) {
            escaped = true;
        } else {
            fatal(inst, llvm::Twine{"unsupported local alloca user: "} + inst->getOpcodeName());
        }
    }
    if (escaped) return std::nullopt;
    return uses;
}

auto rewrite(llvm::AllocaInst* ai, llvm::DataLayout const& dl) -> llvm::AllocaInst* {
    auto uses = collect_uses(ai);
    if (!uses) return nullptr;

    auto total_bytes = ai->getAllocationSize(dl)->getFixedValue();
    auto* i32_ty = llvm::Type::getInt32Ty(ai->getContext());
    auto* elem_ty = uses->loads.empty() ? i32_ty : uses->loads[0]->getType()->getScalarType();
    auto same = [&](llvm::Type* ty) { return ty->getScalarType() == elem_ty; };
    auto uniform = !elem_ty->isPointerTy()
        && dl.getTypeSizeInBits(elem_ty).getFixedValue() == 32
        && std::ranges::all_of(uses->loads, [&](auto* inst) { return same(inst->getType()); })
        && std::ranges::all_of(uses->stores, [&](auto* inst) { return same(inst->getValueOperand()->getType()); });
    if (!uniform) elem_ty = i32_ty;

    auto num_words = std::max<std::uint64_t>(1, (total_bytes + 3) / 4);
    auto promotable = num_words <= 4;
    auto [rep_ty, rep_align] = [&]() -> std::tuple<llvm::Type*, llvm::Align> {
        if (num_words == 1) return {elem_ty, llvm::Align{4}};
        if (num_words == 2) return {llvm::FixedVectorType::get(elem_ty, 2), llvm::Align{8}};
        if (num_words <= 4) return {llvm::FixedVectorType::get(elem_ty, std::uint32_t(num_words)), llvm::Align{16}};
        return {llvm::ArrayType::get(elem_ty, num_words), llvm::Align{4}};
    }();
    auto* rep = llvm::IRBuilder<>{ai}.CreateAlloca(rep_ty, 0, nullptr, ai->getName() + ".slot");
    rep->setAlignment(rep_align);

    auto can_whole = [&](llvm::Type* ty, llvm::Value* wi, llvm::Value* rem) -> bool {
        auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ty);
        return promotable
            && !ty->isPointerTy() && is_zero(wi) && is_zero(rem)
            && (!vt || vt->getNumElements() <= 4)
            && dl.getTypeSizeInBits(ty).getFixedValue() == num_words * 32;
    };

    auto read_word = [&](llvm::IRBuilder<>& b, llvm::Value* wi, std::uint32_t off) -> llvm::Value* {
        auto* idx = off ? b.CreateAdd(wi, b.getInt32(off)) : wi;
        if (num_words == 1) return b.CreateAlignedLoad(elem_ty, rep, rep_align);
        if (promotable) return b.CreateExtractElement(b.CreateAlignedLoad(rep_ty, rep, rep_align), idx);
        auto* ptr = b.CreateInBoundsGEP(rep_ty, rep, {b.getInt32(0), idx});
        return b.CreateAlignedLoad(elem_ty, ptr, llvm::Align{4});
    };

    auto write_word = [&](llvm::IRBuilder<>& b, llvm::Value* wi, std::uint32_t off, llvm::Value* v) {
        auto* idx = off ? b.CreateAdd(wi, b.getInt32(off)) : wi;
        if (num_words == 1) {
            b.CreateAlignedStore(v, rep, rep_align);
            return;
        }
        if (promotable) {
            auto* cur = b.CreateAlignedLoad(rep_ty, rep, rep_align);
            b.CreateAlignedStore(b.CreateInsertElement(cur, v, idx), rep, rep_align);
            return;
        }
        auto* ptr = b.CreateInBoundsGEP(rep_ty, rep, {b.getInt32(0), idx});
        b.CreateAlignedStore(v, ptr, llvm::Align{4});
    };

    auto read_scalar = [&](llvm::IRBuilder<>& b, llvm::Type* ty, llvm::Value* wi, llvm::Value* rem) -> llvm::Value* {
        if (ty == elem_ty) return read_word(b, wi, 0);
        auto bits = ty->isPointerTy() ? 64u : std::uint32_t(dl.getTypeSizeInBits(ty).getFixedValue());
        if (bits == 8 || bits == 16) {
            auto* word = read_word(b, wi, 0);
            if (!is_zero(rem)) word = b.CreateLShr(word, b.CreateShl(rem, 3));
            auto* iv = b.CreateTrunc(word, b.getIntNTy(bits));
            return ty->isIntegerTy() ? iv : b.CreateBitCast(iv, ty);
        }
        if (bits == 32) return b.CreateBitCast(read_word(b, wi, 0), ty);
        if (bits == 64) {
            auto* lo = b.CreateZExt(read_word(b, wi, 0), b.getInt64Ty());
            auto* hi = b.CreateShl(b.CreateZExt(read_word(b, wi, 1), b.getInt64Ty()), 32);
            auto* v = b.CreateOr(lo, hi);
            if (ty->isPointerTy()) return b.CreateIntToPtr(v, ty);
            return ty->isIntegerTy() ? v : b.CreateBitCast(v, ty);
        }
        fatal(&*b.GetInsertPoint(), "unsupported scalar load type on local alloca");
    };

    auto write_scalar = [&](llvm::IRBuilder<>& b, llvm::Value* val, llvm::Value* wi, llvm::Value* rem) {
        auto* ty = val->getType();
        if (ty == elem_ty) {
            write_word(b, wi, 0, val);
            return;
        }
        auto bits = ty->isPointerTy() ? 64u : std::uint32_t(dl.getTypeSizeInBits(ty).getFixedValue());
        if (bits == 8 || bits == 16) {
            auto* iv = ty->isIntegerTy() ? val : b.CreateBitCast(val, b.getIntNTy(bits));
            auto* ins = b.CreateZExt(iv, i32_ty);
            auto* mask = (llvm::Value*)b.getInt32(~((1u << bits) - 1u));
            if (!is_zero(rem)) {
                auto* shift = b.CreateShl(rem, 3);
                mask = b.CreateNot(b.CreateShl(b.getInt32((1u << bits) - 1u), shift));
                ins = b.CreateShl(ins, shift);
            }
            write_word(b, wi, 0, b.CreateOr(b.CreateAnd(read_word(b, wi, 0), mask), ins));
            return;
        }
        if (bits == 32) {
            write_word(b, wi, 0, b.CreateBitCast(val, i32_ty));
            return;
        }
        if (bits == 64) {
            auto* v = (llvm::Value*)nullptr;
            if (ty->isPointerTy()) v = b.CreatePtrToInt(val, b.getInt64Ty());
            else v = ty->isIntegerTy() ? val : b.CreateBitCast(val, b.getInt64Ty());
            write_word(b, wi, 0, b.CreateTrunc(v, i32_ty));
            write_word(b, wi, 1, b.CreateTrunc(b.CreateLShr(v, 32), i32_ty));
            return;
        }
        fatal(&*b.GetInsertPoint(), "unsupported scalar store type on local alloca");
    };

    auto elem_loc = [&](llvm::IRBuilder<>& b, llvm::Value* wi, llvm::Value* rem, std::uint32_t byte_off) -> std::tuple<llvm::Value*, llvm::Value*> {
        if (byte_off == 0) return {wi, rem};
        if (byte_off % 4 == 0) return {b.CreateAdd(wi, b.getInt32(byte_off / 4)), rem};
        auto* sum = b.CreateAdd(rem, b.getInt32(byte_off));
        auto* dw = b.CreateLShr(sum, 2);
        return {is_zero(dw) ? wi : b.CreateAdd(wi, dw), b.CreateAnd(sum, 3)};
    };

    auto rewrite_load = [&](llvm::LoadInst* inst) {
        auto b = llvm::IRBuilder<>{inst};
        auto [wi, rem] = word_index(b, inst->getPointerOperand(), ai, dl);
        auto* ty = inst->getType();
        auto* res = (llvm::Value*)nullptr;
        if (can_whole(ty, wi, rem)) {
            auto* v = (llvm::Value*)b.CreateAlignedLoad(rep_ty, rep, rep_align);
            res = ty == rep_ty ? v : b.CreateBitCast(v, ty);
        } else if (auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ty)) {
            auto stride = std::uint32_t(dl.getTypeAllocSize(vt->getElementType()).getFixedValue());
            res = llvm::PoisonValue::get(vt);
            for (auto i = 0u; i < vt->getNumElements(); ++i) {
                auto [ew, er] = elem_loc(b, wi, rem, i * stride);
                res = b.CreateInsertElement(res, read_scalar(b, vt->getElementType(), ew, er), b.getInt32(i));
            }
        } else {
            res = read_scalar(b, ty, wi, rem);
        }
        inst->replaceAllUsesWith(res);
        inst->eraseFromParent();
    };

    auto rewrite_store = [&](llvm::StoreInst* inst) {
        auto b = llvm::IRBuilder<>{inst};
        auto [wi, rem] = word_index(b, inst->getPointerOperand(), ai, dl);
        auto* val = inst->getValueOperand();
        auto* ty = val->getType();
        if (can_whole(ty, wi, rem)) {
            b.CreateAlignedStore(ty == rep_ty ? val : b.CreateBitCast(val, rep_ty), rep, rep_align);
        } else if (auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ty)) {
            auto stride = std::uint32_t(dl.getTypeAllocSize(vt->getElementType()).getFixedValue());
            for (auto i = 0u; i < vt->getNumElements(); ++i) {
                auto [ew, er] = elem_loc(b, wi, rem, i * stride);
                write_scalar(b, b.CreateExtractElement(val, b.getInt32(i)), ew, er);
            }
        } else {
            write_scalar(b, val, wi, rem);
        }
        inst->eraseFromParent();
    };

    for (auto* inst : uses->loads) rewrite_load(inst);
    for (auto* inst : uses->stores) rewrite_store(inst);
    for (auto* inst : uses->lifetimes) inst->eraseFromParent();
    for (auto* inst : llvm::reverse(uses->geps))
        if (inst->use_empty()) inst->eraseFromParent();
    ai->eraseFromParent();
    return promotable ? rep : nullptr;
}

auto apply(llvm::Function& fn) -> void {
    for (auto& cur : llvm::instructions(fn)) {
        if (auto* ty = llvm::dyn_cast<llvm::PointerType>(cur.getType()); !ty || ty->getAddressSpace() != 0) continue;
        if (llvm::isa<llvm::PHINode>(&cur) || llvm::isa<llvm::SelectInst>(&cur)) fatal(
            &cur,
            "unsupported local pointer phi/select",
            "avoid selecting or branching on references/pointers to local variables (e.g. 'return cond ? a : b;' where a, b are locals; copy or split into 'if (cond) return a; return b;' instead)"
        );
    }

    auto& dl = fn.getDataLayout();
    auto allocas = llvm::SmallVector<llvm::AllocaInst*, 16>{};
    for (auto& cur : llvm::instructions(fn))
        if (auto* inst = llvm::dyn_cast<llvm::AllocaInst>(&cur)) allocas.push_back(inst);

    auto promotable = llvm::SmallVector<llvm::AllocaInst*, 16>{};
    for (auto* ai : allocas)
        if (auto* rep = rewrite(ai, dl); rep && llvm::isAllocaPromotable(rep)) promotable.push_back(rep);
    if (!promotable.empty()) {
        auto dt = llvm::DominatorTree{fn};
        llvm::PromoteMemToReg(promotable, dt);
    }
}

}

namespace cfg {

auto exit(llvm::Loop* loop, llvm::DominatorTree const& dt) -> bool {
    auto* hdr = loop->getHeader();
    auto* ex = loop->getUniqueExitBlock();
    if (!ex) fatal(hdr->getTerminator(), "loop must have a single exit block");
    auto* pe = loop->getParentLoop() ? loop->getParentLoop()->getUniqueExitBlock() : nullptr;
    if (!loop->hasDedicatedExits() || (pe && (ex == pe || dt.dominates(pe, ex)))) {
        auto in_preds = llvm::SmallVector<llvm::BasicBlock*, 8>{};
        for (auto* pred : llvm::predecessors(ex))
            if (loop->contains(pred)) in_preds.push_back(pred);
        llvm::SplitBlockPredecessors(ex, in_preds, ".loop.merge");
        return true;
    }

    auto* la = loop->getLoopLatch();
    if (!la) fatal(hdr->getTerminator(), "loop must have a single latch");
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
            fatal(br, "unsupported loop latch branch");
    } else if (!llvm::isa<llvm::UncondBrInst>(term)) {
        fatal(term, "unsupported loop latch terminator");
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
    alloca::apply(fn);
    cfg::normalize(fn);
    return llvm::PreservedAnalyses::none();
}

}
