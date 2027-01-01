#include <metatron/compiler/cfg.hpp>
#include <metatron/compiler/compile.hpp>
#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/ADT/Twine.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DataLayout.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/GetElementPtrTypeIterator.h>
#include <llvm/IR/GlobalVariable.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/IR/Intrinsics.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Operator.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Support/raw_ostream.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <format>
#include <iterator>
#include <numeric>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace mttr {

namespace {

auto constexpr preamble_bytes = std::to_array<unsigned char>({
#embed "preamble.metal"
});

struct Loop final {
    llvm::BasicBlock* hdr = nullptr;
    llvm::BasicBlock* exit = nullptr;
    llvm::BasicBlock* latch = nullptr;
    bool use_do = false;
    std::string flag{};
};

struct Pointer final {
    llvm::Type* elem = nullptr;
    std::string space{}; // "thread" or "constant"
};

struct Builder final {
    llvm::DataLayout const& dl;
    Kind kind;
    cfg::Plan const& plan;

    std::string types{};
    std::string decls{};
    std::string vars{};
    std::string body{};

    llvm::DenseMap<llvm::Type*, std::string> aggregates{};
    llvm::DenseMap<llvm::Value*, std::string> values{};
    llvm::DenseMap<llvm::Value*, Pointer> ptrs{};
    llvm::SmallPtrSet<llvm::BasicBlock*, 32> visited{};

    std::uint32_t next_type = 0;
    std::uint32_t next_val = 0;
    std::uint32_t next_tmp = 0;
    std::uint32_t next_loop = 0;
    std::uint32_t indent = 1;

    auto line(std::string_view s) -> void;
    template<typename... Args>
    auto line(std::format_string<Args...> fmt, Args&&... args) -> void requires(sizeof...(Args) > 0);
    auto block(std::string_view head, auto&& fn) -> void;
    auto static join(std::uint32_t n, auto&& fn) -> std::string;
    auto static offset(std::string_view addr, std::uint64_t off, std::uint64_t align) -> std::tuple<std::string, std::uint64_t>;

    auto scalar(llvm::Type* ty, bool is_signed = false) -> std::string;
    auto type(llvm::Type* ty, bool is_signed = false) -> std::string;
    auto scast(llvm::Type* ty, std::string_view expr) -> std::string;
    auto ucast(llvm::Type* ty, std::string_view expr) -> std::string;
    auto constant(llvm::Constant* c, bool in_global = false) -> std::string;
    auto value(llvm::Value* v) -> std::string;
    auto tmp() -> std::string;

    auto globals(llvm::Module& mod) -> void;
    auto locals(llvm::Function& fn) -> void;

    auto deref(llvm::Value* ptr, llvm::Type* want) -> std::string;
    auto load(std::string_view addr, llvm::Type* ty, std::uint64_t align) -> std::string;
    auto store(std::string_view addr, std::string_view expr, llvm::Type* ty, std::uint64_t align) -> void;
    auto gepbda(llvm::GEPOperator* gi) -> std::string;
    auto gepstack(llvm::GEPOperator* gi) -> std::string;

    auto image(llvm::CallInst* call, llvm::StringRef key, std::string_view dst) -> void;
    auto accel(llvm::CallInst* call, llvm::StringRef key, std::string_view dst) -> void;
    auto subgroup(llvm::CallInst* call, llvm::StringRef key, std::string_view dst) -> void;
    auto atomic(llvm::CallInst* call, llvm::StringRef key, std::string_view dst) -> void;
    auto math(llvm::CallInst* call, llvm::StringRef key, std::string_view dst) -> void;
    auto shader(llvm::CallInst* call, llvm::StringRef key, std::string_view dst) -> void;
    auto builtin(llvm::CallInst* call, llvm::StringRef key, std::string_view dst) -> void;
    auto intrinsic(llvm::IntrinsicInst* call, std::string_view dst) -> void;
    auto cast(llvm::CastInst* ci, std::string_view dst) -> void;
    auto binary(llvm::BinaryOperator* bo, std::string_view dst) -> void;
    auto cmp(llvm::CmpInst* ci, std::string_view dst) -> void;
    auto vector(llvm::Instruction* cur, std::string_view dst) -> void;
    auto lower(llvm::Instruction& cur) -> void;

    auto phis(llvm::BasicBlock* from, llvm::BasicBlock* to) -> void;
    auto ret(llvm::ReturnInst* inst) -> void;
    auto jump(llvm::BasicBlock* from, llvm::BasicBlock* target, llvm::BasicBlock* stop, Loop const& cur) -> void;
    auto loop(llvm::BasicBlock* hdr, Loop const& outer) -> void;
    auto region(llvm::BasicBlock* start, llvm::BasicBlock* stop, Loop const& cur) -> void;

    auto name(llvm::Function& fn) const -> std::string;
    auto signature(llvm::Function& fn) -> std::string;
    auto finish(llvm::Function& fn) -> std::string;
};

auto Builder::line(std::string_view s) -> void {
    body.append(indent * 4u, ' ');
    body += s;
    body += '\n';
}

template<typename... Args>
auto Builder::line(std::format_string<Args...> fmt, Args&&... args) -> void requires(sizeof...(Args) > 0) {
    body.append(indent * 4u, ' ');
    std::format_to(std::back_inserter(body), fmt, std::forward<Args>(args)...);
    body += '\n';
}

auto Builder::block(std::string_view head, auto&& fn) -> void {
    line(head);
    ++indent;
    fn();
    --indent;
    line("}");
}

auto Builder::join(std::uint32_t n, auto&& fn) -> std::string {
    auto out = std::string{};
    for (auto i = 0u; i < n; ++i) {
        if (i) out += ", ";
        out += fn(i);
    }
    return out;
}

auto Builder::offset(std::string_view addr, std::uint64_t off, std::uint64_t align) -> std::tuple<std::string, std::uint64_t> {
    return {off ? std::format("(({}) + {}ull)", addr, off) : std::string{addr}, std::gcd(align, off ? off : align)};
}

auto Builder::tmp() -> std::string {
    return std::format("_t{}", next_tmp++);
}

auto Builder::scalar(llvm::Type* ty, bool is_signed) -> std::string {
    if (ty->isVoidTy()) return "void";
    if (auto* it = llvm::dyn_cast<llvm::IntegerType>(ty)) {
        switch (it->getBitWidth()) {
        case 1:
            return "bool";
        case 8:
            return is_signed ? "int8_t" : "uint8_t";
        case 16:
            return is_signed ? "int16_t" : "uint16_t";
        case 32:
            return is_signed ? "int32_t" : "uint32_t";
        case 64:
            return is_signed ? "int64_t" : "uint64_t";
        default:
            llvm::report_fatal_error(llvm::Twine{"unsupported integer bitwidth: "} + llvm::Twine{it->getBitWidth()});
        }
    }
    if (ty->isHalfTy()) return "half";
    if (ty->isFloatTy()) return "float";
    if (ty->isDoubleTy()) llvm::report_fatal_error("double (f64) is not supported in Metal 3");
    if (ty->isPointerTy()) return "uint64_t";
    llvm::report_fatal_error("unsupported scalar LLVM type in Metal emitter");
}

auto Builder::type(llvm::Type* ty, bool is_signed) -> std::string {
    if (ty->isVoidTy() || ty->isIntegerTy() || ty->isFloatingPointTy() || ty->isPointerTy())
        return scalar(ty, is_signed);

    auto array = [&](llvm::Type* et, std::uint64_t n) -> std::string {
        if (auto it = aggregates.find(ty); it != aggregates.end()) {
            auto& [_, name] = *it;
            return name;
        }
        auto name = std::format("_a{}", next_type++);
        auto et_s = type(et);
        aggregates[ty] = name;
        types += std::format("struct {} {{ {} e[{}]; }};\n", name, et_s, std::max(std::uint64_t{1}, n));
        return name;
    };

    if (auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ty)) {
        auto n = vt->getNumElements();
        auto* et = vt->getElementType();
        if (n == 1) return scalar(et, is_signed);
        if (n <= 4) return std::format("vec<{}, {}>", scalar(et, is_signed), n);
        return array(et, n);
    }
    if (auto* at = llvm::dyn_cast<llvm::ArrayType>(ty)) return array(at->getElementType(), at->getNumElements());
    if (auto* st = llvm::dyn_cast<llvm::StructType>(ty)) {
        if (auto it = aggregates.find(ty); it != aggregates.end()) {
            auto& [_, name] = *it;
            return name;
        }
        auto name = std::format("_s{}", next_type++);
        auto fields = std::string{};
        for (auto i = 0u; i < st->getNumElements(); ++i)
            fields += std::format("    {} f{};\n", type(st->getElementType(i)), i);
        if (fields.empty()) fields = "    uint8_t _pad;\n";
        aggregates[ty] = name;
        types += std::format("struct {} {{\n{}}};\n", name, fields);
        return name;
    }
    llvm::report_fatal_error("unsupported LLVM type in Metal emitter");
}

