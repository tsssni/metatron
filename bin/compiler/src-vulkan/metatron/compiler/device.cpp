#include <metatron/compiler/cfg.hpp>
#include <metatron/compiler/compile.hpp>
#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/PointerIntPair.h>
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
#include <spirv-tools/libspirv.hpp>
#include <spirv/unified1/GLSL.std.450.h>
#include <spirv/unified1/spirv.hpp11>
#include <array>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <span>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <vector>

namespace mttr {

namespace {

struct Heap final {
    std::array<std::uint32_t, 2> sampled{};
    std::array<std::uint32_t, 2> sampled_t{};
    std::array<std::array<std::uint32_t, 3>, 2> storage{};
    std::array<std::array<std::uint32_t, 3>, 2> storage_t{};
    std::uint32_t tlas = 0;
    std::uint32_t tlas_t = 0;
    std::uint32_t records = 0;
    std::uint32_t sampler = 0;
    std::uint32_t sampler_t = 0;
    std::uint32_t push_ctx = 0;
    std::uint32_t hit_attr = 0;
    std::uint32_t ray_payload = 0;
    std::uint32_t hit_object = 0;
    std::uint32_t local_x = 0;
    std::uint32_t local_size = 0;
};

struct Builder final {
    llvm::DataLayout const& dl;
    std::uint32_t next_id = 1;
    std::uint32_t glsl_ext = 0;
    Heap heap{};

    std::map<std::vector<std::uint32_t>, std::uint32_t> type_cache{};
    std::map<std::vector<std::uint32_t>, std::uint32_t> const_cache{};
    std::map<std::array<std::uint32_t, 3>, std::uint32_t> arr_ts{};
    llvm::DenseMap<llvm::PointerIntPair<llvm::StructType*, 1, bool>, std::uint32_t> struct_ts{};
    llvm::DenseMap<std::uint32_t, std::uint32_t> intrinsics{};
    llvm::DenseMap<llvm::Value*, std::uint32_t> values{};
    llvm::DenseMap<llvm::Value*, std::tuple<llvm::Type*, spv::StorageClass>> ptrs{};
    llvm::DenseMap<llvm::BasicBlock*, std::uint32_t> labels{};
    std::vector<std::tuple<llvm::PHINode*, std::size_t>> phis{};
    std::vector<std::uint32_t> interfaces{};

    std::vector<std::uint32_t> capabilities{};
    std::vector<std::uint32_t> extensions{};
    std::vector<std::uint32_t> imports{};
    std::vector<std::uint32_t> memory_model{};
    std::vector<std::uint32_t> entry_points{};
    std::vector<std::uint32_t> execution_modes{};
    std::vector<std::uint32_t> debug{};
    std::vector<std::uint32_t> annotations{};
    std::vector<std::uint32_t> types{};
    std::vector<std::uint32_t> functions{};

    auto id() -> std::uint32_t;
    template<typename T>
    auto push(std::vector<std::uint32_t>& dst, T&& arg) -> void;
    template<typename... Args>
    auto inst(std::vector<std::uint32_t>& dst, spv::Op code, Args&&... args) -> void;
    template<typename... Args>
    auto op(spv::Op code, std::uint32_t ty, Args&&... args) -> std::uint32_t;
    template<typename... Args>
    auto glsl(GLSLstd450 code, std::uint32_t ty, Args&&... args) -> std::uint32_t;
    template<typename... Args>
    auto type(spv::Op code, Args&&... args) -> std::uint32_t;
    template<typename T, std::uint32_t N = 1>
    auto type() -> std::uint32_t;
    auto type(llvm::Type* ty, bool layout = false) -> std::uint32_t;
    template<typename... Args>
    auto constant(spv::Op code, std::uint32_t ty, Args&&... args) -> std::uint32_t;
    template<typename T>
    auto constant(T v, std::optional<std::uint32_t> spec_id = std::nullopt) -> std::uint32_t requires(std::is_arithmetic_v<T> || (std::is_enum_v<T> && !std::same_as<T, spv::Op>));
    auto constant(llvm::Constant* c) -> std::uint32_t;
    template<typename T>
    auto spec(std::uint32_t spec_id, T def) -> std::uint32_t;
    auto array(std::uint32_t elem_t, std::uint32_t count, std::uint32_t stride = 0) -> std::uint32_t;
    auto value(llvm::Value* v) -> std::uint32_t;

    auto global(spv::StorageClass sc, std::uint32_t pointee_t, std::uint32_t init = 0) -> std::uint32_t;
    auto bind(std::uint32_t elem_t, std::uint32_t slot) -> std::uint32_t;
    auto descriptor(std::uint32_t arr_var, std::uint32_t elem_t, std::uint32_t idx) -> std::uint32_t;
    auto intrinsic(spv::BuiltIn bi, std::uint32_t ty) -> std::uint32_t;
    auto preamble() -> void;
    auto resources() -> void;
    auto globals(llvm::Module& mod) -> void;
    auto rt(llvm::Function& fn, Kind kind) -> void;

