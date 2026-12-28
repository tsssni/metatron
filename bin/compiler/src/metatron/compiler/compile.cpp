#include <metatron/compiler/compile.hpp>
#include <clang/AST/ASTContext.h>
#include <clang/AST/Attr.h>
#include <clang/AST/Decl.h>
#include <clang/AST/DeclTemplate.h>
#include <clang/AST/GlobalDecl.h>
#include <clang/AST/Mangle.h>
#include <clang/Basic/Diagnostic.h>
#include <clang/Basic/DiagnosticIDs.h>
#include <clang/Basic/DiagnosticOptions.h>
#include <clang/Basic/ParsedAttrInfo.h>
#include <clang/Basic/SourceManager.h>
#include <clang/Basic/Version.h>
#include <clang/CodeGen/CodeGenAction.h>
#include <clang/Driver/Compilation.h>
#include <clang/Driver/Driver.h>
#include <clang/Driver/Job.h>
#include <clang/Frontend/CompilerInstance.h>
#include <clang/Frontend/CompilerInvocation.h>
#include <clang/Frontend/TextDiagnosticPrinter.h>
#include <clang/Sema/ParsedAttr.h>
#include <clang/Sema/Sema.h>
#include <llvm/ADT/Twine.h>
#include <llvm/Bitcode/BitcodeWriter.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/Module.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Support/FileSystem.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Support/VirtualFileSystem.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/TargetParser/Host.h>
#include <dlfcn.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace mttr {

namespace {

struct Marked final {
    clang::FunctionDecl* fd;
    std::string kind;
    std::string key;
    std::uint32_t dim = 0;
};

auto marked = std::vector<Marked>{};

auto dim_of(clang::QualType qt) -> std::uint32_t {
    qt = qt.getCanonicalType().getUnqualifiedType();
    if (qt->isSpecificBuiltinType(clang::BuiltinType::UInt)) return 1u;
    auto* cts = llvm::dyn_cast_or_null<clang::ClassTemplateSpecializationDecl>(qt->getAsCXXRecordDecl());
    if (!cts || cts->getQualifiedNameAsString() != "mttr::core::matrix") return 0u;
    auto& args = cts->getTemplateArgs();
    auto pack = args[1].getPackAsArray();
    if (!args[0].getAsType()->isSpecificBuiltinType(clang::BuiltinType::UInt) || pack.size() != 1) return 0u;
    auto n = pack[0].getAsIntegral().getZExtValue();
    return n == 2 || n == 3 ? std::uint32_t(n) : 0u;
}

struct Attributes final : clang::ParsedAttrInfo {
    auto static constexpr spellings = std::array<clang::ParsedAttrInfo::Spelling, 6>{{
        {clang::AttributeCommonInfo::AS_CXX11, "mttr::kernel"},
        {clang::AttributeCommonInfo::AS_CXX11, "mttr::raygen"},
        {clang::AttributeCommonInfo::AS_CXX11, "mttr::visible"},
        {clang::AttributeCommonInfo::AS_CXX11, "mttr::anyhit"},
        {clang::AttributeCommonInfo::AS_CXX11, "mttr::intersection"},
        {clang::AttributeCommonInfo::AS_CXX11, "mttr::builtin"},
    }};