auto Builder::scast(llvm::Type* ty, std::string_view expr) -> std::string {
    if (!ty->isIntOrIntVectorTy() || ty->isIntOrIntVectorTy(1)) return std::string{expr};
    return std::format("{}({})", type(ty, true), expr);
}

auto Builder::ucast(llvm::Type* ty, std::string_view expr) -> std::string {
    if (!ty->isIntOrIntVectorTy() || ty->isIntOrIntVectorTy(1)) return std::string{expr};
    return std::format("{}({})", type(ty, false), expr);
}

auto Builder::constant(llvm::Constant* c, bool in_global) -> std::string {
    auto* ty = c->getType();
    auto tn = type(ty);
    if (llvm::isa<llvm::UndefValue>(c) || llvm::isa<llvm::ConstantAggregateZero>(c)) {
        if (ty->isIntegerTy(1)) return "false";
        if (ty->isIntegerTy() || ty->isPointerTy()) return std::format("{}(0)", tn);
        if (ty->isFloatingPointTy()) return std::format("{}(0.0f)", tn);
        return std::format("{}{{}}", tn);
    }
    if (llvm::isa<llvm::ConstantPointerNull>(c)) {
        if (auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ty); vt && vt->getNumElements() > 1)
            return std::format("{}(0ull)", tn);
        return "0ull";
    }
    if (auto* ci = llvm::dyn_cast<llvm::ConstantInt>(c)) {
        auto bits = ci->getBitWidth();
        auto v = ci->getZExtValue();
        auto s = std::string{};
        if (bits == 1) s = ci->isOne() ? "true" : "false";
        else if (bits == 8) s = std::format("uint8_t({}u)", v);
        else if (bits == 16) s = std::format("uint16_t({}u)", v);
        else if (bits == 32) s = std::format("{}u", std::uint32_t(v));
        else if (bits == 64) s = std::format("{}ull", v);
        else llvm::report_fatal_error("unsupported constant int bitwidth");
        if (auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ty); vt && vt->getNumElements() > 1)
            return std::format("{}({})", tn, s);
        return s;
    }
    if (auto* cf = llvm::dyn_cast<llvm::ConstantFP>(c)) {
        auto* st = ty->getScalarType();
        auto bits = cf->getValueAPF().bitcastToAPInt().getZExtValue();
        auto s = std::string{};
        auto hex_fp = [](float f) -> std::string {
            return std::format("{}0x{:a}f", std::signbit(f) ? "-" : "", std::fabs(f));
        };
        if (st->isFloatTy()) {
            s = hex_fp(std::bit_cast<float>(std::uint32_t(bits)));
        } else if (st->isHalfTy()) {
            auto f = cf->getValueAPF().convertToFloat();
            s = in_global ? std::format("half({})", hex_fp(f)) : std::format("as_type<half>(uint16_t(0x{:04x}u))", std::uint16_t(bits));
        } else {
            llvm::report_fatal_error("double constant is not supported in Metal 3");
        }
        if (auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ty); vt && vt->getNumElements() > 1)
            return std::format("{}({})", tn, s);
        return s;
    }
    if (llvm::isa<llvm::ConstantDataSequential>(c) || llvm::isa<llvm::ConstantAggregate>(c)) {
        auto elems = [&](std::uint32_t n) { return join(n, [&](auto i) { return constant(c->getAggregateElement(i), in_global); }); };
        if (auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ty)) {
            auto n = vt->getNumElements();
            if (n == 1) return constant(c->getAggregateElement(0u), in_global);
            return n <= 4 ? std::format("{}({})", tn, elems(n)) : std::format("{}{{{{{}}}}}", tn, elems(n));
        }
        if (auto* at = llvm::dyn_cast<llvm::ArrayType>(ty))
            return std::format("{}{{{{{}}}}}", tn, elems(std::uint32_t(at->getNumElements())));
        if (auto* st = llvm::dyn_cast<llvm::StructType>(ty))
            return std::format("{}{{{}}}", tn, elems(st->getNumElements()));
    }
    llvm::report_fatal_error("unsupported LLVM constant in Metal emitter");
}

auto Builder::value(llvm::Value* v) -> std::string {
    if (auto it = values.find(v); it != values.end()) {
        auto& [_, name] = *it;
        return name;
    }
    if (auto* ce = llvm::dyn_cast<llvm::ConstantExpr>(v))
        if (auto* ge = llvm::dyn_cast<llvm::GEPOperator>(ce))
            return ge->getPointerAddressSpace() == 4 ? gepbda(ge) : gepstack(ge);
    if (auto* c = llvm::dyn_cast<llvm::Constant>(v)) return constant(c, false);
    llvm::report_fatal_error("unmapped LLVM value in Metal emitter");
}

auto Builder::globals(llvm::Module& mod) -> void {
    auto gidx = 0u;
    auto cidx = 0u;
    for (auto& gv : mod.globals()) {
        if (gv.getAddressSpace() == addrspace_callable) {
            auto name = gv.getName();
            auto tn = type(gv.getValueType());
            if (name == "mttr.callable.in") {
                values[&gv] = std::format("((thread {}*)_payload)", tn);
                ptrs[&gv] = {gv.getValueType(), "thread"};
                continue;
            }
            if (name.starts_with("mttr.callable.out.")) {
                auto var = std::format("_cout{}", cidx++);
                vars += std::format("    {} {};\n", tn, var);
                values[&gv] = std::format("(&{})", var);
                ptrs[&gv] = {gv.getValueType(), "thread"};
                continue;
            }
            llvm::report_fatal_error(llvm::Twine{"unsupported callable global: "} + name);
        }
        if (gv.use_empty()) continue;
        if (gv.getAddressSpace() != 1 || !gv.isConstant() || !gv.hasInitializer())
            llvm::report_fatal_error(llvm::Twine{"unsupported global variable: "} + gv.getName());
        auto gname = std::format("_g{}", gidx++);
        auto tn = type(gv.getValueType());
        auto init = constant(gv.getInitializer(), true);
        decls += std::format("constant {} {} = {};\n", tn, gname, init);
        values[&gv] = std::format("(&{})", gname);
        ptrs[&gv] = {gv.getValueType(), "constant"};
    }
}

auto Builder::locals(llvm::Function& fn) -> void {
    if (kind == Kind::raygen) {
        vars += "    intersection_result<triangle_data, instancing> _hit_res;\n";
        vars += "    HitAttr _hit_attr{};\n";
    } else if (kind == Kind::intersection) {
        vars += "    BoxResult _res = BoxResult{false, 0.0f};\n";
    }

    auto local = [&](llvm::GetElementPtrInst* gi, std::string_view vname) {
        auto* base = gi->getPointerOperand();
        while (auto* ce = llvm::dyn_cast<llvm::ConstantExpr>(base))
            if (auto* ge = llvm::dyn_cast<llvm::GEPOperator>(ce)) base = ge->getPointerOperand();
            else break;

        auto space = std::string{"thread"};
        if (auto it = ptrs.find(base); it != ptrs.end()) {
            auto& [_, info] = *it;
            space = info.space;
        } else if (auto* gv = llvm::dyn_cast<llvm::GlobalVariable>(base); gv && gv->getAddressSpace() == 1) {
            space = "constant";
        }

        auto* cur_ty = [&]() -> llvm::Type* {
            if (auto it = ptrs.find(gi->getPointerOperand()); it != ptrs.end()) {
                auto& [_, info] = *it;
                return info.elem;
            }
            if (auto* gv = llvm::dyn_cast<llvm::GlobalVariable>(gi->getPointerOperand())) return gv->getValueType();
            return gi->getResultElementType();
        }();

        auto* res_ty = cur_ty;
        auto first = gi->idx_begin();
        if (auto* at = llvm::dyn_cast_or_null<llvm::ArrayType>(cur_ty); at && gi->getSourceElementType() == at->getElementType() && gi->getNumIndices() == 1) {
            res_ty = at->getElementType();
        } else if (gi->getNumIndices() > 1) {
            for (auto idx_it = std::next(first), end = gi->idx_end(); idx_it != end; ++idx_it) {
                if (auto* at2 = llvm::dyn_cast<llvm::ArrayType>(res_ty)) res_ty = at2->getElementType();
                else if (auto* st2 = llvm::dyn_cast<llvm::StructType>(res_ty))
                    res_ty = st2->getElementType(std::uint32_t(llvm::cast<llvm::ConstantInt>(idx_it->get())->getZExtValue()));
                else llvm::report_fatal_error("unsupported index step in local GEP pre-scan");
            }
        }
        ptrs[gi] = {res_ty, space};
        vars += std::format("    {} {}* {} = nullptr;\n", space, type(res_ty), vname);
    };

    auto aidx = 0u;
    for (auto* bb : plan.order)
        for (auto& inst : *bb) {
            if (auto* ai = llvm::dyn_cast<llvm::AllocaInst>(&inst)) {
                if (ai->isArrayAllocation()) llvm::report_fatal_error("dynamic alloca is not supported");
                auto aname = std::format("_a{}", aidx++);
                vars += std::format("    {} {};\n", type(ai->getAllocatedType()), aname);
                values[ai] = std::format("(&{})", aname);
                ptrs[ai] = {ai->getAllocatedType(), "thread"};
                continue;
            }
            if (inst.getType()->isVoidTy()) continue;
            auto vname = std::format("_v{}", next_val++);
            values[&inst] = vname;
            if (auto* gi = llvm::dyn_cast<llvm::GetElementPtrInst>(&inst); gi && gi->getPointerAddressSpace() != 4) local(gi, vname);
            else vars += std::format("    {} {};\n", type(inst.getType()), vname);
        }
}

