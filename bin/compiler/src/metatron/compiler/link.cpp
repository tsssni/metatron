#include <metatron/compiler/alloca.hpp>
#include <metatron/compiler/compile.hpp>
#include <metatron/compiler/legalize.hpp>
#include <metatron/compiler/memory.hpp>
#include <metatron/compiler/shader.hpp>
#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/ADT/Twine.h>
#include <llvm/Bitcode/BitcodeReader.h>
#include <llvm/Bitcode/BitcodeWriter.h>
#include <llvm/Demangle/Demangle.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/PassManager.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Linker/Linker.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Passes/OptimizationLevel.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Support/Error.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Support/FileSystem.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/Process.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Support/ThreadPool.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Target/TargetMachine.h>
#include <llvm/Target/TargetOptions.h>
#include <llvm/TargetParser/Triple.h>
#include <llvm/Transforms/InstCombine/InstCombine.h>
#include <llvm/Transforms/Scalar/DeadStoreElimination.h>
#include <llvm/Transforms/Scalar/EarlyCSE.h>
#include <llvm/Transforms/Scalar/InferAddressSpaces.h>
#include <llvm/Transforms/Scalar/LoopUnrollPass.h>
#include <llvm/Transforms/Scalar/LowerMatrixIntrinsics.h>
#include <llvm/Transforms/Scalar/SROA.h>
#include <llvm/Transforms/Scalar/SimplifyCFG.h>
#include <llvm/Transforms/Scalar/StructurizeCFG.h>
#include <llvm/Transforms/Utils/Cloning.h>
#include <llvm/Transforms/Utils/FixIrreducible.h>
#include <llvm/Transforms/Utils/LoopSimplify.h>
#include <llvm/Transforms/Utils/LowerSwitch.h>
#include <llvm/Transforms/Vectorize/LoadStoreVectorizer.h>
#include <magic_enum/magic_enum.hpp>
#include <getopt.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <unordered_set>
#include <vector>

