#include <metatron/compiler/cfg.hpp>
#include <metatron/compiler/compile.hpp>
#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/PointerIntPair.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/ADT/Twine.h>
#include <llvm/IR/DataLayout.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/GlobalVariable.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Module.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Support/raw_ostream.h>
#include <spirv-tools/libspirv.hpp>
#include <spirv/unified1/spirv.hpp11>
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <span>
#include <string_view>
#include <type_traits>
#include <vector>

namespace mttr {

namespace {

struct Heap final {
    std::array<std::uint32_t, 2> sampled{};
    std::array<std::array<std::uint32_t, 3>, 2> storage{};
    std::uint32_t tlas = 0;
    std::uint32_t sampler = 0;
    std::uint32_t push_ctx = 0;
    std::uint32_t hit_attr = 0;
    std::uint32_t shader_record = 0;
    std::uint32_t ray_payload = 0;
    std::uint32_t incoming_callable = 0;
    llvm::DenseMap<llvm::GlobalVariable*, std::uint32_t> globals{};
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
    llvm::DenseMap<std::uint32_t, std::uint32_t> builtin_vars{};
    std::vector<std::uint32_t> interfaces{};

    std::vector<std::uint32_t> capabilities{};
    std::vector<std::uint32_t> extensions{};
    std::vector<std::uint32_t> imports{};
    std::vector<std::uint32_t> memory_model{};
    std::vector<std::uint32_t> entry_points{};
    std::vector<std::uint32_t> execution_modes{};
    std::vector<std::uint32_t> annotations{};
    std::vector<std::uint32_t> types{};
    std::vector<std::uint32_t> functions{};

    auto id() -> std::uint32_t;
    template<typename T>
    auto push_arg(std::vector<std::uint32_t>& dst, T&& arg) -> void;
    template<typename... Args>
    auto inst(std::vector<std::uint32_t>& dst, spv::Op op, Args&&... args) -> void;
    template<typename... Args>
    auto intern_type(spv::Op op, Args&&... args) -> std::uint32_t;
    template<typename... Args>
    auto intern_const(spv::Op op, std::uint32_t ty, Args&&... args) -> std::uint32_t;

    auto type_array(std::uint32_t elem_t, std::uint32_t count, std::uint32_t stride = 0) -> std::uint32_t;
    auto type_of(llvm::Type* ty, bool layout = false) -> std::uint32_t;
    auto spec_u32(std::uint32_t spec_id, std::uint32_t def) -> std::uint32_t;

    auto global_var(spv::StorageClass sc, std::uint32_t pointee_t) -> std::uint32_t;
    auto descriptor_array(std::uint32_t elem_t, std::uint32_t binding) -> std::uint32_t;
    auto init_heap() -> void;
    auto init_rt(llvm::Module& mod, Kind kind) -> void;
    auto builtin_var(spv::BuiltIn bi, std::uint32_t ty) -> std::uint32_t;