auto Builder::deref(llvm::Value* ptr, llvm::Type* want_ty) -> std::string {
    auto expr = value(ptr);
    auto it = ptrs.find(ptr);
    if (it == ptrs.end()) llvm::report_fatal_error("untracked local pointer in Metal emitter");
    auto& [_, info] = *it;
    auto cur_ty = info.elem;
    auto lval = std::format("(*{})", expr);
    while (cur_ty != want_ty) {
        if (auto* at = llvm::dyn_cast<llvm::ArrayType>(cur_ty)) {
            cur_ty = at->getElementType();
            lval = std::format("({}.e[0])", lval);
        } else if (auto* st = llvm::dyn_cast<llvm::StructType>(cur_ty)) {
            cur_ty = st->getElementType(0);
            lval = std::format("({}.f0)", lval);
        } else {
            llvm::report_fatal_error("mismatched local pointer element type in Metal emitter");
        }
    }
    return lval;
}

auto Builder::load(std::string_view addr, llvm::Type* ty, std::uint64_t align) -> std::string {
    if (ty->isIntegerTy(1)) return std::format("((*(device const uint8_t*)({})) != 0u)", addr);
    if (ty->isIntegerTy() || ty->isFloatingPointTy() || ty->isPointerTy()) {
        auto tn = type(ty);
        auto sz = dl.getTypeStoreSize(ty).getFixedValue();
        if (align >= sz) return std::format("(*(device const {}*)({}))", tn, addr);
        return std::format("mttr_ld_u<{}>({})", tn, addr);
    }
    if (auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ty)) {
        auto n = vt->getNumElements();
        auto* et = vt->getElementType();
        if (n == 1) return load(addr, et, align);
        auto esz = dl.getTypeStoreSize(et).getFixedValue();
        auto tn = type(ty);
        if ((n == 2 || n == 4) && !et->isIntegerTy(1) && align >= n * esz)
            return std::format("(*(device const {}*)({}))", tn, addr);
        auto inner = join(n, [&](auto i) {
            auto [a, al] = offset(addr, i * esz, align);
            return load(a, et, al);
        });
        return n <= 4 ? std::format("{}({})", tn, inner) : std::format("{}{{{{{}}}}}", tn, inner);
    }
    if (auto* at = llvm::dyn_cast<llvm::ArrayType>(ty)) {
        auto* et = at->getElementType();
        auto stride = dl.getTypeAllocSize(et).getFixedValue();
        auto inner = join(std::uint32_t(at->getNumElements()), [&](auto i) {
            auto [a, al] = offset(addr, i * stride, align);
            return load(a, et, al);
        });
        return std::format("{}{{{{{}}}}}", type(ty), inner);
    }
    if (auto* st = llvm::dyn_cast<llvm::StructType>(ty)) {
        auto* sl = dl.getStructLayout(st);
        auto inner = join(st->getNumElements(), [&](auto i) {
            auto [a, al] = offset(addr, std::uint64_t(sl->getElementOffset(i)), align);
            return load(a, st->getElementType(i), al);
        });
        return std::format("{}{{{}}}", type(ty), inner);
    }
    llvm::report_fatal_error("unsupported global load type in Metal emitter");
}

auto Builder::store(std::string_view addr, std::string_view expr, llvm::Type* ty, std::uint64_t align) -> void {
    if (ty->isIntegerTy(1)) {
        line("*(device uint8_t*)({}) = ({}) ? uint8_t(1) : uint8_t(0);", addr, expr);
        return;
    }
    if (ty->isIntegerTy() || ty->isFloatingPointTy() || ty->isPointerTy()) {
        auto tn = type(ty);
        auto sz = dl.getTypeStoreSize(ty).getFixedValue();
        if (align >= sz) line("*(device {}*)({}) = {};", tn, addr, expr);
        else line("mttr_st_u<{}>({}, {});", tn, addr, expr);
        return;
    }
    if (auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ty)) {
        auto n = vt->getNumElements();
        auto* et = vt->getElementType();
        if (n == 1) return store(addr, expr, et, align);
        auto esz = dl.getTypeStoreSize(et).getFixedValue();
        auto tn = type(ty);
        if ((n == 2 || n == 4) && !et->isIntegerTy(1) && align >= n * esz) {
            line("*(device {}*)({}) = {};", tn, addr, expr);
            return;
        }
        for (auto i = 0u; i < n; ++i) {
            auto [a, al] = offset(addr, i * esz, align);
            auto lane = n <= 4 ? std::format("({})[{}]", expr, i) : std::format("({}).e[{}]", expr, i);
            store(a, lane, et, al);
        }
        return;
    }
    if (auto* at = llvm::dyn_cast<llvm::ArrayType>(ty)) {
        auto* et = at->getElementType();
        auto stride = dl.getTypeAllocSize(et).getFixedValue();
        for (auto i = 0u; i < std::uint32_t(at->getNumElements()); ++i) {
            auto [a, al] = offset(addr, i * stride, align);
            store(a, std::format("({}).e[{}]", expr, i), et, al);
        }
        return;
    }
    if (auto* st = llvm::dyn_cast<llvm::StructType>(ty)) {
        auto* sl = dl.getStructLayout(st);
        for (auto i = 0u; i < st->getNumElements(); ++i) {
            auto [a, al] = offset(addr, std::uint64_t(sl->getElementOffset(i)), align);
            store(a, std::format("({}).f{}", expr, i), st->getElementType(i), al);
        }
        return;
    }
    llvm::report_fatal_error("unsupported global store type in Metal emitter");
}

auto Builder::gepbda(llvm::GEPOperator* gi) -> std::string {
    auto expr = value(gi->getPointerOperand());
    auto off = std::int64_t{0};
    for (auto it = llvm::gep_type_begin(gi), end = llvm::gep_type_end(gi); it != end; ++it) {
        auto* idx = it.getOperand();
        if (auto* st = it.getStructTypeOrNull()) {
            auto field = std::uint32_t(llvm::cast<llvm::ConstantInt>(idx)->getZExtValue());
            off += std::int64_t(dl.getStructLayout(st)->getElementOffset(field));
            continue;
        }
        auto stride = std::int64_t(dl.getTypeAllocSize(it.getIndexedType()).getFixedValue());
        if (auto* ci = llvm::dyn_cast<llvm::ConstantInt>(idx)) {
            off += ci->getSExtValue() * stride;
            continue;
        }
        auto i = std::format("uint64_t(int64_t({}))", scast(idx->getType(), value(idx)));
        auto term = stride == 1 ? i : std::format("({} * {}ull)", i, std::uint64_t(stride));
        expr = std::format("({} + {})", expr, term);
    }
    if (off != 0) expr = std::format("({} + {}ull)", expr, std::uint64_t(off));
    return expr;
}

auto Builder::gepstack(llvm::GEPOperator* gi) -> std::string {
    auto* ptr = gi->getPointerOperand();
    auto base = value(ptr);
    auto it = ptrs.find(ptr);
    if (it == ptrs.end()) llvm::report_fatal_error("untracked local GEP base in Metal emitter");
    auto& [_, info] = *it;
    auto cur = info.elem;
    auto space = info.space;

    auto first = gi->idx_begin();
    if (auto* at = llvm::dyn_cast<llvm::ArrayType>(cur); at && gi->getSourceElementType() == at->getElementType() && gi->getNumIndices() == 1) {
        cur = at->getElementType();
        ptrs[gi] = {cur, space};
        return std::format("(&((*{}).e[{}]))", base, value(first->get()));
    }

    auto* c0 = llvm::dyn_cast<llvm::ConstantInt>(first->get());
    if (!c0 || !c0->isZero()) llvm::report_fatal_error("non-zero outer index on local GEP in Metal emitter");
    if (gi->getNumIndices() == 1) {
        ptrs[gi] = {cur, space};
        return base;
    }

    auto lval = std::format("(*{})", base);
    for (auto idx = std::next(first), end = gi->idx_end(); idx != end; ++idx) {
        if (auto* at = llvm::dyn_cast<llvm::ArrayType>(cur)) {
            cur = at->getElementType();
            lval = std::format("({}.e[{}])", lval, value(idx->get()));
        } else if (auto* st = llvm::dyn_cast<llvm::StructType>(cur)) {
            auto field = std::uint32_t(llvm::cast<llvm::ConstantInt>(idx->get())->getZExtValue());
            cur = st->getElementType(field);
            lval = std::format("({}.f{})", lval, field);
        } else {
            llvm::report_fatal_error("unsupported index step in local GEP in Metal emitter");
        }
    }
    ptrs[gi] = {cur, space};
    return std::format("(&{})", lval);
}