    auto image(llvm::CallInst* call, llvm::StringRef key) -> std::uint32_t;
    auto accel(llvm::CallInst* call, llvm::StringRef key) -> std::uint32_t;
    auto subgroup(llvm::CallInst* call, llvm::StringRef key) -> std::uint32_t;
    auto atomic(llvm::CallInst* call, llvm::StringRef key) -> std::uint32_t;
    auto math(llvm::CallInst* call, llvm::StringRef key) -> std::uint32_t;
    auto shader(llvm::CallInst* call, llvm::StringRef key) -> std::uint32_t;
    auto builtin(llvm::CallInst* call, llvm::StringRef key) -> std::uint32_t;
    auto intrinsic(llvm::IntrinsicInst* call) -> std::uint32_t;
    auto deref(llvm::Value* ptr, llvm::Type* want_ty) -> std::uint32_t;
    auto gep(llvm::GEPOperator* gi) -> std::uint32_t;
    auto load(llvm::LoadInst* inst) -> std::uint32_t;
    auto store(llvm::StoreInst* inst) -> void;
    auto cast(llvm::CastInst* ci) -> std::uint32_t;
    auto binary(llvm::BinaryOperator* bo) -> std::uint32_t;
    auto cmp(llvm::CmpInst* ci) -> std::uint32_t;
    auto vector(llvm::Instruction* cur) -> std::uint32_t;
    auto phi(llvm::PHINode* pn) -> std::uint32_t;
    auto lower(llvm::Instruction& cur) -> std::uint32_t;
    auto patch() -> void;
    auto locals(llvm::Function& fn, Kind kind) -> void;
    auto block(llvm::BasicBlock* bb, cfg::Plan const& plan, Kind kind) -> void;
    auto entry(llvm::Function& fn, Kind kind, std::uint32_t fn_id) -> void;
    auto finish(llvm::StringRef key) const -> llvm::SmallVector<char, 0>;
};

auto Builder::id() -> std::uint32_t { return next_id++; }

template<typename T>
auto Builder::push(std::vector<std::uint32_t>& dst, T&& arg) -> void {
    using D = std::decay_t<T>;
    if constexpr (std::convertible_to<D, std::string_view>) {
        auto s = std::string_view{arg};
        auto words = (s.size() + 4) / 4;
        auto base = dst.size();
        dst.resize(base + words, 0u);
        std::memcpy(dst.data() + base, s.data(), s.size());
    } else if constexpr (std::is_enum_v<D> || std::integral<D>) {
        dst.push_back(std::uint32_t(arg));
    } else {
        dst.insert(dst.end(), arg.begin(), arg.end());
    }
}

template<typename... Args>
auto Builder::inst(std::vector<std::uint32_t>& dst, spv::Op code, Args&&... args) -> void {
    auto base = dst.size();
    dst.push_back(0u);
    (push(dst, std::forward<Args>(args)), ...);
    dst[base] = (std::uint32_t(dst.size() - base) << 16) | std::uint32_t(code);
}

template<typename... Args>
auto Builder::op(spv::Op code, std::uint32_t ty, Args&&... args) -> std::uint32_t {
    auto res = id();
    inst(functions, code, ty, res, std::forward<Args>(args)...);
    return res;
}

template<typename... Args>
auto Builder::glsl(GLSLstd450 code, std::uint32_t ty, Args&&... args) -> std::uint32_t {
    return op(spv::Op::OpExtInst, ty, glsl_ext, code, std::forward<Args>(args)...);
}

template<typename... Args>
auto Builder::type(spv::Op code, Args&&... args) -> std::uint32_t {
    auto key = std::vector<std::uint32_t>{std::uint32_t(code)};
    (push(key, std::forward<Args>(args)), ...);
    if (auto it = type_cache.find(key); it != type_cache.end()) return it->second;
    auto t = id();
    inst(types, code, t, std::span<std::uint32_t const>{key.data() + 1, key.size() - 1});
    return type_cache[std::move(key)] = t;
}

template<typename T, std::uint32_t N>
auto Builder::type() -> std::uint32_t {
    if constexpr (N > 1) {
        return type(spv::Op::OpTypeVector, type<T>(), N);
    } else if constexpr (std::same_as<T, void>) {
        return type(spv::Op::OpTypeVoid);
    } else if constexpr (std::same_as<T, bool>) {
        return type(spv::Op::OpTypeBool);
    } else if constexpr (std::floating_point<T>) {
        return type(spv::Op::OpTypeFloat, std::uint32_t(sizeof(T) * 8));
    } else if constexpr (std::integral<T>) {
        return type(spv::Op::OpTypeInt, std::uint32_t(sizeof(T) * 8), std::uint32_t(std::signed_integral<T>));
    } else {
        static_assert(false, "unsupported SPIR-V type");
    }
}

template<typename... Args>
auto Builder::constant(spv::Op code, std::uint32_t ty, Args&&... args) -> std::uint32_t {
    auto key = std::vector<std::uint32_t>{std::uint32_t(code), ty};
    (push(key, std::forward<Args>(args)), ...);
    if (auto it = const_cache.find(key); it != const_cache.end()) return it->second;
    auto c = id();
    inst(types, code, ty, c, std::span<std::uint32_t const>{key.data() + 2, key.size() - 2});
    return const_cache[std::move(key)] = c;
}

template<typename T>
auto Builder::constant(T v, std::optional<std::uint32_t> spec_id) -> std::uint32_t requires(std::is_arithmetic_v<T> || (std::is_enum_v<T> && !std::same_as<T, spv::Op>)) {
    auto emit = [&](spv::Op code, std::uint32_t ty, auto... words) -> std::uint32_t {
        if (!spec_id) return constant(code, ty, words...);
        auto c = id();
        inst(types, code, ty, c, words...);
        inst(annotations, spv::Op::OpDecorate, c, spv::Decoration::SpecId, *spec_id);
        return c;
    };
    if constexpr (std::same_as<T, bool>) {
        auto ty = type<bool>();
        if (spec_id) return emit(v ? spv::Op::OpSpecConstantTrue : spv::Op::OpSpecConstantFalse, ty);
        return emit(v ? spv::Op::OpConstantTrue : spv::Op::OpConstantFalse, ty);
    } else if constexpr (std::is_enum_v<T>) {
        return constant(std::uint32_t(v), spec_id);
    } else if constexpr (std::floating_point<T>) {
        auto ty = type<T>();
        auto code = spec_id ? spv::Op::OpSpecConstant : spv::Op::OpConstant;
        if constexpr (sizeof(T) == 4) {
            return emit(code, ty, std::bit_cast<std::uint32_t>(v));
        } else {
            static_assert(sizeof(T) == 8);
            auto u = std::bit_cast<std::uint64_t>(v);
            return emit(code, ty, std::uint32_t(u), std::uint32_t(u >> 32));
        }
    } else if constexpr (std::integral<T>) {
        auto ty = type<std::make_unsigned_t<T>>();
        auto code = spec_id ? spv::Op::OpSpecConstant : spv::Op::OpConstant;
        auto u = std::uint64_t(std::make_unsigned_t<T>(v));
        if constexpr (sizeof(T) <= 4) {
            return emit(code, ty, std::uint32_t(u));
        } else {
            static_assert(sizeof(T) == 8);
            return emit(code, ty, std::uint32_t(u), std::uint32_t(u >> 32));
        }
    } else {
        static_assert(false, "unsupported constant type");
    }
}

template<typename T>
auto Builder::spec(std::uint32_t spec_id, T def) -> std::uint32_t {
    return constant(def, spec_id);
}

auto Builder::array(std::uint32_t elem_t, std::uint32_t count, std::uint32_t stride) -> std::uint32_t {
    auto key = std::array{elem_t, count, stride};
    if (auto it = arr_ts.find(key); it != arr_ts.end()) return it->second;
    auto len = constant(count);
    auto t = id();
    inst(types, spv::Op::OpTypeArray, t, elem_t, len);
    if (stride) inst(annotations, spv::Op::OpDecorate, t, spv::Decoration::ArrayStride, stride);
    return arr_ts[key] = t;
}

auto Builder::type(llvm::Type* ty, bool layout) -> std::uint32_t {
    if (ty->isVoidTy()) return type<void>();
    if (auto* it = llvm::dyn_cast<llvm::IntegerType>(ty)) {
        auto bits = it->getBitWidth();
        if (bits == 1) return layout ? type<std::uint8_t>() : type<bool>();
        if (bits == 8 || bits == 16 || bits == 32 || bits == 64) return type(spv::Op::OpTypeInt, bits, 0u);
        llvm::report_fatal_error(llvm::Twine{"unsupported integer bitwidth: "} + llvm::Twine{bits});
    }
    if (ty->isHalfTy()) return type(spv::Op::OpTypeFloat, 16u);
    if (ty->isFloatTy()) return type<float>();
    if (ty->isDoubleTy()) return type<double>();
    if (ty->isPointerTy()) return type<std::uint64_t>();
    if (auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ty)) {
        auto n = vt->getNumElements();
        auto elem_t = type(vt->getElementType(), layout);
        if (n == 1) return elem_t;
        if (n >= 2 && n <= 4) return type(spv::Op::OpTypeVector, elem_t, n);
        auto stride = layout ? std::uint32_t(dl.getTypeAllocSize(vt->getElementType())) : 0u;
        return array(elem_t, n, stride);
    }
    if (auto* at = llvm::dyn_cast<llvm::ArrayType>(ty)) {
        auto elem_t = type(at->getElementType(), layout);
        auto stride = layout ? std::uint32_t(dl.getTypeAllocSize(at->getElementType())) : 0u;
        return array(elem_t, std::uint32_t(at->getNumElements()), stride);
    }
    if (auto* st = llvm::dyn_cast<llvm::StructType>(ty)) {
        auto key = llvm::PointerIntPair<llvm::StructType*, 1, bool>{st, layout};
        if (auto it = struct_ts.find(key); it != struct_ts.end()) return it->second;

        auto members = std::vector<std::uint32_t>{};
        members.reserve(st->getNumElements());
        for (auto* elem : st->elements())
            members.push_back(type(elem, layout));

        auto t = id();
        inst(types, spv::Op::OpTypeStruct, t, members);
        if (layout) {
            auto* sl = dl.getStructLayout(st);
            for (auto i = 0u; i < st->getNumElements(); ++i)
                inst(annotations, spv::Op::OpMemberDecorate, t, i, spv::Decoration::Offset, std::uint32_t(sl->getElementOffset(i)));
        }
        return struct_ts[key] = t;
    }
    llvm::report_fatal_error("unsupported LLVM type in Vulkan SPIR-V emitter");
}

auto Builder::constant(llvm::Constant* c) -> std::uint32_t {
    auto ty = type(c->getType());
    auto splat = [&](std::uint32_t elem_c) -> std::uint32_t {
        auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(c->getType());
        if (!vt || vt->getNumElements() == 1) return elem_c;
        auto elems = llvm::SmallVector<std::uint32_t, 16>(vt->getNumElements(), elem_c);
        return constant(spv::Op::OpConstantComposite, ty, elems);
    };

    if (llvm::isa<llvm::UndefValue>(c)) return constant(spv::Op::OpUndef, ty);
    if (llvm::isa<llvm::ConstantAggregateZero>(c)) return constant(spv::Op::OpConstantNull, ty);
    if (llvm::isa<llvm::ConstantPointerNull>(c)) return splat(constant(std::uint64_t{0}));
    if (auto* ci = llvm::dyn_cast<llvm::ConstantInt>(c)) {
        auto scalar_t = type(c->getType()->getScalarType());
        auto bits = ci->getBitWidth();
        if (bits == 1) return splat(constant(ci->isOne() ? spv::Op::OpConstantTrue : spv::Op::OpConstantFalse, scalar_t));
        auto v = ci->getZExtValue();
        auto elem_c = bits <= 32
            ? constant(spv::Op::OpConstant, scalar_t, std::uint32_t(v))
            : constant(spv::Op::OpConstant, scalar_t, std::uint32_t(v), std::uint32_t(v >> 32));
        return splat(elem_c);
    }
    if (auto* cf = llvm::dyn_cast<llvm::ConstantFP>(c)) {
        auto* s = c->getType()->getScalarType();
        auto scalar_t = type(s);
        auto v = cf->getValueAPF().bitcastToAPInt().getZExtValue();
        auto elem_c = s->isDoubleTy()
            ? constant(spv::Op::OpConstant, scalar_t, std::uint32_t(v), std::uint32_t(v >> 32))
            : constant(spv::Op::OpConstant, scalar_t, std::uint32_t(v));
        return splat(elem_c);
    }
    if (llvm::isa<llvm::ConstantDataSequential>(c) || llvm::isa<llvm::ConstantAggregate>(c)) {
        auto n = 0u;
        if (auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(c->getType())) n = vt->getNumElements();
        else if (auto* at = llvm::dyn_cast<llvm::ArrayType>(c->getType())) n = std::uint32_t(at->getNumElements());
        else n = llvm::cast<llvm::StructType>(c->getType())->getNumElements();
        if (auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(c->getType()); vt && n == 1)
            return constant(c->getAggregateElement(0u));
        auto elems = std::vector<std::uint32_t>{};
        elems.reserve(n);
        for (auto i = 0u; i < n; ++i) elems.push_back(constant(c->getAggregateElement(i)));
        return constant(spv::Op::OpConstantComposite, ty, elems);
    }
    llvm::report_fatal_error("unsupported LLVM constant in Vulkan SPIR-V emitter");
}

auto Builder::value(llvm::Value* v) -> std::uint32_t {
    if (auto it = values.find(v); it != values.end()) return it->second;
    if (auto* ce = llvm::dyn_cast<llvm::ConstantExpr>(v))
        if (auto* ge = llvm::dyn_cast<llvm::GEPOperator>(ce)) return gep(ge);
    if (auto* c = llvm::dyn_cast<llvm::Constant>(v)) return constant(c);
    llvm::report_fatal_error("unmapped LLVM value in Vulkan SPIR-V emitter");
}

auto Builder::global(spv::StorageClass sc, std::uint32_t pointee_t, std::uint32_t init) -> std::uint32_t {
    auto ptr_t = type(spv::Op::OpTypePointer, sc, pointee_t);
    auto var = id();
    if (init) inst(types, spv::Op::OpVariable, ptr_t, var, sc, init);
    else inst(types, spv::Op::OpVariable, ptr_t, var, sc);
    interfaces.push_back(var);
    return var;
}

auto Builder::bind(std::uint32_t elem_t, std::uint32_t slot) -> std::uint32_t {
    auto arr_t = id();
    inst(types, spv::Op::OpTypeRuntimeArray, arr_t, elem_t);
    auto var = global(spv::StorageClass::UniformConstant, arr_t);
    inst(annotations, spv::Op::OpDecorate, var, spv::Decoration::DescriptorSet, 0u);
    inst(annotations, spv::Op::OpDecorate, var, spv::Decoration::Binding, slot);
    return var;
}

auto Builder::descriptor(std::uint32_t arr_var, std::uint32_t elem_t, std::uint32_t idx) -> std::uint32_t {
    auto ptr_t = type(spv::Op::OpTypePointer, spv::StorageClass::UniformConstant, elem_t);
    auto ac = op(spv::Op::OpAccessChain, ptr_t, arr_var, idx);
    auto val = op(spv::Op::OpLoad, elem_t, ac);
    inst(annotations, spv::Op::OpDecorate, ac, spv::Decoration::NonUniform);
    inst(annotations, spv::Op::OpDecorate, val, spv::Decoration::NonUniform);
    return val;
}

auto Builder::intrinsic(spv::BuiltIn bi, std::uint32_t ty) -> std::uint32_t {
    auto key = std::uint32_t(bi);
    if (auto it = intrinsics.find(key); it != intrinsics.end()) return it->second;
    auto var = global(spv::StorageClass::Input, ty);
    inst(annotations, spv::Op::OpDecorate, var, spv::Decoration::BuiltIn, bi);
    return intrinsics[key] = var;
}

auto Builder::preamble() -> void {
    auto constexpr caps = std::array{
        spv::Capability::Shader,
        spv::Capability::Int8,
        spv::Capability::Int16,
        spv::Capability::Int64,
        spv::Capability::Float16,
        spv::Capability::Float64,
        spv::Capability::Int64Atomics,
        spv::Capability::AtomicFloat32AddEXT,
        spv::Capability::PhysicalStorageBufferAddresses,
        spv::Capability::RuntimeDescriptorArray,
        spv::Capability::ShaderNonUniform,
        spv::Capability::SampledImageArrayNonUniformIndexing,
        spv::Capability::StorageImageArrayNonUniformIndexing,
        spv::Capability::ImageQuery,
        spv::Capability::StorageImageReadWithoutFormat,
        spv::Capability::StorageImageWriteWithoutFormat,
        spv::Capability::GroupNonUniform,
        spv::Capability::GroupNonUniformVote,
        spv::Capability::GroupNonUniformArithmetic,
        spv::Capability::GroupNonUniformBallot,
        spv::Capability::GroupNonUniformShuffle,
        spv::Capability::RayTracingKHR,
        spv::Capability::ShaderInvocationReorderEXT,
        spv::Capability::VulkanMemoryModel,
        spv::Capability::VulkanMemoryModelDeviceScope,
        spv::Capability::FloatControls2,
    };
    auto constexpr exts = std::array<std::string_view, 4>{
        "SPV_KHR_ray_tracing",
        "SPV_EXT_shader_invocation_reorder",
        "SPV_EXT_shader_atomic_float_add",
        "SPV_KHR_float_controls2",
    };

    for (auto c : caps) inst(capabilities, spv::Op::OpCapability, c);
    for (auto e : exts) inst(extensions, spv::Op::OpExtension, e);
    glsl_ext = id();
    inst(imports, spv::Op::OpExtInstImport, glsl_ext, "GLSL.std.450");
    inst(memory_model, spv::Op::OpMemoryModel, spv::AddressingModel::PhysicalStorageBuffer64, spv::MemoryModel::Vulkan);
}

auto Builder::resources() -> void {
    auto elems = std::array{type<float>(), type<std::int32_t>(), type<std::uint32_t>()};
    auto dims = std::array{spv::Dim::Dim2D, spv::Dim::Dim3D};

    auto img = [&](std::uint32_t elem_t, std::size_t d, bool storage) -> std::tuple<std::uint32_t, std::uint32_t> {
        auto img_t = id();
        inst(types, spv::Op::OpTypeImage, img_t, elem_t, dims[d], 0u, 0u, 0u, storage ? 2u : 1u, spv::ImageFormat::Unknown);
        return {bind(img_t, storage ? 1u : 0u), img_t};
    };

    for (auto d = 0uz; d < 2; ++d) {
        std::tie(heap.sampled[d], heap.sampled_t[d]) = img(type<float>(), d, false);
        for (auto k = 0uz; k < 3; ++k)
            std::tie(heap.storage[d][k], heap.storage_t[d][k]) = img(elems[k], d, true);
    }

    heap.tlas_t = type(spv::Op::OpTypeAccelerationStructureKHR);
    heap.tlas = bind(heap.tlas_t, 2u);
    heap.sampler_t = type(spv::Op::OpTypeSampler);
    heap.sampler = global(spv::StorageClass::UniformConstant, heap.sampler_t);
    inst(annotations, spv::Op::OpDecorate, heap.sampler, spv::Decoration::DescriptorSet, 0u);
    inst(annotations, spv::Op::OpDecorate, heap.sampler, spv::Decoration::Binding, 3u);

    auto rec_arr_t = id();
    inst(types, spv::Op::OpTypeRuntimeArray, rec_arr_t, type<std::uint64_t>());
    inst(annotations, spv::Op::OpDecorate, rec_arr_t, spv::Decoration::ArrayStride, 8u);
    auto rec_blk_t = id();
    inst(types, spv::Op::OpTypeStruct, rec_blk_t, rec_arr_t);
    inst(annotations, spv::Op::OpDecorate, rec_blk_t, spv::Decoration::Block);
    inst(annotations, spv::Op::OpMemberDecorate, rec_blk_t, 0u, spv::Decoration::Offset, 0u);
    inst(annotations, spv::Op::OpMemberDecorate, rec_blk_t, 0u, spv::Decoration::NonWritable);
    heap.records = global(spv::StorageClass::StorageBuffer, rec_blk_t);
    inst(annotations, spv::Op::OpDecorate, heap.records, spv::Decoration::DescriptorSet, 0u);
    inst(annotations, spv::Op::OpDecorate, heap.records, spv::Decoration::Binding, 4u);

    auto pc_t = id();
    inst(types, spv::Op::OpTypeStruct, pc_t, type<std::uint64_t>());
    inst(annotations, spv::Op::OpDecorate, pc_t, spv::Decoration::Block);
    inst(annotations, spv::Op::OpMemberDecorate, pc_t, 0u, spv::Decoration::Offset, 0u);
    heap.push_ctx = global(spv::StorageClass::PushConstant, pc_t);
}

auto Builder::globals(llvm::Module& mod) -> void {
    auto callable = [&](llvm::GlobalVariable& gv) -> std::tuple<std::uint32_t, spv::StorageClass> {
        auto ty = type(gv.getValueType());
        auto name = gv.getName();
        if (name == "mttr.callable.in")
            return {global(spv::StorageClass::IncomingCallableDataKHR, ty), spv::StorageClass::IncomingCallableDataKHR};
        if (name.consume_front("mttr.callable.out.")) {
            auto loc = 0u;
            if (name.getAsInteger(10, loc)) llvm::report_fatal_error("invalid callable payload location");
            auto var = global(spv::StorageClass::CallableDataKHR, ty);
            inst(annotations, spv::Op::OpDecorate, var, spv::Decoration::Location, loc);
            return {var, spv::StorageClass::CallableDataKHR};
        }
        llvm::report_fatal_error(llvm::Twine{"unsupported callable global: "} + name);
    };

    for (auto& gv : mod.globals()) {
        if (gv.getAddressSpace() == addrspace_callable) {
            auto [var, sc] = callable(gv);
            values[&gv] = var;
            ptrs[&gv] = {gv.getValueType(), sc};
            continue;
        }
        if (gv.use_empty()) continue;
        if (gv.getAddressSpace() != 1 || !gv.isConstant() || !gv.hasInitializer())
            llvm::report_fatal_error(llvm::Twine{"unsupported global variable: "} + gv.getName());
        auto init = constant(gv.getInitializer());
        values[&gv] = global(spv::StorageClass::Private, type(gv.getValueType()), init);
        ptrs[&gv] = {gv.getValueType(), spv::StorageClass::Private};
    }
}

auto Builder::rt(llvm::Function& fn, Kind kind) -> void {
    if (kind == Kind::kernel) {
        auto dim = 0u;
        fn.getFnAttribute("mttr.dim").getValueAsString().getAsInteger(10, dim);
        auto v3u = type<std::uint32_t, 3>();
        if (dim == 1) {
            heap.local_x = spec(0u, 1u);
            heap.local_size = id();
            inst(types, spv::Op::OpSpecConstantComposite, v3u, heap.local_size, heap.local_x, constant(1u), constant(1u));
        } else if (dim == 2) {
            heap.local_size = constant(spv::Op::OpConstantComposite, v3u, constant(8u), constant(8u), constant(1u));
        } else {
            heap.local_size = constant(spv::Op::OpConstantComposite, v3u, constant(4u), constant(4u), constant(4u));
        }
        return;
    }
    if (kind == Kind::raygen) {
        heap.ray_payload = global(spv::StorageClass::RayPayloadKHR, type<std::uint32_t>());
        inst(annotations, spv::Op::OpDecorate, heap.ray_payload, spv::Decoration::Location, 0u);
        heap.hit_attr = global(spv::StorageClass::HitObjectAttributeEXT, type<float, 2>());
    } else if (kind == Kind::anyhit || kind == Kind::intersection) {
        heap.hit_attr = global(spv::StorageClass::HitAttributeKHR, type<float, 2>());
    }
}

auto Builder::image(llvm::CallInst* call, llvm::StringRef key) -> std::uint32_t {
    auto dim = [&](llvm::Value* v) -> std::size_t {
        if (auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(v->getType())) {
            auto n = vt->getNumElements();
            if (n == 2 || n == 3) return n == 3 ? 1uz : 0uz;
        } else if (auto* ci = llvm::dyn_cast<llvm::ConstantInt>(v)) {
            auto n = ci->getZExtValue();
            if (n == 2 || n == 3) return n == 3 ? 1uz : 0uz;
        }
        llvm::report_fatal_error("image dims must be 2 or 3");
    };

    auto sample = [&](std::uint32_t img, std::size_t d) -> std::uint32_t {
        auto samp = op(spv::Op::OpLoad, heap.sampler_t, heap.sampler);
        auto si = op(spv::Op::OpSampledImage, type(spv::Op::OpTypeSampledImage, heap.sampled_t[d]), img, samp);
        inst(annotations, spv::Op::OpDecorate, si, spv::Decoration::NonUniform);
        return si;
    };

    auto idx = value(call->getArgOperand(0));
    if (key.consume_front("sampled::")) {
        if (key == "grad") {
            auto si = sample(descriptor(heap.sampled[0], heap.sampled_t[0], idx), 0uz);
            return op(spv::Op::OpImageSampleExplicitLod, type<float, 4>(), si, value(call->getArgOperand(1)), spv::ImageOperandsMask::Grad, value(call->getArgOperand(2)), value(call->getArgOperand(3)));
        }

        auto d = dim(call->getArgOperand(1));
        auto img = descriptor(heap.sampled[d], heap.sampled_t[d], idx);
        if (key == "size") {
            auto sz_t = d == 0 ? type<std::uint32_t, 2>() : type<std::uint32_t, 3>();
            auto sz = op(spv::Op::OpImageQuerySizeLod, sz_t, img, value(call->getArgOperand(2)));
            if (d == 1) return sz;
            auto lv = op(spv::Op::OpImageQueryLevels, type<std::uint32_t>(), img);
            return op(spv::Op::OpCompositeConstruct, type<std::uint32_t, 3>(), sz, lv);
        }
        if (key == "load")
            return op(spv::Op::OpImageFetch, type<float, 4>(), img, value(call->getArgOperand(1)), spv::ImageOperandsMask::Lod, value(call->getArgOperand(2)));
        if (key == "lod")
            return op(spv::Op::OpImageSampleExplicitLod, type<float, 4>(), sample(img, d), value(call->getArgOperand(1)), spv::ImageOperandsMask::Lod, constant(0.f));
    } else if (key.consume_front("storage::")) {
        auto d = dim(call->getArgOperand(1));
        if (key == "size") {
            auto img = descriptor(heap.storage[d][0], heap.storage_t[d][0], idx);
            if (d == 1) return op(spv::Op::OpImageQuerySize, type<std::uint32_t, 3>(), img);
            auto sz = op(spv::Op::OpImageQuerySize, type<std::uint32_t, 2>(), img);
            return op(spv::Op::OpCompositeConstruct, type<std::uint32_t, 3>(), sz, constant(1u));
        }
        auto k = 0uz;
        if (key.starts_with("s")) k = 1uz;
        else if (key.starts_with("u")) k = 2uz;
        auto img = descriptor(heap.storage[d][k], heap.storage_t[d][k], idx);
        auto coord = value(call->getArgOperand(1));
        if (key.ends_with("load")) {
            auto raw_ts = std::array{type<float, 4>(), type<std::int32_t, 4>(), type<std::uint32_t, 4>()};
            auto res = op(spv::Op::OpImageRead, raw_ts[k], img, coord);
            if (k == 1) return op(spv::Op::OpBitcast, type<std::uint32_t, 4>(), res);
            return res;
        }
        if (key.ends_with("store")) {
            auto val = value(call->getArgOperand(2));
            if (k == 1) val = op(spv::Op::OpBitcast, type<std::int32_t, 4>(), val);
            inst(functions, spv::Op::OpImageWrite, img, coord, val);
            return 0u;
        }
    }
    llvm::report_fatal_error(llvm::Twine{"unsupported image builtin: "} + key);
}

auto Builder::accel(llvm::CallInst* call, llvm::StringRef key) -> std::uint32_t {
    if (key == "trace") {
        auto tlas = descriptor(heap.tlas, heap.tlas_t, value(call->getArgOperand(0)));
        auto flags = op(spv::Op::OpSelect, type<std::uint32_t>(), value(call->getArgOperand(6)), constant(spv::RayFlagsMask::TerminateOnFirstHitKHR), constant(0u));
        inst(
            functions, spv::Op::OpHitObjectTraceRayEXT,
            heap.hit_object, tlas, flags, value(call->getArgOperand(5)), constant(0u), constant(1u), constant(0u),
            value(call->getArgOperand(1)), value(call->getArgOperand(3)), value(call->getArgOperand(2)), value(call->getArgOperand(4)),
            heap.ray_payload
        );
        return op(spv::Op::OpHitObjectIsHitEXT, type<bool>(), heap.hit_object);
    }
    if (key == "instance") return op(spv::Op::OpHitObjectGetInstanceIdEXT, type<std::uint32_t>(), heap.hit_object);
    if (key == "primitive") return op(spv::Op::OpHitObjectGetPrimitiveIndexEXT, type<std::uint32_t>(), heap.hit_object);
    if (key == "bary") {
        inst(functions, spv::Op::OpHitObjectGetAttributesEXT, heap.hit_object, heap.hit_attr);
        return op(spv::Op::OpLoad, type<float, 2>(), heap.hit_attr);
    }
    if (key == "t") return op(spv::Op::OpHitObjectGetRayTMaxEXT, type<float>(), heap.hit_object);
    if (key == "front") {
        auto kind = op(spv::Op::OpHitObjectGetHitKindEXT, type<std::uint32_t>(), heap.hit_object);
        return op(spv::Op::OpIEqual, type<bool>(), kind, constant(0xFEu));
    }
    if (key == "reorder") {
        inst(functions, spv::Op::OpReorderThreadWithHintEXT, value(call->getArgOperand(0)), value(call->getArgOperand(1)));
        return 0u;
    }
    llvm::report_fatal_error(llvm::Twine{"unsupported accel builtin: "} + key);
}

auto Builder::subgroup(llvm::CallInst* call, llvm::StringRef key) -> std::uint32_t {
    auto scope = constant(spv::Scope::Subgroup);
    if (key == "size") return op(spv::Op::OpLoad, type<std::uint32_t>(), intrinsic(spv::BuiltIn::SubgroupSize, type<std::uint32_t>()));
    if (key == "elect") return op(spv::Op::OpGroupNonUniformElect, type<bool>(), scope);
    if (key == "ballot") {
        auto b = op(spv::Op::OpGroupNonUniformBallot, type<std::uint32_t, 4>(), scope, value(call->getArgOperand(0)));
        auto lo = op(spv::Op::OpVectorShuffle, type<std::uint32_t, 2>(), b, b, 0u, 1u);
        return op(spv::Op::OpBitcast, type<std::uint64_t>(), lo);
    }

    auto ty = type(call->getType());
    auto val = value(call->getArgOperand(0));
    if (key == "broadcast") return op(spv::Op::OpGroupNonUniformBroadcast, ty, scope, val, value(call->getArgOperand(1)));
    if (key == "shuffle") return op(spv::Op::OpGroupNonUniformShuffle, ty, scope, val, value(call->getArgOperand(1)));
    if (key == "sum" || key == "prefix") {
        auto code = call->getType()->isFPOrFPVectorTy() ? spv::Op::OpGroupNonUniformFAdd : spv::Op::OpGroupNonUniformIAdd;
        auto grp = key == "sum" ? spv::GroupOperation::Reduce : spv::GroupOperation::ExclusiveScan;
        return op(code, ty, scope, grp, val);
    }

    auto constexpr table = std::array<std::tuple<llvm::StringRef, spv::Op>, 6>{{
        {"fmin", spv::Op::OpGroupNonUniformFMin},
        {"smin", spv::Op::OpGroupNonUniformSMin},
        {"umin", spv::Op::OpGroupNonUniformUMin},
        {"fmax", spv::Op::OpGroupNonUniformFMax},
        {"smax", spv::Op::OpGroupNonUniformSMax},
        {"umax", spv::Op::OpGroupNonUniformUMax},
    }};
    for (auto [name, code] : table)
        if (key == name) return op(code, ty, scope, spv::GroupOperation::Reduce, val);
    llvm::report_fatal_error(llvm::Twine{"unsupported subgroup builtin: "} + key);
}

auto Builder::atomic(llvm::CallInst* call, llvm::StringRef key) -> std::uint32_t {
    auto mask = [&](llvm::Value* v, bool allow_acq, bool allow_rel, bool barrier = false) -> std::uint32_t {
        auto* ci = llvm::dyn_cast<llvm::ConstantInt>(v);
        if (!ci) llvm::report_fatal_error("atomic memory order must be constant");
        auto o = ci->getZExtValue();
        auto acq = allow_acq && (o == 1 || o == 2 || o == 4 || o == 5);
        auto rel = allow_rel && (o == 3 || o == 4 || o == 5);
        auto m = 0u;
        if (acq && rel) m = std::uint32_t(spv::MemorySemanticsMask::AcquireRelease);
        else if (acq) m = std::uint32_t(spv::MemorySemanticsMask::Acquire);
        else if (rel) m = std::uint32_t(spv::MemorySemanticsMask::Release);
        if (m) {
            m |= std::uint32_t(spv::MemorySemanticsMask::UniformMemory);
            if (barrier) {
                m |= std::uint32_t(spv::MemorySemanticsMask::ImageMemory);
                if (acq) m |= std::uint32_t(spv::MemorySemanticsMask::MakeVisible);
                if (rel) m |= std::uint32_t(spv::MemorySemanticsMask::MakeAvailable);
            }
        }
        return m;
    };

    auto ptr = [&](std::uint32_t elem_t) -> std::uint32_t {
        auto ptr_t = type(spv::Op::OpTypePointer, spv::StorageClass::PhysicalStorageBuffer, elem_t);
        return op(spv::Op::OpConvertUToPtr, ptr_t, value(call->getArgOperand(0)));
    };

    auto scope = constant(spv::Scope::Device);
    if (key == "fence") {
        if (auto m = mask(call->getArgOperand(0), true, true, true))
            inst(functions, spv::Op::OpMemoryBarrier, scope, constant(m));
        return 0u;
    }
    if (key == "store") {
        auto elem_t = type(call->getArgOperand(1)->getType());
        inst(functions, spv::Op::OpAtomicStore, ptr(elem_t), scope, constant(mask(call->getArgOperand(2), false, true)), value(call->getArgOperand(1)));
        return 0u;
    }

    auto ty = type(call->getType());
    if (key == "load") return op(spv::Op::OpAtomicLoad, ty, ptr(ty), scope, constant(mask(call->getArgOperand(1), true, false)));
    if (key == "cas") {
        auto eq = constant(mask(call->getArgOperand(3), true, true));
        auto neq = constant(mask(call->getArgOperand(3), true, false));
        return op(spv::Op::OpAtomicCompareExchange, ty, ptr(ty), scope, eq, neq, value(call->getArgOperand(2)), value(call->getArgOperand(1)));
    }

    auto constexpr rmw = std::array<std::tuple<llvm::StringRef, spv::Op>, 3>{{
        {"exchange", spv::Op::OpAtomicExchange},
        {"fadd", spv::Op::OpAtomicFAddEXT},
        {"iadd", spv::Op::OpAtomicIAdd},
    }};
    for (auto [name, code] : rmw)
        if (key == name) return op(code, ty, ptr(ty), scope, constant(mask(call->getArgOperand(2), true, true)), value(call->getArgOperand(1)));

    auto constexpr minmax = std::array<std::tuple<llvm::StringRef, spv::Op>, 4>{{
        {"smin", spv::Op::OpAtomicSMin},
        {"umin", spv::Op::OpAtomicUMin},
        {"smax", spv::Op::OpAtomicSMax},
        {"umax", spv::Op::OpAtomicUMax},
    }};
    for (auto [name, code] : minmax)
        if (key == name) return op(code, ty, ptr(ty), scope, constant(0u), value(call->getArgOperand(1)));
    llvm::report_fatal_error(llvm::Twine{"unsupported atomic builtin: "} + key);
}

auto Builder::math(llvm::CallInst* call, llvm::StringRef key) -> std::uint32_t {
    if (key == "dot")
        return op(spv::Op::OpDot, type(call->getType()), value(call->getArgOperand(0)), value(call->getArgOperand(1)));

    auto constexpr table = std::array<std::tuple<llvm::StringRef, GLSLstd450>, 10>{{
        {"length", GLSLstd450Length},
        {"normalize", GLSLstd450Normalize},
        {"cross", GLSLstd450Cross},
        {"reflect", GLSLstd450Reflect},
        {"refract", GLSLstd450Refract},
        {"fclamp", GLSLstd450FClamp},
        {"sclamp", GLSLstd450SClamp},
        {"uclamp", GLSLstd450UClamp},
        {"lerp", GLSLstd450FMix},
        {"atanh", GLSLstd450Atanh},
    }};
    for (auto [name, code] : table) {
        if (key != name) continue;
        auto args = llvm::SmallVector<std::uint32_t, 4>{};
        for (auto& arg : call->args()) args.push_back(value(arg.get()));
        return glsl(code, type(call->getType()), args);
    }
    llvm::report_fatal_error(llvm::Twine{"unsupported math builtin: "} + key);
}

auto Builder::shader(llvm::CallInst* call, llvm::StringRef key) -> std::uint32_t {
    if (key == "mttr.callable.exec") {
        inst(functions, spv::Op::OpExecuteCallableKHR, value(call->getArgOperand(0)), value(call->getArgOperand(1)));
        return 0u;
    }
    if (!key.consume_front("mttr.rt.")) llvm::report_fatal_error(llvm::Twine{"unsupported shader builtin: "} + key);
    if (key == "push_ctx") {
        auto ptr_t = type(spv::Op::OpTypePointer, spv::StorageClass::PushConstant, type<std::uint64_t>());
        return op(spv::Op::OpLoad, type<std::uint64_t>(), op(spv::Op::OpAccessChain, ptr_t, heap.push_ctx, constant(0u)));
    }
    if (key == "shader_record") {
        auto u32_t = type<std::uint32_t>();
        auto u64_t = type<std::uint64_t>();
        auto tlas_idx = op(spv::Op::OpLoad, u32_t, intrinsic(spv::BuiltIn::InstanceCustomIndexKHR, u32_t));
        auto inst_id = op(spv::Op::OpLoad, u32_t, intrinsic(spv::BuiltIn::InstanceId, u32_t));
        auto sb_ptr_t = type(spv::Op::OpTypePointer, spv::StorageClass::StorageBuffer, u64_t);
        auto table_ptr = op(spv::Op::OpAccessChain, sb_ptr_t, heap.records, constant(0u), tlas_idx);
        auto base = op(spv::Op::OpLoad, u64_t, table_ptr, spv::MemoryAccessMask::NonPrivatePointer);
        auto off = op(spv::Op::OpIMul, u64_t, op(spv::Op::OpUConvert, u64_t, inst_id), constant(std::uint64_t{8}));
        auto addr = op(spv::Op::OpIAdd, u64_t, base, off);
        auto psb_ptr_t = type(spv::Op::OpTypePointer, spv::StorageClass::PhysicalStorageBuffer, u64_t);
        auto elem_ptr = op(spv::Op::OpConvertUToPtr, psb_ptr_t, addr);
        auto flags = spv::MemoryAccessMask::MaskNone
            | spv::MemoryAccessMask::Aligned
            | spv::MemoryAccessMask::NonPrivatePointer;
        return op(spv::Op::OpLoad, u64_t, elem_ptr, flags, 8u);
    }
    if (key == "workgroup_size") return heap.local_size;
    if (key == "hit_attribute") return op(spv::Op::OpLoad, type<float, 2>(), heap.hit_attr);
    if (key == "ray_tmax") return op(spv::Op::OpLoad, type<float>(), intrinsic(spv::BuiltIn::RayTmaxKHR, type<float>()), spv::MemoryAccessMask::Volatile);
    if (key == "report_intersection") {
        inst(functions, spv::Op::OpStore, heap.hit_attr, value(call->getArgOperand(0)));
        auto kind = op(spv::Op::OpSelect, type<std::uint32_t>(), value(call->getArgOperand(2)), constant(0xFEu), constant(0xFFu));
        op(spv::Op::OpReportIntersectionKHR, type<bool>(), value(call->getArgOperand(1)), kind);
        return 0u;
    }

    auto constexpr table = std::array<std::tuple<llvm::StringRef, spv::BuiltIn>, 6>{{
        {"global_id", spv::BuiltIn::GlobalInvocationId},
        {"launch_id", spv::BuiltIn::LaunchIdKHR},
        {"object_ray_origin", spv::BuiltIn::ObjectRayOriginKHR},
        {"object_ray_direction", spv::BuiltIn::ObjectRayDirectionKHR},
        {"primitive_id", spv::BuiltIn::PrimitiveId},
        {"ray_tmin", spv::BuiltIn::RayTminKHR},
    }};
    for (auto [name, bi] : table)
        if (key == name) {
            auto ty = type(call->getType());
            return op(spv::Op::OpLoad, ty, intrinsic(bi, ty));
        }
    llvm::report_fatal_error(llvm::Twine{"unsupported rt builtin: "} + key);
}

auto Builder::builtin(llvm::CallInst* call, llvm::StringRef key) -> std::uint32_t {
    if (key.consume_front("mttr::core::device::image::")) return image(call, key);
    if (key.consume_front("mttr::core::device::accel::")) return accel(call, key);
    if (key.consume_front("mttr::core::device::subgroup::")) return subgroup(call, key);
    if (key.consume_front("mttr::core::device::atomic::")) return atomic(call, key);
    if (key.consume_front("mttr::core::device::")) return math(call, key);
    if (key.starts_with("mttr.rt.") || key == "mttr.callable.exec") return shader(call, key);
    llvm::report_fatal_error(llvm::Twine{"unsupported builtin: "} + key);
}

auto Builder::intrinsic(llvm::IntrinsicInst* call) -> std::uint32_t {
    auto id = call->getIntrinsicID();
    switch (id) {
    case llvm::Intrinsic::lifetime_start:
    case llvm::Intrinsic::lifetime_end:
    case llvm::Intrinsic::experimental_noalias_scope_decl:
    case llvm::Intrinsic::assume:
        return 0u;
    default:
        break;
    }

    auto ty = type(call->getType());
    auto constexpr table = std::array<std::tuple<llvm::Intrinsic::ID, GLSLstd450>, 34>{{
        {llvm::Intrinsic::sin, GLSLstd450Sin},
        {llvm::Intrinsic::cos, GLSLstd450Cos},
        {llvm::Intrinsic::tan, GLSLstd450Tan},
        {llvm::Intrinsic::sinh, GLSLstd450Sinh},
        {llvm::Intrinsic::cosh, GLSLstd450Cosh},
        {llvm::Intrinsic::tanh, GLSLstd450Tanh},
        {llvm::Intrinsic::asin, GLSLstd450Asin},
        {llvm::Intrinsic::acos, GLSLstd450Acos},
        {llvm::Intrinsic::atan, GLSLstd450Atan},
        {llvm::Intrinsic::atan2, GLSLstd450Atan2},
        {llvm::Intrinsic::exp, GLSLstd450Exp},
        {llvm::Intrinsic::exp2, GLSLstd450Exp2},
        {llvm::Intrinsic::log, GLSLstd450Log},
        {llvm::Intrinsic::log2, GLSLstd450Log2},
        {llvm::Intrinsic::pow, GLSLstd450Pow},
        {llvm::Intrinsic::sqrt, GLSLstd450Sqrt},
        {llvm::Intrinsic::fabs, GLSLstd450FAbs},
        {llvm::Intrinsic::floor, GLSLstd450Floor},
        {llvm::Intrinsic::ceil, GLSLstd450Ceil},
        {llvm::Intrinsic::trunc, GLSLstd450Trunc},
        {llvm::Intrinsic::round, GLSLstd450Round},
        {llvm::Intrinsic::roundeven, GLSLstd450RoundEven},
        {llvm::Intrinsic::rint, GLSLstd450RoundEven},
        {llvm::Intrinsic::nearbyint, GLSLstd450RoundEven},
        {llvm::Intrinsic::fma, GLSLstd450Fma},
        {llvm::Intrinsic::fmuladd, GLSLstd450Fma},
        {llvm::Intrinsic::minnum, GLSLstd450NMin},
        {llvm::Intrinsic::maxnum, GLSLstd450NMax},
        {llvm::Intrinsic::minimum, GLSLstd450FMin},
        {llvm::Intrinsic::maximum, GLSLstd450FMax},
        {llvm::Intrinsic::smin, GLSLstd450SMin},
        {llvm::Intrinsic::smax, GLSLstd450SMax},
        {llvm::Intrinsic::umin, GLSLstd450UMin},
        {llvm::Intrinsic::umax, GLSLstd450UMax},
    }};
    for (auto [iid, code] : table) {
        if (id != iid) continue;
        auto args = llvm::SmallVector<std::uint32_t, 4>{};
        for (auto& arg : call->args()) args.push_back(value(arg.get()));
        return glsl(code, ty, args);
    }

    if (id == llvm::Intrinsic::abs)
        return glsl(GLSLstd450SAbs, ty, value(call->getArgOperand(0)));

    auto* ret_ty = call->getType();
    auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ret_ty);
    auto lanes = vt ? vt->getNumElements() : 1u;
    auto splat = [&](std::uint32_t vec_t, std::uint32_t c) -> std::uint32_t {
        if (lanes == 1) return c;
        auto elems = llvm::SmallVector<std::uint32_t, 4>(lanes, c);
        return constant(spv::Op::OpConstantComposite, vec_t, elems);
    };
    auto bool_t = [&]() -> std::uint32_t {
        return lanes == 1 ? type<bool>() : type(spv::Op::OpTypeVector, type<bool>(), lanes);
    };

