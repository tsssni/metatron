#include <metatron/compiler/alloca.hpp>
#include <metatron/compiler/compile.hpp>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/ADT/Twine.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DataLayout.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/Dominators.h>
#include <llvm/IR/GetElementPtrTypeIterator.h>
#include <llvm/IR/GlobalVariable.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Operator.h>
#include <llvm/Support/Alignment.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Transforms/Utils/PromoteMemToReg.h>
#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <tuple>

namespace mttr {

namespace {

struct Uses final {
    llvm::SmallVector<llvm::GetElementPtrInst*, 32> geps{};
    llvm::SmallVector<llvm::LoadInst*, 32> loads{};
    llvm::SmallVector<llvm::StoreInst*, 32> stores{};
    llvm::SmallVector<llvm::IntrinsicInst*, 8> lifetimes{};
};

struct Storage final {
    llvm::Value* root;
    llvm::Value* rep;
    llvm::Type* rep_ty;
    llvm::Type* elem_ty;
    llvm::Align rep_align;
    std::uint64_t num_words;
    bool promotable;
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

auto word_index(llvm::IRBuilder<>& b, llvm::Value* ptr, llvm::Value* root, llvm::DataLayout const& dl) -> std::tuple<llvm::Value*, llvm::Value*> {
    auto const_bytes = std::int64_t{0};
    auto* dyn_words = (llvm::Value*)nullptr;
    auto* dyn_bytes = (llvm::Value*)nullptr;
    auto add_term = [&](llvm::Value*& acc, llvm::Value* term) { acc = acc ? b.CreateAdd(acc, term) : term; };

    auto chain = llvm::SmallVector<llvm::GEPOperator*, 8>{};
    for (auto* p = ptr; p != root;) {
        auto* gep = llvm::dyn_cast<llvm::GEPOperator>(p);
        if (!gep) llvm::report_fatal_error("unexpected pointer derivation from local storage");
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

auto collect_uses(llvm::Value* root, llvm::Function& fn) -> std::optional<Uses> {
    auto uses = Uses{};
    auto visited = llvm::SmallPtrSet<llvm::Value*, 32>{};
    auto ptrs = llvm::SmallPtrSet<llvm::Value*, 32>{root};
    auto queue = llvm::SmallVector<llvm::Value*, 32>{};
    auto is_alloca = llvm::isa<llvm::AllocaInst>(root);
    auto escaped = false;

    auto push_users = [&](llvm::Value* v) {
        for (auto* u : v->users())
            if (visited.insert(u).second) queue.push_back(u);
    };
    push_users(root);

    for (auto qi = 0uz; qi < queue.size(); ++qi) {
        auto* u = queue[qi];
        if (auto* ce = llvm::dyn_cast<llvm::ConstantExpr>(u)) {
            if (!llvm::isa<llvm::GEPOperator>(ce))
                llvm::report_fatal_error(llvm::Twine{"unsupported constant expr on storage: "} + ce->getOpcodeName());
            ptrs.insert(ce);
            push_users(ce);
            continue;
        }
        auto* inst = llvm::dyn_cast<llvm::Instruction>(u);
        if (!inst || inst->getFunction() != &fn) continue;
        if (auto* gep = llvm::dyn_cast<llvm::GetElementPtrInst>(inst)) {
            uses.geps.push_back(gep);
            ptrs.insert(gep);
            push_users(gep);
        } else if (auto* ld = llvm::dyn_cast<llvm::LoadInst>(inst)) {
            uses.loads.push_back(ld);
        } else if (auto* st = llvm::dyn_cast<llvm::StoreInst>(inst)) {
            if (ptrs.contains(st->getValueOperand()))
                llvm::report_fatal_error("storing address of local storage is not supported");
            uses.stores.push_back(st);
        } else if (auto* ii = llvm::dyn_cast<llvm::IntrinsicInst>(inst); is_alloca && ii && ii->isLifetimeStartOrEnd()) {
            uses.lifetimes.push_back(ii);
        } else if (is_alloca && llvm::isa<llvm::AddrSpaceCastInst>(inst)) {
            escaped = true;
        } else if (auto* call = llvm::dyn_cast<llvm::CallBase>(inst); !is_alloca && call) {
            auto* callee = call->getCalledFunction();
            if (!callee || callee->getName() != "mttr.callable.exec")
                llvm::report_fatal_error("unsupported payload call user");
        } else {
            llvm::report_fatal_error(llvm::Twine{"unsupported local storage user: "} + inst->getOpcodeName());
        }
    }
    if (escaped) return std::nullopt;
    return uses;
}

auto rewrite_storage(Storage const& s, Uses const& uses, llvm::DataLayout const& dl) -> void {
    auto* i32_ty = llvm::Type::getInt32Ty(s.root->getContext());

    auto can_whole = [&](llvm::Type* ty, llvm::Value* wi, llvm::Value* rem) -> bool {
        auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ty);
        return s.promotable
            && !ty->isPointerTy() && !ty->isAggregateType() && is_zero(wi) && is_zero(rem)
            && (!vt || vt->getNumElements() <= 4)
            && dl.getTypeSizeInBits(ty).getFixedValue() == s.num_words * 32;
    };

    auto elem_loc = [&](llvm::IRBuilder<>& b, llvm::Value* wi, llvm::Value* rem, std::uint32_t byte_off) -> std::tuple<llvm::Value*, llvm::Value*> {
        if (byte_off == 0) return {wi, rem};
        if (byte_off % 4 == 0) return {b.CreateAdd(wi, b.getInt32(byte_off / 4)), rem};
        auto* sum = b.CreateAdd(rem, b.getInt32(byte_off));
        auto* dw = b.CreateLShr(sum, 2);
        return {is_zero(dw) ? wi : b.CreateAdd(wi, dw), b.CreateAnd(sum, 3)};
    };

    auto type_str = [](llvm::Type* ty) {
        auto str = std::string{};
        auto os = llvm::raw_string_ostream{str};
        ty->print(os);
        return str;
    };

    auto read_word = [&](llvm::IRBuilder<>& b, llvm::Value* wi, std::uint32_t off) -> llvm::Value* {
        auto* idx = off ? b.CreateAdd(wi, b.getInt32(off)) : wi;
        if (s.promotable && s.num_words == 1) return b.CreateAlignedLoad(s.elem_ty, s.rep, s.rep_align);
        if (s.promotable) return b.CreateExtractElement(b.CreateAlignedLoad(s.rep_ty, s.rep, s.rep_align), idx);
        auto* ptr = b.CreateInBoundsGEP(s.rep_ty, s.rep, {b.getInt32(0), idx});
        return b.CreateAlignedLoad(s.elem_ty, ptr, llvm::Align{4});
    };

    auto write_word = [&](llvm::IRBuilder<>& b, llvm::Value* wi, std::uint32_t off, llvm::Value* v) {
        auto* idx = off ? b.CreateAdd(wi, b.getInt32(off)) : wi;
        if (s.promotable && s.num_words == 1) {
            b.CreateAlignedStore(v, s.rep, s.rep_align);
            return;
        }
        if (s.promotable) {
            auto* cur = b.CreateAlignedLoad(s.rep_ty, s.rep, s.rep_align);
            b.CreateAlignedStore(b.CreateInsertElement(cur, v, idx), s.rep, s.rep_align);
            return;
        }
        auto* ptr = b.CreateInBoundsGEP(s.rep_ty, s.rep, {b.getInt32(0), idx});
        b.CreateAlignedStore(v, ptr, llvm::Align{4});
    };

    auto read_i32 = [&](llvm::IRBuilder<>& b, llvm::Value* wi, std::uint32_t off) -> llvm::Value* {
        auto* v = read_word(b, wi, off);
        return s.elem_ty == i32_ty ? v : b.CreateBitCast(v, i32_ty);
    };

    auto write_i32 = [&](llvm::IRBuilder<>& b, llvm::Value* wi, std::uint32_t off, llvm::Value* v) {
        write_word(b, wi, off, s.elem_ty == i32_ty ? v : b.CreateBitCast(v, s.elem_ty));
    };

    auto read_scalar = [&](llvm::IRBuilder<>& b, llvm::Type* ty, llvm::Value* wi, llvm::Value* rem) -> llvm::Value* {
        if (ty == s.elem_ty && is_zero(rem)) return read_word(b, wi, 0);
        if (!ty->isIntegerTy() && !ty->isFloatingPointTy() && !ty->isPointerTy())
            llvm::report_fatal_error(llvm::Twine{"unsupported scalar load type on local storage: "} + type_str(ty));
        auto bits = ty->isPointerTy() ? 64u : std::uint32_t(dl.getTypeSizeInBits(ty).getFixedValue());
        auto* rc = llvm::dyn_cast<llvm::ConstantInt>(rem);
        if (bits == 1 || bits == 8 || (bits == 16 && rc && rc->getZExtValue() <= 2)) {
            auto* word = read_i32(b, wi, 0);
            if (!is_zero(rem)) word = b.CreateLShr(word, b.CreateShl(rem, 3));
            auto* iv = b.CreateTrunc(word, b.getIntNTy(bits));
            return ty->isIntegerTy() ? iv : b.CreateBitCast(iv, ty);
        }
        if (bits == 32 && is_zero(rem)) return b.CreateBitCast(read_i32(b, wi, 0), ty);
        if (bits == 64 && is_zero(rem)) {
            auto* lo = b.CreateZExt(read_i32(b, wi, 0), b.getInt64Ty());
            auto* hi = b.CreateShl(b.CreateZExt(read_i32(b, wi, 1), b.getInt64Ty()), 32);
            auto* v = b.CreateOr(lo, hi);
            if (ty->isPointerTy()) return b.CreateIntToPtr(v, ty);
            return ty->isIntegerTy() ? v : b.CreateBitCast(v, ty);
        }
        if (bits % 32 == 0 && is_zero(rem) && ty->isIntegerTy()) {
            auto* acc = (llvm::Value*)llvm::ConstantInt::get(ty, 0);
            for (auto w = 0u; w < bits / 32; ++w) {
                auto* part = b.CreateZExt(read_i32(b, wi, w), ty);
                if (w) part = b.CreateShl(part, w * 32);
                acc = w ? b.CreateOr(acc, part) : part;
            }
            return acc;
        }
        auto nbytes = (bits + 7u) / 8u;
        auto* full_ty = b.getIntNTy(nbytes * 8u);
        auto* acc = (llvm::Value*)llvm::ConstantInt::get(full_ty, 0);
        for (auto i = 0u; i < nbytes; ++i) {
            auto [bw, br] = elem_loc(b, wi, rem, i);
            auto* word = read_i32(b, bw, 0);
            if (!is_zero(br)) word = b.CreateLShr(word, b.CreateShl(br, 3));
            auto* part = b.CreateZExt(b.CreateTrunc(word, b.getInt8Ty()), full_ty);
            if (i) part = b.CreateShl(part, i * 8);
            acc = i ? b.CreateOr(acc, part) : part;
        }
        auto* iv = nbytes * 8u == bits ? acc : b.CreateTrunc(acc, b.getIntNTy(bits));
        if (ty->isPointerTy()) return b.CreateIntToPtr(iv, ty);
        return ty->isIntegerTy() ? iv : b.CreateBitCast(iv, ty);
    };

    auto write_scalar = [&](llvm::IRBuilder<>& b, llvm::Value* val, llvm::Value* wi, llvm::Value* rem) {
        auto* ty = val->getType();
        if (ty == s.elem_ty && is_zero(rem)) {
            write_word(b, wi, 0, val);
            return;
        }
        if (!ty->isIntegerTy() && !ty->isFloatingPointTy() && !ty->isPointerTy())
            llvm::report_fatal_error(llvm::Twine{"unsupported scalar store type on local storage: "} + type_str(ty));
        auto bits = ty->isPointerTy() ? 64u : std::uint32_t(dl.getTypeSizeInBits(ty).getFixedValue());
        auto* rc = llvm::dyn_cast<llvm::ConstantInt>(rem);
        if (bits == 1 || bits == 8 || (bits == 16 && rc && rc->getZExtValue() <= 2)) {
            auto width = bits == 1 ? 8u : bits;
            auto* iv = bits == 1 ? b.CreateZExt(val, b.getInt8Ty()) : (ty->isIntegerTy() ? val : b.CreateBitCast(val, b.getIntNTy(width)));
            auto* ins = b.CreateZExt(iv, i32_ty);
            auto* mask = (llvm::Value*)b.getInt32(~((1u << width) - 1u));
            if (!is_zero(rem)) {
                auto* shift = b.CreateShl(rem, 3);
                mask = b.CreateNot(b.CreateShl(b.getInt32((1u << width) - 1u), shift));
                ins = b.CreateShl(ins, shift);
            }
            write_i32(b, wi, 0, b.CreateOr(b.CreateAnd(read_i32(b, wi, 0), mask), ins));
            return;
        }
        if (bits == 32 && is_zero(rem)) {
            write_i32(b, wi, 0, b.CreateBitCast(val, i32_ty));
            return;
        }
        if (bits == 64 && is_zero(rem)) {
            auto* v = (llvm::Value*)nullptr;
            if (ty->isPointerTy()) v = b.CreatePtrToInt(val, b.getInt64Ty());
            else v = ty->isIntegerTy() ? val : b.CreateBitCast(val, b.getInt64Ty());
            write_i32(b, wi, 0, b.CreateTrunc(v, i32_ty));
            write_i32(b, wi, 1, b.CreateTrunc(b.CreateLShr(v, 32), i32_ty));
            return;
        }
        if (bits % 32 == 0 && is_zero(rem) && ty->isIntegerTy()) {
            for (auto w = 0u; w < bits / 32; ++w)
                write_i32(b, wi, w, b.CreateTrunc(w ? b.CreateLShr(val, w * 32) : val, i32_ty));
            return;
        }
        auto nbytes = (bits + 7u) / 8u;
        auto* full_ty = b.getIntNTy(nbytes * 8u);
        auto* iv = (llvm::Value*)nullptr;
        if (ty->isPointerTy()) iv = b.CreatePtrToInt(val, b.getInt64Ty());
        else if (ty->isIntegerTy()) iv = nbytes * 8u == bits ? val : b.CreateZExt(val, full_ty);
        else iv = b.CreateBitCast(val, full_ty);
        for (auto i = 0u; i < nbytes; ++i) {
            auto [bw, br] = elem_loc(b, wi, rem, i);
            auto* byte = b.CreateTrunc(i ? b.CreateLShr(iv, i * 8) : iv, b.getInt8Ty());
            auto* ins = b.CreateZExt(byte, i32_ty);
            auto* mask = (llvm::Value*)b.getInt32(~0xffu);
            if (!is_zero(br)) {
                auto* shift = b.CreateShl(br, 3);
                mask = b.CreateNot(b.CreateShl(b.getInt32(0xffu), shift));
                ins = b.CreateShl(ins, shift);
            }
            write_i32(b, bw, 0, b.CreateOr(b.CreateAnd(read_i32(b, bw, 0), mask), ins));
        }
    };

    auto read_value = [&](this auto&& self, llvm::IRBuilder<>& b, llvm::Type* ty, llvm::Value* wi, llvm::Value* rem) -> llvm::Value* {
        if (auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ty)) {
            auto stride = std::uint32_t(dl.getTypeAllocSize(vt->getElementType()).getFixedValue());
            auto* res = (llvm::Value*)llvm::PoisonValue::get(vt);
            for (auto i = 0u; i < vt->getNumElements(); ++i) {
                auto [ew, er] = elem_loc(b, wi, rem, i * stride);
                res = b.CreateInsertElement(res, self(b, vt->getElementType(), ew, er), b.getInt32(i));
            }
            return res;
        }
        if (auto* at = llvm::dyn_cast<llvm::ArrayType>(ty)) {
            auto stride = std::uint32_t(dl.getTypeAllocSize(at->getElementType()).getFixedValue());
            auto* res = (llvm::Value*)llvm::PoisonValue::get(at);
            for (auto i = 0u; i < at->getNumElements(); ++i) {
                auto [ew, er] = elem_loc(b, wi, rem, i * stride);
                res = b.CreateInsertValue(res, self(b, at->getElementType(), ew, er), {i});
            }
            return res;
        }
        if (auto* st = llvm::dyn_cast<llvm::StructType>(ty)) {
            auto* layout = dl.getStructLayout(st);
            auto* res = (llvm::Value*)llvm::PoisonValue::get(st);
            for (auto i = 0u; i < st->getNumElements(); ++i) {
                auto [ew, er] = elem_loc(b, wi, rem, std::uint32_t(layout->getElementOffset(i)));
                res = b.CreateInsertValue(res, self(b, st->getElementType(i), ew, er), {i});
            }
            return res;
        }
        return read_scalar(b, ty, wi, rem);
    };

    auto write_value = [&](this auto&& self, llvm::IRBuilder<>& b, llvm::Value* val, llvm::Value* wi, llvm::Value* rem) -> void {
        auto* ty = val->getType();
        if (auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ty)) {
            auto stride = std::uint32_t(dl.getTypeAllocSize(vt->getElementType()).getFixedValue());
            for (auto i = 0u; i < vt->getNumElements(); ++i) {
                auto [ew, er] = elem_loc(b, wi, rem, i * stride);
                self(b, b.CreateExtractElement(val, b.getInt32(i)), ew, er);
            }
            return;
        }
        if (auto* at = llvm::dyn_cast<llvm::ArrayType>(ty)) {
            auto stride = std::uint32_t(dl.getTypeAllocSize(at->getElementType()).getFixedValue());
            for (auto i = 0u; i < at->getNumElements(); ++i) {
                auto [ew, er] = elem_loc(b, wi, rem, i * stride);
                self(b, b.CreateExtractValue(val, {i}), ew, er);
            }
            return;
        }
        if (auto* st = llvm::dyn_cast<llvm::StructType>(ty)) {
            auto* layout = dl.getStructLayout(st);
            for (auto i = 0u; i < st->getNumElements(); ++i) {
                auto [ew, er] = elem_loc(b, wi, rem, std::uint32_t(layout->getElementOffset(i)));
                self(b, b.CreateExtractValue(val, {i}), ew, er);
            }
            return;
        }
        write_scalar(b, val, wi, rem);
    };

