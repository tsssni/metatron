#include <metatron/compiler/memory.hpp>
#include <llvm/ADT/STLFunctionalExtras.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/Analysis/TargetTransformInfo.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/Support/Alignment.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Transforms/Utils/LowerMemIntrinsics.h>
#include <algorithm>
#include <bit>
#include <cstdint>
#include <utility>

namespace mttr {

namespace {

auto stride(std::uint64_t rem, std::uint64_t align) -> std::uint64_t {
    for (auto s : {8ull, 4ull, 2ull})
        if (rem >= s && align >= s) return s;
    return 1ull;
}

auto offset(llvm::IRBuilder<>& b, llvm::Value* p, std::uint64_t off) -> llvm::Value* {
    return off ? b.CreateInBoundsGEP(b.getInt8Ty(), p, b.getInt64(off)) : p;
}

auto splat(llvm::IRBuilder<>& b, llvm::Value* byte, std::uint64_t step) -> llvm::Value* {
    if (step == 1) return byte;
    auto* ty = b.getIntNTy(unsigned(step * 8));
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

auto expand(llvm::MemIntrinsic* mi, llvm::Value* src, llvm::Value* byte, llvm::Align sa, llvm::Align da, llvm::TargetTransformInfo const& tti) -> void {
    auto vol = mi->isVolatile();
    auto* dst = mi->getRawDest();
    auto* len = mi->getLength();

    if (auto* n = llvm::dyn_cast<llvm::ConstantInt>(len); n && n->getZExtValue() <= 64) {
        auto b = llvm::IRBuilder<>{mi};
        auto total = n->getZExtValue();
        auto vals = llvm::SmallVector<std::pair<std::uint64_t, llvm::Value*>, 16>{};
        for (auto off = 0ull; off < total;) {
            auto ca = llvm::commonAlignment(sa, off);
            auto cb = llvm::commonAlignment(da, off);
            auto step = stride(total - off, src ? std::min(ca.value(), cb.value()) : cb.value());
            auto* v = src ? (llvm::Value*)b.CreateAlignedLoad(b.getIntNTy(unsigned(step * 8)), offset(b, src, off), ca, vol) : splat(b, byte, step);
            vals.push_back({off, v});
            off += step;
        }
        for (auto [off, v] : vals)
            b.CreateAlignedStore(v, offset(b, dst, off), llvm::commonAlignment(da, off), vol);
        return;
    }

    if (auto* mm = llvm::dyn_cast<llvm::MemMoveInst>(mi)) {
        if (!llvm::expandMemMoveAsLoop(mm, tti)) llvm::report_fatal_error("failed to expand llvm.memmove");
        return;
    }

    auto step = stride(8ull, src ? std::min(sa.value(), da.value()) : da.value());
    auto shift = unsigned(std::countr_zero(step));
    auto b = llvm::IRBuilder<>{mi};
    auto* ty = b.getIntNTy(unsigned(step * 8));
    auto* fill = src ? (llvm::Value*)nullptr : splat(b, byte, step);
    auto* count = shift ? b.CreateLShr(len, shift) : len;
    auto* done = shift ? b.CreateShl(count, shift) : len;
    auto* rem = shift ? b.CreateAnd(len, step - 1) : llvm::ConstantInt::get(len->getType(), 0);
    auto align = llvm::Align{step};

    loop(mi, count, [&](llvm::IRBuilder<>& lb, llvm::Value* iv) {
        auto* v = src ? (llvm::Value*)lb.CreateAlignedLoad(ty, lb.CreateInBoundsGEP(ty, src, iv), align, vol) : fill;
        lb.CreateAlignedStore(v, lb.CreateInBoundsGEP(ty, dst, iv), align, vol);
    });
    if (auto* c = llvm::dyn_cast<llvm::ConstantInt>(rem); !c || !c->isZero()) {
        auto tb = llvm::IRBuilder<>{mi};
        auto* i8 = tb.getInt8Ty();
        if (src) src = tb.CreateInBoundsGEP(i8, src, done);
        dst = tb.CreateInBoundsGEP(i8, dst, done);
        loop(mi, rem, [&](llvm::IRBuilder<>& lb, llvm::Value* iv) {
            auto* v = src ? (llvm::Value*)lb.CreateAlignedLoad(i8, lb.CreateInBoundsGEP(i8, src, iv), llvm::Align{1}, vol) : byte;
            lb.CreateAlignedStore(v, lb.CreateInBoundsGEP(i8, dst, iv), llvm::Align{1}, vol);
        });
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
            expand(mt, mt->getRawSource(), nullptr, mt->getSourceAlign().valueOrOne(), mt->getDestAlign().valueOrOne(), tti);
        else if (auto* ms = llvm::dyn_cast<llvm::MemSetInst>(ii))
            expand(ms, nullptr, ms->getValue(), llvm::Align{1}, ms->getDestAlign().valueOrOne(), tti);
        else if (auto* msp = llvm::dyn_cast<llvm::MemSetPatternInst>(ii))
            llvm::expandMemSetPatternAsLoop(msp, tti);
        ii->eraseFromParent();
    }
    return llvm::PreservedAnalyses::none();
}

}
