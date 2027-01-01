#include <metatron/compiler/shader.hpp>
#include <metatron/compiler/compile.hpp>
#include <llvm/ADT/ArrayRef.h>
#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/ADT/StringRef.h>
#include <llvm/ADT/Twine.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/GlobalVariable.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Module.h>
#include <llvm/Support/Alignment.h>
#include <llvm/Support/ErrorHandling.h>
#include <algorithm>
#include <cstdint>
#include <tuple>

namespace mttr {

namespace {

auto attr(llvm::Function const& fn, llvm::StringRef name) -> llvm::StringRef {
    return fn.hasFnAttribute(name) ? fn.getFnAttribute(name).getValueAsString() : llvm::StringRef{};
}

auto parse(llvm::StringRef s) -> std::uint32_t {
    auto v = 0u;
    if (s.getAsInteger(10, v)) llvm::report_fatal_error(llvm::Twine{"invalid integer in mttr attribute: "} + s);
    return v;
}

auto builtin(llvm::Module& mod, llvm::StringRef name, llvm::Type* ret, llvm::ArrayRef<llvm::Type*> args = {}, bool pure = false) -> llvm::Function* {
    auto* fn = llvm::cast<llvm::Function>(mod.getOrInsertFunction(name, llvm::FunctionType::get(ret, args, false)).getCallee());
    fn->addFnAttr("mttr.kind", "builtin");
    fn->addFnAttr("mttr.key", name);
    if (pure) fn->setDoesNotAccessMemory();
    return fn;
}

auto payload(llvm::Module& mod, std::uint32_t bytes, llvm::Twine name) -> llvm::GlobalVariable* {
    auto* arr_ty = llvm::ArrayType::get(llvm::Type::getInt32Ty(mod.getContext()), std::max(1u, (bytes + 3u) / 4u));
    auto* gv = new llvm::GlobalVariable{
        mod, arr_ty, false, llvm::GlobalValue::ExternalLinkage,
        nullptr, name, nullptr, llvm::GlobalValue::NotThreadLocal, addrspace_callable
    };
    gv->setAlignment(llvm::Align{4});
    return gv;
}

auto bind(llvm::IRBuilder<>& b, llvm::Module& mod, llvm::Argument* ray_arg, llvm::Argument* prim_arg, llvm::Argument* data_arg) -> void {
    if (!ray_arg->use_empty()) {
        auto* f32_ty = b.getFloatTy();
        auto* v3_ty = llvm::FixedVectorType::get(f32_ty, 3);
        auto* arr_ty = llvm::ArrayType::get(f32_ty, 6);
        auto* ray_slot = b.CreateAlloca(arr_ty);
        ray_slot->setAlignment(llvm::Align{4});
        auto* orig = b.CreateCall(builtin(mod, "mttr.rt.object_ray_origin", v3_ty, {}, true));
        auto* dir = b.CreateCall(builtin(mod, "mttr.rt.object_ray_direction", v3_ty, {}, true));
        for (auto i = 0u; i < 3u; ++i) {
            b.CreateAlignedStore(b.CreateExtractElement(orig, b.getInt32(i)), b.CreateInBoundsGEP(arr_ty, ray_slot, {b.getInt32(0), b.getInt32(i)}), llvm::Align{4});
            b.CreateAlignedStore(b.CreateExtractElement(dir, b.getInt32(i)), b.CreateInBoundsGEP(arr_ty, ray_slot, {b.getInt32(0), b.getInt32(i + 3u)}), llvm::Align{4});
        }
        ray_arg->replaceAllUsesWith(b.CreateAddrSpaceCast(ray_slot, ray_arg->getType()));
    }
    if (!prim_arg->use_empty())
        prim_arg->replaceAllUsesWith(b.CreateCall(builtin(mod, "mttr.rt.primitive_id", b.getInt32Ty(), {}, true)));
    if (!data_arg->use_empty())
        data_arg->replaceAllUsesWith(b.CreateCall(builtin(mod, "mttr.rt.shader_record", data_arg->getType(), {}, true)));
}

auto sbt(
    llvm::IRBuilder<>& b,
    llvm::GlobalVariable* gv,
    llvm::Value* elem_idx,
    llvm::Module& mod,
    llvm::DenseMap<llvm::GlobalVariable*, llvm::GlobalVariable*>& sbt_tables,
    llvm::SmallPtrSetImpl<llvm::GlobalVariable*>& dead_tables
) -> std::tuple<llvm::Value*, std::uint32_t> {
    if (!gv || !gv->isConstant() || !gv->hasInitializer())
        llvm::report_fatal_error("expected constant global table in device::pipeline::invoke");

    auto* init = gv->getInitializer();
    while (auto* cs = llvm::dyn_cast<llvm::ConstantStruct>(init)) {
        if (cs->getNumOperands() != 1) break;
        init = cs->getOperand(0);
    }
    auto* ca = llvm::dyn_cast<llvm::ConstantArray>(init);
    if (!ca || ca->getNumOperands() == 0)
        llvm::report_fatal_error("expected constant array of mttr::visible functions");

    auto* i32_ty = b.getInt32Ty();
    auto vals = llvm::SmallVector<llvm::Constant*, 16>{};
    auto bytes = 0u;
    auto sized = false;
    for (auto i = 0u; i < ca->getNumOperands(); ++i) {
        auto* op = ca->getOperand(i)->stripPointerCasts();
        if (llvm::isa<llvm::ConstantPointerNull>(op)) {
            vals.push_back(llvm::ConstantInt::get(i32_ty, 0u));
            continue;
        }
        auto* fn = llvm::dyn_cast<llvm::Function>(op);
        if (!fn || attr(*fn, "mttr.kind") != "visible")
            llvm::report_fatal_error("dispatch table contains non-visible function");
        auto cur = parse(attr(*fn, "mttr.payload"));
        if (!sized) {
            bytes = cur;
            sized = true;
        } else if (cur != bytes) {
            llvm::report_fatal_error("mismatched mttr.payload in dispatch table");
        }
        vals.push_back(llvm::ConstantInt::get(i32_ty, parse(attr(*fn, "mttr.sbt"))));
    }
    if (!sized)
        llvm::report_fatal_error("dispatch table contains no mttr::visible functions");

    dead_tables.insert(gv);
    auto* tbl = sbt_tables.lookup(gv);
    if (!tbl) {
        auto* arr_ty = llvm::ArrayType::get(i32_ty, vals.size());
        tbl = mod.getOrInsertGlobal((gv->getName() + ".sbt").str(), arr_ty);
        tbl->setConstant(true);
        tbl->setLinkage(llvm::GlobalValue::InternalLinkage);
        tbl->setInitializer(llvm::ConstantArray::get(arr_ty, vals));
        tbl->setAlignment(llvm::Align{4});
        tbl->setUnnamedAddr(llvm::GlobalValue::UnnamedAddr::Global);
        sbt_tables[gv] = tbl;
    }

    auto* ptr = b.CreateInBoundsGEP(tbl->getValueType(), tbl, {b.getInt32(0), elem_idx});
    return {b.CreateAlignedLoad(i32_ty, ptr, llvm::Align{4}), bytes};
}

namespace lower {

auto dispatch(llvm::Function& fn, bool raygen) -> void {
    auto dim = parse(attr(fn, "mttr.dim"));
    fn.removeFnAttr(llvm::Attribute::Memory);
    auto& mod = *fn.getParent();
    auto b = llvm::IRBuilder<>{&*fn.getEntryBlock().getFirstInsertionPt()};
    auto* i32_ty = b.getInt32Ty();
    auto* v3_ty = llvm::FixedVectorType::get(i32_ty, 3);

    if (auto* arg = fn.getArg(0); !arg->use_empty())
        arg->replaceAllUsesWith(b.CreateCall(builtin(mod, "mttr.rt.push_ctx", arg->getType(), {}, true)));

    auto vec = [&](llvm::Argument* arg, llvm::StringRef name) {
        if (arg->use_empty()) return;
        auto* v = b.CreateCall(builtin(mod, name, v3_ty, {}, true));
        if (dim == 1) {
            arg->replaceAllUsesWith(b.CreateExtractElement(v, b.getInt32(0)));
            return;
        }
        auto* arr_ty = llvm::ArrayType::get(i32_ty, dim);
        auto* slot = b.CreateAlloca(arr_ty);
        slot->setAlignment(std::max(llvm::Align{4}, fn.getParamAlign(arg->getArgNo()).valueOrOne()));
        for (auto i = 0u; i < dim; ++i)
            b.CreateAlignedStore(b.CreateExtractElement(v, b.getInt32(i)), b.CreateInBoundsGEP(arr_ty, slot, {b.getInt32(0), b.getInt32(i)}), llvm::Align{4});
        arg->replaceAllUsesWith(slot);
    };

    vec(fn.getArg(1), raygen ? "mttr.rt.launch_id" : "mttr.rt.global_id");
    if (!raygen) vec(fn.getArg(2), "mttr.rt.workgroup_size");
}

auto visible(llvm::Function& fn) -> void {
    auto bytes = parse(attr(fn, "mttr.payload"));
    fn.removeFnAttr(llvm::Attribute::Memory);
    auto b = llvm::IRBuilder<>{&*fn.getEntryBlock().getFirstInsertionPt()};
    auto* gv = payload(*fn.getParent(), bytes, "mttr.callable.in");
    if (auto* arg = fn.getArg(0); !arg->use_empty())
        arg->replaceAllUsesWith(b.CreateAddrSpaceCast(gv, arg->getType()));
}

auto anyhit(llvm::Function& fn) -> void {
    if (fn.arg_size() != 4) llvm::report_fatal_error("unexpected mttr::anyhit signature");
    fn.removeFnAttr(llvm::Attribute::Memory);
    auto& mod = *fn.getParent();
    auto b = llvm::IRBuilder<>{&*fn.getEntryBlock().getFirstInsertionPt()};
    bind(b, mod, fn.getArg(0), fn.getArg(1), fn.getArg(3));
    if (auto* arg = fn.getArg(2); !arg->use_empty()) {
        auto* v2_ty = llvm::FixedVectorType::get(b.getFloatTy(), 2);
        auto* bary_slot = b.CreateAlloca(v2_ty);
        bary_slot->setAlignment(llvm::Align{8});
        b.CreateAlignedStore(b.CreateCall(builtin(mod, "mttr.rt.hit_attribute", v2_ty, {}, true)), bary_slot, llvm::Align{8});
        arg->replaceAllUsesWith(b.CreateAddrSpaceCast(bary_slot, arg->getType()));
    }
}

auto intersection(llvm::Function& fn) -> void {
    if (fn.arg_size() != 4 || !fn.hasParamAttribute(0, llvm::Attribute::StructRet))
        llvm::report_fatal_error("unexpected mttr::intersection signature");
    fn.removeFnAttr(llvm::Attribute::Memory);
    auto& mod = *fn.getParent();
    auto& ctx = mod.getContext();
    auto eb = llvm::IRBuilder<>{&*fn.getEntryBlock().getFirstInsertionPt()};

    auto* hit_slot = eb.CreateAlloca(fn.getParamStructRetType(0));
    hit_slot->setAlignment(llvm::Align{8});
    fn.getArg(0)->replaceAllUsesWith(hit_slot);
    bind(eb, mod, fn.getArg(1), fn.getArg(2), fn.getArg(3));

    auto rets = llvm::SmallVector<llvm::ReturnInst*, 4>{};
    for (auto& bb : fn)
        if (auto* ret = llvm::dyn_cast<llvm::ReturnInst>(bb.getTerminator())) rets.push_back(ret);

    auto* f32_ty = llvm::Type::getFloatTy(ctx);
    auto* v2_ty = llvm::FixedVectorType::get(f32_ty, 2);
    auto* i1_ty = llvm::Type::getInt1Ty(ctx);
    auto* tmin_fn = builtin(mod, "mttr.rt.ray_tmin", f32_ty, {}, true);
    auto* tmax_fn = builtin(mod, "mttr.rt.ray_tmax", f32_ty, {}, false);
    auto* report_fn = builtin(mod, "mttr.rt.report_intersection", llvm::Type::getVoidTy(ctx), {v2_ty, f32_ty, i1_ty});

    for (auto* ret : rets) {
        auto b = llvm::IRBuilder<>{ret};
        auto* bary = b.CreateAlignedLoad(v2_ty, hit_slot, llvm::Align{8});
        auto* t = b.CreateAlignedLoad(f32_ty, b.CreateInBoundsGEP(b.getInt8Ty(), hit_slot, b.getInt64(8)), llvm::Align{4});
        auto* front = b.CreateTrunc(b.CreateAlignedLoad(b.getInt8Ty(), b.CreateInBoundsGEP(b.getInt8Ty(), hit_slot, b.getInt64(12)), llvm::Align{4}), i1_ty);
        auto* ok = b.CreateAnd(b.CreateFCmpOGE(t, b.CreateCall(tmin_fn)), b.CreateFCmpOLE(t, b.CreateCall(tmax_fn)));

        auto* cur = ret->getParent();
        auto* done = cur->splitBasicBlock(ret, "intr.done");
        auto* report = llvm::BasicBlock::Create(ctx, "intr.report", &fn, done);
        cur->getTerminator()->eraseFromParent();
        llvm::IRBuilder<>{cur}.CreateCondBr(ok, report, done);

        auto rb = llvm::IRBuilder<>{report};
        rb.CreateCall(report_fn, {bary, t, front});
        rb.CreateBr(done);
    }
}

auto calls(llvm::Function& fn) -> void {
    auto& mod = *fn.getParent();
    auto& ctx = mod.getContext();

    auto visible_calls = llvm::SmallVector<llvm::CallBase*, 8>{};
    for (auto& cur : llvm::instructions(fn)) {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&cur);
        if (!call) continue;
        auto* callee = call->getCalledFunction();
        if (!callee) llvm::report_fatal_error("unsupported indirect call");
        if (attr(*callee, "mttr.kind") == "visible" || attr(*callee, "mttr.key") == "mttr::core::device::pipeline::invoke")
            visible_calls.push_back(call);
    }
    if (visible_calls.empty()) return;

