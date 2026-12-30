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
#include <llvm/Transforms/Utils/FixIrreducible.h>
#include <llvm/Transforms/Utils/LoopSimplify.h>
#include <llvm/Transforms/Utils/LowerSwitch.h>
#include <llvm/Transforms/Vectorize/LoadStoreVectorizer.h>
#include <magic_enum/magic_enum.hpp>
#include <getopt.h>
#include <algorithm>
#include <array>
#include <cstdint>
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
    std::string key;
    llvm::Function* fn;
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
        if (*kind == Kind::builtin) continue;

        auto key = fn.getFnAttribute("mttr.key").getValueAsString().str();
        if (auto [_, ok] = seen.insert(key); !ok)
            llvm::report_fatal_error(llvm::Twine{"duplicate entry key: "} + key);
        entries.push_back({*kind, std::move(key), &fn});
    }
    std::ranges::sort(entries, {}, &Entry::key);
    auto visible_sbt = 0u;
    auto hit_sbt = 1u;
    for (auto& [kind, _, fn] : entries)
        if (kind == Kind::visible) fn->addFnAttr("mttr.sbt", std::to_string(visible_sbt++));
        else if (kind == Kind::anyhit || kind == Kind::intersection) fn->addFnAttr("mttr.sbt", std::to_string(hit_sbt++));
}

auto reach(std::span<llvm::Function* const> roots) -> llvm::SmallPtrSet<llvm::Constant*, 32> {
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
    for (auto* fn : roots) mark(fn);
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
    auto roots = std::vector<llvm::Function*>{};
    roots.reserve(entries.size());
    for (auto& [_, _, fn] : entries) roots.push_back(fn);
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
    auto roots = std::array{entry};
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

}

auto link(int argc, char* argv[]) -> int {
    LLVMInitializeSPIRVTargetInfo();
    LLVMInitializeSPIRVTarget();
    LLVMInitializeSPIRVTargetMC();

    auto output = std::string{};
    auto embed = std::string{};
    auto dump = std::string{};

    auto constexpr options = std::array<option, 4>{{
        {"output", required_argument, nullptr, 'o'},
        {"embed", required_argument, nullptr, 'e'},
        {"dump", required_argument, nullptr, 'd'},
        {nullptr, 0, nullptr, 0},
    }};

    for (auto opt = 0; (opt = getopt_long(argc, argv, "o:e:d:", options.data(), nullptr)) != -1;) {
        switch (opt) {
        case 'o':
            output = optarg;
            break;
        case 'e':
            embed = optarg;
            break;
        case 'd':
            dump = optarg;
            break;
        default:
            return 1;
        }
    }

    auto inputs = std::vector<std::string>{};
    for (auto i = optind; i < argc; ++i)
        inputs.emplace_back(argv[i]);

    auto finish = [&] {
        if (!output.empty()) std::ofstream{output, std::ios::binary | std::ios::trunc};
        if (!embed.empty()) std::ofstream{embed, std::ios::binary | std::ios::trunc};
        return 0;
    };

    auto ctx = llvm::LLVMContext{};
    auto unit = Unit{merge(ctx, inputs)};
    if (!unit.module) return finish();
    collect(unit);
    if (unit.entries.empty()) return finish();
    prune(unit);

    auto bc = llvm::SmallVector<char, 0>{};
    auto os = llvm::raw_svector_ostream{bc};
    llvm::WriteBitcodeToFile(*unit.module, os);
    Dumper::instance().init(dump);

    auto n = unit.entries.size();
    auto names = std::vector<std::string>(n);
    for (auto i = 0uz; i < n; ++i) names[i] = unit.entries[i].fn->getName().str();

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

    return finish();
}

}