    if (id == llvm::Intrinsic::copysign) {
        auto bits = ret_ty->getScalarSizeInBits();
        auto int_s = type(spv::Op::OpTypeInt, bits, 0u);
        auto int_t = lanes == 1 ? int_s : type(spv::Op::OpTypeVector, int_s, lanes);
        auto mask_u = std::uint64_t{1} << (bits - 1);
        auto sign_c = bits == 64
            ? constant(spv::Op::OpConstant, int_s, std::uint32_t(mask_u), std::uint32_t(mask_u >> 32))
            : constant(spv::Op::OpConstant, int_s, std::uint32_t(mask_u));
        auto mag_u = bits == 64 ? ~mask_u : (mask_u - 1);
        auto mag_c = bits == 64
            ? constant(spv::Op::OpConstant, int_s, std::uint32_t(mag_u), std::uint32_t(mag_u >> 32))
            : constant(spv::Op::OpConstant, int_s, std::uint32_t(mag_u));
        auto a = op(spv::Op::OpBitcast, int_t, value(call->getArgOperand(0)));
        auto b = op(spv::Op::OpBitcast, int_t, value(call->getArgOperand(1)));
        auto hi = op(spv::Op::OpBitwiseAnd, int_t, b, splat(int_t, sign_c));
        auto lo = op(spv::Op::OpBitwiseAnd, int_t, a, splat(int_t, mag_c));
        return op(spv::Op::OpBitcast, ty, op(spv::Op::OpBitwiseOr, int_t, lo, hi));
    }