auto Builder::image(llvm::CallInst* call, llvm::StringRef key, std::string_view dst) -> void {
    auto dim = [&](llvm::Value* v) -> std::uint32_t {
        if (auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(v->getType())) {
            auto n = vt->getNumElements();
            if (n == 2 || n == 3) return n;
        } else if (auto* ci = llvm::dyn_cast<llvm::ConstantInt>(v)) {
            auto n = std::uint32_t(ci->getZExtValue());
            if (n == 2 || n == 3) return n;
        }
        llvm::report_fatal_error("image dims must be 2 or 3");
    };

    auto idx = value(call->getArgOperand(0));
    if (key.consume_front("sampled::")) {
        if (key == "grad") {
            auto tex = std::format("(*(device const texture2d<float, access::sample>*)(_heap.sampled + uint64_t({}) * 8ull))", idx);
            line("{} = {}.sample(_heap.samp, {}, gradient2d({}, {}));", dst, tex, value(call->getArgOperand(1)), value(call->getArgOperand(2)), value(call->getArgOperand(3)));
            return;
        }
        auto d = dim(call->getArgOperand(1));
        auto ttype = d == 3 ? "texture3d<float, access::sample>" : "texture2d<float, access::sample>";
        auto tex = std::format("(*(device const {}*)(_heap.sampled + uint64_t({}) * 8ull))", ttype, idx);
        if (key == "size") {
            auto mip = value(call->getArgOperand(2));
            auto t = tmp();
            line("auto {} = {};", t, tex);
            if (d == 3) line("{} = vec<uint32_t, 3>({}.get_width({}), {}.get_height({}), {}.get_depth({}));", dst, t, mip, t, mip, t, mip);
            else line("{} = vec<uint32_t, 3>({}.get_width({}), {}.get_height({}), {}.get_num_mip_levels());", dst, t, mip, t, mip, t);
            return;
        }
        if (key == "load") return line("{} = {}.read({}, {});", dst, tex, value(call->getArgOperand(1)), value(call->getArgOperand(2)));
        if (key == "lod") return line("{} = {}.sample(_heap.samp, {}, level(0.0f));", dst, tex, value(call->getArgOperand(1)));
    } else if (key.consume_front("storage::")) {
        auto d = dim(call->getArgOperand(1));
        auto dstr = d == 3 ? "texture3d" : "texture2d";
        if (key == "size") {
            auto tex = std::format("(*(device const {}<float, access::read_write>*)(_heap.storage + uint64_t({}) * 8ull))", dstr, idx);
            auto t = tmp();
            line("auto {} = {};", t, tex);
            if (d == 3) line("{} = vec<uint32_t, 3>({}.get_width(), {}.get_height(), {}.get_depth());", dst, t, t, t);
            else line("{} = vec<uint32_t, 3>({}.get_width(), {}.get_height(), 1u);", dst, t, t);
            return;
        }
        auto is_s = key.starts_with("s");
        auto elem = is_s ? "int32_t" : (key.starts_with("u") ? "uint32_t" : "float");
        auto tex = std::format("(*(device const {}<{}, access::read_write>*)(_heap.storage + uint64_t({}) * 8ull))", dstr, elem, idx);
        auto coord = value(call->getArgOperand(1));
        if (key.ends_with("load")) {
            auto r = std::format("{}.read({})", tex, coord);
            if (is_s) r = std::format("as_type<vec<uint32_t, 4>>({})", r);
            return line("{} = {};", dst, r);
        }
        if (key.ends_with("store")) {
            auto v = value(call->getArgOperand(2));
            if (is_s) v = std::format("as_type<vec<int32_t, 4>>({})", v);
            return line("{}.write({}, {});", tex, v, coord);
        }
    }
    llvm::report_fatal_error(llvm::Twine{"unsupported image builtin: "} + key);
}

auto Builder::accel(llvm::CallInst* call, llvm::StringRef key, std::string_view dst) -> void {
    if (key == "reorder") return;
    if (key == "trace") {
        block("{", [&] {
            line("auto _acc = *(device const instance_acceleration_structure*)(_heap.tlas + uint64_t({}) * 8ull);", value(call->getArgOperand(0)));
            line("intersector<triangle_data, instancing> _inter;");
            line("_inter.accept_any_intersection({});", value(call->getArgOperand(6)));
            line("_inter.assume_geometry_type(geometry_type::all);");
            line("_hit_attr = HitAttr{};");
            line("_hit_res = _inter.intersect(ray({}, {}, {}, {}), _acc, {}, _ift, _hit_attr);", value(call->getArgOperand(1)), value(call->getArgOperand(2)), value(call->getArgOperand(3)), value(call->getArgOperand(4)), value(call->getArgOperand(5)));
            line("{} = _hit_res.type != intersection_type::none;", dst);
        });
        return;
    }
    auto constexpr table = std::array<std::tuple<llvm::StringRef, std::string_view>, 5>{{
        {"instance", "_hit_res.instance_id"},
        {"primitive", "_hit_res.primitive_id"},
        {"bary", "_hit_res.type == intersection_type::triangle ? _hit_res.triangle_barycentric_coord : _hit_attr.bary"},
        {"t", "_hit_res.distance"},
        {"front", "_hit_res.type == intersection_type::triangle ? _hit_res.triangle_front_facing : _hit_attr.front"},
    }};
    for (auto [name, expr] : table)
        if (key == name) return line("{} = {};", dst, expr);
    llvm::report_fatal_error(llvm::Twine{"unsupported accel builtin: "} + key);
}

auto Builder::subgroup(llvm::CallInst* call, llvm::StringRef key, std::string_view dst) -> void {
    if (key == "size") return line("{} = _sgs;", dst);
    if (key == "elect") return line("{} = simd_is_first();", dst);
    auto v = value(call->getArgOperand(0));
    if (key == "ballot") return line("{} = uint64_t(simd_vote::vote_t(simd_ballot({})));", dst, v);
    if (key == "broadcast" || key == "shuffle")
        return line("{} = simd_{}({}, uint16_t({}));", dst, key.str(), v, value(call->getArgOperand(1)));

    auto* rty = call->getType();
    if (key == "smin" || key == "smax")
        return line("{} = {};", dst, ucast(rty, std::format("simd_{}({})", key.drop_front(1).str(), scast(rty, v))));

    auto constexpr table = std::array<std::tuple<llvm::StringRef, std::string_view>, 6>{{
        {"sum", "simd_sum"},
        {"prefix", "simd_prefix_exclusive_sum"},
        {"fmin", "simd_min"},
        {"umin", "simd_min"},
        {"fmax", "simd_max"},
        {"umax", "simd_max"},
    }};
    for (auto [name, fn] : table)
        if (key == name) return line("{} = {}({});", dst, fn, v);
    llvm::report_fatal_error(llvm::Twine{"unsupported subgroup builtin: "} + key);
}

auto Builder::atomic(llvm::CallInst* call, llvm::StringRef key, std::string_view dst) -> void {
    auto order_of = [](llvm::Value* v) -> std::tuple<bool, bool> {
        auto* ci = llvm::dyn_cast<llvm::ConstantInt>(v);
        if (!ci) llvm::report_fatal_error("atomic memory order must be constant");
        auto o = ci->getZExtValue();
        return {o == 1 || o == 2 || o == 4 || o == 5, o == 3 || o == 4 || o == 5};
    };
    auto fence = [&] { line("atomic_thread_fence(mem_flags::mem_device, memory_order_seq_cst, thread_scope_device);"); };

    if (key == "fence") {
        auto [acq, rel] = order_of(call->getArgOperand(0));
        if (acq || rel) fence();
        return;
    }

    auto atomic_type = [&](llvm::Type* ty, bool is_signed = false) -> std::string {
        if (ty->isFloatTy() || ty->isIntegerTy(32) || ty->isIntegerTy(64))
            return std::format("atomic<{}>", scalar(ty, is_signed));
        llvm::report_fatal_error("unsupported atomic type in Metal 3");
    };

    auto addr = value(call->getArgOperand(0));
    if (key == "store") {
        auto* vty = call->getArgOperand(1)->getType();
        auto [acq, rel] = order_of(call->getArgOperand(2));
        if (rel) fence();
        line("atomic_store_explicit((device {}*)({}), {}, memory_order_relaxed);", atomic_type(vty), addr, value(call->getArgOperand(1)));
        return;
    }

    auto* rty = call->getType();
    if (key == "load") {
        auto [acq, rel] = order_of(call->getArgOperand(1));
        line("{} = atomic_load_explicit((device {}*)({}), memory_order_relaxed);", dst, atomic_type(rty), addr);
        if (acq) fence();
        return;
    }
    if (key == "cas") {
        auto [acq, rel] = order_of(call->getArgOperand(3));
        if (rel) fence();
        line("{} = mttr_cas((device {}*)({}), {}, {});", dst, atomic_type(rty), addr, value(call->getArgOperand(1)), value(call->getArgOperand(2)));
        if (acq) fence();
        return;
    }
    if (key == "exchange" || key == "iadd" || key == "fadd") {
        auto [acq, rel] = order_of(call->getArgOperand(2));
        auto fn = key == "exchange" ? "atomic_exchange_explicit" : "atomic_fetch_add_explicit";
        if (rel) fence();
        line("{} = {}((device {}*)({}), {}, memory_order_relaxed);", dst, fn, atomic_type(rty), addr, value(call->getArgOperand(1)));
        if (acq) fence();
        return;
    }
    if (key == "smin" || key == "umin" || key == "smax" || key == "umax") {
        auto s = key.starts_with("s");
        auto fn = key.ends_with("min") ? "atomic_fetch_min_explicit" : "atomic_fetch_max_explicit";
        auto arg = s ? scast(rty, value(call->getArgOperand(1))) : value(call->getArgOperand(1));
        auto expr = std::format("{}((device {}*)({}), {}, memory_order_relaxed)", fn, atomic_type(rty, s), addr, arg);
        if (s) expr = ucast(rty, expr);
        line("{} = {};", dst, expr);
        return;
    }
    llvm::report_fatal_error(llvm::Twine{"unsupported atomic builtin: "} + key);
}