    auto emit_entry(llvm::Function& entry, Kind kind, std::uint32_t fn_id) -> void;
    auto finish(llvm::StringRef key) const -> llvm::SmallVector<char, 0>;
};

auto Builder::id() -> std::uint32_t { return next_id++; }

template<typename T>
auto Builder::push_arg(std::vector<std::uint32_t>& dst, T&& arg) -> void {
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
auto Builder::inst(std::vector<std::uint32_t>& dst, spv::Op op, Args&&... args) -> void {
    auto base = dst.size();
    dst.push_back(0u);
    (push_arg(dst, std::forward<Args>(args)), ...);
    dst[base] = (std::uint32_t(dst.size() - base) << 16) | std::uint32_t(op);
}

template<typename... Args>
auto Builder::intern_type(spv::Op op, Args&&... args) -> std::uint32_t {
    auto key = std::vector<std::uint32_t>{std::uint32_t(op)};
    (push_arg(key, std::forward<Args>(args)), ...);
    if (auto it = type_cache.find(key); it != type_cache.end()) return it->second;
    auto t = id();
    inst(types, op, t, std::span<std::uint32_t const>{key.data() + 1, key.size() - 1});
    return type_cache[std::move(key)] = t;
}

template<typename... Args>
auto Builder::intern_const(spv::Op op, std::uint32_t ty, Args&&... args) -> std::uint32_t {
    auto key = std::vector<std::uint32_t>{std::uint32_t(op), ty};
    (push_arg(key, std::forward<Args>(args)), ...);
    if (auto it = const_cache.find(key); it != const_cache.end()) return it->second;
    auto c = id();
    inst(types, op, ty, c, std::span<std::uint32_t const>{key.data() + 2, key.size() - 2});
    return const_cache[std::move(key)] = c;
}

auto Builder::type_array(std::uint32_t elem_t, std::uint32_t count, std::uint32_t stride) -> std::uint32_t {
    auto key = std::array{elem_t, count, stride};
    if (auto it = arr_ts.find(key); it != arr_ts.end()) return it->second;
    auto len = intern_const(spv::Op::OpConstant, intern_type(spv::Op::OpTypeInt, 32u, 0u), count);
    auto t = id();
    inst(types, spv::Op::OpTypeArray, t, elem_t, len);
    if (stride) inst(annotations, spv::Op::OpDecorate, t, spv::Decoration::ArrayStride, stride);
    return arr_ts[key] = t;
}

auto Builder::type_of(llvm::Type* ty, bool layout) -> std::uint32_t {
    if (ty->isVoidTy()) return intern_type(spv::Op::OpTypeVoid);
    if (auto* it = llvm::dyn_cast<llvm::IntegerType>(ty)) {
        auto bits = it->getBitWidth();
        if (bits == 1) return layout ? intern_type(spv::Op::OpTypeInt, 8u, 0u) : intern_type(spv::Op::OpTypeBool);
        if (bits == 8 || bits == 16 || bits == 32 || bits == 64) return intern_type(spv::Op::OpTypeInt, bits, 0u);
        llvm::report_fatal_error(llvm::Twine{"unsupported integer bitwidth: "} + llvm::Twine{bits});
    }
    if (ty->isHalfTy()) return intern_type(spv::Op::OpTypeFloat, 16u);
    if (ty->isFloatTy()) return intern_type(spv::Op::OpTypeFloat, 32u);
    if (ty->isDoubleTy()) return intern_type(spv::Op::OpTypeFloat, 64u);
    if (ty->isPointerTy()) return intern_type(spv::Op::OpTypeInt, 64u, 0u);
    if (auto* vt = llvm::dyn_cast<llvm::FixedVectorType>(ty)) {
        auto n = vt->getNumElements();
        auto elem_t = type_of(vt->getElementType(), layout);
        if (n == 1) return elem_t;
        if (n >= 2 && n <= 4) return intern_type(spv::Op::OpTypeVector, elem_t, n);
        auto stride = layout ? std::uint32_t(dl.getTypeAllocSize(vt->getElementType())) : 0u;
        return type_array(elem_t, n, stride);
    }
    if (auto* at = llvm::dyn_cast<llvm::ArrayType>(ty)) {
        auto elem_t = type_of(at->getElementType(), layout);
        auto stride = layout ? std::uint32_t(dl.getTypeAllocSize(at->getElementType())) : 0u;
        return type_array(elem_t, std::uint32_t(at->getNumElements()), stride);
    }
    if (auto* st = llvm::dyn_cast<llvm::StructType>(ty)) {
        auto key = llvm::PointerIntPair<llvm::StructType*, 1, bool>{st, layout};
        if (auto it = struct_ts.find(key); it != struct_ts.end()) return it->second;

        auto members = std::vector<std::uint32_t>{};
        members.reserve(st->getNumElements());
        for (auto* elem : st->elements())
            members.push_back(type_of(elem, layout));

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

auto Builder::spec_u32(std::uint32_t spec_id, std::uint32_t def) -> std::uint32_t {
    auto c = id();
    inst(types, spv::Op::OpSpecConstant, intern_type(spv::Op::OpTypeInt, 32u, 0u), c, def);
    inst(annotations, spv::Op::OpDecorate, c, spv::Decoration::SpecId, spec_id);
    return c;
}

auto Builder::global_var(spv::StorageClass sc, std::uint32_t pointee_t) -> std::uint32_t {
    auto ptr_t = intern_type(spv::Op::OpTypePointer, sc, pointee_t);
    auto var = id();
    inst(types, spv::Op::OpVariable, ptr_t, var, sc);
    interfaces.push_back(var);
    return var;
}

auto Builder::descriptor_array(std::uint32_t elem_t, std::uint32_t binding) -> std::uint32_t {
    auto arr_t = id();
    inst(types, spv::Op::OpTypeRuntimeArray, arr_t, elem_t);
    auto var = global_var(spv::StorageClass::UniformConstant, arr_t);
    inst(annotations, spv::Op::OpDecorate, var, spv::Decoration::DescriptorSet, 0u);
    inst(annotations, spv::Op::OpDecorate, var, spv::Decoration::Binding, binding);
    return var;
}

auto Builder::init_heap() -> void {
    auto f32_t = intern_type(spv::Op::OpTypeFloat, 32u);
    auto i32_t = intern_type(spv::Op::OpTypeInt, 32u, 1u);
    auto u32_t = intern_type(spv::Op::OpTypeInt, 32u, 0u);
    auto u64_t = intern_type(spv::Op::OpTypeInt, 64u, 0u);
    auto elems = std::array{f32_t, i32_t, u32_t};
    auto dims = std::array{spv::Dim::Dim2D, spv::Dim::Dim3D};

    auto make_img = [&](std::uint32_t elem_t, std::size_t d, bool storage) -> std::uint32_t {
        auto img_t = id();
        inst(types, spv::Op::OpTypeImage, img_t, elem_t, dims[d], 0u, d == 0, 0u, storage ? 2u : 1u, spv::ImageFormat::Unknown);
        return descriptor_array(img_t, storage ? 1u : 0u);
    };

    for (auto d = 0uz; d < 2; ++d) {
        heap.sampled[d] = make_img(f32_t, d, false);
        for (auto k = 0uz; k < 3; ++k)
            heap.storage[d][k] = make_img(elems[k], d, true);
    }

    heap.tlas = descriptor_array(intern_type(spv::Op::OpTypeAccelerationStructureKHR), 2u);
    heap.sampler = global_var(spv::StorageClass::UniformConstant, intern_type(spv::Op::OpTypeSampler));
    inst(annotations, spv::Op::OpDecorate, heap.sampler, spv::Decoration::DescriptorSet, 0u);
    inst(annotations, spv::Op::OpDecorate, heap.sampler, spv::Decoration::Binding, 3u);

    auto pc_t = id();
    inst(types, spv::Op::OpTypeStruct, pc_t, u64_t);
    inst(annotations, spv::Op::OpDecorate, pc_t, spv::Decoration::Block);
    inst(annotations, spv::Op::OpMemberDecorate, pc_t, 0u, spv::Decoration::Offset, 0u);
    heap.push_ctx = global_var(spv::StorageClass::PushConstant, pc_t);
}

auto Builder::init_rt(llvm::Module& mod, Kind kind) -> void {
    auto f32_t = intern_type(spv::Op::OpTypeFloat, 32u);
    auto u32_t = intern_type(spv::Op::OpTypeInt, 32u, 0u);
    auto u64_t = intern_type(spv::Op::OpTypeInt, 64u, 0u);
    auto v2f_t = intern_type(spv::Op::OpTypeVector, f32_t, 2u);

    for (auto& gv : mod.globals()) {
        if (gv.getAddressSpace() != addrspace_callable) continue;
        auto ty = type_of(gv.getValueType());
        auto name = gv.getName();
        if (name == "mttr.callable.in") {
            heap.incoming_callable = global_var(spv::StorageClass::IncomingCallableDataKHR, ty);
            heap.globals[&gv] = heap.incoming_callable;
        } else if (name.consume_front("mttr.callable.out.")) {
            auto loc = 0u;
            if (name.getAsInteger(10, loc)) llvm::report_fatal_error("invalid callable payload location");
            auto var = global_var(spv::StorageClass::CallableDataKHR, ty);
            inst(annotations, spv::Op::OpDecorate, var, spv::Decoration::Location, loc);
            heap.globals[&gv] = var;
        }
    }

    if (kind == Kind::raygen) {
        heap.ray_payload = global_var(spv::StorageClass::RayPayloadKHR, u32_t);
        inst(annotations, spv::Op::OpDecorate, heap.ray_payload, spv::Decoration::Location, 0u);
        heap.hit_attr = global_var(spv::StorageClass::HitObjectAttributeEXT, v2f_t);
    } else if (kind == Kind::anyhit || kind == Kind::intersection) {
        heap.hit_attr = global_var(spv::StorageClass::HitAttributeKHR, v2f_t);
        auto srb_t = id();
        inst(types, spv::Op::OpTypeStruct, srb_t, u64_t);
        inst(annotations, spv::Op::OpDecorate, srb_t, spv::Decoration::Block);
        inst(annotations, spv::Op::OpMemberDecorate, srb_t, 0u, spv::Decoration::Offset, 0u);
        heap.shader_record = global_var(spv::StorageClass::ShaderRecordBufferKHR, srb_t);
    }
}

auto Builder::builtin_var(spv::BuiltIn bi, std::uint32_t ty) -> std::uint32_t {
    auto key = std::uint32_t(bi);
    if (auto it = builtin_vars.find(key); it != builtin_vars.end()) return it->second;
    auto var = global_var(spv::StorageClass::Input, ty);
    inst(annotations, spv::Op::OpDecorate, var, spv::Decoration::BuiltIn, bi);
    return builtin_vars[key] = var;
}

auto Builder::emit_entry(llvm::Function& entry, Kind kind, std::uint32_t fn_id) -> void {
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
    case Kind::builtin:
        llvm::report_fatal_error("cannot emit entry point for builtin");
    }

    inst(entry_points, spv::Op::OpEntryPoint, model, fn_id, "main", interfaces);
    if (kind == Kind::kernel) {
        auto dim = 0u;
        entry.getFnAttribute("mttr.dim").getValueAsString().getAsInteger(10, dim);
        if (dim == 1) {
            auto one = intern_const(spv::Op::OpConstant, intern_type(spv::Op::OpTypeInt, 32u, 0u), 1u);
            inst(execution_modes, spv::Op::OpExecutionModeId, fn_id, spv::ExecutionMode::LocalSizeId, spec_u32(0, 1), one, one);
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

auto init_module(Builder& b) -> void {
    auto constexpr caps = std::array{
        spv::Capability::Shader,
        spv::Capability::Int8,
        spv::Capability::Int16,
        spv::Capability::Int64,
        spv::Capability::Float16,
        spv::Capability::Float64,
        spv::Capability::Int64Atomics,
        spv::Capability::AtomicFloat32AddEXT,
        spv::Capability::AtomicFloat32MinMaxEXT,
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
    };
    auto constexpr exts = std::array<std::string_view, 4>{
        "SPV_KHR_ray_tracing",
        "SPV_EXT_shader_invocation_reorder",
        "SPV_EXT_shader_atomic_float_add",
        "SPV_EXT_shader_atomic_float_min_max",
    };

    for (auto c : caps) b.inst(b.capabilities, spv::Op::OpCapability, c);
    for (auto e : exts) b.inst(b.extensions, spv::Op::OpExtension, e);
    b.glsl_ext = b.id();
    b.inst(b.imports, spv::Op::OpExtInstImport, b.glsl_ext, "GLSL.std.450");
    b.inst(b.memory_model, spv::Op::OpMemoryModel, spv::AddressingModel::PhysicalStorageBuffer64, spv::MemoryModel::Vulkan);
}

}

auto emit(llvm::Module& mod, llvm::Function& entry, Kind kind) -> llvm::SmallVector<char, 0> {
    auto plan = cfg::plan(entry);
    auto b = Builder{mod.getDataLayout()};
    init_module(b);
    b.init_heap();
    b.init_rt(mod, kind);

    auto void_t = b.intern_type(spv::Op::OpTypeVoid);
    auto bool_t = b.intern_type(spv::Op::OpTypeBool);
    auto main_t = b.intern_type(spv::Op::OpTypeFunction, void_t);
    auto main_fn = b.id();
    auto dummy_cond = b.id();
    b.inst(b.types, spv::Op::OpUndef, bool_t, dummy_cond);

    auto labels = llvm::DenseMap<llvm::BasicBlock*, std::uint32_t>{};
    for (auto* bb : plan.order) labels[bb] = b.id();

    b.inst(b.functions, spv::Op::OpFunction, void_t, main_fn, spv::FunctionControlMask::MaskNone, main_t);
    for (auto* bb : plan.order) {
        b.inst(b.functions, spv::Op::OpLabel, labels[bb]);
        if (auto it = plan.loops.find(bb); it != plan.loops.end()) {
            auto [merge, cont] = it->second;
            b.inst(b.functions, spv::Op::OpLoopMerge, labels[merge], labels[cont], spv::LoopControlMask::MaskNone);
        } else if (auto it = plan.selections.find(bb); it != plan.selections.end()) {
            b.inst(b.functions, spv::Op::OpSelectionMerge, labels[it->second], spv::SelectionControlMask::MaskNone);
        }
        auto* term = bb->getTerminator();
        if (auto* br = llvm::dyn_cast<llvm::UncondBrInst>(term)) {
            b.inst(b.functions, spv::Op::OpBranch, labels[br->getSuccessor(0)]);
        } else if (auto* br = llvm::dyn_cast<llvm::CondBrInst>(term)) {
            b.inst(b.functions, spv::Op::OpBranchConditional, dummy_cond, labels[br->getSuccessor(0)], labels[br->getSuccessor(1)]);
        } else if (llvm::isa<llvm::ReturnInst>(term)) {
            b.inst(b.functions, spv::Op::OpReturn);
        } else if (llvm::isa<llvm::UnreachableInst>(term)) {
            b.inst(b.functions, spv::Op::OpUnreachable);
        } else {
            llvm::report_fatal_error("unsupported terminator in Vulkan SPIR-V emitter");
        }
    }
    b.inst(b.functions, spv::Op::OpFunctionEnd);

    b.emit_entry(entry, kind, main_fn);
    return b.finish(entry.getFnAttribute("mttr.key").getValueAsString());
}

}