    if (id == llvm::Intrinsic::usub_sat || id == llvm::Intrinsic::uadd_sat) {
        auto a = value(call->getArgOperand(0));
        auto b = value(call->getArgOperand(1));
        auto zero = constant(spv::Op::OpConstantNull, ty);
        if (id == llvm::Intrinsic::usub_sat) {
            auto sub = op(spv::Op::OpISub, ty, a, b);
            auto ok = op(spv::Op::OpUGreaterThan, bool_t(), a, b);
            return op(spv::Op::OpSelect, ty, ok, sub, zero);
        }
        auto sum = op(spv::Op::OpIAdd, ty, a, b);
        auto ovf = op(spv::Op::OpULessThan, bool_t(), sum, a);
        return op(spv::Op::OpSelect, ty, ovf, op(spv::Op::OpNot, ty, zero), sum);
    }

    if (id == llvm::Intrinsic::fshr || id == llvm::Intrinsic::fshl) {
        auto bits = ret_ty->getScalarSizeInBits();
        auto int_s = type(spv::Op::OpTypeInt, bits, 0u);
        auto make_c = [&](std::uint32_t v) -> std::uint32_t {
            auto c = bits == 64 ? constant(spv::Op::OpConstant, int_s, v, 0u) : constant(spv::Op::OpConstant, int_s, v);
            return splat(ty, c);
        };
        auto a = value(call->getArgOperand(0));
        auto b = value(call->getArgOperand(1));
        auto s = op(spv::Op::OpBitwiseAnd, ty, value(call->getArgOperand(2)), make_c(bits - 1));
        auto inv = op(spv::Op::OpISub, ty, make_c(bits), s);
        auto zero = op(spv::Op::OpIEqual, bool_t(), s, constant(spv::Op::OpConstantNull, ty));
        if (id == llvm::Intrinsic::fshr) {
            auto r = op(spv::Op::OpBitwiseOr, ty, op(spv::Op::OpShiftRightLogical, ty, b, s), op(spv::Op::OpShiftLeftLogical, ty, a, inv));
            return op(spv::Op::OpSelect, ty, zero, b, r);
        }
        auto r = op(spv::Op::OpBitwiseOr, ty, op(spv::Op::OpShiftLeftLogical, ty, a, s), op(spv::Op::OpShiftRightLogical, ty, b, inv));
        return op(spv::Op::OpSelect, ty, zero, a, r);
    }

