#include <metatron/compiler/compile.hpp>
#include <clang/AST/ASTConsumer.h>
#include <clang/AST/ASTContext.h>
#include <clang/AST/Attr.h>
#include <clang/AST/Decl.h>
#include <clang/AST/DeclCXX.h>
#include <clang/AST/DeclTemplate.h>
#include <clang/AST/GlobalDecl.h>
#include <clang/AST/Mangle.h>
#include <clang/Basic/ABI.h>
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
#include <clang/Frontend/MultiplexConsumer.h>
#include <clang/Frontend/TextDiagnosticPrinter.h>
#include <clang/Sema/ParsedAttr.h>
#include <clang/Sema/Sema.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/ADT/Twine.h>
#include <llvm/Bitcode/BitcodeWriter.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/Module.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Support/FileSystem.h>
#include <llvm/Support/Path.h>
#include <llvm/Support/VirtualFileSystem.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Support/xxhash.h>
#include <llvm/TargetParser/Host.h>
#include <llvm/Transforms/Utils/ModuleUtils.h>
#include <dlfcn.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <span>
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
// anonymous-namespace entries cannot carry SYCLExternalAttr during Sema (rejected for internal linkage),
// so defer attaching it until HandleTopLevelDecl right before CodeGen.
auto deferred = std::vector<clang::FunctionDecl*>{};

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
    auto static constexpr spellings = std::array<clang::ParsedAttrInfo::Spelling, 7>{{
        {clang::AttributeCommonInfo::AS_CXX11, "mttr::kernel"},
        {clang::AttributeCommonInfo::AS_CXX11, "mttr::raygen"},
        {clang::AttributeCommonInfo::AS_CXX11, "mttr::visible"},
        {clang::AttributeCommonInfo::AS_CXX11, "mttr::anyhit"},
        {clang::AttributeCommonInfo::AS_CXX11, "mttr::intersection"},
        {clang::AttributeCommonInfo::AS_CXX11, "mttr::builtin"},
        {clang::AttributeCommonInfo::AS_CXX11, "mttr::device"},
    }};

    Attributes();
    auto diagAppertainsToDecl(clang::Sema& s, clang::ParsedAttr const& attr, clang::Decl const* d) const -> bool override;
    auto handleDeclAttribute(clang::Sema& s, clang::Decl* d, clang::ParsedAttr const& attr) const -> AttrHandling override;
};

struct Emit_Consumer final : clang::ASTConsumer {
    clang::ASTContext* ctx = nullptr;

    auto Initialize(clang::ASTContext& c) -> void override;
    auto HandleTopLevelDecl(clang::DeclGroupRef dg) -> bool override;
};

