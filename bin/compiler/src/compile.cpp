#include <clang/AST/ASTContext.h>
#include <clang/AST/Attr.h>
#include <clang/AST/Decl.h>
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
#include <dlfcn.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Support/VirtualFileSystem.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/TargetParser/Host.h>
#include <algorithm>
#include <array>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace mtt {

namespace {

struct Attributes final : clang::ParsedAttrInfo {
    auto static constexpr spellings = std::array<clang::ParsedAttrInfo::Spelling, 5>{{
        {clang::AttributeCommonInfo::AS_CXX11, "mtt::kernel"},
        {clang::AttributeCommonInfo::AS_CXX11, "mtt::raygen"},
        {clang::AttributeCommonInfo::AS_CXX11, "mtt::visible"},
        {clang::AttributeCommonInfo::AS_CXX11, "mtt::anyhit"},
        {clang::AttributeCommonInfo::AS_CXX11, "mtt::intersection"},
    }};

    Attributes() {
        OptArgs = 0;
        Spellings = spellings;
    }

    auto diagAppertainsToDecl(clang::Sema& s, clang::ParsedAttr const& attr, clang::Decl const* d) const -> bool override {
        if (!llvm::isa<clang::FunctionDecl>(d)) {
            auto id = s.Diags.getCustomDiagID(
                clang::DiagnosticsEngine::Error,
                "'mtt::%0' attribute only applies to functions"
            );
            s.Diag(attr.getLoc(), id) << attr.getAttrName()->getName();
            return false;
        }
        return true;
    }

    auto handleDeclAttribute(clang::Sema& s, clang::Decl* d, clang::ParsedAttr const& attr) const -> AttrHandling override {
        auto* fd = llvm::dyn_cast<clang::FunctionDecl>(d);
        if (!fd) return AttributeNotApplied;

        auto kind = attr.getAttrName()->getName();
        auto annotation = std::string{};

        if (kind == "visible") {
            fd->addAttr(clang::NoInlineAttr::CreateImplicit(s.Context, attr));
            annotation = "mtt:visible";
        } else {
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
            annotation = "mtt:" + kind.str() + ":" + key;
        }

        fd->addAttr(clang::AnnotateAttr::CreateImplicit(s.Context, annotation, attr));
        fd->addAttr(clang::UsedAttr::CreateImplicit(s.Context, attr));
        return AttributeApplied;
    }
};

auto reg = clang::ParsedAttrInfoRegistry::Add<Attributes>{"mtt-attr", "metatron device attributes"};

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
    ci.createVirtualFileSystem();
    ci.createDiagnostics();
    if (!ci.hasDiagnostics()) return 1;

    auto action = clang::EmitBCAction{};
    return ci.ExecuteAction(action) ? 0 : 1;
}

}