    if (false
        || id == llvm::Intrinsic::ctpop
        || id == llvm::Intrinsic::bitreverse
        || id == llvm::Intrinsic::ctlz
        || id == llvm::Intrinsic::cttz) {
        auto bits = ret_ty->getScalarSizeInBits();
        auto x = value(call->getArgOperand(0));
        if (bits == 32) {
            if (id == llvm::Intrinsic::ctpop) return op(spv::Op::OpBitCount, ty, x);
            if (id == llvm::Intrinsic::bitreverse) return op(spv::Op::OpBitReverse, ty, x);
            if (id == llvm::Intrinsic::ctlz) return op(spv::Op::OpISub, ty, splat(ty, constant(31u)), glsl(GLSLstd450FindUMsb, ty, x));
            auto lsb = glsl(GLSLstd450FindILsb, ty, x);
            auto zero = op(spv::Op::OpIEqual, bool_t(), x, constant(spv::Op::OpConstantNull, ty));
            return op(spv::Op::OpSelect, ty, zero, splat(ty, constant(32u)), lsb);
        }
        if (bits < 32) {
            auto u32_t = lanes == 1 ? type<std::uint32_t>() : type(spv::Op::OpTypeVector, type<std::uint32_t>(), lanes);
            auto x32 = op(spv::Op::OpUConvert, u32_t, x);
            auto r32 = 0u;
            if (id == llvm::Intrinsic::ctpop) {
                r32 = op(spv::Op::OpBitCount, u32_t, x32);
            } else if (id == llvm::Intrinsic::bitreverse) {
                r32 = op(spv::Op::OpShiftRightLogical, u32_t, op(spv::Op::OpBitReverse, u32_t, x32), splat(u32_t, constant(32u - bits)));
            } else if (id == llvm::Intrinsic::ctlz) {
                r32 = op(spv::Op::OpISub, u32_t, splat(u32_t, constant(bits - 1u)), glsl(GLSLstd450FindUMsb, u32_t, x32));
            } else {
                auto lsb = glsl(GLSLstd450FindILsb, u32_t, x32);
                auto zero = op(spv::Op::OpIEqual, bool_t(), x32, constant(spv::Op::OpConstantNull, u32_t));
                r32 = op(spv::Op::OpSelect, u32_t, zero, splat(u32_t, constant(bits)), lsb);
            }
            return op(spv::Op::OpUConvert, ty, r32);
        }
        if (bits == 64 && lanes == 1) {
            auto v2u = type<std::uint32_t, 2>();
            auto u32_t = type<std::uint32_t>();
            auto p = op(spv::Op::OpBitcast, v2u, x);
            if (id == llvm::Intrinsic::ctpop) {
                auto c = op(spv::Op::OpBitCount, v2u, p);
                auto sum = op(spv::Op::OpIAdd, u32_t, op(spv::Op::OpCompositeExtract, u32_t, c, 0u), op(spv::Op::OpCompositeExtract, u32_t, c, 1u));
                return op(spv::Op::OpUConvert, ty, sum);
            }
            if (id == llvm::Intrinsic::bitreverse) {
                auto r = op(spv::Op::OpBitReverse, v2u, p);
                return op(spv::Op::OpBitcast, ty, op(spv::Op::OpVectorShuffle, v2u, r, r, 1u, 0u));
            }
            auto lo = op(spv::Op::OpCompositeExtract, u32_t, p, 0u);
            auto hi = op(spv::Op::OpCompositeExtract, u32_t, p, 1u);
            if (id == llvm::Intrinsic::ctlz) {
                auto hi_lz = op(spv::Op::OpISub, u32_t, constant(31u), glsl(GLSLstd450FindUMsb, u32_t, hi));
                auto lo_lz = op(spv::Op::OpISub, u32_t, constant(63u), glsl(GLSLstd450FindUMsb, u32_t, lo));
                auto nz = op(spv::Op::OpINotEqual, type<bool>(), hi, constant(0u));
                return op(spv::Op::OpUConvert, ty, op(spv::Op::OpSelect, u32_t, nz, hi_lz, lo_lz));
            }
            auto lo_tz = glsl(GLSLstd450FindILsb, u32_t, lo);
            auto hi_nz = op(spv::Op::OpINotEqual, type<bool>(), hi, constant(0u));
            auto hi_tz = op(spv::Op::OpSelect, u32_t, hi_nz, op(spv::Op::OpIAdd, u32_t, glsl(GLSLstd450FindILsb, u32_t, hi), constant(32u)), constant(64u));
            auto lo_nz = op(spv::Op::OpINotEqual, type<bool>(), lo, constant(0u));
            return op(spv::Op::OpUConvert, ty, op(spv::Op::OpSelect, u32_t, lo_nz, lo_tz, hi_tz));
        }
    }

    llvm::report_fatal_error(llvm::Twine{"unsupported LLVM intrinsic: "} + call->getCalledFunction()->getName());
}

auto Builder::deref(llvm::Value* ptr, llvm::Type* want_ty) -> std::uint32_t {
    auto cur = 0u;
    if (auto* ce = llvm::dyn_cast<llvm::ConstantExpr>(ptr))
        cur = gep(llvm::cast<llvm::GEPOperator>(ce));
    else
        cur = value(ptr);
    auto it = ptrs.find(ptr);
    if (it == ptrs.end()) llvm::report_fatal_error("untracked local pointer in Vulkan SPIR-V emitter");
    auto [cur_ty, sc] = it->second;
    auto zero = constant(0u);
    while (cur_ty != want_ty) {
        if (auto* at = llvm::dyn_cast<llvm::ArrayType>(cur_ty)) cur_ty = at->getElementType();
        else if (auto* st = llvm::dyn_cast<llvm::StructType>(cur_ty)) cur_ty = st->getElementType(0);
        else llvm::report_fatal_error("mismatched local pointer element type");
        cur = op(spv::Op::OpAccessChain, type(spv::Op::OpTypePointer, sc, type(cur_ty)), cur, zero);
    }
    return cur;
}

