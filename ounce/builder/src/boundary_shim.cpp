// The boundary's declarations (src/boundary.rs) read from C++ headers in this process, through clang's libraries: the
// functions annotated hookshot.<kind>:<label> (libs/include/engine/engine_Boundary.h), each with what the AAPCS64
// classification needs of its parameters and its result (the canonical type, its size and alignment, and whether it is
// made of floats only or doubles only). Built with the clang feature, as clang_shim.cpp.

#include "clang/AST/ASTConsumer.h"
#include "clang/AST/ASTContext.h"
#include "clang/AST/Attr.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/AST/RecursiveASTVisitor.h"
#include "clang/Basic/DiagnosticOptions.h"
#include "clang/Driver/CreateInvocationFromArgs.h"
#include "clang/Frontend/CompilerInstance.h"
#include "clang/Frontend/CompilerInvocation.h"
#include "clang/Frontend/FrontendAction.h"
#include "clang/Frontend/TextDiagnosticPrinter.h"
#include "llvm/Support/VirtualFileSystem.h"
#include "llvm/Support/raw_ostream.h"

#include <cstdlib>
#include <cstring>
#include <memory>
#include <set>
#include <string>

using namespace clang;

namespace {

char *dup_str(const std::string &s) {
    char *p = (char *)malloc(s.size() + 1);
    memcpy(p, s.data(), s.size() + 1);
    return p;
}

// whether the type is made only of floats or only of doubles: their size (elem) and how many (count)
bool homogeneous(ASTContext &ctx, QualType t, uint64_t &elem, uint64_t &count) {
    t = t.getCanonicalType();
    if (const auto *b = t->getAs<BuiltinType>()) {
        if (b->getKind() != BuiltinType::Float && b->getKind() != BuiltinType::Double) return false;
        elem = ctx.getTypeSize(t) / 8;
        count = 1;
        return true;
    }
    if (const auto *a = ctx.getAsConstantArrayType(t)) {
        uint64_t n = a->getZExtSize();
        if (n == 0 || !homogeneous(ctx, a->getElementType(), elem, count)) return false;
        count *= n;
        return true;
    }
    const auto *r = t->getAs<RecordType>();
    if (!r) return false;
    const RecordDecl *rd = r->getDecl()->getDefinition();
    if (!rd) return false;
    uint64_t e = 0, total = 0;
    auto part = [&](QualType p) {
        uint64_t pe = 0, pc = 0;
        if (!homogeneous(ctx, p, pe, pc) || (e && pe != e)) return false;
        e = pe;
        total += pc;
        return true;
    };
    if (const auto *cxx = dyn_cast<CXXRecordDecl>(rd)) {
        if (cxx->isDynamicClass()) return false;
        for (const CXXBaseSpecifier &b : cxx->bases())
            if (!part(b.getType())) return false;
    }
    for (const FieldDecl *f : rd->fields())
        if (f->isBitField() || !part(f->getType())) return false;
    if (!e) return false;
    const uint64_t size = ctx.getTypeSize(t) / 8;
    if (rd->isUnion()) total = size / e;
    if (total * e != size) return false;
    elem = e;
    count = total;
    return true;
}

// kind size align elem count, or "refused <why>"
std::string shape(ASTContext &ctx, QualType t) {
    QualType c = t.getCanonicalType();
    auto row = [&](const char *kind, uint64_t elem = 0, uint64_t count = 0) {
        return std::string(kind) + "\t" + std::to_string(ctx.getTypeSize(c) / 8) + "\t" + std::to_string(ctx.getTypeAlign(c) / 8) +
               "\t" + std::to_string(elem) + "\t" + std::to_string(count);
    };
    if (c->isReferenceType() || c->isPointerType() || c->isNullPtrType()) return row("int");
    if (const auto *b = c->getAs<BuiltinType>()) {
        switch (b->getKind()) {
        case BuiltinType::Float:
        case BuiltinType::Double: return row("fp");
        case BuiltinType::Int128:
        case BuiltinType::UInt128: return row("composite");
        default: break;
        }
        if (b->isInteger()) return row("int");
        return "refused\ta " + c.getAsString() + " (its size or its registers differ between the game and the host)";
    }
    if (c->isEnumeralType()) return row("int");
    if (const auto *r = c->getAs<RecordType>()) {
        const RecordDecl *rd = r->getDecl()->getDefinition();
        if (!rd) return "refused\tan incomplete type";
        // (a class the C++ ABI passes by a hidden reference and returns in memory at x8: not trivially copyable)
        if (const auto *cxx = dyn_cast<CXXRecordDecl>(rd); cxx && !cxx->canPassInRegisters()) return row("memory");
        uint64_t elem = 0, count = 0;
        if (homogeneous(ctx, c, elem, count) && count >= 1 && count <= 4) return row("hfa", elem, count);
        return row("composite");
    }
    return "refused\ta " + c.getAsString() + " (member pointers, vectors and arrays are not passed across)";
}

struct Visitor : RecursiveASTVisitor<Visitor> {
    ASTContext &ctx;
    std::string &out;
    std::set<std::pair<const FunctionDecl *, std::string>> seen;   // (a declaration may carry several: one patch of two labels)
    Visitor(ASTContext &c, std::string &o) : ctx(c), out(o) {}