auto Builder::math(llvm::CallInst* call, llvm::StringRef key, std::string_view dst) -> void {
    auto* rty = call->getType();
    if (key == "sclamp") {
        auto args = join(3, [&](auto i) { return scast(rty, value(call->getArgOperand(i))); });
        return line("{} = {};", dst, ucast(rty, std::format("clamp({})", args)));
    }
    auto constexpr table = std::array<std::tuple<llvm::StringRef, std::string_view>, 10>{{
        {"dot", "dot"},
        {"length", "length"},
        {"normalize", "normalize"},
        {"cross", "cross"},
        {"reflect", "reflect"},
        {"refract", "refract"},
        {"fclamp", "clamp"},
        {"uclamp", "clamp"},
        {"lerp", "mix"},
        {"atanh", "atanh"},
    }};
    for (auto [name, fn] : table)
        if (key == name) return line("{} = {}({});", dst, fn, join(call->arg_size(), [&](auto i) { return value(call->getArgOperand(i)); }));
    llvm::report_fatal_error(llvm::Twine{"unsupported math builtin: "} + key);
}

auto Builder::shader(llvm::CallInst* call, llvm::StringRef key, std::string_view dst) -> void {
    if (key == "mttr.callable.exec")
        return line("_vft[{}](_heap, (thread uint8_t*)({}));", value(call->getArgOperand(0)), value(call->getArgOperand(1)));
    if (!key.consume_front("mttr.rt.")) llvm::report_fatal_error(llvm::Twine{"unsupported shader builtin: "} + key);

    auto constexpr table = std::array<std::tuple<llvm::StringRef, std::string_view>, 11>{{
        {"push_ctx", "_push_ctx"},
        {"global_id", "_tid"},
        {"launch_id", "_tid"},
        {"workgroup_size", "_tpg"},
        {"object_ray_origin", "_orig"},
        {"object_ray_direction", "_dir"},
        {"primitive_id", "_prim_id"},
        {"hit_attribute", "_bary"},
        {"ray_tmin", "_tmin"},
        {"ray_tmax", "_tmax"},
        {"shader_record", "*(device const uint64_t*)(*(device const uint64_t*)(_heap.records + uint64_t(_tlas_idx) * 8ull) + uint64_t(_inst_id) * 8ull)"},
    }};
    for (auto [name, expr] : table)
        if (key == name) return line("{} = {};", dst, expr);
    if (key == "report_intersection") {
        auto bary = value(call->getArgOperand(0));
        auto t = value(call->getArgOperand(1));
        auto front = value(call->getArgOperand(2));
        return line("if (!_res.accept || ({}) < _res.distance) {{ _attr.bary = {}; _attr.front = {}; _res = BoxResult{{true, {}}}; }}", t, bary, front, t);
    }
    llvm::report_fatal_error(llvm::Twine{"unsupported rt builtin: "} + key);
}

auto Builder::builtin(llvm::CallInst* call, llvm::StringRef key, std::string_view dst) -> void {
    if (key.consume_front("mttr::core::device::image::")) return image(call, key, dst);
    if (key.consume_front("mttr::core::device::accel::")) return accel(call, key, dst);
    if (key.consume_front("mttr::core::device::subgroup::")) return subgroup(call, key, dst);
    if (key.consume_front("mttr::core::device::atomic::")) return atomic(call, key, dst);
    if (key.consume_front("mttr::core::device::")) return math(call, key, dst);
    if (key.starts_with("mttr.rt.") || key == "mttr.callable.exec") return shader(call, key, dst);
    llvm::report_fatal_error(llvm::Twine{"unsupported builtin: "} + key);
}

auto Builder::intrinsic(llvm::IntrinsicInst* call, std::string_view dst) -> void {
    auto id = call->getIntrinsicID();
    switch (id) {
    case llvm::Intrinsic::lifetime_start:
    case llvm::Intrinsic::lifetime_end:
    case llvm::Intrinsic::experimental_noalias_scope_decl:
    case llvm::Intrinsic::assume:
        return;
    default:
        break;
    }

    auto* rty = call->getType();
    auto constexpr table = std::array<std::tuple<llvm::Intrinsic::ID, std::string_view, std::uint32_t>, 41>{{
        {llvm::Intrinsic::sin, "sin", 1},
        {llvm::Intrinsic::cos, "cos", 1},
        {llvm::Intrinsic::tan, "tan", 1},
        {llvm::Intrinsic::sinh, "sinh", 1},
        {llvm::Intrinsic::cosh, "cosh", 1},
        {llvm::Intrinsic::tanh, "tanh", 1},
        {llvm::Intrinsic::asin, "asin", 1},
        {llvm::Intrinsic::acos, "acos", 1},
        {llvm::Intrinsic::atan, "atan", 1},
        {llvm::Intrinsic::atan2, "atan2", 2},
        {llvm::Intrinsic::exp, "exp", 1},
        {llvm::Intrinsic::exp2, "exp2", 1},
        {llvm::Intrinsic::log, "log", 1},
        {llvm::Intrinsic::log2, "log2", 1},
        {llvm::Intrinsic::pow, "pow", 2},
        {llvm::Intrinsic::sqrt, "sqrt", 1},
        {llvm::Intrinsic::fabs, "fabs", 1},
        {llvm::Intrinsic::floor, "floor", 1},
        {llvm::Intrinsic::ceil, "ceil", 1},
        {llvm::Intrinsic::trunc, "trunc", 1},
        {llvm::Intrinsic::round, "round", 1},
        {llvm::Intrinsic::roundeven, "rint", 1},
        {llvm::Intrinsic::rint, "rint", 1},
        {llvm::Intrinsic::nearbyint, "rint", 1},
        {llvm::Intrinsic::fma, "fma", 3},
        {llvm::Intrinsic::fmuladd, "fma", 3},
        {llvm::Intrinsic::minnum, "fmin", 2},
        {llvm::Intrinsic::maxnum, "fmax", 2},
        {llvm::Intrinsic::minimum, "fmin", 2},
        {llvm::Intrinsic::maximum, "fmax", 2},
        {llvm::Intrinsic::umin, "min", 2},
        {llvm::Intrinsic::umax, "max", 2},
        {llvm::Intrinsic::copysign, "copysign", 2},
        {llvm::Intrinsic::uadd_sat, "addsat", 2},
        {llvm::Intrinsic::usub_sat, "subsat", 2},
        {llvm::Intrinsic::fshr, "mttr_fshr", 3},
        {llvm::Intrinsic::fshl, "mttr_fshl", 3},
        {llvm::Intrinsic::ctpop, "popcount", 1},
        {llvm::Intrinsic::bitreverse, "reverse_bits", 1},
        {llvm::Intrinsic::ctlz, "clz", 1},
        {llvm::Intrinsic::cttz, "ctz", 1},
    }};
    for (auto [iid, fn, nargs] : table)
        if (id == iid) return line("{} = {}({});", dst, fn, join(nargs, [&](auto i) { return value(call->getArgOperand(i)); }));

    if (id == llvm::Intrinsic::smin || id == llvm::Intrinsic::smax) {
        auto fn = id == llvm::Intrinsic::smin ? "min" : "max";
        return line("{} = {};", dst, ucast(rty, std::format("{}({}, {})", fn, scast(rty, value(call->getArgOperand(0))), scast(rty, value(call->getArgOperand(1))))));
    }
    if (id == llvm::Intrinsic::abs)
        return line("{} = {};", dst, ucast(rty, std::format("abs({})", scast(rty, value(call->getArgOperand(0))))));
    llvm::report_fatal_error(llvm::Twine{"unsupported LLVM intrinsic: "} + call->getCalledFunction()->getName());
}