auto Builder::gep(llvm::GEPOperator* gi) -> std::uint32_t {
    auto offset = [&](llvm::gep_type_iterator const& it, std::uint32_t& base, std::int64_t& off) {
        auto* idx_v = it.getOperand();
        if (auto* st = it.getStructTypeOrNull()) {
            auto field = std::uint32_t(llvm::cast<llvm::ConstantInt>(idx_v)->getZExtValue());
            off += std::int64_t(dl.getStructLayout(st)->getElementOffset(field));
            return;
        }
        auto stride = std::int64_t(dl.getTypeAllocSize(it.getIndexedType()));
        if (auto* ci = llvm::dyn_cast<llvm::ConstantInt>(idx_v)) {
            off += ci->getSExtValue() * stride;
            return;
        }
        auto u64_t = type<std::uint64_t>();
        auto idx = value(idx_v);
        if (idx_v->getType()->getIntegerBitWidth() != 64) idx = op(spv::Op::OpSConvert, u64_t, idx);
        auto term = stride == 1 ? idx : op(spv::Op::OpIMul, u64_t, idx, constant(std::uint64_t(stride)));
        base = op(spv::Op::OpIAdd, u64_t, base, term);
    };

    if (gi->getPointerAddressSpace() == 4) {
        auto base = value(gi->getPointerOperand());
        auto off = std::int64_t{0};
        for (auto it = llvm::gep_type_begin(gi), end = llvm::gep_type_end(gi); it != end; ++it)
            offset(it, base, off);
        if (off != 0) base = op(spv::Op::OpIAdd, type<std::uint64_t>(), base, constant(std::uint64_t(off)));
        return base;
    }

    auto* base_v = gi->getPointerOperand();
    auto base = 0u;
    if (auto* ce = llvm::dyn_cast<llvm::ConstantExpr>(base_v))
        base = gep(llvm::cast<llvm::GEPOperator>(ce));
    else
        base = value(base_v);
    auto it = ptrs.find(base_v);
    if (it == ptrs.end()) llvm::report_fatal_error("untracked local GEP base");
    auto [cur_ty, sc] = it->second;
    auto first = gi->idx_begin();
    if (auto* at = llvm::dyn_cast<llvm::ArrayType>(cur_ty); at && gi->getSourceElementType() == at->getElementType() && gi->getNumIndices() == 1) {
        cur_ty = at->getElementType();
        ptrs[gi] = {cur_ty, sc};
        return op(spv::Op::OpAccessChain, type(spv::Op::OpTypePointer, sc, type(cur_ty)), base, value(first->get()));
    }

    auto* c0 = llvm::dyn_cast<llvm::ConstantInt>(first->get());
    if (!c0 || !c0->isZero()) llvm::report_fatal_error("non-zero outer index on local GEP");
    if (gi->getNumIndices() == 1) {
        ptrs[gi] = {cur_ty, sc};
        return base;
    }

    auto idxs = llvm::SmallVector<std::uint32_t, 4>{};
    auto chain = [&](llvm::Value* iv) {
        if (auto* at = llvm::dyn_cast<llvm::ArrayType>(cur_ty)) {
            cur_ty = at->getElementType();
            idxs.push_back(value(iv));
            return;
        }
        if (auto* st = llvm::dyn_cast<llvm::StructType>(cur_ty)) {
            auto field = std::uint32_t(llvm::cast<llvm::ConstantInt>(iv)->getZExtValue());
            cur_ty = st->getElementType(field);
            idxs.push_back(constant(field));
            return;
        }
        llvm::report_fatal_error("unsupported index step in local GEP");
    };
    for (auto idx_it = std::next(first), end = gi->idx_end(); idx_it != end; ++idx_it)
        chain(idx_it->get());

    ptrs[gi] = {cur_ty, sc};
    return op(spv::Op::OpAccessChain, type(spv::Op::OpTypePointer, sc, type(cur_ty)), base, idxs);
}

auto Builder::load(llvm::LoadInst* li) -> std::uint32_t {
    auto* val_ty = li->getType();
    if (li->getPointerAddressSpace() == 4) {
        auto mem_t = type(val_ty, true);
        auto ptr_t = type(spv::Op::OpTypePointer, spv::StorageClass::PhysicalStorageBuffer, mem_t);
        auto ptr = op(spv::Op::OpConvertUToPtr, ptr_t, value(li->getPointerOperand()));
        auto flags = std::uint32_t(spv::MemoryAccessMask::Aligned) | std::uint32_t(spv::MemoryAccessMask::NonPrivatePointer);
        auto raw = op(spv::Op::OpLoad, mem_t, ptr, flags, std::uint32_t(li->getAlign().value()));
        if (val_ty->isIntegerTy(1)) return op(spv::Op::OpINotEqual, type<bool>(), raw, constant(std::uint8_t{0}));
        return raw;
    }

    auto ptr = deref(li->getPointerOperand(), val_ty);
    auto raw = op(spv::Op::OpLoad, type(val_ty), ptr);
    return raw;
}

auto Builder::store(llvm::StoreInst* si) -> void {
    auto* val_v = si->getValueOperand();
    auto* val_ty = val_v->getType();
    auto val = value(val_v);
    if (si->getPointerAddressSpace() == 4) {
        auto mem_t = type(val_ty, true);
        if (val_ty->isIntegerTy(1))
            val = op(spv::Op::OpSelect, type<std::uint8_t>(), val, constant(std::uint8_t{1}), constant(std::uint8_t{0}));
        auto ptr_t = type(spv::Op::OpTypePointer, spv::StorageClass::PhysicalStorageBuffer, mem_t);
        auto ptr = op(spv::Op::OpConvertUToPtr, ptr_t, value(si->getPointerOperand()));
        auto flags = std::uint32_t(spv::MemoryAccessMask::Aligned) | std::uint32_t(spv::MemoryAccessMask::NonPrivatePointer);
        inst(functions, spv::Op::OpStore, ptr, val, flags, std::uint32_t(si->getAlign().value()));
        return;
    }

    auto ptr = deref(si->getPointerOperand(), val_ty);
    inst(functions, spv::Op::OpStore, ptr, val);
}

auto Builder::cast(llvm::CastInst* ci) -> std::uint32_t {
    auto* src_ty = ci->getSrcTy();
    auto* dst_ty = ci->getDestTy();
    auto src = value(ci->getOperand(0));
    auto src_t = type(src_ty);
    auto dst_t = type(dst_ty);

    auto splat_int = [&](llvm::Type* ty, std::uint32_t v) -> std::uint32_t {
        auto bits = ty->getScalarSizeInBits();
        auto s_t = type(spv::Op::OpTypeInt, bits, 0u);
        auto c = bits == 64 ? constant(spv::Op::OpConstant, s_t, v, 0u) : constant(spv::Op::OpConstant, s_t, v);
        auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ty);
        if (!vt || vt->getNumElements() == 1) return c;
        auto elems = llvm::SmallVector<std::uint32_t, 4>(vt->getNumElements(), c);
        return constant(spv::Op::OpConstantComposite, type(ty), elems);
    };

    auto splat_fp = [&](llvm::Type* ty, double v) -> std::uint32_t {
        auto* s = ty->getScalarType();
        auto c = 0u;
        if (s->isHalfTy()) c = constant(spv::Op::OpConstant, type(s), v < 0.0 ? 0xBC00u : 0x3C00u);
        else if (s->isDoubleTy()) c = constant(v);
        else c = constant(float(v));
        auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ty);
        if (!vt || vt->getNumElements() == 1) return c;
        auto elems = llvm::SmallVector<std::uint32_t, 4>(vt->getNumElements(), c);
        return constant(spv::Op::OpConstantComposite, type(ty), elems);
    };

    auto is_wide = [](llvm::Type* ty) {
        auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ty);
        return vt && vt->getNumElements() > 4u;
    };

    auto bitcast = [&]() -> std::uint32_t {
        if (src_t == dst_t) return src;
        if (!is_wide(src_ty) && !is_wide(dst_ty))
            return op(spv::Op::OpBitcast, dst_t, src);

        auto total_bytes = std::uint32_t(dl.getTypeSizeInBits(src_ty).getFixedValue() / 8u);
        if ((total_bytes % 4u) != 0u)
            llvm::report_fatal_error("unsupported non-word-aligned wide vector bitcast");
        auto u32_t = type<std::uint32_t>();

        auto to_u32 = [&](std::uint32_t v, llvm::Type* ty) -> llvm::SmallVector<std::uint32_t, 8> {
            auto words = llvm::SmallVector<std::uint32_t, 8>{};
            auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ty);
            auto n = vt ? vt->getNumElements() : 1u;
            auto* et = vt ? vt->getElementType() : ty;
            auto eb = std::uint32_t(dl.getTypeSizeInBits(et).getFixedValue());
            auto elem_t = type(et);

            if (n <= 4u && total_bytes <= 16u) {
                auto nw = total_bytes / 4u;
                auto wt = nw == 1u ? u32_t : type(spv::Op::OpTypeVector, u32_t, nw);
                auto wv = type(ty) == wt ? v : op(spv::Op::OpBitcast, wt, v);
                if (nw == 1u) words.push_back(wv);
                else
                    for (auto i = 0u; i < nw; ++i)
                        words.push_back(op(spv::Op::OpCompositeExtract, u32_t, wv, i));
                return words;
            }
            if (eb == 32u) {
                for (auto i = 0u; i < n; ++i) {
                    auto e = n == 1u ? v : op(spv::Op::OpCompositeExtract, elem_t, v, i);
                    words.push_back(elem_t == u32_t ? e : op(spv::Op::OpBitcast, u32_t, e));
                }
            } else if (eb == 64u) {
                auto v2u = type<std::uint32_t, 2>();
                for (auto i = 0u; i < n; ++i) {
                    auto e = n == 1u ? v : op(spv::Op::OpCompositeExtract, elem_t, v, i);
                    auto pair = op(spv::Op::OpBitcast, v2u, e);
                    words.push_back(op(spv::Op::OpCompositeExtract, u32_t, pair, 0u));
                    words.push_back(op(spv::Op::OpCompositeExtract, u32_t, pair, 1u));
                }
            } else if (eb == 8u || eb == 16u) {
                auto per = 32u / eb;
                auto sub_t = type(spv::Op::OpTypeVector, elem_t, per);
                for (auto i = 0u; i < n; i += per) {
                    auto lanes = llvm::SmallVector<std::uint32_t, 4>{};
                    for (auto j = 0u; j < per; ++j)
                        lanes.push_back(op(spv::Op::OpCompositeExtract, elem_t, v, i + j));
                    auto sub = op(spv::Op::OpCompositeConstruct, sub_t, lanes);
                    words.push_back(op(spv::Op::OpBitcast, u32_t, sub));
                }
            } else {
                llvm::report_fatal_error("unsupported wide vector bitcast source");
            }
            return words;
        };

        auto from_u32 = [&](llvm::SmallVector<std::uint32_t, 8> const& words, llvm::Type* ty) -> std::uint32_t {
            auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ty);
            auto n = vt ? vt->getNumElements() : 1u;
            auto* et = vt ? vt->getElementType() : ty;
            auto eb = std::uint32_t(dl.getTypeSizeInBits(et).getFixedValue());
            auto elem_t = type(et);
            auto res_t = type(ty);

            if (n <= 4u && words.size() <= 4u) {
                auto nw = std::uint32_t(words.size());
                auto wt = nw == 1u ? u32_t : type(spv::Op::OpTypeVector, u32_t, nw);
                auto wv = nw == 1u ? words[0] : op(spv::Op::OpCompositeConstruct, wt, words);
                return wt == res_t ? wv : op(spv::Op::OpBitcast, res_t, wv);
            }
            auto elems = llvm::SmallVector<std::uint32_t, 16>{};
            if (eb == 32u) {
                for (auto w : words)
                    elems.push_back(elem_t == u32_t ? w : op(spv::Op::OpBitcast, elem_t, w));
            } else if (eb == 64u) {
                auto v2u = type<std::uint32_t, 2>();
                for (auto i = 0u; i < words.size(); i += 2u) {
                    auto pair = op(spv::Op::OpCompositeConstruct, v2u, words[i], words[i + 1u]);
                    elems.push_back(op(spv::Op::OpBitcast, elem_t, pair));
                }
            } else if (eb == 8u || eb == 16u) {
                auto per = 32u / eb;
                auto sub_t = type(spv::Op::OpTypeVector, elem_t, per);
                for (auto w : words) {
                    auto sub = op(spv::Op::OpBitcast, sub_t, w);
                    for (auto j = 0u; j < per; ++j)
                        elems.push_back(op(spv::Op::OpCompositeExtract, elem_t, sub, j));
                }
            } else {
                llvm::report_fatal_error("unsupported wide vector bitcast destination");
            }
            return op(spv::Op::OpCompositeConstruct, res_t, elems);
        };

        return from_u32(to_u32(src, src_ty), dst_ty);
    };

    switch (ci->getOpcode()) {
    case llvm::Instruction::BitCast:
        return bitcast();
    case llvm::Instruction::PtrToInt:
    case llvm::Instruction::IntToPtr:
        return src_t == dst_t ? src : op(spv::Op::OpUConvert, dst_t, src);
    case llvm::Instruction::ZExt:
        if (src_ty->isIntOrIntVectorTy(1))
            return op(spv::Op::OpSelect, dst_t, src, splat_int(dst_ty, 1u), constant(spv::Op::OpConstantNull, dst_t));
        return op(spv::Op::OpUConvert, dst_t, src);
    case llvm::Instruction::SExt:
        if (src_ty->isIntOrIntVectorTy(1)) {
            auto zero = constant(spv::Op::OpConstantNull, dst_t);
            return op(spv::Op::OpSelect, dst_t, src, op(spv::Op::OpNot, dst_t, zero), zero);
        }
        return op(spv::Op::OpSConvert, dst_t, src);
    case llvm::Instruction::Trunc:
        if (dst_ty->isIntOrIntVectorTy(1)) {
            auto bit = op(spv::Op::OpBitwiseAnd, src_t, src, splat_int(src_ty, 1u));
            return op(spv::Op::OpINotEqual, dst_t, bit, constant(spv::Op::OpConstantNull, src_t));
        }
        return op(spv::Op::OpUConvert, dst_t, src);
    case llvm::Instruction::FPTrunc:
    case llvm::Instruction::FPExt:
        return op(spv::Op::OpFConvert, dst_t, src);
    case llvm::Instruction::FPToUI:
        return op(spv::Op::OpConvertFToU, dst_t, src);
    case llvm::Instruction::FPToSI:
        return op(spv::Op::OpConvertFToS, dst_t, src);
    case llvm::Instruction::UIToFP:
        if (src_ty->isIntOrIntVectorTy(1))
            return op(spv::Op::OpSelect, dst_t, src, splat_fp(dst_ty, 1.0), constant(spv::Op::OpConstantNull, dst_t));
        return op(spv::Op::OpConvertUToF, dst_t, src);
    case llvm::Instruction::SIToFP:
        if (src_ty->isIntOrIntVectorTy(1))
            return op(spv::Op::OpSelect, dst_t, src, splat_fp(dst_ty, -1.0), constant(spv::Op::OpConstantNull, dst_t));
        return op(spv::Op::OpConvertSToF, dst_t, src);
    default:
        llvm::report_fatal_error(llvm::Twine{"unsupported cast instruction: "} + ci->getOpcodeName());
    }
}