    std::string type(QualType t) {
        PrintingPolicy pp(ctx.getLangOpts());
        pp.SuppressTagKeyword = true;
        pp.FullyQualifiedName = true;
        pp.PrintAsCanonical = true;
        return t.getCanonicalType().getAsString(pp);
    }

    // T of an engine::HookResult<T>& (engine_Boundary.h), else a null type
    static QualType hook_result(QualType t) {
        const auto *ref = t.getCanonicalType()->getAs<LValueReferenceType>();
        if (!ref) return {};
        const auto *spec = dyn_cast_or_null<ClassTemplateSpecializationDecl>(ref->getPointeeType()->getAsCXXRecordDecl());
        if (!spec || spec->getQualifiedNameAsString() != "engine::HookResult" || spec->getTemplateArgs().size() != 1) return {};
        return spec->getTemplateArgs()[0].getAsType();
    }

    // whether the type is an engine::Original<F> (engine_Boundary.h): a GUEST_WRAP's way to the game's function
    static bool is_original(QualType t) {
        const auto *spec = dyn_cast_or_null<ClassTemplateSpecializationDecl>(t.getCanonicalType()->getAsCXXRecordDecl());
        return spec && spec->getQualifiedNameAsString() == "engine::Original" && spec->getTemplateArgs().size() == 1;
    }