auto Builder::cast(llvm::CastInst* ci, std::string_view dst) -> void {
    auto* src_ty = ci->getSrcTy();
    auto* dst_ty = ci->getDestTy();
    auto src = value(ci->getOperand(0));
    auto dst_t = type(dst_ty);

    auto is_wide = [](llvm::Type* ty) {
        auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ty);
        return vt && vt->getNumElements() > 4u;
    };

    switch (ci->getOpcode()) {
    case llvm::Instruction::BitCast:
        if (type(src_ty) == dst_t) return line("{} = {};", dst, src);
        if (is_wide(src_ty) || is_wide(dst_ty)) return line("{} = mttr_bitcast<{}>({});", dst, dst_t, src);
        return line("{} = as_type<{}>({});", dst, dst_t, src);
    case llvm::Instruction::PtrToInt:
    case llvm::Instruction::IntToPtr:
    case llvm::Instruction::FPTrunc:
    case llvm::Instruction::FPExt:
    case llvm::Instruction::FPToUI:
        return line("{} = {}({});", dst, dst_t, src);
    case llvm::Instruction::ZExt:
        if (src_ty->isIntOrIntVectorTy(1)) return line("{} = select({}(0), {}(1), {});", dst, dst_t, dst_t, src);
        return line("{} = {}({});", dst, dst_t, src);
    case llvm::Instruction::SExt:
        if (src_ty->isIntOrIntVectorTy(1)) return line("{} = select({}(0), ~{}(0), {});", dst, dst_t, dst_t, src);
        return line("{} = {};", dst, ucast(dst_ty, std::format("{}({})", type(dst_ty, true), scast(src_ty, src))));
    case llvm::Instruction::Trunc:
        if (dst_ty->isIntOrIntVectorTy(1)) return line("{} = (({}) & {}(1)) != {}(0);", dst, src, type(src_ty), type(src_ty));
        return line("{} = {}({});", dst, dst_t, src);
    case llvm::Instruction::FPToSI:
        return line("{} = {};", dst, ucast(dst_ty, std::format("{}({})", type(dst_ty, true), src)));
    case llvm::Instruction::UIToFP:
        if (src_ty->isIntOrIntVectorTy(1)) return line("{} = select({}(0.0f), {}(1.0f), {});", dst, dst_t, dst_t, src);
        return line("{} = {}({});", dst, dst_t, src);
    case llvm::Instruction::SIToFP:
        if (src_ty->isIntOrIntVectorTy(1)) return line("{} = select({}(0.0f), {}(-1.0f), {});", dst, dst_t, dst_t, src);
        return line("{} = {}({});", dst, dst_t, scast(src_ty, src));
    default:
        llvm::report_fatal_error(llvm::Twine{"unsupported cast instruction: "} + ci->getOpcodeName());
    }
}

auto Builder::binary(llvm::BinaryOperator* bo, std::string_view dst) -> void {
    auto* ty = bo->getType();
    auto a = value(bo->getOperand(0));
    auto b = value(bo->getOperand(1));
    auto op = bo->getOpcode();

    if (ty->isIntOrIntVectorTy(1)) {
        auto constexpr bools = std::array<std::tuple<unsigned, std::string_view>, 3>{{
            {llvm::Instruction::And, "&&"},
            {llvm::Instruction::Or, "||"},
            {llvm::Instruction::Xor, "!="},
        }};
        for (auto [code, sym] : bools)
            if (op == code) return line("{} = ({} {} {});", dst, a, sym, b);
        llvm::report_fatal_error(llvm::Twine{"unsupported i1 binary op: "} + bo->getOpcodeName());
    }
    if (op == llvm::Instruction::FRem) return line("{} = fmod({}, {});", dst, a, b);
    if (op == llvm::Instruction::SDiv || op == llvm::Instruction::SRem) {
        auto sym = op == llvm::Instruction::SDiv ? "/" : "%";
        return line("{} = {};", dst, ucast(ty, std::format("({} {} {})", scast(ty, a), sym, scast(ty, b))));
    }
    if (op == llvm::Instruction::AShr) return line("{} = {};", dst, ucast(ty, std::format("({} >> {})", scast(ty, a), b)));

    auto constexpr ops = std::array<std::tuple<unsigned, std::string_view>, 14>{{
        {llvm::Instruction::Add, "+"},
        {llvm::Instruction::FAdd, "+"},
        {llvm::Instruction::Sub, "-"},
        {llvm::Instruction::FSub, "-"},
        {llvm::Instruction::Mul, "*"},
        {llvm::Instruction::FMul, "*"},
        {llvm::Instruction::UDiv, "/"},
        {llvm::Instruction::FDiv, "/"},
        {llvm::Instruction::URem, "%"},
        {llvm::Instruction::Shl, "<<"},
        {llvm::Instruction::LShr, ">>"},
        {llvm::Instruction::And, "&"},
        {llvm::Instruction::Or, "|"},
        {llvm::Instruction::Xor, "^"},
    }};
    for (auto [code, sym] : ops)
        if (op == code) return line("{} = ({} {} {});", dst, a, sym, b);
    llvm::report_fatal_error(llvm::Twine{"unsupported binary op: "} + bo->getOpcodeName());
}

auto Builder::cmp(llvm::CmpInst* ci, std::string_view dst) -> void {
    auto* op_ty = ci->getOperand(0)->getType();
    auto a = value(ci->getOperand(0));
    auto b = value(ci->getOperand(1));
    auto pred = ci->getPredicate();

    if (op_ty->isIntOrIntVectorTy(1)) {
        switch (pred) {
        case llvm::CmpInst::ICMP_EQ:
            return line("{} = ({} == {});", dst, a, b);
        case llvm::CmpInst::ICMP_NE:
            return line("{} = ({} != {});", dst, a, b);
        case llvm::CmpInst::ICMP_UGT:
        case llvm::CmpInst::ICMP_SLT:
            return line("{} = ({} && !{});", dst, a, b);
        case llvm::CmpInst::ICMP_ULT:
        case llvm::CmpInst::ICMP_SGT:
            return line("{} = (!{} && {});", dst, a, b);
        case llvm::CmpInst::ICMP_UGE:
        case llvm::CmpInst::ICMP_SLE:
            return line("{} = ({} || !{});", dst, a, b);
        case llvm::CmpInst::ICMP_ULE:
        case llvm::CmpInst::ICMP_SGE:
            return line("{} = (!{} || {});", dst, a, b);
        default:
            llvm::report_fatal_error("unsupported i1 icmp predicate");
        }
    }

    if (pred == llvm::CmpInst::FCMP_FALSE || pred == llvm::CmpInst::FCMP_UNO)
        return line("{} = {}(false);", dst, type(ci->getType()));
    if (pred == llvm::CmpInst::FCMP_TRUE || pred == llvm::CmpInst::FCMP_ORD)
        return line("{} = {}(true);", dst, type(ci->getType()));

    auto constexpr ops = std::array<std::tuple<llvm::CmpInst::Predicate, std::string_view, bool>, 22>{{
        {llvm::CmpInst::ICMP_EQ, "==", false},
        {llvm::CmpInst::FCMP_OEQ, "==", false},
        {llvm::CmpInst::FCMP_UEQ, "==", false},
        {llvm::CmpInst::ICMP_NE, "!=", false},
        {llvm::CmpInst::FCMP_ONE, "!=", false},
        {llvm::CmpInst::FCMP_UNE, "!=", false},
        {llvm::CmpInst::ICMP_UGT, ">", false},
        {llvm::CmpInst::FCMP_OGT, ">", false},
        {llvm::CmpInst::FCMP_UGT, ">", false},
        {llvm::CmpInst::ICMP_UGE, ">=", false},
        {llvm::CmpInst::FCMP_OGE, ">=", false},
        {llvm::CmpInst::FCMP_UGE, ">=", false},
        {llvm::CmpInst::ICMP_ULT, "<", false},
        {llvm::CmpInst::FCMP_OLT, "<", false},
        {llvm::CmpInst::FCMP_ULT, "<", false},
        {llvm::CmpInst::ICMP_ULE, "<=", false},
        {llvm::CmpInst::FCMP_OLE, "<=", false},
        {llvm::CmpInst::FCMP_ULE, "<=", false},
        {llvm::CmpInst::ICMP_SGT, ">", true},
        {llvm::CmpInst::ICMP_SGE, ">=", true},
        {llvm::CmpInst::ICMP_SLT, "<", true},
        {llvm::CmpInst::ICMP_SLE, "<=", true},
    }};
    for (auto [p, sym, is_signed] : ops) {
        if (pred != p) continue;
        return is_signed ? line("{} = ({} {} {});", dst, scast(op_ty, a), sym, scast(op_ty, b))
                         : line("{} = ({} {} {});", dst, a, sym, b);
    }
    llvm::report_fatal_error("unsupported cmp predicate");
}