auto Builder::binary(llvm::BinaryOperator* bo) -> std::uint32_t {
    auto ty = type(bo->getType());
    auto a = value(bo->getOperand(0));
    auto b = value(bo->getOperand(1));
    if (bo->getType()->isIntOrIntVectorTy(1)) {
        switch (bo->getOpcode()) {
        case llvm::Instruction::And:
            return op(spv::Op::OpLogicalAnd, ty, a, b);
        case llvm::Instruction::Or:
            return op(spv::Op::OpLogicalOr, ty, a, b);
        case llvm::Instruction::Xor:
            return op(spv::Op::OpLogicalNotEqual, ty, a, b);
        default:
            llvm::report_fatal_error(llvm::Twine{"unsupported i1 binary op: "} + bo->getOpcodeName());
        }
    }
    switch (bo->getOpcode()) {
    case llvm::Instruction::Add:
        return op(spv::Op::OpIAdd, ty, a, b);
    case llvm::Instruction::Sub:
        return op(spv::Op::OpISub, ty, a, b);
    case llvm::Instruction::Mul:
        return op(spv::Op::OpIMul, ty, a, b);
    case llvm::Instruction::UDiv:
        return op(spv::Op::OpUDiv, ty, a, b);
    case llvm::Instruction::SDiv:
        return op(spv::Op::OpSDiv, ty, a, b);
    case llvm::Instruction::URem:
        return op(spv::Op::OpUMod, ty, a, b);
    case llvm::Instruction::SRem:
        return op(spv::Op::OpSRem, ty, a, b);
    case llvm::Instruction::Shl:
        return op(spv::Op::OpShiftLeftLogical, ty, a, b);
    case llvm::Instruction::LShr:
        return op(spv::Op::OpShiftRightLogical, ty, a, b);
    case llvm::Instruction::AShr:
        return op(spv::Op::OpShiftRightArithmetic, ty, a, b);
    case llvm::Instruction::And:
        return op(spv::Op::OpBitwiseAnd, ty, a, b);
    case llvm::Instruction::Or:
        return op(spv::Op::OpBitwiseOr, ty, a, b);
    case llvm::Instruction::Xor:
        return op(spv::Op::OpBitwiseXor, ty, a, b);
    case llvm::Instruction::FAdd:
        return op(spv::Op::OpFAdd, ty, a, b);
    case llvm::Instruction::FSub:
        return op(spv::Op::OpFSub, ty, a, b);
    case llvm::Instruction::FMul:
        return op(spv::Op::OpFMul, ty, a, b);
    case llvm::Instruction::FDiv:
        return op(spv::Op::OpFDiv, ty, a, b);
    case llvm::Instruction::FRem:
        return op(spv::Op::OpFRem, ty, a, b);
    default:
        llvm::report_fatal_error(llvm::Twine{"unsupported binary op: "} + bo->getOpcodeName());
    }
}

auto Builder::cmp(llvm::CmpInst* ci) -> std::uint32_t {
    auto ty = type(ci->getType());
    auto a = value(ci->getOperand(0));
    auto b = value(ci->getOperand(1));
    auto pred = ci->getPredicate();

    auto bool_cmp = [&]() -> std::uint32_t {
        switch (pred) {
        case llvm::CmpInst::ICMP_EQ:
            return op(spv::Op::OpLogicalEqual, ty, a, b);
        case llvm::CmpInst::ICMP_NE:
            return op(spv::Op::OpLogicalNotEqual, ty, a, b);
        case llvm::CmpInst::ICMP_UGT:
        case llvm::CmpInst::ICMP_SLT:
            return op(spv::Op::OpLogicalAnd, ty, a, op(spv::Op::OpLogicalNot, ty, b));
        case llvm::CmpInst::ICMP_ULT:
        case llvm::CmpInst::ICMP_SGT:
            return op(spv::Op::OpLogicalAnd, ty, op(spv::Op::OpLogicalNot, ty, a), b);
        case llvm::CmpInst::ICMP_UGE:
        case llvm::CmpInst::ICMP_SLE:
            return op(spv::Op::OpLogicalOr, ty, a, op(spv::Op::OpLogicalNot, ty, b));
        case llvm::CmpInst::ICMP_ULE:
        case llvm::CmpInst::ICMP_SGE:
            return op(spv::Op::OpLogicalOr, ty, op(spv::Op::OpLogicalNot, ty, a), b);
        default:
            llvm::report_fatal_error("unsupported i1 icmp predicate");
        }
    };

    auto splat_bool = [&](bool v) -> std::uint32_t {
        auto c = constant(v);
        auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ci->getType());
        if (!vt || vt->getNumElements() == 1) return c;
        auto elems = llvm::SmallVector<std::uint32_t, 4>(vt->getNumElements(), c);
        return constant(spv::Op::OpConstantComposite, ty, elems);
    };

    if (ci->getOperand(0)->getType()->isIntOrIntVectorTy(1)) return bool_cmp();

    switch (pred) {
    case llvm::CmpInst::ICMP_EQ:
        return op(spv::Op::OpIEqual, ty, a, b);
    case llvm::CmpInst::ICMP_NE:
        return op(spv::Op::OpINotEqual, ty, a, b);
    case llvm::CmpInst::ICMP_UGT:
        return op(spv::Op::OpUGreaterThan, ty, a, b);
    case llvm::CmpInst::ICMP_UGE:
        return op(spv::Op::OpUGreaterThanEqual, ty, a, b);
    case llvm::CmpInst::ICMP_ULT:
        return op(spv::Op::OpULessThan, ty, a, b);
    case llvm::CmpInst::ICMP_ULE:
        return op(spv::Op::OpULessThanEqual, ty, a, b);
    case llvm::CmpInst::ICMP_SGT:
        return op(spv::Op::OpSGreaterThan, ty, a, b);
    case llvm::CmpInst::ICMP_SGE:
        return op(spv::Op::OpSGreaterThanEqual, ty, a, b);
    case llvm::CmpInst::ICMP_SLT:
        return op(spv::Op::OpSLessThan, ty, a, b);
    case llvm::CmpInst::ICMP_SLE:
        return op(spv::Op::OpSLessThanEqual, ty, a, b);
    case llvm::CmpInst::FCMP_FALSE:
        return splat_bool(false);
    case llvm::CmpInst::FCMP_TRUE:
        return splat_bool(true);
    case llvm::CmpInst::FCMP_OEQ:
        return op(spv::Op::OpFOrdEqual, ty, a, b);
    case llvm::CmpInst::FCMP_OGT:
        return op(spv::Op::OpFOrdGreaterThan, ty, a, b);
    case llvm::CmpInst::FCMP_OGE:
        return op(spv::Op::OpFOrdGreaterThanEqual, ty, a, b);
    case llvm::CmpInst::FCMP_OLT:
        return op(spv::Op::OpFOrdLessThan, ty, a, b);
    case llvm::CmpInst::FCMP_OLE:
        return op(spv::Op::OpFOrdLessThanEqual, ty, a, b);
    case llvm::CmpInst::FCMP_ONE:
        return op(spv::Op::OpFOrdNotEqual, ty, a, b);
    case llvm::CmpInst::FCMP_UEQ:
        return op(spv::Op::OpFUnordEqual, ty, a, b);
    case llvm::CmpInst::FCMP_UGT:
        return op(spv::Op::OpFUnordGreaterThan, ty, a, b);
    case llvm::CmpInst::FCMP_UGE:
        return op(spv::Op::OpFUnordGreaterThanEqual, ty, a, b);
    case llvm::CmpInst::FCMP_ULT:
        return op(spv::Op::OpFUnordLessThan, ty, a, b);
    case llvm::CmpInst::FCMP_ULE:
        return op(spv::Op::OpFUnordLessThanEqual, ty, a, b);
    case llvm::CmpInst::FCMP_UNE:
        return op(spv::Op::OpFUnordNotEqual, ty, a, b);
    case llvm::CmpInst::FCMP_UNO:
        return op(spv::Op::OpLogicalOr, ty, op(spv::Op::OpIsNan, ty, a), op(spv::Op::OpIsNan, ty, b));
    case llvm::CmpInst::FCMP_ORD: {
        auto uno = op(spv::Op::OpLogicalOr, ty, op(spv::Op::OpIsNan, ty, a), op(spv::Op::OpIsNan, ty, b));
        return op(spv::Op::OpLogicalNot, ty, uno);
    }
    default:
        llvm::report_fatal_error("unsupported cmp predicate");
    }
}

auto Builder::vector(llvm::Instruction* cur) -> std::uint32_t {
    auto ty = type(cur->getType());
    if (auto* ee = llvm::dyn_cast<llvm::ExtractElementInst>(cur)) {
        auto vec = value(ee->getVectorOperand());
        auto n = llvm::cast<llvm::FixedVectorType>(ee->getVectorOperandType())->getNumElements();
        if (n == 1) return vec;
        if (auto* ci = llvm::dyn_cast<llvm::ConstantInt>(ee->getIndexOperand()))
            return op(spv::Op::OpCompositeExtract, ty, vec, std::uint32_t(ci->getZExtValue()));
        if (n > 4) llvm::report_fatal_error("dynamic extract on wide vector is not supported");
        return op(spv::Op::OpVectorExtractDynamic, ty, vec, value(ee->getIndexOperand()));
    }
    if (auto* ie = llvm::dyn_cast<llvm::InsertElementInst>(cur)) {
        auto vec = value(ie->getOperand(0));
        auto elem = value(ie->getOperand(1));
        auto n = llvm::cast<llvm::FixedVectorType>(ie->getType())->getNumElements();
        if (n == 1) return elem;
        if (auto* ci = llvm::dyn_cast<llvm::ConstantInt>(ie->getOperand(2)))
            return op(spv::Op::OpCompositeInsert, ty, elem, vec, std::uint32_t(ci->getZExtValue()));
        if (n > 4) llvm::report_fatal_error("dynamic insert on wide vector is not supported");
        return op(spv::Op::OpVectorInsertDynamic, ty, vec, elem, value(ie->getOperand(2)));
    }
    if (auto* sv = llvm::dyn_cast<llvm::ShuffleVectorInst>(cur)) {
        auto a = value(sv->getOperand(0));
        auto b = value(sv->getOperand(1));
        auto src_n = llvm::cast<llvm::FixedVectorType>(sv->getOperand(0)->getType())->getNumElements();
        auto dst_n = llvm::cast<llvm::FixedVectorType>(sv->getType())->getNumElements();
        auto mask = sv->getShuffleMask();
        if (src_n >= 2 && src_n <= 4 && dst_n >= 2 && dst_n <= 4) {
            auto idxs = llvm::SmallVector<std::uint32_t, 4>{};
            for (auto m : mask) idxs.push_back(m < 0 ? 0xFFFFFFFFu : std::uint32_t(m));
            return op(spv::Op::OpVectorShuffle, ty, a, b, idxs);
        }
        auto elem_t = type(sv->getType()->getElementType());
        auto elems = llvm::SmallVector<std::uint32_t, 16>{};
        elems.reserve(dst_n);
        for (auto m : mask) {
            if (m < 0) {
                elems.push_back(constant(spv::Op::OpUndef, elem_t));
                continue;
            }
            auto u = std::uint32_t(m);
            auto src = u < src_n ? a : b;
            auto idx = u < src_n ? u : u - src_n;
            elems.push_back(src_n == 1 ? src : op(spv::Op::OpCompositeExtract, elem_t, src, idx));
        }
        return dst_n == 1 ? elems[0] : op(spv::Op::OpCompositeConstruct, ty, elems);
    }
    llvm::report_fatal_error(llvm::Twine{"unsupported vector instruction: "} + cur->getOpcodeName());
}