    Attributes();
    auto diagAppertainsToDecl(clang::Sema& s, clang::ParsedAttr const& attr, clang::Decl const* d) const -> bool override;
    auto handleDeclAttribute(clang::Sema& s, clang::Decl* d, clang::ParsedAttr const& attr) const -> AttrHandling override;
};

struct EmitAction final : clang::EmitLLVMOnlyAction {
    auto EndSourceFileAction() -> void override;
};

Attributes::Attributes() {
    OptArgs = 0;
    Spellings = spellings;
}

auto Attributes::diagAppertainsToDecl(clang::Sema& s, clang::ParsedAttr const& attr, clang::Decl const* d) const -> bool {
    if (!llvm::isa<clang::FunctionDecl>(d)) {
        auto id = s.Diags.getCustomDiagID(
            clang::DiagnosticsEngine::Error,
            "'mttr::%0' attribute only applies to functions"
        );
        s.Diag(attr.getLoc(), id) << attr.getAttrName()->getName();
        return false;
    }
    return true;
}

auto Attributes::handleDeclAttribute(clang::Sema& s, clang::Decl* d, clang::ParsedAttr const& attr) const -> AttrHandling {
    auto* fd = llvm::dyn_cast<clang::FunctionDecl>(d);
    if (!fd) return AttributeNotApplied;

    auto kind = attr.getAttrName()->getName();
    auto dim = 0u;
    if (kind == "kernel" || kind == "raygen") {
        auto n = fd->getNumParams();
        auto ok = (kind == "kernel" ? n == 3 : n == 2) && fd->getParamDecl(0)->getType()->isLValueReferenceType();
        if (ok) {
            dim = dim_of(fd->getParamDecl(1)->getType());
            ok = dim != 0 && (n == 2 || dim_of(fd->getParamDecl(2)->getType()) == dim);
        }
        if (!ok) {
            auto id = s.Diags.getCustomDiagID(clang::DiagnosticsEngine::Error, "'mttr::%0' expects signature %1");
            s.Diag(fd->getLocation(), id) << kind << (kind == "kernel" ? "(C&, D, D)" : "(C&, D)");
            return AttributeNotApplied;
        }
    }
    if (kind == "visible") fd->addAttr(clang::NoInlineAttr::CreateImplicit(s.Context, attr));
    if (kind != "builtin") fd->addAttr(clang::UsedAttr::CreateImplicit(s.Context, attr));

    auto key = std::string{};
    if (fd->isInAnonymousNamespace()) {
        auto& sm = s.getSourceManager();
        auto loc = sm.getExpansionLoc(fd->getLocation());
        auto path = llvm::SmallString<256>{sm.getFilename(loc)};
        s.getLangOpts().remapPathPrefix(path);
        std::ranges::replace(path, '\\', '/');
        key = path.str().str() + "::" + fd->getNameAsString();
    } else {
        key = fd->getQualifiedNameAsString();
    }
    marked.push_back({fd, kind.str(), std::move(key), dim});
    return AttributeApplied;
}

auto EmitAction::EndSourceFileAction() -> void {
    clang::EmitLLVMOnlyAction::EndSourceFileAction();
    auto mod = takeModule();
    if (!mod) return;

    auto& ci = getCompilerInstance();
    auto mc = std::unique_ptr<clang::MangleContext>{ci.getASTContext().createMangleContext()};
    auto stamp = [&](clang::FunctionDecl* fd, std::string_view kind, std::string_view key, std::uint32_t dim) {
        auto name = std::string{};
        auto os = llvm::raw_string_ostream{name};
        mc->mangleName(clang::GlobalDecl{fd}, os);
        auto* fn = mod->getFunction(name);
        if (!fn) return;
        fn->addFnAttr("mttr.kind", kind);
        fn->addFnAttr("mttr.key", key);
        if (dim) fn->addFnAttr("mttr.dim", std::to_string(dim));
    };
    for (auto& [fd, kind, key, dim] : marked) {
        if (auto* ftd = fd->getDescribedFunctionTemplate()) {
            for (auto* spec : ftd->specializations()) stamp(spec, kind, key, dim);
        } else {
            stamp(fd, kind, key, dim);
        }
    }
    marked.clear();

    auto ec = std::error_code{};
    auto out = llvm::raw_fd_ostream{ci.getFrontendOpts().OutputFile, ec, llvm::sys::fs::OF_None};
    if (ec) llvm::report_fatal_error(llvm::Twine{"failed to write "} + ci.getFrontendOpts().OutputFile + ": " + ec.message());
    llvm::WriteBitcodeToFile(*mod, out);
}

auto reg = clang::ParsedAttrInfoRegistry::Add<Attributes>{"mttr-attr", "metatron device attributes"};

auto resource_directory() -> std::string {
    auto info = Dl_info{};
    if (dladdr((void*)&clang::CompilerInvocation::CreateFromArgs, &info) && info.dli_fname) {
        auto lib = std::filesystem::weakly_canonical(info.dli_fname).parent_path();
        auto major = std::to_string(CLANG_VERSION_MAJOR);
        if (auto dir = lib / "clang" / major; std::filesystem::exists(dir)) return dir.string();
        if (auto dir = lib.parent_path() / "lib/clang" / major; std::filesystem::exists(dir)) return dir.string();
    }
    llvm::report_fatal_error("clang resource directory not found");
}

}

auto compile(int argc, char* argv[]) -> int {
    llvm::InitializeNativeTarget();
    llvm::InitializeNativeTargetAsmPrinter();
    llvm::InitializeNativeTargetAsmParser();

    auto res = resource_directory();
    auto args = std::vector<char const*>{
        "clang++",
        "-resource-dir",
        res.c_str(),
        "-fno-exceptions",
        "-U_LIBCPP_HARDENING_MODE",
        "-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_NONE",
        "-ffast-math",
        "-Wno-missing-braces",
        "-Wno-psabi",
        "-O2",
        "-Xclang",
        "-disable-llvm-passes",
        "-DNDEBUG",
        "-emit-llvm",
    };
    for (auto i = 1; i < argc; ++i)
        args.push_back(argv[i]);

    auto diag_opts = clang::DiagnosticOptions{};
    auto diag_client = clang::TextDiagnosticPrinter{llvm::errs(), diag_opts};
    auto diag_ids = llvm::makeIntrusiveRefCnt<clang::DiagnosticIDs>();
    auto diags = clang::DiagnosticsEngine{diag_ids, diag_opts, &diag_client, false};

    auto triple = llvm::sys::getDefaultTargetTriple();
    auto driver = clang::driver::Driver{"clang++", triple, diags};
    driver.setCheckInputsExist(true);
    auto comp = std::unique_ptr<clang::driver::Compilation>{driver.BuildCompilation(args)};
    if (!comp || diags.hasErrorOccurred()) return 1;

    auto& cmd = llvm::cast<clang::driver::Command>(*comp->getJobs().begin());
    auto ci = clang::CompilerInstance{};
    if (!clang::CompilerInvocation::CreateFromArgs(ci.getInvocation(), cmd.getArguments(), diags))
        return 1;
    ci.getCodeGenOpts().ClearASTBeforeBackend = false;
    ci.createVirtualFileSystem();
    ci.createDiagnostics();
    if (!ci.hasDiagnostics()) return 1;

    auto action = EmitAction{};
    return ci.ExecuteAction(action) ? 0 : 1;
}

}