    for (auto* inst : uses.loads) {
        auto b = llvm::IRBuilder<>{inst};
        auto [wi, rem] = word_index(b, inst->getPointerOperand(), s.root, dl);
        auto* ty = inst->getType();
        auto* res = (llvm::Value*)nullptr;
        if (can_whole(ty, wi, rem)) {
            auto* v = (llvm::Value*)b.CreateAlignedLoad(s.rep_ty, s.rep, s.rep_align);
            res = ty == s.rep_ty ? v : b.CreateBitCast(v, ty);
        } else {
            res = read_value(b, ty, wi, rem);
        }
        inst->replaceAllUsesWith(res);
        inst->eraseFromParent();
    }

    for (auto* inst : uses.stores) {
        auto b = llvm::IRBuilder<>{inst};
        auto [wi, rem] = word_index(b, inst->getPointerOperand(), s.root, dl);
        auto* val = inst->getValueOperand();
        auto* ty = val->getType();
        if (can_whole(ty, wi, rem))
            b.CreateAlignedStore(ty == s.rep_ty ? val : b.CreateBitCast(val, s.rep_ty), s.rep, s.rep_align);
        else
            write_value(b, val, wi, rem);
        inst->eraseFromParent();
    }

    for (auto* inst : uses.lifetimes) inst->eraseFromParent();
    for (auto* inst : llvm::reverse(uses.geps))
        if (inst->use_empty()) inst->eraseFromParent();
}

auto rewrite_alloca(llvm::AllocaInst* ai, llvm::Function& fn, llvm::DataLayout const& dl) -> llvm::AllocaInst* {
    auto uses = collect_uses(ai, fn);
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

    rewrite_storage({ai, rep, rep_ty, elem_ty, rep_align, num_words, promotable}, *uses, dl);
    ai->eraseFromParent();
    return promotable ? rep : nullptr;
}

auto rewrite_payload(llvm::GlobalVariable& gv, llvm::Function& fn, llvm::DataLayout const& dl) -> void {
    gv.removeDeadConstantUsers();
    auto uses = collect_uses(&gv, fn);
    if (!uses || (uses->loads.empty() && uses->stores.empty())) return;
    auto* rep_ty = llvm::cast<llvm::ArrayType>(gv.getValueType());
    rewrite_storage({&gv, &gv, rep_ty, rep_ty->getElementType(), llvm::Align{4}, rep_ty->getNumElements(), false}, *uses, dl);
    gv.removeDeadConstantUsers();
}

}

auto Alloca_Pass::run(llvm::Function& fn, llvm::FunctionAnalysisManager&) -> llvm::PreservedAnalyses {
    for (auto& cur : llvm::instructions(fn)) {
        auto* ty = llvm::dyn_cast<llvm::PointerType>(cur.getType());
        if (!ty) continue;
        auto as = ty->getAddressSpace();
        if (as != 0 && as != addrspace_callable) continue;
        if (llvm::isa<llvm::PHINode>(&cur) || llvm::isa<llvm::SelectInst>(&cur))
            llvm::report_fatal_error("unsupported local pointer phi/select");
    }

    auto& dl = fn.getDataLayout();
    auto allocas = llvm::SmallVector<llvm::AllocaInst*, 16>{};
    for (auto& cur : llvm::instructions(fn))
        if (auto* inst = llvm::dyn_cast<llvm::AllocaInst>(&cur)) allocas.push_back(inst);

    auto promotable = llvm::SmallVector<llvm::AllocaInst*, 16>{};
    for (auto* ai : allocas)
        if (auto* rep = rewrite_alloca(ai, fn, dl); rep && llvm::isAllocaPromotable(rep)) promotable.push_back(rep);
    if (!promotable.empty()) {
        auto dt = llvm::DominatorTree{fn};
        llvm::PromoteMemToReg(promotable, dt);
    }

    for (auto& gv : fn.getParent()->globals())
        if (gv.getAddressSpace() == addrspace_callable) rewrite_payload(gv, fn, dl);
    return llvm::PreservedAnalyses::none();
}

}