auto Builder::vector(llvm::Instruction* cur, std::string_view dst) -> void {
    if (auto* ee = llvm::dyn_cast<llvm::ExtractElementInst>(cur)) {
        auto vec = value(ee->getVectorOperand());
        auto n = llvm::cast<llvm::FixedVectorType>(ee->getVectorOperandType())->getNumElements();
        if (n == 1) return line("{} = {};", dst, vec);
        if (n <= 4) return line("{} = ({})[{}];", dst, vec, value(ee->getIndexOperand()));
        return line("{} = ({}).e[{}];", dst, vec, value(ee->getIndexOperand()));
    }
    if (auto* ie = llvm::dyn_cast<llvm::InsertElementInst>(cur)) {
        auto vec = value(ie->getOperand(0));
        auto elem = value(ie->getOperand(1));
        auto n = llvm::cast<llvm::FixedVectorType>(ie->getType())->getNumElements();
        if (n == 1) return line("{} = {};", dst, elem);
        line("{} = {};", dst, vec);
        if (n <= 4) return line("{}[{}] = {};", dst, value(ie->getOperand(2)), elem);
        return line("{}.e[{}] = {};", dst, value(ie->getOperand(2)), elem);
    }
    if (auto* sv = llvm::dyn_cast<llvm::ShuffleVectorInst>(cur)) {
        auto a = value(sv->getOperand(0));
        auto b = value(sv->getOperand(1));
        auto src_n = llvm::cast<llvm::FixedVectorType>(sv->getOperand(0)->getType())->getNumElements();
        auto dst_n = llvm::cast<llvm::FixedVectorType>(sv->getType())->getNumElements();
        auto et_s = type(sv->getType()->getElementType());
        auto mask = sv->getShuffleMask();

        auto lane = [&](std::int32_t m) -> std::string {
            if (m < 0) return std::format("{}(0)", et_s);
            auto u = std::uint32_t(m);
            auto const& src = u < src_n ? a : b;
            auto idx = u < src_n ? u : u - src_n;
            if (src_n == 1) return src;
            return src_n <= 4 ? std::format("({})[{}]", src, idx) : std::format("({}).e[{}]", src, idx);
        };

        if (dst_n == 1) return line("{} = {};", dst, lane(mask[0]));
        auto inner = join(dst_n, [&](auto i) { return lane(mask[i]); });
        auto tn = type(sv->getType());
        if (dst_n <= 4) return line("{} = {}({});", dst, tn, inner);
        return line("{} = {}{{{{{}}}}};", dst, tn, inner);
    }
    llvm::report_fatal_error(llvm::Twine{"unsupported vector instruction: "} + cur->getOpcodeName());
}

auto Builder::lower(llvm::Instruction& cur) -> void {
    if (llvm::isa<llvm::AllocaInst>(&cur) || llvm::isa<llvm::PHINode>(&cur)) return;

    auto dst = cur.getType()->isVoidTy() ? std::string_view{} : std::string_view{values[&cur]};
    if (auto* gi = llvm::dyn_cast<llvm::GEPOperator>(&cur))
        return line("{} = {};", dst, gi->getPointerAddressSpace() == 4 ? gepbda(gi) : gepstack(gi));
    if (auto* li = llvm::dyn_cast<llvm::LoadInst>(&cur)) {
        auto rhs = li->getPointerAddressSpace() == 4
            ? load(value(li->getPointerOperand()), li->getType(), li->getAlign().value())
            : deref(li->getPointerOperand(), li->getType());
        return line("{} = {};", dst, rhs);
    }
    if (auto* si = llvm::dyn_cast<llvm::StoreInst>(&cur)) {
        auto* vv = si->getValueOperand();
        if (si->getPointerAddressSpace() == 4)
            return store(value(si->getPointerOperand()), value(vv), vv->getType(), si->getAlign().value());
        return line("{} = {};", deref(si->getPointerOperand(), vv->getType()), value(vv));
    }
    if (auto* ci = llvm::dyn_cast<llvm::CastInst>(&cur)) return cast(ci, dst);
    if (auto* bo = llvm::dyn_cast<llvm::BinaryOperator>(&cur)) return binary(bo, dst);
    if (auto* uo = llvm::dyn_cast<llvm::UnaryOperator>(&cur)) {
        if (uo->getOpcode() == llvm::Instruction::FNeg) return line("{} = -({});", dst, value(uo->getOperand(0)));
        llvm::report_fatal_error(llvm::Twine{"unsupported unary op: "} + uo->getOpcodeName());
    }
    if (auto* ci = llvm::dyn_cast<llvm::CmpInst>(&cur)) return cmp(ci, dst);
    if (auto* sel = llvm::dyn_cast<llvm::SelectInst>(&cur)) {
        if (auto* pt = llvm::dyn_cast<llvm::PointerType>(sel->getType()); pt && pt->getAddressSpace() != 4)
            llvm::report_fatal_error("unsupported non-global pointer select");
        auto cond = value(sel->getCondition());
        auto tv = value(sel->getTrueValue());
        auto fv = value(sel->getFalseValue());
        if (sel->getCondition()->getType()->isVectorTy()) return line("{} = select({}, {}, {});", dst, fv, tv, cond);
        return line("{} = ({}) ? ({}) : ({});", dst, cond, tv, fv);
    }
    if (false
        || llvm::isa<llvm::ExtractElementInst>(&cur)
        || llvm::isa<llvm::InsertElementInst>(&cur)
        || llvm::isa<llvm::ShuffleVectorInst>(&cur))
        return vector(&cur, dst);
    if (auto* call = llvm::dyn_cast<llvm::CallInst>(&cur)) {
        if (auto* ii = llvm::dyn_cast<llvm::IntrinsicInst>(call)) return intrinsic(ii, dst);
        auto* callee = call->getCalledFunction();
        if (!callee || !callee->hasFnAttribute("mttr.kind") || callee->getFnAttribute("mttr.kind").getValueAsString() != "builtin")
            llvm::report_fatal_error("unsupported function call in Metal emitter");
        return builtin(call, callee->getFnAttribute("mttr.key").getValueAsString(), dst);
    }
    llvm::report_fatal_error(llvm::Twine{"unsupported LLVM instruction: "} + cur.getOpcodeName());
}

auto Builder::phis(llvm::BasicBlock* from, llvm::BasicBlock* to) -> void {
    auto copies = llvm::SmallVector<std::tuple<llvm::PHINode*, std::string>, 8>{};
    for (auto& phi : to->phis()) {
        auto idx = phi.getBasicBlockIndex(from);
        if (idx < 0) continue;
        copies.emplace_back(&phi, value(phi.getIncomingValue(std::uint32_t(idx))));
    }
    if (copies.empty()) return;
    if (copies.size() == 1) {
        auto& [phi, rhs] = copies[0];
        return line("{} = {};", values[phi], rhs);
    }
    auto tmps = llvm::SmallVector<std::string, 8>{};
    tmps.reserve(copies.size());
    for (auto& [phi, rhs] : copies) {
        auto t = tmp();
        line("{} {} = {};", type(phi->getType()), t, rhs);
        tmps.push_back(std::move(t));
    }
    for (auto i = 0uz; i < copies.size(); ++i) {
        auto& [phi, _] = copies[i];
        line("{} = {};", values[phi], tmps[i]);
    }
}

auto Builder::ret(llvm::ReturnInst* inst) -> void {
    if (kind == Kind::anyhit && inst->getReturnValue()) line("return {};", value(inst->getReturnValue()));
    else if (kind == Kind::intersection) line("return _res;");
    else line("return;");
}

auto Builder::jump(llvm::BasicBlock* from, llvm::BasicBlock* target, llvm::BasicBlock* stop, Loop const& cur) -> void {
    phis(from, target);
    if (target == cur.exit) {
        if (cur.use_do) line("{} = true; break;", cur.flag);
        else line("break;");
        return;
    }
    if (cur.use_do && target == cur.latch) return line("break;");
    if (target == cur.hdr) return line("continue;");
    if (target == stop) return;
    region(target, stop, cur);
}