    auto out_slots = llvm::DenseMap<std::uint32_t, llvm::GlobalVariable*>{};
    auto sbt_tables = llvm::DenseMap<llvm::GlobalVariable*, llvm::GlobalVariable*>{};
    auto dead_tables = llvm::SmallPtrSet<llvm::GlobalVariable*, 8>{};
    auto dead_casts = llvm::SmallVector<llvm::Instruction*, 8>{};
    auto next_loc = 0u;

    auto* i32_ty = llvm::Type::getInt32Ty(ctx);
    auto* exec_fn = builtin(mod, "mttr.callable.exec", llvm::Type::getVoidTy(ctx), {i32_ty, llvm::PointerType::get(ctx, addrspace_callable)});

    for (auto* call : visible_calls) {
        auto b = llvm::IRBuilder<>{call};
        auto* callee = call->getCalledFunction();
        auto [sbt_idx, bytes, arg_idx] = [&]() -> std::tuple<llvm::Value*, std::uint32_t, std::uint32_t> {
            if (attr(*callee, "mttr.kind") == "visible")
                return {b.getInt32(parse(attr(*callee, "mttr.sbt"))), parse(attr(*callee, "mttr.payload")), 0u};
            auto* raw = call->getArgOperand(0);
            if (auto* inst = llvm::dyn_cast<llvm::Instruction>(raw)) dead_casts.push_back(inst);
            auto* gv = llvm::dyn_cast<llvm::GlobalVariable>(raw->stripPointerCasts());
            auto [idx, sz] = sbt(b, gv, call->getArgOperand(1), mod, sbt_tables, dead_tables);
            return {idx, sz, 2u};
        }();

        auto words = std::max(1u, (bytes + 3u) / 4u);
        auto*& gv = out_slots[words];
        if (!gv) gv = payload(mod, bytes, llvm::Twine{"mttr.callable.out."} + llvm::Twine{next_loc++});

        auto* arg = call->getArgOperand(arg_idx);
        b.CreateMemCpy(gv, llvm::Align{4}, arg, llvm::Align{4}, bytes);
        b.CreateCall(exec_fn, {sbt_idx, gv});
        b.CreateMemCpy(arg, llvm::Align{4}, gv, llvm::Align{4}, bytes);
        call->eraseFromParent();
    }

    for (auto* inst : dead_casts)
        if (inst->use_empty()) inst->eraseFromParent();
    for (auto* gv : dead_tables) {
        gv->removeDeadConstantUsers();
        if (gv->use_empty()) gv->eraseFromParent();
    }
}

}

}

auto Shader_Pass::run(llvm::Function& fn, llvm::FunctionAnalysisManager&) -> llvm::PreservedAnalyses {
    auto kind = attr(fn, "mttr.kind");
    if (kind == "kernel") {
        lower::dispatch(fn, false);
    } else if (kind == "raygen") {
        lower::dispatch(fn, true);
        lower::calls(fn);
    } else if (kind == "visible") {
        lower::visible(fn);
    } else if (kind == "anyhit") {
        lower::anyhit(fn);
    } else if (kind == "intersection") {
        lower::intersection(fn);
    } else {
        return llvm::PreservedAnalyses::all();
    }
    return llvm::PreservedAnalyses::none();
}

}
