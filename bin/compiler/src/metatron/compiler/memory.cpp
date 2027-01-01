#include <metatron/compiler/memory.hpp>
#include <metatron/compiler/compile.hpp>
#include <llvm/ADT/STLFunctionalExtras.h>
#include <llvm/ADT/SetVector.h>
#include <llvm/ADT/SmallBitVector.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/Analysis/TargetTransformInfo.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DataLayout.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/Support/Alignment.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Transforms/Utils/LowerMemIntrinsics.h>
#include <algorithm>
#include <bit>
#include <cstdint>
#include <optional>
#include <tuple>

namespace mttr {

namespace {

auto offset(llvm::IRBuilder<>& b, llvm::Value* p, std::uint64_t off) -> llvm::Value* {
    return off ? b.CreateInBoundsGEP(b.getInt8Ty(), p, b.getInt64(off)) : p;
}

namespace expand {

auto stride(std::uint64_t rem, std::uint64_t align) -> std::uint64_t {
    for (auto s : {8ull, 4ull, 2ull})
        if (rem >= s && align >= s) return s;
    return 1ull;
}

auto splat(llvm::IRBuilder<>& b, llvm::Value* byte, std::uint64_t step) -> llvm::Value* {
    if (step == 1) return byte;
    auto* ty = b.getIntNTy(std::uint32_t(step * 8));
    auto mask = step == 8 ? 0x0101010101010101ull : (step == 4 ? 0x01010101ull : 0x0101ull);
    return b.CreateMul(b.CreateZExt(byte, ty), llvm::ConstantInt::get(ty, mask));
}

auto loop(llvm::Instruction* at, llvm::Value* count, llvm::function_ref<void(llvm::IRBuilder<>&, llvm::Value*)> body) -> void {
    auto* pre = at->getParent();
    auto* after = pre->splitBasicBlock(at, "mem.done");
    auto* hdr = llvm::BasicBlock::Create(pre->getContext(), "mem.loop", pre->getParent(), after);
    pre->getTerminator()->eraseFromParent();

    auto b = llvm::IRBuilder<>{pre};
    auto* zero = llvm::ConstantInt::get(count->getType(), 0);
    auto* one = llvm::ConstantInt::get(count->getType(), 1);
    b.CreateCondBr(b.CreateICmpNE(count, zero), hdr, after);

    b.SetInsertPoint(hdr);
    auto* iv = b.CreatePHI(count->getType(), 2);
    iv->addIncoming(zero, pre);
    body(b, iv);
    auto* next = b.CreateAdd(iv, one, "", true, false);
    iv->addIncoming(next, hdr);
    b.CreateCondBr(b.CreateICmpULT(next, count), hdr, after);
}

auto apply(llvm::MemIntrinsic* mi, llvm::Value* src, llvm::Value* byte, llvm::Align sa, llvm::Align da, llvm::TargetTransformInfo const& tti) -> void {
    auto* dst = mi->getRawDest();
    auto* len = mi->getLength();

    auto callable = dst->getType()->getPointerAddressSpace() == addrspace_callable || (src && src->getType()->getPointerAddressSpace() == addrspace_callable);
    if (auto* n = llvm::dyn_cast<llvm::ConstantInt>(len); n && (callable || n->getZExtValue() <= 64)) {
        auto b = llvm::IRBuilder<>{mi};
        auto total = n->getZExtValue();
        auto move = llvm::isa<llvm::MemMoveInst>(mi);
        auto vals = llvm::SmallVector<std::tuple<std::uint64_t, llvm::Value*>, 16>{};
        for (auto off = 0ull; off < total;) {
            auto ca = llvm::commonAlignment(sa, off);
            auto cb = llvm::commonAlignment(da, off);
            auto step = stride(total - off, src ? std::min(ca.value(), cb.value()) : cb.value());
            auto* v = src ? (llvm::Value*)b.CreateAlignedLoad(b.getIntNTy(std::uint32_t(step * 8)), offset(b, src, off), ca) : splat(b, byte, step);
            if (move) vals.push_back({off, v});
            else b.CreateAlignedStore(v, offset(b, dst, off), cb);
            off += step;
        }
        for (auto [off, v] : vals)
            b.CreateAlignedStore(v, offset(b, dst, off), llvm::commonAlignment(da, off));
        return;
    }

    if (auto* mm = llvm::dyn_cast<llvm::MemMoveInst>(mi)) {
        if (!llvm::expandMemMoveAsLoop(mm, tti)) llvm::report_fatal_error("failed to expand llvm.memmove");
        return;
    }

    auto step = stride(8ull, src ? std::min(sa.value(), da.value()) : da.value());
    auto shift = std::uint32_t(std::countr_zero(step));
    auto b = llvm::IRBuilder<>{mi};
    auto* ty = b.getIntNTy(std::uint32_t(step * 8));
    auto* fill = src ? (llvm::Value*)nullptr : splat(b, byte, step);
    auto* count = shift ? b.CreateLShr(len, shift) : len;
    auto* done = shift ? b.CreateShl(count, shift) : len;
    auto* rem = shift ? b.CreateAnd(len, step - 1) : llvm::ConstantInt::get(len->getType(), 0);
    auto align = llvm::Align{step};

    loop(mi, count, [&](llvm::IRBuilder<>& lb, llvm::Value* iv) {
        auto* v = src ? (llvm::Value*)lb.CreateAlignedLoad(ty, lb.CreateInBoundsGEP(ty, src, iv), align) : fill;
        lb.CreateAlignedStore(v, lb.CreateInBoundsGEP(ty, dst, iv), align);
    });
    if (auto* c = llvm::dyn_cast<llvm::ConstantInt>(rem); !c || !c->isZero()) {
        auto tb = llvm::IRBuilder<>{mi};
        auto* i8 = tb.getInt8Ty();
        if (src) src = tb.CreateInBoundsGEP(i8, src, done);
        dst = tb.CreateInBoundsGEP(i8, dst, done);
        loop(mi, rem, [&](llvm::IRBuilder<>& lb, llvm::Value* iv) {
            auto* v = src ? (llvm::Value*)lb.CreateAlignedLoad(i8, lb.CreateInBoundsGEP(i8, src, iv), llvm::Align{1}) : byte;
            lb.CreateAlignedStore(v, lb.CreateInBoundsGEP(i8, dst, iv), llvm::Align{1});
        });
    }
}

}

namespace shrink {

auto splat(llvm::IRBuilder<>& b, llvm::FixedVectorType* dst_ty, llvm::Value* v, llvm::ArrayRef<std::int32_t> mask, std::int32_t lane) -> llvm::Value* {
    if (std::ranges::all_of(mask, [&](std::int32_t m) { return m == lane; })) {
        auto* ins = b.CreateInsertElement(llvm::PoisonValue::get(dst_ty), v, b.getInt32(0));
        return b.CreateShuffleVector(ins, llvm::SmallVector<std::int32_t, 4>(mask.size(), 0));
    }
    auto* acc = (llvm::Value*)llvm::PoisonValue::get(dst_ty);
    for (auto i = 0u; i < mask.size(); ++i)
        if (mask[i] == lane) acc = b.CreateInsertElement(acc, v, b.getInt32(i));
    return acc;
}

auto range(llvm::LoadInst* ld, std::uint32_t n) -> std::optional<std::tuple<std::uint32_t, std::uint32_t>> {
    auto lo = n;
    auto hi = 0u;
    auto touch = [&](std::uint32_t idx) {
        lo = std::min(lo, idx);
        hi = std::max(hi, idx);
    };

    auto extract = [&](llvm::ExtractElementInst* inst) -> bool {
        auto* ci = llvm::dyn_cast<llvm::ConstantInt>(inst->getIndexOperand());
        if (inst->getVectorOperand() != ld || !ci || ci->getZExtValue() >= n) return false;
        touch(std::uint32_t(ci->getZExtValue()));
        return true;
    };

    auto shuffle = [&](llvm::ShuffleVectorInst* inst) -> bool {
        auto op0 = inst->getOperand(0) == ld;
        auto op1 = inst->getOperand(1) == ld;
        for (auto m : inst->getShuffleMask()) {
            if (m < 0) continue;
            if (m < std::int32_t(n) && op0) touch(std::uint32_t(m));
            else if (m >= std::int32_t(n) && op1) touch(std::uint32_t(m - n));
        }
        return true;
    };

    auto insert = [&](llvm::InsertElementInst* inst) -> bool {
        if (inst->getOperand(0) != ld) return false;
        auto written = llvm::SmallBitVector{n};
        for (auto* cur = inst;;) {
            auto* ci = llvm::dyn_cast<llvm::ConstantInt>(cur->getOperand(2));
            if (!ci || ci->getZExtValue() >= n) break;
            written.set(std::uint32_t(ci->getZExtValue()));
            if (!cur->hasOneUse()) break;
            auto* next = llvm::dyn_cast<llvm::InsertElementInst>(*cur->user_begin());
            if (!next || next->getOperand(0) != cur) break;
            cur = next;
        }
        for (auto i = 0u; i < n; ++i)
            if (!written.test(i)) touch(i);
        return true;
    };

    for (auto* u : ld->users()) {
        if (auto* inst = llvm::dyn_cast<llvm::ExtractElementInst>(u)) {
            if (!extract(inst)) return std::nullopt;
        } else if (auto* inst = llvm::dyn_cast<llvm::ShuffleVectorInst>(u)) {
            if (!shuffle(inst)) return std::nullopt;
        } else if (auto* inst = llvm::dyn_cast<llvm::InsertElementInst>(u)) {
            if (!insert(inst)) return std::nullopt;
        } else {
            return std::nullopt;
        }
    }
    if (lo > hi) return std::nullopt;
    return std::tuple{lo, hi};
}

auto apply(llvm::LoadInst* ld, llvm::DataLayout const& dl) -> bool {
    auto* vt = llvm::cast<llvm::FixedVectorType>(ld->getType());
    auto n = vt->getNumElements();
    auto r = range(ld, n);
    if (!r) return false;

    auto [lo, hi] = *r;
    auto k = hi - lo + 1;
    if (k >= n) return false;

    auto load = [&]() -> llvm::Value* {
        auto b = llvm::IRBuilder<>{ld};
        auto emit = [&](llvm::Type* ty, std::uint64_t off) {
            auto* inst = b.CreateAlignedLoad(ty, offset(b, ld->getPointerOperand(), off), llvm::commonAlignment(ld->getAlign(), off));
            inst->copyMetadata(*ld);
            return inst;
        };
        auto* elem_ty = vt->getElementType();
        auto elem_bits = dl.getTypeSizeInBits(elem_ty).getFixedValue();
        auto alloc_bits = dl.getTypeAllocSizeInBits(elem_ty).getFixedValue();
        if (elem_bits == 1 && k == 1) {
            auto* v = (llvm::Value*)emit(b.getInt8Ty(), std::uint64_t(lo / 8));
            if (auto bit = lo % 8) v = b.CreateLShr(v, b.getInt8(std::uint8_t(bit)));
            return b.CreateTrunc(v, elem_ty);
        }
        if (elem_bits != alloc_bits && ((lo * elem_bits) % 8 != 0 || (k * elem_bits) % 8 != 0)) return nullptr;
        auto* new_ty = k == 1 ? elem_ty : (llvm::Type*)llvm::FixedVectorType::get(elem_ty, k);
        auto off = elem_bits == alloc_bits ? std::uint64_t(lo) * (alloc_bits / 8) : std::uint64_t(lo * elem_bits) / 8;
        return emit(new_ty, off);
    };

    auto* rep = load();
    if (!rep) return false;

    auto widen = [&](llvm::IRBuilder<>& ub) -> llvm::Value* {
        if (k == 1) return ub.CreateInsertElement(llvm::PoisonValue::get(vt), rep, ub.getInt32(lo));
        auto mask = llvm::SmallVector<std::int32_t, 16>(n, llvm::PoisonMaskElem);
        for (auto i = 0u; i < k; ++i) mask[lo + i] = std::int32_t(i);
        return ub.CreateShuffleVector(rep, mask);
    };

    auto extract = [&](llvm::IRBuilder<>& ub, llvm::ExtractElementInst* inst) {
        auto idx = std::uint32_t(llvm::cast<llvm::ConstantInt>(inst->getIndexOperand())->getZExtValue()) - lo;
        inst->replaceAllUsesWith(k == 1 ? rep : ub.CreateExtractElement(rep, ub.getInt32(idx)));
        inst->eraseFromParent();
    };

    auto shuffle = [&](llvm::IRBuilder<>& ub, llvm::ShuffleVectorInst* inst) {
        auto solo = inst->getOperand(0) == ld && llvm::isa<llvm::UndefValue>(inst->getOperand(1));
        if (!solo) {
            auto* w = widen(ub);
            if (inst->getOperand(0) == ld) inst->setOperand(0, w);
            if (inst->getOperand(1) == ld) inst->setOperand(1, w);
            return;
        }
        if (k == 1) {
            inst->replaceAllUsesWith(splat(ub, llvm::cast<llvm::FixedVectorType>(inst->getType()), rep, inst->getShuffleMask(), std::int32_t(lo)));
            inst->eraseFromParent();
            return;
        }
        auto mask = llvm::SmallVector<std::int32_t, 16>{};
        mask.reserve(inst->getShuffleMask().size());
        for (auto m : inst->getShuffleMask())
            mask.push_back(m < 0 || m >= std::int32_t(n) ? llvm::PoisonMaskElem : m - std::int32_t(lo));
        inst->replaceAllUsesWith(ub.CreateShuffleVector(rep, mask));
        inst->eraseFromParent();
    };

    auto insert = [&](llvm::IRBuilder<>& ub, llvm::InsertElementInst* inst) {
        inst->setOperand(0, widen(ub));
    };

    auto users = llvm::SmallSetVector<llvm::Instruction*, 4>{};
    for (auto* u : ld->users()) users.insert(llvm::cast<llvm::Instruction>(u));
    for (auto* u : users) {
        auto ub = llvm::IRBuilder<>{u};
        if (auto* inst = llvm::dyn_cast<llvm::ExtractElementInst>(u)) extract(ub, inst);
        else if (auto* inst = llvm::dyn_cast<llvm::ShuffleVectorInst>(u)) shuffle(ub, inst);
        else if (auto* inst = llvm::dyn_cast<llvm::InsertElementInst>(u)) insert(ub, inst);
    }
    ld->eraseFromParent();
    return true;
}

}

}

auto Expand_Memory_Pass::run(llvm::Function& fn, llvm::FunctionAnalysisManager& fam) -> llvm::PreservedAnalyses {
    auto worklist = llvm::SmallVector<llvm::IntrinsicInst*, 16>{};
    for (auto& inst : llvm::instructions(fn))
        if (auto* ii = llvm::dyn_cast<llvm::IntrinsicInst>(&inst))
            if (llvm::isa<llvm::MemIntrinsic>(ii) || llvm::isa<llvm::MemSetPatternInst>(ii))
                worklist.push_back(ii);
    if (worklist.empty()) return llvm::PreservedAnalyses::all();

    auto& tti = fam.getResult<llvm::TargetIRAnalysis>(fn);
    for (auto* ii : worklist) {
        if (auto* mt = llvm::dyn_cast<llvm::MemTransferInst>(ii))
            expand::apply(mt, mt->getRawSource(), nullptr, mt->getSourceAlign().valueOrOne(), mt->getDestAlign().valueOrOne(), tti);
        else if (auto* ms = llvm::dyn_cast<llvm::MemSetInst>(ii))
            expand::apply(ms, nullptr, ms->getValue(), llvm::Align{1}, ms->getDestAlign().valueOrOne(), tti);
        else if (auto* msp = llvm::dyn_cast<llvm::MemSetPatternInst>(ii))
            llvm::expandMemSetPatternAsLoop(msp, tti);
        ii->eraseFromParent();
    }
    return llvm::PreservedAnalyses::none();
}

auto Shrink_Load_Pass::run(llvm::Function& fn, llvm::FunctionAnalysisManager&) -> llvm::PreservedAnalyses {
    auto& dl = fn.getDataLayout();
    auto loads = llvm::SmallVector<llvm::LoadInst*, 16>{};
    for (auto& cur : llvm::instructions(fn)) {
        auto* inst = llvm::dyn_cast<llvm::LoadInst>(&cur);
        if (!inst || inst->use_empty()) continue;
        auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(inst->getType());
        if (vt && vt->getNumElements() > 1) loads.push_back(inst);
    }
    auto changed = false;
    for (auto* ld : loads) changed |= shrink::apply(ld, dl);
    return changed ? llvm::PreservedAnalyses::none() : llvm::PreservedAnalyses::all();
}

}