auto Builder::loop(llvm::BasicBlock* hdr, Loop const&) -> void {
    auto [ex, la] = plan.loops.lookup(hdr);
    auto use_do = la != hdr;
    auto flag = use_do ? std::format("_ex{}", next_loop++) : std::string{};
    auto inner = Loop{hdr, ex, la, use_do, flag};

    auto latch = [&] {
        auto ctx = Loop{hdr, ex, la, false, {}};
        visited.insert(la);
        for (auto& inst : *la) {
            if (inst.isTerminator()) break;
            lower(inst);
        }
        auto* term = la->getTerminator();
        if (auto* br = llvm::dyn_cast<llvm::UncondBrInst>(term)) {
            auto* succ = br->getSuccessor(0);
            phis(la, succ);
            if (succ == hdr) return line("continue;");
            if (succ == ex) return line("break;");
            llvm::report_fatal_error("unexpected latch target in Metal emitter");
        }
        auto* br = llvm::dyn_cast<llvm::CondBrInst>(term);
        if (!br) llvm::report_fatal_error("unsupported loop latch terminator in Metal emitter");
        line("if ({}) {{", value(br->getCondition()));
        ++indent;
        jump(la, br->getSuccessor(0), nullptr, ctx);
        --indent;
        block("} else {", [&] { jump(la, br->getSuccessor(1), nullptr, ctx); });
    };

    block("while (true) {", [&] {
        if (!use_do) return region(hdr, ex, inner);
        line("bool {} = false;", flag);
        line("do {");
        ++indent;
        region(hdr, la, inner);
        --indent;
        line("} while (false);");
        line("if ({}) break;", flag);
        latch();
    });
}

auto Builder::region(llvm::BasicBlock* start, llvm::BasicBlock* stop, Loop const& cur) -> void {
    auto step = [&](llvm::BasicBlock* target) -> llvm::BasicBlock* {
        if (!target) return nullptr;
        if (target == cur.exit) {
            if (cur.use_do) line("{} = true; break;", cur.flag);
            else line("break;");
            return nullptr;
        }
        if (cur.use_do && target == cur.latch) {
            line("break;");
            return nullptr;
        }
        if (target == cur.hdr) {
            line("continue;");
            return nullptr;
        }
        if (target == stop) return nullptr;
        return target;
    };

    auto branch = [&](llvm::BasicBlock* bb, llvm::CondBrInst* br) -> llvm::BasicBlock* {
        auto cond = value(br->getCondition());
        auto* t = br->getSuccessor(0);
        auto* f = br->getSuccessor(1);

        if (bb == cur.hdr && (t == cur.exit || f == cur.exit)) {
            auto exit_on_true = t == cur.exit;
            auto* next = exit_on_true ? f : t;
            block(exit_on_true ? std::format("if ({}) {{", cond) : std::format("if (!({})) {{", cond), [&] {
                jump(bb, cur.exit, stop, cur);
            });
            phis(bb, next);
            return step(next);
        }

        auto* m = plan.selections.lookup(bb);
        auto has_phi = [&](llvm::BasicBlock* target) {
            for (auto& phi : target->phis())
                if (phi.getBasicBlockIndex(bb) >= 0) return true;
            return false;
        };

        if (m && t == m && !has_phi(m)) {
            block(std::format("if (!({})) {{", cond), [&] { jump(bb, f, m, cur); });
        } else if (m && f == m && !has_phi(m)) {
            block(std::format("if ({}) {{", cond), [&] { jump(bb, t, m, cur); });
        } else {
            line("if ({}) {{", cond);
            ++indent;
            jump(bb, t, m ? m : stop, cur);
            --indent;
            block("} else {", [&] { jump(bb, f, m ? m : stop, cur); });
        }
        return step(m);
    };

    for (auto* bb = start; bb && bb != stop;) {
        if (bb != cur.hdr && plan.loops.contains(bb)) {
            loop(bb, cur);
            auto [ex, _] = plan.loops.lookup(bb);
            bb = step(ex);
            continue;
        }

        visited.insert(bb);
        for (auto& inst : *bb) {
            if (inst.isTerminator()) break;
            lower(inst);
        }

        auto* term = bb->getTerminator();
        if (auto* ri = llvm::dyn_cast<llvm::ReturnInst>(term)) {
            ret(ri);
            return;
        }
        if (llvm::isa<llvm::UnreachableInst>(term)) return;
        if (auto* br = llvm::dyn_cast<llvm::UncondBrInst>(term)) {
            auto* succ = br->getSuccessor(0);
            phis(bb, succ);
            bb = step(succ);
            continue;
        }
        if (auto* br = llvm::dyn_cast<llvm::CondBrInst>(term)) {
            bb = branch(bb, br);
            continue;
        }
        llvm::report_fatal_error("unsupported terminator in Metal emitter");
    }
}

auto Builder::name(llvm::Function& fn) const -> std::string {
    auto sbt = std::uint32_t{0};
    if (fn.hasFnAttribute("mttr.sbt")) fn.getFnAttribute("mttr.sbt").getValueAsString().getAsInteger(10, sbt);
    switch (kind) {
    case Kind::kernel:
    case Kind::raygen:
        return "mttr_main";
    case Kind::visible:
        return std::format("mttr_v_{}", sbt);
    case Kind::anyhit:
    case Kind::intersection:
        return std::format("mttr_h_{}", sbt);
    default:
        llvm::report_fatal_error("unsupported entry kind in Metal emitter");
    }
}

auto Builder::signature(llvm::Function& fn) -> std::string {
    auto sym = name(fn);
    switch (kind) {
    case Kind::kernel:
        return std::format(
            "[[kernel]] void {}(\n"
            "    constant Heap& _heap [[buffer(0)]],\n"
            "    constant uint64_t& _push_ctx [[buffer(1)]],\n"
            "    vec<uint32_t, 3> _tid [[thread_position_in_grid]],\n"
            "    vec<uint32_t, 3> _tpg [[threads_per_threadgroup]],\n"
            "    uint32_t _sgs [[threads_per_simdgroup]]\n"
            ") {{\n",
            sym
        );
    case Kind::raygen:
        return std::format(
            "[[kernel]] void {}(\n"
            "    constant Heap& _heap [[buffer(0)]],\n"
            "    constant uint64_t& _push_ctx [[buffer(1)]],\n"
            "    visible_function_table<void(constant Heap&, thread uint8_t*)> _vft [[buffer(2)]],\n"
            "    intersection_function_table<triangle_data, instancing> _ift [[buffer(3)]],\n"
            "    vec<uint32_t, 3> _tid [[thread_position_in_grid]],\n"
            "    uint32_t _sgs [[threads_per_simdgroup]]\n"
            ") {{\n",
            sym
        );
    case Kind::visible:
        return std::format(
            "[[visible]] void {}(\n"
            "    constant Heap& _heap,\n"
            "    thread uint8_t* _payload\n"
            ") {{\n",
            sym
        );
    case Kind::anyhit:
        return std::format(
            "[[intersection(triangle, triangle_data, instancing)]]\n"
            "bool {}(\n"
            "    vec<float, 3> _orig [[origin]],\n"
            "    vec<float, 3> _dir [[direction]],\n"
            "    uint32_t _prim_id [[primitive_id]],\n"
            "    uint32_t _inst_id [[instance_id]],\n"
            "    uint32_t _tlas_idx [[user_instance_id]],\n"
            "    vec<float, 2> _bary [[barycentric_coord]],\n"
            "    constant Heap& _heap [[buffer(0)]]\n"
            ") {{\n",
            sym
        );
    case Kind::intersection:
        return std::format(
            "[[intersection(bounding_box, instancing)]]\n"
            "BoxResult {}(\n"
            "    vec<float, 3> _orig [[origin]],\n"
            "    vec<float, 3> _dir [[direction]],\n"
            "    float _tmin [[min_distance]],\n"
            "    float _tmax [[max_distance]],\n"
            "    uint32_t _prim_id [[primitive_id]],\n"
            "    uint32_t _inst_id [[instance_id]],\n"
            "    uint32_t _tlas_idx [[user_instance_id]],\n"
            "    ray_data HitAttr& _attr [[payload]],\n"
            "    constant Heap& _heap [[buffer(0)]]\n"
            ") {{\n",
            sym
        );
    default:
        llvm::report_fatal_error("unsupported entry kind in Metal emitter");
    }
}

auto Builder::finish(llvm::Function& fn) -> std::string {
    auto out = std::format("// {}\n", fn.getFnAttribute("mttr.key").getValueAsString().str());
    out.append((char const*)preamble_bytes.data(), preamble_bytes.size());
    out += '\n';
    if (!types.empty()) {
        out += types;
        out += '\n';
    }
    if (!decls.empty()) {
        out += decls;
        out += '\n';
    }
    out += signature(fn);
    out += vars;
    out += body;
    out += "}\n";
    return out;
}

}

auto emit(llvm::Module& mod, llvm::Function& entry, Kind kind) -> llvm::SmallVector<char, 0> {
    auto plan = cfg::plan(entry);
    auto b = Builder{mod.getDataLayout(), kind, plan};
    b.globals(mod);
    b.locals(entry);
    b.region(plan.order.front(), nullptr, {});
    for (auto* bb : plan.order)
        if (!b.visited.contains(bb))
            llvm::report_fatal_error(llvm::Twine{"unvisited basic block in Metal CFG reconstruction: "} + bb->getName());

    auto key = entry.getFnAttribute("mttr.key").getValueAsString();
    auto src = b.finish(entry);
    Dumper::instance().write(key, "metal", src);

    auto out = llvm::SmallVector<char, 0>{};
    out.assign(src.begin(), src.end());
    return out;
}

}