namespace mttr {

namespace {

struct Entry final {
    Kind kind;
    std::uint8_t dim;
    std::uint32_t sbt;
    std::string key;
    llvm::Function* fn;
    std::vector<std::uint32_t> deps{};
};

struct Unit final {
    std::unique_ptr<llvm::Module> module;
    std::vector<Entry> entries;
};

auto merge(llvm::LLVMContext& ctx, std::vector<std::string> const& inputs) -> std::unique_ptr<llvm::Module> {
    auto merged = std::unique_ptr<llvm::Module>{};
    for (auto& path : inputs) {
        auto buf = llvm::cantFail(llvm::errorOrToExpected(llvm::MemoryBuffer::getFile(path)));
        auto mod = llvm::cantFail(llvm::parseBitcodeFile(buf->getMemBufferRef(), ctx));
        if (!merged) merged = std::move(mod);
        else if (llvm::Linker::linkModules(*merged, std::move(mod)))
            llvm::report_fatal_error(llvm::Twine{"failed to link "} + path);
    }
    return merged;
}

auto expect(llvm::Function const& fn, llvm::StringRef expected) -> bool {
    return fn.hasFnAttribute("mttr.kind") && fn.getFnAttribute("mttr.kind").getValueAsString() == expected;
}

auto collect(Unit& unit) -> void {
    auto& [mod, entries] = unit;
    auto seen = std::unordered_set<std::string>{};
    for (auto& fn : mod->functions()) {
        if (fn.isDeclaration() || !fn.hasFnAttribute("mttr.kind")) continue;
        auto kind_str = fn.getFnAttribute("mttr.kind").getValueAsString();
        auto kind = magic_enum::enum_cast<Kind>(kind_str);
        if (!kind) llvm::report_fatal_error(llvm::Twine{"unknown mttr kind: "} + kind_str);
        if (*kind == Kind::builtin || *kind == Kind::device) continue;

        auto key = fn.getFnAttribute("mttr.key").getValueAsString().str();
        if (auto [_, ok] = seen.insert(key); !ok)
            llvm::report_fatal_error(llvm::Twine{"duplicate entry key: "} + key);
        auto dim = std::uint8_t{0};
        if (fn.hasFnAttribute("mttr.dim")) {
            auto v = 0u;
            fn.getFnAttribute("mttr.dim").getValueAsString().getAsInteger(10, v);
            dim = std::uint8_t(v);
        }
        entries.push_back({*kind, dim, 0u, std::move(key), &fn});
    }
    std::ranges::sort(entries, {}, [](auto const& e) { return std::tuple{e.kind, e.key}; });
    auto visible_sbt = 0u;
    auto hit_sbt = 1u;
    for (auto& e : entries)
        if (e.kind == Kind::visible) {
            e.sbt = visible_sbt++;
            e.fn->addFnAttr("mttr.sbt", std::to_string(e.sbt));
        } else if (e.kind == Kind::anyhit || e.kind == Kind::intersection) {
            e.sbt = hit_sbt++;
            e.fn->addFnAttr("mttr.sbt", std::to_string(e.sbt));
        }
}

auto reach(std::span<llvm::Constant* const> roots) -> llvm::SmallPtrSet<llvm::Constant*, 32> {
    auto reachable = llvm::SmallPtrSet<llvm::Constant*, 32>{};
    auto mark = [&](this auto&& self, llvm::Constant* c) -> void {
        if (auto [_, ok] = reachable.insert(c); !ok) return;
        if (auto* fn = llvm::dyn_cast<llvm::Function>(c)) {
            for (auto& inst : llvm::instructions(*fn))
                for (auto* op : inst.operand_values())
                    if (auto* sub = llvm::dyn_cast<llvm::Constant>(op)) self(sub);
        } else if (auto* var = llvm::dyn_cast<llvm::GlobalVariable>(c)) {
            if (var->hasInitializer()) self(var->getInitializer());
        } else if (auto* alias = llvm::dyn_cast<llvm::GlobalAlias>(c)) {
            self(alias->getAliasee());
        } else {
            for (auto* op : c->operand_values())
                self(llvm::cast<llvm::Constant>(op));
        }
    };
    for (auto* root : roots) mark(root);
    return reachable;
}

auto sweep(llvm::Module& mod, llvm::SmallPtrSet<llvm::Constant*, 32> const& keep) -> void {
    auto apply = [&](auto&&... fs) { ((fs(mod.ifuncs()), fs(mod.aliases()), fs(mod.globals()), fs(mod.functions())), ...); };
    apply(
        [&](auto&& list) {
            for (auto& gv : list)
                if (!keep.contains(&gv)) gv.dropAllReferences();
        },
        [&](auto&& list) {
            for (auto& gv : llvm::make_early_inc_range(list)) {
                if (keep.contains(&gv)) continue;
                gv.removeDeadConstantUsers();
                gv.eraseFromParent();
            }
        }
    );
}

auto prune(Unit& unit) -> void {
    auto& [mod, entries] = unit;
    auto roots = std::vector<llvm::Constant*>{};
    roots.reserve(entries.size());
    for (auto& e : entries) roots.push_back(e.fn);
    sweep(*mod, reach(roots));
}

auto optimize(llvm::SmallVector<char, 0> const& bc, llvm::StringRef entry_name, llvm::StringRef key, Kind kind) -> llvm::SmallVector<char, 0> {
    auto ctx = llvm::LLVMContext{};
    auto ref = llvm::MemoryBufferRef{llvm::StringRef{bc.data(), bc.size()}, key};
    auto mod = llvm::cantFail(llvm::parseBitcodeFile(ref, ctx));
    auto* entry = mod->getFunction(entry_name);
    for (auto& fn : mod->functions()) {
        if (&fn == entry || fn.isDeclaration() || !expect(fn, "visible")) continue;
        fn.deleteBody();
        fn.setComdat(nullptr);
        fn.setLinkage(llvm::GlobalValue::ExternalLinkage);
    }
    auto roots = std::array<llvm::Constant*, 1>{entry};
    sweep(*mod, reach(roots));

    auto triple = llvm::Triple{"spirv64-unknown-unknown"};
    auto err = std::string{};
    auto* target = llvm::TargetRegistry::lookupTarget(triple, err);
    if (!target) llvm::report_fatal_error(llvm::Twine{"spirv64 target not found: "} + err);
    auto tm = std::unique_ptr<llvm::TargetMachine>{target->createTargetMachine(triple, "", "", llvm::TargetOptions{}, std::nullopt)};

    for (auto& fn : mod->functions()) {
        if (fn.isDeclaration()) continue;
        fn.setComdat(nullptr);
        if (&fn == entry) {
            fn.setLinkage(llvm::GlobalValue::ExternalLinkage);
        } else {
            fn.setLinkage(llvm::GlobalValue::InternalLinkage);
            fn.removeFnAttr(llvm::Attribute::NoInline);
            fn.addFnAttr(llvm::Attribute::AlwaysInline);
        }
    }
    for (auto& var : mod->globals()) {
        if (var.isDeclaration()) continue;
        var.setComdat(nullptr);
        var.setLinkage(llvm::GlobalValue::InternalLinkage);
    }
    for (auto& alias : mod->aliases())
        alias.setLinkage(llvm::GlobalValue::InternalLinkage);

    auto lam = llvm::LoopAnalysisManager{};
    auto fam = llvm::FunctionAnalysisManager{};
    auto cgam = llvm::CGSCCAnalysisManager{};
    auto mam = llvm::ModuleAnalysisManager{};
    auto pto = llvm::PipelineTuningOptions{};
    pto.LoopVectorization = false;
    pto.SLPVectorization = false;
    auto pb = llvm::PassBuilder{tm.get(), pto};
    pb.registerModuleAnalyses(mam);
    pb.registerCGSCCAnalyses(cgam);
    pb.registerFunctionAnalyses(fam);
    pb.registerLoopAnalyses(lam);
    pb.crossRegisterProxies(lam, fam, cgam, mam);
    auto mpm = pb.buildPerModuleDefaultPipeline(llvm::OptimizationLevel::O2);
    auto fpm = llvm::FunctionPassManager{};
    fpm.addPass(Shader_Pass{});
    fpm.addPass(llvm::InferAddressSpacesPass{4u});
    fpm.addPass(Expand_Memory_Pass{});
    fpm.addPass(llvm::InferAddressSpacesPass{4u});
    fpm.addPass(llvm::LoopUnrollPass{});
    fpm.addPass(llvm::LowerMatrixIntrinsicsPass{});
    fpm.addPass(llvm::SROAPass{llvm::SROAOptions::ModifyCFG});
    fpm.addPass(llvm::InstCombinePass{});
    fpm.addPass(llvm::EarlyCSEPass{true});
    fpm.addPass(llvm::DSEPass{});
    fpm.addPass(llvm::SimplifyCFGPass{});
    fpm.addPass(llvm::InferAddressSpacesPass{4u});
    fpm.addPass(llvm::LoadStoreVectorizerPass{});
    fpm.addPass(llvm::LowerSwitchPass{});
    fpm.addPass(llvm::FixIrreduciblePass{});
    fpm.addPass(llvm::LoopSimplifyPass{});
    fpm.addPass(llvm::StructurizeCFGPass{false});
    fpm.addPass(Shrink_Load_Pass{});
    fpm.addPass(Alloca_Pass{});
    fpm.addPass(llvm::InstCombinePass{});
    fpm.addPass(Alloca_Pass{});
    fpm.addPass(Legalize_Pass{});
    mpm.addPass(llvm::createModuleToFunctionPassAdaptor(std::move(fpm)));
    mpm.run(*mod, mam);

    auto failed = false;
    for (auto& fn : llvm::make_early_inc_range(mod->functions())) {
        if (!fn.isDeclaration()) continue;
        if (fn.use_empty()) {
            fn.eraseFromParent();
            continue;
        }
        if (fn.isIntrinsic() || expect(fn, "builtin") || expect(fn, "visible")) continue;
        failed = true;
        llvm::errs() << "unresolved device symbol in " << key << ": " << llvm::demangle(fn.getName()) << "\n";
    }
    if (failed) llvm::report_fatal_error("device link failed");
    if (llvm::verifyModule(*mod, &llvm::errs())) llvm::report_fatal_error(llvm::Twine{"invalid device IR in "} + key);

    Dumper::instance().write(key, "ll", *mod);
    return emit(*mod, *entry, kind);
}

auto archive(llvm::Module const& src, std::string_view path) -> void {
    auto mod = llvm::CloneModule(src);
    auto roots = std::vector<llvm::Constant*>{};
    for (auto& fn : mod->functions())
        if (!fn.isDeclaration() && !fn.isDiscardableIfUnused() && expect(fn, "device"))
            roots.push_back(&fn);
    for (auto& alias : mod->aliases()) {
        if (alias.isDiscardableIfUnused()) continue;
        auto* fn = llvm::dyn_cast_or_null<llvm::Function>(alias.getAliaseeObject());
        if (fn && expect(*fn, "device")) roots.push_back(&alias);
    }
    sweep(*mod, reach(roots));

    auto ec = std::error_code{};
    auto out = llvm::raw_fd_ostream{path, ec, llvm::sys::fs::OF_None};
    if (ec) llvm::report_fatal_error(llvm::Twine{"failed to write "} + path + ": " + ec.message());
    llvm::WriteBitcodeToFile(*mod, out);
}

auto pack(
    std::string_view output,
    std::string_view embed,
    std::span<Entry const> entries,
    std::span<llvm::SmallVector<char, 0> const> results
) -> int {
    auto offsets = std::vector<std::uint32_t>(entries.size());
    auto buf = std::vector<char>{};
    for (auto i = 0uz; i < entries.size(); ++i) {
        buf.resize((buf.size() + 3uz) & ~3uz, 0);
        offsets[i] = std::uint32_t(buf.size());
        buf.insert(buf.end(), results[i].begin(), results[i].end());
    }
    if (!entries.empty() && buf.empty()) buf.resize(4, 0);

    if (!output.empty()) {
        auto os = std::ofstream{std::string{output}, std::ios::binary | std::ios::trunc};
        if (!os) llvm::report_fatal_error(llvm::Twine{"failed to write "} + output);
        if (!buf.empty()) os.write(buf.data(), std::streamsize(buf.size()));
    }

    if (!embed.empty()) {
        auto os = std::ofstream{std::string{embed}, std::ios::binary | std::ios::trunc};
        if (!os) llvm::report_fatal_error(llvm::Twine{"failed to write "} + embed);
        if (!entries.empty() && !output.empty()) {
            auto static constexpr tmpl = std::to_array<unsigned char>({
#embed "embed.cpp.in"
            });

            auto deps = std::string{};
            auto rows = std::string{};
            for (auto i = 0uz; i < entries.size(); ++i) {
                auto dep = std::string{"{}"};
                if (!entries[i].deps.empty()) {
                    deps += std::format("mttr::u32 static constexpr deps_{}[] = {{", i);
                    for (auto j = 0uz; j < entries[i].deps.size(); ++j) {
                        if (j > 0uz) deps += ", ";
                        deps += std::format("{}u", entries[i].deps[j]);
                    }
                    deps += "};\n";
                    dep = std::format("deps_{}", i);
                }

                rows += std::format(
                    "    {{\"{}\", {{data + {}u, {}u}}, mttr::core::archive::kind::{}, {}u, {}u, {}}},\n",
                    entries[i].key, offsets[i], results[i].size(),
                    magic_enum::enum_name(entries[i].kind), unsigned(entries[i].dim), entries[i].sbt, dep
                );
            }

            auto src = std::string{(char const*)tmpl.data(), tmpl.size()};
            auto replace = [&](std::string_view from, std::string_view to) {
                if (auto pos = src.find(from); pos != std::string::npos) src.replace(pos, from.size(), to);
            };
            replace("@FILE@", std::filesystem::path{output}.filename().string());
            replace("@DEPS@", deps);
            replace("@ENTRIES@", rows);
            os << src;
        }
    }
    return 0;
}

}

auto link(int argc, char* argv[]) -> int {
    LLVMInitializeSPIRVTargetInfo();
    LLVMInitializeSPIRVTarget();
    LLVMInitializeSPIRVTargetMC();

    auto output = std::string{};
    auto embed = std::string{};
    auto lib = std::string{};
    auto dump = std::string{};
    auto libs = std::vector<std::string>{};

    auto constexpr options = std::array<option, 6>{{
        {"output", required_argument, nullptr, 'o'},
        {"embed", required_argument, nullptr, 'e'},
        {"archive", required_argument, nullptr, 'a'},
        {"dump", required_argument, nullptr, 'd'},
        {"lib", required_argument, nullptr, 'l'},
        {nullptr, 0, nullptr, 0},
    }};

    optind = 1;
    for (auto opt = 0; (opt = getopt_long(argc, argv, "o:e:a:d:l:", options.data(), nullptr)) != -1;) {
        switch (opt) {
        case 'o':
            output = optarg;
            break;
        case 'e':
            embed = optarg;
            break;
        case 'a':
            lib = optarg;
            break;
        case 'd':
            dump = optarg;
            break;
        case 'l':
            libs.emplace_back(optarg);
            break;
        default:
            return 1;
        }
    }

    auto inputs = std::vector<std::string>{};
    for (auto i = optind; i < argc; ++i)
        inputs.emplace_back(argv[i]);

    auto ctx = llvm::LLVMContext{};
    auto unit = Unit{merge(ctx, inputs)};
    if (!unit.module) {
        if (!lib.empty()) {
            auto empty = llvm::Module{"mttrlib", ctx};
            archive(empty, lib);
        }
        return pack(output, embed, {}, {});
    }
    if (!lib.empty()) archive(*unit.module, lib);

    collect(unit);
    if (unit.entries.empty()) return pack(output, embed, {}, {});
    for (auto& path : libs) {
        auto buf = llvm::cantFail(llvm::errorOrToExpected(llvm::MemoryBuffer::getFile(path)));
        auto mod = llvm::cantFail(llvm::parseBitcodeFile(buf->getMemBufferRef(), ctx));
        if (mod->empty() && mod->global_empty() && mod->alias_empty()) continue;
        if (llvm::Linker::linkModules(*unit.module, std::move(mod)))
            llvm::report_fatal_error(llvm::Twine{"failed to link "} + path);
    }
    prune(unit);

    for (auto& e : unit.entries) {
        if (e.kind != Kind::raygen) continue;
        auto roots = std::array<llvm::Constant*, 1>{e.fn};
        for (auto* c : reach(roots)) {
            auto* fn = llvm::dyn_cast<llvm::Function>(c);
            if (!fn || !expect(*fn, "visible") || !fn->hasFnAttribute("mttr.sbt")) continue;
            auto sbt = 0u;
            fn->getFnAttribute("mttr.sbt").getValueAsString().getAsInteger(10, sbt);
            e.deps.push_back(sbt);
        }
        std::ranges::sort(e.deps);
    }

    auto bc = llvm::SmallVector<char, 0>{};
    auto os = llvm::raw_svector_ostream{bc};
    llvm::WriteBitcodeToFile(*unit.module, os);
    Dumper::instance().init(dump);

    auto n = unit.entries.size();
    auto names = std::vector<std::string>(n);
    auto keys = std::vector<llvm::StringRef>(n);
    for (auto i = 0uz; i < n; ++i) {
        names[i] = unit.entries[i].fn->getName().str();
        keys[i] = unit.entries[i].key;
    }
    Dumper::instance().manifest(keys);

    auto results = std::vector<llvm::SmallVector<char, 0>>(n);
    auto done = 0uz;
    auto log_mu = std::mutex{};
    auto tty = llvm::sys::Process::StandardOutIsDisplayed();

    auto pool = llvm::DefaultThreadPool{};
    for (auto i = 0uz; i < n; ++i)
        pool.async([&, i] {
            results[i] = optimize(bc, names[i], unit.entries[i].key, unit.entries[i].kind);
            auto lock = std::scoped_lock{log_mu};
            auto line = std::format("[{}/{}] Building MTTR kernel {}", ++done, n, unit.entries[i].key);
            if (tty) {
                if (auto cols = llvm::sys::Process::StandardOutColumns(); cols > 4 && line.size() >= cols)
                    line = line.substr(0, cols - 4) + "...";
                llvm::outs() << "\r\x1b[2K" << line;
            } else {
                llvm::outs() << line << "\n";
            }
            llvm::outs().flush();
        });
    pool.wait();

    if (tty) {
        llvm::outs() << "\n";
        llvm::outs().flush();
    }
    return pack(output, embed, unit.entries, results);
}

}