    bool VisitFunctionDecl(FunctionDecl *fd) {
        const FunctionDecl *first = fd->getCanonicalDecl();
        for (const auto *a : fd->specific_attrs<AnnotateAttr>()) {
            llvm::StringRef s = a->getAnnotation();
            if (!s.starts_with("hookshot.")) continue;
            if (!seen.insert({first, s.str()}).second) continue;
            SourceManager &sm = ctx.getSourceManager();
            PresumedLoc at = sm.getPresumedLoc(sm.getFileLoc(first->getLocation()));
            std::string method = "-";
            if (const auto *md = dyn_cast<CXXMethodDecl>(first); md && !md->isStatic()) {
                method = md->isVirtual() ? (md->isConst() ? "virtualconst" : "virtual") : md->isConst() ? "const" : "plain";
                if (md->getRefQualifier() != RQ_None) method = "refqualified";
            }
            const auto *proto = first->getType()->getAs<FunctionProtoType>();
            out += "decl\t" + s.str() + "\t" + first->getQualifiedNameAsString() + "\t" + (at.isValid() ? at.getFilename() : "?") +
                   "\t" + std::to_string(at.isValid() ? at.getLine() : 0) + "\t" + method + "\t" +
                   (first->isVariadic() ? "1" : "0") + "\t" + (proto && proto->isNothrow() ? "1" : "0") + "\t" +
                   (first->isTemplated() ? "1" : "0") + "\n";
            // (a virtual function's class: the vtables its GUEST_CLASS names; "-": no GUEST_CLASS, an empty column: GUEST_CLASS()
            // of no vtable, the unchecked form)
            if (s.starts_with("hookshot.guest_virtual")) {
                std::string labels;
                bool annotated = false;
                if (const auto *md = dyn_cast<CXXMethodDecl>(first))
                    if (const CXXRecordDecl *rd = md->getParent()->getDefinition())
                        for (const auto *c : rd->specific_attrs<AnnotateAttr>())
                            if (c->getAnnotation().starts_with("hookshot.guest_class:")) {
                                annotated = true;
                                const std::string these = c->getAnnotation().substr(21).str();
                                if (!these.empty()) labels += (labels.empty() ? "" : ",") + these;
                            }
                out += "class\t" + (annotated ? labels : std::string("-")) + "\n";
            }
            for (const ParmVarDecl *p : first->parameters()) {
                // (a hook's engine::HookResult<T>&: the game function's result is T)
                if (const QualType v = hook_result(p->getType()); !v.isNull()) {
                    out += "hookresult\t" + type(v) + "\t" + shape(ctx, v) + "\n";
                    continue;
                }
                // (a wrap's engine::Original<F>: its type as C++ spells it, which the entry makes)
                if (is_original(p->getType())) {
                    out += "original\t" + type(p->getType()) + "\n";
                    continue;
                }
                out += "param\t" + type(p->getType()) + "\t" + shape(ctx, p->getType()) + "\n";
            }
            QualType r = first->getReturnType();
            out += r->isVoidType() ? std::string("result\tvoid\tvoid\t0\t0\t0\t0\n") : "result\t" + type(r) + "\t" + shape(ctx, r) + "\n";
        }
        return true;
    }
};

struct Consumer : ASTConsumer {
    std::string &out;
    explicit Consumer(std::string &o) : out(o) {}
    void HandleTranslationUnit(ASTContext &ctx) override { Visitor(ctx, out).TraverseDecl(ctx.getTranslationUnitDecl()); }
};

struct Action : ASTFrontendAction {
    std::string &out;
    explicit Action(std::string &o) : out(o) {}
    std::unique_ptr<ASTConsumer> CreateASTConsumer(CompilerInstance &, llvm::StringRef) override {
        return std::make_unique<Consumer>(out);
    }
};

}  // namespace

// argv: clang's driver arguments (argv[0] a clang path, the flags, -fsyntax-only, the file); the declarations as lines
// (malloc'd), or NULL and *err (malloc'd)
extern "C" char *hk_boundary_scan(const char *const *argv, int argc, char **err) {
    std::string text;
    llvm::raw_string_ostream os(text);
    auto vfs = llvm::vfs::getRealFileSystem();
    DiagnosticOptions dopts;
    auto *printer = new TextDiagnosticPrinter(os, dopts);
    IntrusiveRefCntPtr<DiagnosticsEngine> diags = CompilerInstance::createDiagnostics(*vfs, dopts, printer, true);
    CreateInvocationOptions co;
    co.Diags = diags;
    co.VFS = vfs;
    std::shared_ptr<CompilerInvocation> inv = createInvocation(llvm::ArrayRef<const char *>(argv, argc), co);
    if (!inv) {
        *err = dup_str("the driver made no compiler invocation:\n" + text);
        return nullptr;
    }
    CompilerInstance ci(inv);
    ci.createDiagnostics(new TextDiagnosticPrinter(os, ci.getDiagnosticOpts()), true);
    ci.createVirtualFileSystem(vfs);
    std::string out;
    Action act(out);
    if (!ci.ExecuteAction(act) || ci.getDiagnostics().hasErrorOccurred()) {
        *err = dup_str("the headers do not compile:\n" + text);
        return nullptr;
    }
    return dup_str(out);
}