auto Builder::phi(llvm::PHINode* pn) -> std::uint32_t {
    if (auto* pt = llvm::dyn_cast<llvm::PointerType>(pn->getType()); pt && pt->getAddressSpace() != 4)
        llvm::report_fatal_error("unsupported non-global pointer phi");
    auto res = id();
    auto pos = functions.size();
    auto args = llvm::SmallVector<std::uint32_t, 8>{};
    args.reserve(pn->getNumIncomingValues() * 2);
    for (auto i = 0u; i < pn->getNumIncomingValues(); ++i) {
        auto it = labels.find(pn->getIncomingBlock(i));
        if (it == labels.end()) continue;
        args.push_back(0u);
        args.push_back(it->second);
    }
    inst(functions, spv::Op::OpPhi, type(pn->getType()), res, args);
    phis.emplace_back(pn, pos + 3);
    return res;
}

auto Builder::lower(llvm::Instruction& cur) -> std::uint32_t {
    if (llvm::isa<llvm::AllocaInst>(&cur)) return 0u;
    if (auto* pn = llvm::dyn_cast<llvm::PHINode>(&cur)) return phi(pn);
    if (auto* gi = llvm::dyn_cast<llvm::GEPOperator>(&cur)) return gep(gi);
    if (auto* li = llvm::dyn_cast<llvm::LoadInst>(&cur)) return load(li);
    if (auto* si = llvm::dyn_cast<llvm::StoreInst>(&cur)) {
        store(si);
        return 0u;
    }
    if (auto* ci = llvm::dyn_cast<llvm::CastInst>(&cur)) return cast(ci);
    if (auto* bo = llvm::dyn_cast<llvm::BinaryOperator>(&cur)) return binary(bo);
    if (auto* uo = llvm::dyn_cast<llvm::UnaryOperator>(&cur)) {
        if (uo->getOpcode() == llvm::Instruction::FNeg)
            return op(spv::Op::OpFNegate, type(uo->getType()), value(uo->getOperand(0)));
        llvm::report_fatal_error(llvm::Twine{"unsupported unary op: "} + uo->getOpcodeName());
    }
    if (auto* ci = llvm::dyn_cast<llvm::CmpInst>(&cur)) return cmp(ci);
    if (auto* sel = llvm::dyn_cast<llvm::SelectInst>(&cur)) {
        if (auto* pt = llvm::dyn_cast<llvm::PointerType>(sel->getType()); pt && pt->getAddressSpace() != 4)
            llvm::report_fatal_error("unsupported non-global pointer select");
        return op(spv::Op::OpSelect, type(sel->getType()), value(sel->getCondition()), value(sel->getTrueValue()), value(sel->getFalseValue()));
    }
    if (false
        || llvm::isa<llvm::ExtractElementInst>(&cur)
        || llvm::isa<llvm::InsertElementInst>(&cur)
        || llvm::isa<llvm::ShuffleVectorInst>(&cur))
        return vector(&cur);
    if (auto* call = llvm::dyn_cast<llvm::CallInst>(&cur)) {
        if (auto* ii = llvm::dyn_cast<llvm::IntrinsicInst>(call)) return intrinsic(ii);
        auto* callee = call->getCalledFunction();
        if (!callee || !callee->hasFnAttribute("mttr.kind") || callee->getFnAttribute("mttr.kind").getValueAsString() != "builtin")
            llvm::report_fatal_error("unsupported function call in Vulkan SPIR-V emitter");
        return builtin(call, callee->getFnAttribute("mttr.key").getValueAsString());
    }
    llvm::report_fatal_error(llvm::Twine{"unsupported LLVM instruction: "} + cur.getOpcodeName());
}

auto Builder::patch() -> void {
    for (auto [pn, off] : phis) {
        auto slot = 0uz;
        for (auto i = 0u; i < pn->getNumIncomingValues(); ++i) {
            if (!labels.contains(pn->getIncomingBlock(i))) continue;
            functions[off + 2 * slot] = value(pn->getIncomingValue(i));
            ++slot;
        }
    }
}

auto Builder::locals(llvm::Function& fn, Kind kind) -> void {
    if (kind == Kind::raygen) {
        auto ho_ptr_t = type(spv::Op::OpTypePointer, spv::StorageClass::Function, type(spv::Op::OpTypeHitObjectEXT));
        heap.hit_object = op(spv::Op::OpVariable, ho_ptr_t, spv::StorageClass::Function);
    }
    for (auto& cur : llvm::instructions(fn)) {
        auto* ai = llvm::dyn_cast<llvm::AllocaInst>(&cur);
        if (!ai) continue;
        if (ai->isArrayAllocation()) llvm::report_fatal_error("dynamic alloca is not supported");
        auto ptr_t = type(spv::Op::OpTypePointer, spv::StorageClass::Function, type(ai->getAllocatedType()));
        values[ai] = op(spv::Op::OpVariable, ptr_t, spv::StorageClass::Function);
        ptrs[ai] = {ai->getAllocatedType(), spv::StorageClass::Function};
    }
}

auto Builder::block(llvm::BasicBlock* bb, cfg::Plan const& plan, Kind kind) -> void {
    auto anyhit = [&](llvm::Value* rv) {
        if (auto* ci = llvm::dyn_cast<llvm::ConstantInt>(rv)) {
            inst(functions, ci->isOne() ? spv::Op::OpReturn : spv::Op::OpIgnoreIntersectionKHR);
            return;
        }
        auto accept = id();
        auto ignore = id();
        inst(functions, spv::Op::OpSelectionMerge, accept, spv::SelectionControlMask::MaskNone);
        inst(functions, spv::Op::OpBranchConditional, value(rv), accept, ignore);
        inst(functions, spv::Op::OpLabel, ignore);
        inst(functions, spv::Op::OpIgnoreIntersectionKHR);
        inst(functions, spv::Op::OpLabel, accept);
        inst(functions, spv::Op::OpReturn);
    };

    inst(functions, spv::Op::OpLabel, labels[bb]);
    if (bb == plan.order.front()) locals(*bb->getParent(), kind);
    for (auto& cur : *bb) {
        if (cur.isTerminator()) break;
        if (auto r = lower(cur)) values[&cur] = r;
    }
    if (auto it = plan.loops.find(bb); it != plan.loops.end()) {
        auto [merge, cont] = it->second;
        inst(functions, spv::Op::OpLoopMerge, labels[merge], labels[cont], spv::LoopControlMask::MaskNone);
    } else if (auto it = plan.selections.find(bb); it != plan.selections.end()) {
        inst(functions, spv::Op::OpSelectionMerge, labels[it->second], spv::SelectionControlMask::MaskNone);
    }

    auto* term = bb->getTerminator();
    if (auto* br = llvm::dyn_cast<llvm::UncondBrInst>(term)) {
        inst(functions, spv::Op::OpBranch, labels[br->getSuccessor(0)]);
    } else if (auto* br = llvm::dyn_cast<llvm::CondBrInst>(term)) {
        inst(functions, spv::Op::OpBranchConditional, value(br->getCondition()), labels[br->getSuccessor(0)], labels[br->getSuccessor(1)]);
    } else if (auto* ret = llvm::dyn_cast<llvm::ReturnInst>(term)) {
        if (kind == Kind::anyhit && ret->getReturnValue()) anyhit(ret->getReturnValue());
        else inst(functions, spv::Op::OpReturn);
    } else if (llvm::isa<llvm::UnreachableInst>(term)) {
        inst(functions, spv::Op::OpUnreachable);
    } else {
        llvm::report_fatal_error("unsupported terminator in Vulkan SPIR-V emitter");
    }
}

auto Builder::entry(llvm::Function& fn, Kind kind, std::uint32_t fn_id) -> void {
    auto model = spv::ExecutionModel::GLCompute;
    switch (kind) {
    case Kind::kernel:
        model = spv::ExecutionModel::GLCompute;
        break;
    case Kind::raygen:
        model = spv::ExecutionModel::RayGenerationKHR;
        break;
    case Kind::anyhit:
        model = spv::ExecutionModel::AnyHitKHR;
        break;
    case Kind::intersection:
        model = spv::ExecutionModel::IntersectionKHR;
        break;
    case Kind::visible:
        model = spv::ExecutionModel::CallableKHR;
        break;
    case Kind::device:
    case Kind::builtin:
        llvm::report_fatal_error("cannot emit entry point for non-entry function");
    }

    inst(entry_points, spv::Op::OpEntryPoint, model, fn_id, "main", interfaces);
    inst(debug, spv::Op::OpString, id(), std::string_view{fn.getFnAttribute("mttr.key").getValueAsString()});
    auto mask = spv::FPFastMathModeMask::MaskNone
        | spv::FPFastMathModeMask::NotNaN
        | spv::FPFastMathModeMask::NotInf
        | spv::FPFastMathModeMask::NSZ
        | spv::FPFastMathModeMask::AllowRecip
        | spv::FPFastMathModeMask::AllowContract
        | spv::FPFastMathModeMask::AllowReassoc
        | spv::FPFastMathModeMask::AllowTransform;
    auto fast = constant(mask);
    for (auto bits : {16u, 32u, 64u})
        inst(execution_modes, spv::Op::OpExecutionModeId, fn_id, spv::ExecutionMode::FPFastMathDefault, type(spv::Op::OpTypeFloat, bits), fast);
    if (kind == Kind::kernel) {
        auto dim = 0u;
        fn.getFnAttribute("mttr.dim").getValueAsString().getAsInteger(10, dim);
        if (dim == 1) {
            auto one = constant(1u);
            inst(execution_modes, spv::Op::OpExecutionModeId, fn_id, spv::ExecutionMode::LocalSizeId, heap.local_x, one, one);
        } else if (dim == 2) {
            inst(execution_modes, spv::Op::OpExecutionMode, fn_id, spv::ExecutionMode::LocalSize, 8u, 8u, 1u);
        } else {
            inst(execution_modes, spv::Op::OpExecutionMode, fn_id, spv::ExecutionMode::LocalSize, 4u, 4u, 4u);
        }
    }
}

auto Builder::finish(llvm::StringRef key) const -> llvm::SmallVector<char, 0> {
    auto words = std::vector<std::uint32_t>{
        spv::MagicNumber,
        spv::Version,
        0u,
        next_id,
        0u,
    };
    auto append = [&](std::vector<std::uint32_t> const& sec) {
        words.insert(words.end(), sec.begin(), sec.end());
    };
    append(capabilities);
    append(extensions);
    append(imports);
    append(memory_model);
    append(entry_points);
    append(execution_modes);
    append(debug);
    append(annotations);
    append(types);
    append(functions);

    Dumper::instance().write(key, "spv", {(char const*)words.data(), words.size() * sizeof(std::uint32_t)});
    auto tools = spvtools::SpirvTools{SPV_ENV_VULKAN_1_4};
    tools.SetMessageConsumer([&](spv_message_level_t, char const*, spv_position_t const& pos, char const* msg) {
        llvm::errs() << "spirv-val (" << key << ") [" << pos.index << "]: " << msg << "\n";
    });
    if (!tools.Validate(words.data(), words.size()))
        llvm::report_fatal_error(llvm::Twine{"generated invalid Vulkan 1.4 SPIR-V in "} + key);

    auto out = llvm::SmallVector<char, 0>{};
    out.resize(words.size() * sizeof(std::uint32_t));
    std::memcpy(out.data(), words.data(), out.size());
    return out;
}

}

auto emit(llvm::Module& mod, llvm::Function& fn, Kind kind) -> llvm::SmallVector<char, 0> {
    auto plan = cfg::plan(fn);
    auto b = Builder{mod.getDataLayout()};
    b.preamble();
    b.resources();
    b.globals(mod);
    b.rt(fn, kind);

    auto main_fn = b.id();
    for (auto* bb : plan.order) b.labels[bb] = b.id();

    b.inst(b.functions, spv::Op::OpFunction, b.type<void>(), main_fn, spv::FunctionControlMask::MaskNone, b.type(spv::Op::OpTypeFunction, b.type<void>()));
    for (auto* bb : plan.order) b.block(bb, plan, kind);
    b.inst(b.functions, spv::Op::OpFunctionEnd);
    b.patch();

    b.entry(fn, kind, main_fn);
    return b.finish(fn.getFnAttribute("mttr.key").getValueAsString());
}

}