struct Emit_Action final : clang::EmitLLVMOnlyAction {
    auto CreateASTConsumer(clang::CompilerInstance& ci, llvm::StringRef file) -> std::unique_ptr<clang::ASTConsumer> override;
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
    if (kind == "device") {
        if (fd->isInAnonymousNamespace()) deferred.push_back(fd);
        else fd->addAttr(clang::SYCLExternalAttr::CreateImplicit(s.Context, attr));
        marked.push_back({fd, "device", {}, 0u});
        return AttributeApplied;
    }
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
    if (kind == "visible") {
        auto ok = true
            && fd->getReturnType()->isVoidType()
            && fd->getNumParams() == 1
            && fd->getParamDecl(0)->getType()->isLValueReferenceType()
            && !fd->getParamDecl(0)->getType().getNonReferenceType().isConstQualified();
        if (!ok) {
            auto id = s.Diags.getCustomDiagID(clang::DiagnosticsEngine::Error, "'mttr::visible' expects signature (P&) -> void");
            s.Diag(fd->getLocation(), id);
            return AttributeNotApplied;
        }
        fd->addAttr(clang::NoInlineAttr::CreateImplicit(s.Context, attr));
    }
    if (kind != "builtin") {
        if (fd->isInAnonymousNamespace()) deferred.push_back(fd);
        else fd->addAttr(clang::SYCLExternalAttr::CreateImplicit(s.Context, attr));
    }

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

auto Emit_Consumer::Initialize(clang::ASTContext& c) -> void { ctx = &c; }

auto Emit_Consumer::HandleTopLevelDecl(clang::DeclGroupRef) -> bool {
    std::erase_if(deferred, [&](clang::FunctionDecl* fd) {
        auto* def = fd->getDefinition();
        if (!def) return false;
        if (!def->hasAttr<clang::SYCLExternalAttr>())
            def->addAttr(clang::SYCLExternalAttr::CreateImplicit(*ctx));
        return true;
    });
    return true;
}

auto Emit_Action::CreateASTConsumer(clang::CompilerInstance& ci, llvm::StringRef file) -> std::unique_ptr<clang::ASTConsumer> {
    auto consumers = std::vector<std::unique_ptr<clang::ASTConsumer>>{};
    consumers.push_back(std::make_unique<Emit_Consumer>());
    consumers.push_back(clang::EmitLLVMOnlyAction::CreateASTConsumer(ci, file));
    return std::make_unique<clang::MultiplexConsumer>(std::move(consumers));
}

auto Emit_Action::EndSourceFileAction() -> void {
    clang::EmitLLVMOnlyAction::EndSourceFileAction();
    auto mod = takeModule();
    if (!mod) return;

    auto& ci = getCompilerInstance();
    auto mc = std::unique_ptr<clang::MangleContext>{ci.getASTContext().createMangleContext()};
    auto used = std::vector<llvm::GlobalValue*>{};

    auto stamp = [&](clang::FunctionDecl* fd, std::string_view kind, std::string_view key, std::uint32_t dim) {
        if (fd->isDependentContext()) return;
        auto decls = llvm::SmallVector<clang::GlobalDecl, 2>{};
        if (auto* cd = llvm::dyn_cast<clang::CXXConstructorDecl>(fd))
            decls = {{cd, clang::Ctor_Complete}, {cd, clang::Ctor_Base}};
        else if (auto* dd = llvm::dyn_cast<clang::CXXDestructorDecl>(fd))
            decls = {{dd, clang::Dtor_Complete}, {dd, clang::Dtor_Base}};
        else decls.emplace_back(fd);

        for (auto gd : decls) {
            auto name = std::string{};
            auto os = llvm::raw_string_ostream{name};
            mc->mangleName(gd, os);
            auto* fn = mod->getFunction(name);
            if (!fn || (kind == "device" && fn->isDeclaration())) continue;
            fn->addFnAttr("mttr.kind", kind);
            if (!key.empty()) fn->addFnAttr("mttr.key", key);
            if (dim) fn->addFnAttr("mttr.dim", std::to_string(dim));
            if (kind == "visible") {
                auto pt = fd->getParamDecl(0)->getType().getNonReferenceType();
                fn->addFnAttr("mttr.payload", std::to_string(ci.getASTContext().getTypeSizeInChars(pt).getQuantity()));
            }
            if (kind != "builtin" && fn->hasLocalLinkage()) used.push_back(fn);
        }
    };

    auto policy = ci.getASTContext().getPrintingPolicy();
    for (auto& [fd, kind, key, dim] : marked)
        if (auto* ftd = fd->getDescribedFunctionTemplate()) {
            for (auto* spec : ftd->specializations()) {
                if (kind == "builtin" || kind == "device") {
                    stamp(spec, kind, key, dim);
                } else {
                    auto full = key;
                    auto os = llvm::raw_string_ostream{full};
                    clang::printTemplateArgumentList(os, spec->getTemplateSpecializationArgs()->asArray(), policy);
                    stamp(spec, kind, full, dim);
                }
            }
        } else {
            stamp(fd, kind, key, dim);
        }
    if (!used.empty()) llvm::appendToCompilerUsed(*mod, used);
    marked.clear();
    deferred.clear();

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

auto dump_stem(llvm::StringRef key) -> std::string {
    auto hash = std::format("{:016x}", llvm::xxh3_64bits((std::uint8_t const*)key.data(), key.size()));
    auto head = key.split('<').first;
    if (auto slash = head.rfind('/'); slash != llvm::StringRef::npos) head = head.substr(slash + 1);
    auto name = std::string{};
    name.reserve(std::min<std::size_t>(head.size(), 120) + 17);
    for (auto c : head) {
        if (name.size() >= 120) break;
        name.push_back(std::isalnum((unsigned char)c) || c == '_' || c == '.' || c == '-' ? c : '_');
    }
    if (!name.empty()) name.push_back('_');
    name.append(hash);
    return name;
}

auto dump_path(llvm::StringRef dir, llvm::StringRef key, llvm::StringRef ext) -> llvm::SmallString<256> {
    auto name = dump_stem(key);
    name.push_back('.');
    name.append(ext.data(), ext.size());
    auto path = llvm::SmallString<256>{dir};
    llvm::sys::path::append(path, name);
    return path;
}

}

auto Dumper::instance() -> Dumper& {
    auto static inst = Dumper{};
    return inst;
}

auto Dumper::init(llvm::StringRef path) -> void {
    dir = path;
    if (dir.empty()) return;
    if (auto ec = llvm::sys::fs::create_directories(dir))
        llvm::report_fatal_error(llvm::Twine{"failed to create "} + dir + ": " + ec.message());
}

auto Dumper::manifest(std::span<llvm::StringRef const> keys) const -> void {
    if (dir.empty()) return;
    auto path = llvm::SmallString<256>{dir};
    llvm::sys::path::append(path, "manifest.txt");
    auto ec = std::error_code{};
    auto os = llvm::raw_fd_ostream{path, ec, llvm::sys::fs::OF_Text};
    if (ec) llvm::report_fatal_error(llvm::Twine{"failed to write "} + path + ": " + ec.message());
    for (auto key : keys)
        os << dump_stem(key) << '\t' << key << '\n';
}

auto Dumper::write(llvm::StringRef key, llvm::StringRef ext, llvm::StringRef data) const -> void {
    if (dir.empty()) return;
    auto path = dump_path(dir, key, ext);
    auto ec = std::error_code{};
    auto os = llvm::raw_fd_ostream{path, ec, llvm::sys::fs::OF_None};
    if (ec) llvm::report_fatal_error(llvm::Twine{"failed to write "} + path + ": " + ec.message());
    os.write(data.data(), data.size());
}

auto Dumper::write(llvm::StringRef key, llvm::StringRef ext, llvm::Module const& mod) const -> void {
    if (dir.empty()) return;
    auto path = dump_path(dir, key, ext);
    auto ec = std::error_code{};
    auto os = llvm::raw_fd_ostream{path, ec, llvm::sys::fs::OF_Text};
    if (ec) llvm::report_fatal_error(llvm::Twine{"failed to write "} + path + ": " + ec.message());
    os << "; key: " << key << '\n';
    mod.print(os, nullptr);
}

auto compile(int argc, char* argv[]) -> int {
    auto res = resource_directory();
    auto host = llvm::sys::getDefaultTargetTriple();
    auto triple = std::string{"spirv64-unknown-unknown"};
    auto args = std::vector<char const*>{
        "clang++",
        "--target=spirv64-unknown-unknown",
        "-Xclang",
        "-fsycl-is-device",
        "-Xclang",
        "-aux-triple",
        "-Xclang",
        host.c_str(),
        "-nostdlibinc",
        "-resource-dir",
        res.c_str(),
        "-fno-exceptions",
        "-U_LIBCPP_HARDENING_MODE",
        "-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_NONE",
        "-ffast-math",
        "-fenable-matrix",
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

    auto action = Emit_Action{};
    return ci.ExecuteAction(action) ? 0 : 1;
}

}
