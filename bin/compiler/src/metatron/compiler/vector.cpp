#include <metatron/compiler/vector.hpp>
#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <algorithm>

namespace mttr {

namespace {

auto isv1(llvm::Type* ty) -> bool {
    auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ty);
    return vt && vt->getNumElements() == 1;
}

auto scalarize(llvm::Function& fn) -> bool {
    auto scalars = llvm::DenseMap<llvm::Value*, llvm::Value*>{};
    auto dead = llvm::SmallVector<llvm::Instruction*, 16>{};
    auto changed = false;

    auto to_scalar = [&](llvm::IRBuilder<>& b, llvm::Value* v) -> llvm::Value* {
        if (auto it = scalars.find(v); it != scalars.end()) return it->second;
        auto* elem_ty = llvm::cast<llvm::FixedVectorType>(v->getType())->getElementType();
        if (llvm::isa<llvm::PoisonValue>(v)) return llvm::PoisonValue::get(elem_ty);
        if (llvm::isa<llvm::UndefValue>(v)) return llvm::UndefValue::get(elem_ty);
        if (auto* c = llvm::dyn_cast<llvm::Constant>(v)) return c->getAggregateElement(0u);
        return b.CreateExtractElement(v, b.getInt32(0));
    };

    for (auto& inst : llvm::instructions(fn)) {
        if (!isv1(inst.getType())) continue;
        auto* elem_ty = llvm::cast<llvm::FixedVectorType>(inst.getType())->getElementType();
        auto b = llvm::IRBuilder<>{&inst};
        if (auto* ld = llvm::dyn_cast<llvm::LoadInst>(&inst)) {
            auto* s = b.CreateAlignedLoad(elem_ty, ld->getPointerOperand(), ld->getAlign(), ld->isVolatile());
            s->copyMetadata(*ld);
            scalars[ld] = s;
            dead.push_back(ld);
            changed = true;
        } else if (auto* ins = llvm::dyn_cast<llvm::InsertElementInst>(&inst)) {
            scalars[ins] = ins->getOperand(1);
            dead.push_back(ins);
            changed = true;
        } else if (auto* bc = llvm::dyn_cast<llvm::BitCastInst>(&inst)) {
            auto* src = isv1(bc->getSrcTy()) ? to_scalar(b, bc->getOperand(0)) : bc->getOperand(0);
            scalars[bc] = src->getType() == elem_ty ? src : b.CreateBitCast(src, elem_ty);
            dead.push_back(bc);
            changed = true;
        } else if (auto* sh = llvm::dyn_cast<llvm::ShuffleVectorInst>(&inst)) {
            auto idx = sh->getMaskValue(0);
            auto* s = static_cast<llvm::Value*>(nullptr);
            if (idx < 0) {
                s = llvm::PoisonValue::get(elem_ty);
            } else {
                auto* src_vt = llvm::cast<llvm::FixedVectorType>(sh->getOperand(0)->getType());
                auto n = int(src_vt->getNumElements());
                auto* op = idx < n ? sh->getOperand(0) : sh->getOperand(1);
                auto lane = idx < n ? idx : idx - n;
                s = n == 1 ? to_scalar(b, op) : b.CreateExtractElement(op, b.getInt32(lane));
            }
            scalars[sh] = s;
            dead.push_back(sh);
            changed = true;
        }
    }

    auto consumers = llvm::SmallVector<llvm::Instruction*, 16>{};
    for (auto& inst : llvm::instructions(fn)) {
        if (auto* ext = llvm::dyn_cast<llvm::ExtractElementInst>(&inst); ext && isv1(ext->getVectorOperandType()))
            consumers.push_back(ext);
        else if (auto* st = llvm::dyn_cast<llvm::StoreInst>(&inst); st && isv1(st->getValueOperand()->getType()))
            consumers.push_back(st);
        else if (auto* bc = llvm::dyn_cast<llvm::BitCastInst>(&inst); bc && isv1(bc->getSrcTy()) && !isv1(bc->getType()))
            consumers.push_back(bc);
        else if (auto* sh = llvm::dyn_cast<llvm::ShuffleVectorInst>(&inst); sh && isv1(sh->getOperand(0)->getType()) && !isv1(sh->getType()))
            consumers.push_back(sh);
    }

    for (auto* inst : consumers) {
        auto b = llvm::IRBuilder<>{inst};
        if (auto* ext = llvm::dyn_cast<llvm::ExtractElementInst>(inst)) {
            ext->replaceAllUsesWith(to_scalar(b, ext->getVectorOperand()));
            dead.push_back(ext);
            changed = true;
        } else if (auto* st = llvm::dyn_cast<llvm::StoreInst>(inst)) {
            auto* rep = b.CreateAlignedStore(to_scalar(b, st->getValueOperand()), st->getPointerOperand(), st->getAlign(), st->isVolatile());
            rep->copyMetadata(*st);
            dead.push_back(st);
            changed = true;
        } else if (auto* bc = llvm::dyn_cast<llvm::BitCastInst>(inst)) {
            auto* s = to_scalar(b, bc->getOperand(0));
            bc->replaceAllUsesWith(s->getType() == bc->getType() ? s : b.CreateBitCast(s, bc->getType()));
            dead.push_back(bc);
            changed = true;
        } else if (auto* sh = llvm::dyn_cast<llvm::ShuffleVectorInst>(inst)) {
            auto* dst_ty = llvm::cast<llvm::FixedVectorType>(sh->getType());
            auto mask = sh->getShuffleMask();
            auto* a = to_scalar(b, sh->getOperand(0));
            auto* rep = static_cast<llvm::Value*>(nullptr);
            if (std::ranges::all_of(mask, [](int i) { return i == 0; })) {
                auto* v = b.CreateInsertElement(llvm::PoisonValue::get(dst_ty), a, b.getInt32(0));
                rep = b.CreateShuffleVector(v, llvm::SmallVector<int, 4>(mask.size(), 0));
            } else {
                auto* bv = std::ranges::any_of(mask, [](int i) { return i == 1; }) ? to_scalar(b, sh->getOperand(1)) : nullptr;
                rep = llvm::PoisonValue::get(dst_ty);
                for (auto i = 0u; i < mask.size(); ++i) {
                    if (mask[i] == 0) rep = b.CreateInsertElement(rep, a, b.getInt32(i));
                    else if (mask[i] == 1) rep = b.CreateInsertElement(rep, bv, b.getInt32(i));
                }
            }
            sh->replaceAllUsesWith(rep);
            dead.push_back(sh);
            changed = true;
        }
    }

    for (auto it = dead.rbegin(); it != dead.rend(); ++it)
        if ((*it)->use_empty()) (*it)->eraseFromParent();

    return changed;
}

}

auto Legalize_Vector_Pass::run(llvm::Function& fn, llvm::FunctionAnalysisManager&) -> llvm::PreservedAnalyses {
    return scalarize(fn) ? llvm::PreservedAnalyses::none() : llvm::PreservedAnalyses::all();
}

}
