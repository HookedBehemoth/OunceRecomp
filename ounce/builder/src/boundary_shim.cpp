// The boundary's declarations (src/boundary.rs) read from C++ headers in this process, through clang's libraries: the
// functions annotated hookshot.<kind>:<arguments> (libs/include/engine/engine_Boundary.h), each with what the AAPCS64
// classification needs of its parameters and its result (the canonical type, its size and alignment, and whether it is
// made of floats only or doubles only). Built with the clang feature, as clang_shim.cpp.

#include "clang/AST/ASTConsumer.h"
#include "clang/AST/ASTContext.h"
#include "clang/AST/Attr.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/AST/Mangle.h"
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
#include <vector>

using namespace clang;

namespace {

char *dup_str(const std::string &s) {
    char *p = (char *)malloc(s.size() + 1);
    memcpy(p, s.data(), s.size() + 1);
    return p;
}

// a file's path as the rows have it: / between its folders on every system
std::string file_of(const PresumedLoc &at) {
    std::string s = at.getFilename();
#ifdef _WIN32
    for (char &c : s)
        if (c == '\\') c = '/';
#endif
    return s;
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

// whether a value of the type holds a vector: AAPCS64 passes a class of vectors in v registers, which the boundary does not
bool has_vector(ASTContext &ctx, QualType t) {
    t = t.getCanonicalType();
    if (t->isVectorType()) return true;
    if (const auto *a = ctx.getAsArrayType(t)) return has_vector(ctx, a->getElementType());
    const auto *r = t->getAs<RecordType>();
    const RecordDecl *rd = r ? r->getDecl()->getDefinition() : nullptr;
    if (!rd) return false;
    if (const auto *cxx = dyn_cast<CXXRecordDecl>(rd))
        for (const CXXBaseSpecifier &b : cxx->bases())
            if (has_vector(ctx, b.getType())) return true;
    for (const FieldDecl *f : rd->fields())
        if (has_vector(ctx, f->getType())) return true;
    return false;
}

// kind size align elem count, or "refused <why>". The alignment is AAPCS64's natural one, which places the argument: that of the
// members, without an alignas of the class itself (Clang's AArch64 ABI asks for the same)
std::string shape(ASTContext &ctx, QualType t) {
    QualType c = t.getCanonicalType();
    auto row = [&](const char *kind, uint64_t elem = 0, uint64_t count = 0) {
        return std::string(kind) + "\t" + std::to_string(ctx.getTypeSize(c) / 8) + "\t" + std::to_string(ctx.getTypeUnadjustedAlign(c) / 8) +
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
        // (its destructor and move constructor asked too: Windows' rule, which clang answers with there, passes a class of 8
        // bytes with one in a register)
        if (const auto *cxx = dyn_cast<CXXRecordDecl>(rd);
            cxx && (!cxx->canPassInRegisters() || cxx->hasNonTrivialDestructor() || cxx->hasNonTrivialMoveConstructor()))
            return row("memory");
        if (has_vector(ctx, c)) return "refused\ta " + c.getAsString() + " (it holds a vector: pass a pointer)";
        uint64_t elem = 0, count = 0;
        if (homogeneous(ctx, c, elem, count) && count >= 1 && count <= 4) return row("hfa", elem, count);
        return row("composite");
    }
    return "refused\ta " + c.getAsString() + " (member pointers, vectors and arrays are not passed across)";
}

struct Visitor : RecursiveASTVisitor<Visitor> {
    ASTContext &ctx;
    std::string &out;
    std::set<std::pair<const FunctionDecl *, std::string>> seen;   // (a declaration may carry several, which resolve refuses)
    Visitor(ASTContext &c, std::string &o) : ctx(c), out(o) {}

    std::string type(QualType t) {
        PrintingPolicy pp(ctx.getLangOpts());
        pp.SuppressTagKeyword = true;
        pp.FullyQualifiedName = true;
        pp.PrintAsCanonical = true;
        return t.getCanonicalType().getAsString(pp);
    }

    // T of an <name><T>& (engine_Boundary.h: engine::HookResult, engine::SvcOut), else a null type
    static QualType result_of(QualType t, llvm::StringRef name) {
        const auto *ref = t.getCanonicalType()->getAs<LValueReferenceType>();
        if (!ref) return {};
        const auto *spec = dyn_cast_or_null<ClassTemplateSpecializationDecl>(ref->getPointeeType()->getAsCXXRecordDecl());
        if (!spec || spec->getQualifiedNameAsString() != name || spec->getTemplateArgs().size() != 1) return {};
        return spec->getTemplateArgs()[0].getAsType();
    }

    // the function's symbol as the console's linker has it (the Itanium C++ ABI's mangling, whatever the target's is)
    std::string symbol(const FunctionDecl *fd) {
        if (isa<CXXConstructorDecl>(fd) || isa<CXXDestructorDecl>(fd)) return "";   // (refused: several symbols)
        std::unique_ptr<ItaniumMangleContext> mc(ItaniumMangleContext::create(ctx, ctx.getDiagnostics()));
        if (!mc->shouldMangleDeclName(fd)) return fd->getNameAsString();
        std::string s;
        llvm::raw_string_ostream os(s);
        mc->mangleName(GlobalDecl(fd), os);
        return s;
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
                if (isa<CXXConstructorDecl>(md)) method = "constructor";
                if (isa<CXXDestructorDecl>(md)) method = "destructor";
            }
            const auto *proto = first->getType()->getAs<FunctionProtoType>();
            out += "decl\t" + s.str() + "\t" + first->getQualifiedNameAsString() + "\t" + (at.isValid() ? file_of(at) : "?") +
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
            // (a function of the SDK, replaced or answered: its symbol, and whether long is 4 bytes here, 8 on the console)
            if (s.starts_with("hookshot.sdk:") || s.starts_with("hookshot.answer:"))
                out += "symbol\t" + symbol(first) + "\t" + (ctx.getTypeSize(ctx.LongTy) == 32 ? "llp64" : "lp64") + "\n";
            for (const ParmVarDecl *p : first->parameters()) {
                // (a supervisor call's engine::SvcOut<T>&: a register it writes)
                if (const QualType v = result_of(p->getType(), "engine::SvcOut"); !v.isNull()) {
                    out += "svcout\t" + type(v) + "\t" + shape(ctx, v) + "\n";
                    continue;
                }
                // (a hook's engine::HookResult<T>&: the game function's result is T)
                if (const QualType v = result_of(p->getType(), "engine::HookResult"); !v.isNull()) {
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

// The C++ virtual calls of a translation unit (lint/virtuals.rs): each call that dispatches through the object's vtable
// (not qualified, not of a final function or class), and each delete of a class with a virtual destructor, in a file
// under the root: file, line, the object's class, the function
struct VirtualCalls : RecursiveASTVisitor<VirtualCalls> {
    ASTContext &ctx;
    std::string &out;
    std::string root;
    std::set<std::string> seen;
    // what the traversal is in: a function's key, "var <name>" for a global's initializer (reached from what refers to
    // the variable; a root when it runs code at start), "fields <class>" for the default member initializers (reached
    // from the class's constructors); "" for anything else, a root
    std::vector<std::string> within;
    VirtualCalls(ASTContext &c, std::string &o, std::string r) : ctx(c), out(o), root(std::move(r)) {}

    // (the calls and constructions of templates as instantiated, and of implicit members)
    bool shouldVisitTemplateInstantiations() const { return true; }
    bool shouldVisitImplicitCode() const { return true; }

    static std::string name(const NamedDecl *d) { return d ? d->getQualifiedNameAsString() : std::string("?"); }

    // a function, the same in every unit: its qualified name and its type ("" for none)
    static std::string key(const FunctionDecl *d) {
        if (!d) return "";
        d = d->getCanonicalDecl();
        return d->getQualifiedNameAsString() + " " + d->getType().getCanonicalType().getAsString();
    }

    void emit(const std::string &line) {
        if (seen.insert(line).second) out += line;
    }

    bool under(SourceLocation loc, const char *sub = "") {
        SourceManager &sm = ctx.getSourceManager();
        PresumedLoc at = sm.getPresumedLoc(sm.getFileLoc(loc));
        return at.isValid() && file_of(at).rfind(root + sub, 0) == 0;
    }

    std::string caller() const { return within.empty() ? std::string() : within.back(); }

    // what the function the traversal is in reaches: a call, a reference (a callback), a construction, a deletion.
    // Only functions declared under the root, and the library's templates as instantiated (std::make_unique's
    // constructor call is in one); "" for the caller: an initializer, reached
    void reach(const FunctionDecl *to) {
        if (!to || !(to->isTemplateInstantiation() || under(to->getCanonicalDecl()->getLocation()))) return;
        emit("edge\t" + caller() + "\t" + key(to) + "\n");
    }

    // what the end of an object of the type runs: its class's destructor, and its members' and bases' (no call in the
    // tree says so); `from` reaches them
    void ends(const std::string &from, QualType t, std::set<const CXXRecordDecl *> &done) {
        const CXXRecordDecl *cls = t.isNull() || t->isDependentType() ? nullptr : t->getBaseElementTypeUnsafe()->getAsCXXRecordDecl();
        if (!cls || !cls->hasDefinition() || cls->isDependentContext()) return;
        cls = cls->getDefinition();
        if (cls->hasTrivialDestructor() || !done.insert(cls).second) return;
        if (const CXXDestructorDecl *d = cls->getDestructor()) emit("edge\t" + from + "\t" + key(d) + "\n");
        for (const FieldDecl *f : cls->fields()) ends(from, f->getType(), done);
        for (const CXXBaseSpecifier &b : cls->bases()) ends(from, b.getType(), done);
    }
    void ends(const std::string &from, QualType t) {
        std::set<const CXXRecordDecl *> done;
        ends(from, t, done);
    }

    bool TraverseDecl(Decl *d) {
        std::string at;
        bool push = false;
        if (auto *fn = d ? dyn_cast<FunctionDecl>(d) : nullptr; fn && fn->doesThisDeclarationHaveABody()) {
            at = key(fn);
            push = true;
        } else if (auto *vd = d ? dyn_cast<VarDecl>(d) : nullptr;
                   vd && vd->hasGlobalStorage() && !vd->isStaticLocal() && vd->getInit() && !vd->getType()->isDependentType() &&
                   !vd->getInit()->isValueDependent()) {
            at = "var " + name(vd);
            push = true;
            // (an initializer that runs code at start: a root)
            if (!vd->getInit()->isConstantInitializer(ctx, vd->getType()->isReferenceType())) emit("root\t" + at + "\n");
        } else if (auto *field = d ? dyn_cast<FieldDecl>(d) : nullptr; field && field->hasInClassInitializer()) {
            at = "fields " + name(field->getParent());
            push = true;
        }
        if (!push) return RecursiveASTVisitor::TraverseDecl(d);
        within.push_back(at);
        bool r = RecursiveASTVisitor::TraverseDecl(d);
        within.pop_back();
        return r;
    }

    // the boundary's entries (GUEST_REPLACE, GUEST_HOOK, GUEST_WRAP; the functions of the game's patches), and a GUEST_VIRTUAL_DEFAULT's
    // port, reached from its declaration; a virtual function's overriders, from it
    bool VisitFunctionDecl(FunctionDecl *d) {
        if (d->isDependentContext()) return true;
        if (d->doesThisDeclarationHaveABody() && under(d->getLocation(), "games/")) emit("root\t" + key(d) + "\n");
        // (a function a source of libs defines: tools/lint/unreached.tsv is about these. No lambda, whose body is part
        // of what makes it, and nothing the compiler writes)
        if (d->doesThisDeclarationHaveABody() && !d->isImplicit() && !d->isDefaulted() && under(d->getLocation(), "libs/src/")) {
            const auto *md = dyn_cast<CXXMethodDecl>(d);
            // (what C calls: the C runtime, the lifted code, the loader)
            if (d->isExternC() || d->isMain() || d->hasAttr<ConstructorAttr>() || d->hasAttr<UsedAttr>()) emit("root\t" + key(d) + "\n");
            // (NN_UTIL_ENUM_FLAGS writes all its operators)
            if ((!md || !md->getParent()->isLambda()) && !d->getLocation().isMacroID()) {
                PresumedLoc at = ctx.getSourceManager().getPresumedLoc(d->getLocation());
                emit("def\t" + file_of(at).substr(root.size()) + "\t" + name(d) + "\t" + key(d) + "\n");
            }
        }
        for (const AnnotateAttr *a : d->specific_attrs<AnnotateAttr>()) {
            llvm::StringRef s = a->getAnnotation();
            if (s.starts_with("hookshot.replace:") || s.starts_with("hookshot.hook:") || s.starts_with("hookshot.wrap:") ||
                s.starts_with("hookshot.sdk:") || s.starts_with("hookshot.svc:"))
                emit("root\t" + key(d) + "\n");
            if (s.consume_front("hookshot.guest_virtual:")) {
                const llvm::StringRef named = s.split(':').second;
                auto *md = dyn_cast<CXXMethodDecl>(d);
                if (!named.empty() && md)
                    for (const NamedDecl *port : md->getParent()->lookup(&ctx.Idents.get(named)))
                        if (const auto *p = dyn_cast<FunctionDecl>(port))
                            emit("edge\t" + key(d) + "\t" + key(p) + "\n");
            }
        }
        if (const auto *md = dyn_cast<CXXMethodDecl>(d))
            for (const CXXMethodDecl *base : md->overridden_methods()) {
                emit("edge\t" + key(base) + "\t" + key(md) + "\n");
                // (an interface from outside libs: its callers are not read)
                if (!under(base->getCanonicalDecl()->getLocation(), "libs/") && md->doesThisDeclarationHaveABody()) emit("root\t" + key(md) + "\n");
            }
        // (a constructor runs the default member initializers)
        if (const auto *c = dyn_cast<CXXConstructorDecl>(d)) emit("edge\t" + key(c) + "\tfields " + name(c->getParent()) + "\n");
        if (const auto *e = dyn_cast<CXXDestructorDecl>(d); e && e->doesThisDeclarationHaveABody())
            ends(key(e), ctx.getCanonicalTagType(e->getParent()));
        return true;
    }

    // a virtual call in a file under the root: the file, the line, the class, the function and the caller
    void row(SourceLocation loc, const CXXRecordDecl *cls, const std::string &fn) {
        SourceManager &sm = ctx.getSourceManager();
        PresumedLoc at = sm.getPresumedLoc(sm.getFileLoc(loc));
        if (!at.isValid()) return;
        std::string file = file_of(at);
        if (file.rfind(root, 0) != 0) return;
        emit("call\t" + file.substr(root.size()) + "\t" + std::to_string(at.getLine()) + "\t" + name(cls) + "\t" + fn +
             "\t" + caller() + "\n");
    }

    // the host's memory taken or given back in a file under the root: a plain new or delete, the C library's functions
    // (lint/host_memory.rs)
    void hostMemory(SourceLocation loc, const std::string &what) {
        PresumedLoc at = ctx.getSourceManager().getPresumedLoc(ctx.getSourceManager().getFileLoc(loc));
        if (!at.isValid() || file_of(at).rfind(root, 0) != 0) return;
        emit("hostmem\t" + file_of(at).substr(root.size()) + "\t" + std::to_string(at.getLine()) + "\t" +
             what + "\t" + caller() + "\n");
    }
    static bool isHostsNew(const FunctionDecl *f) {
        if (!f || isa<CXXMethodDecl>(f)) return false;
        // (a size, and an alignment or std::nothrow; the game's take a heap, placement takes a place)
        for (unsigned i = 1; i < f->getNumParams(); i++) {
            const std::string t = f->getParamDecl(i)->getType().getNonReferenceType().getUnqualifiedType().getAsString();
            if (t.find("nothrow_t") == std::string::npos && t.find("align_val_t") == std::string::npos) return false;
        }
        return true;
    }
    bool VisitCXXNewExpr(CXXNewExpr *e) {
        if (!e->isTypeDependent() && isHostsNew(e->getOperatorNew())) hostMemory(e->getBeginLoc(), "new " + e->getAllocatedType().getAsString());
        return true;
    }

    bool VisitDeclRefExpr(DeclRefExpr *e) {
        if (e->isTypeDependent() || e->isValueDependent()) return true;
        if (const auto *f = dyn_cast<FunctionDecl>(e->getDecl()); f && !isa<CXXMethodDecl>(f)) {
            const std::string n = f->getNameAsString();
            const auto op = f->getOverloadedOperator();
            if (op == OO_Delete || op == OO_Array_Delete || ((op == OO_New || op == OO_Array_New) && isHostsNew(f)) ||
                (f->isExternC() && (n == "malloc" || n == "calloc" || n == "realloc" || n == "aligned_alloc" || n == "free")))
                hostMemory(e->getBeginLoc(), n);
        }
        reach(dyn_cast<FunctionDecl>(e->getDecl()));
        // (a global's initializer: reached from what refers to the variable)
        if (auto *vd = dyn_cast<VarDecl>(e->getDecl()); vd && vd->hasGlobalStorage() && !vd->isStaticLocal())
            emit("edge\t" + caller() + "\tvar " + name(vd) + "\n");
        return true;
    }

    bool VisitMemberExpr(MemberExpr *e) {
        if (!e->isTypeDependent() && !e->isValueDependent()) reach(dyn_cast<FunctionDecl>(e->getMemberDecl()));
        return true;
    }

    // (a lambda: its body is reached where it is written; a generic one's bodies are its call operator's instances, which
    // no traversal of the expression visits)
    bool VisitLambdaExpr(LambdaExpr *e) {
        const CXXMethodDecl *call = e->getCallOperator();
        if (!call || e->getLambdaClass()->isDependentContext()) return true;
        if (FunctionTemplateDecl *t = e->getLambdaClass()->getDependentLambdaCallOperator()) {
            for (FunctionDecl *instance : t->specializations()) {
                emit("edge\t" + caller() + "\t" + key(instance) + "\n");
                TraverseDecl(instance);
            }
        } else {
            emit("edge\t" + caller() + "\t" + key(call) + "\n");
        }
        return true;
    }

    // (an object's end, where it is made: a variable, a temporary)
    bool VisitVarDecl(VarDecl *d) {
        if (!d->isInvalidDecl() && !d->getType()->isReferenceType()) ends(caller(), d->getType());
        return true;
    }
    bool VisitCXXBindTemporaryExpr(CXXBindTemporaryExpr *e) {
        if (!e->isTypeDependent()) ends(caller(), e->getType());
        return true;
    }

    bool VisitCXXMemberCallExpr(CXXMemberCallExpr *e) {
        if (e->isTypeDependent() || e->isValueDependent()) return true;
        const CXXMethodDecl *md = e->getMethodDecl();
        if (!md || !md->isVirtual()) return true;
        if (const auto *me = dyn_cast<MemberExpr>(e->getCallee()->IgnoreParens()); me && me->hasQualifier()) return true;
        const CXXRecordDecl *cls = e->getRecordDecl();
        if (md->hasAttr<FinalAttr>() || (cls && cls->hasAttr<FinalAttr>())) return true;
        row(e->getExprLoc(), cls ? cls : md->getParent(), md->getNameAsString());
        return true;
    }

    // a construction of a dynamic class declared under the root (anywhere: std::construct_at's is in the library's
    // header): the class and each of its bases, transitively, as classes whose objects libs makes ("made" rows)
    bool VisitCXXConstructExpr(CXXConstructExpr *e) {
        if (e->isTypeDependent() || e->isValueDependent()) return true;
        const CXXConstructorDecl *c = e->getConstructor();
        reach(c);
        ends(caller(), e->getType());
        const CXXRecordDecl *cls = c ? c->getParent() : nullptr;
        if (!cls || !cls->hasDefinition() || !cls->getDefinition()->isDynamicClass()) return true;
        if (!under(cls->getDefinition()->getLocation())) return true;
        made(cls->getDefinition());
        return true;
    }

    void made(const CXXRecordDecl *cls) {
        std::string line = "made\t" + name(cls) + "\n";
        if (!seen.insert(line).second) return;
        out += line;
        for (const CXXBaseSpecifier &b : cls->bases())
            if (const CXXRecordDecl *base = b.getType()->getAsCXXRecordDecl(); base && base->hasDefinition()) made(base->getDefinition());
    }

    bool VisitCXXDeleteExpr(CXXDeleteExpr *e) {
        if (e->isTypeDependent() || e->isValueDependent()) return true;
        if (const FunctionDecl *f = e->getOperatorDelete(); f && !isa<CXXMethodDecl>(f)) hostMemory(e->getBeginLoc(), "delete");
        const QualType t = e->getDestroyedType();
        if (t.isNull() || t->isDependentType()) return true;
        const CXXRecordDecl *cls = t->getAsCXXRecordDecl();
        if (!cls || !cls->hasDefinition()) return true;
        const CXXDestructorDecl *d = cls->getDestructor();
        reach(d);
        if (!d || !d->isVirtual() || cls->hasAttr<FinalAttr>()) return true;
        row(e->getBeginLoc(), cls, "~" + cls->getNameAsString());
        return true;
    }
};

struct CallsConsumer : ASTConsumer {
    std::string &out;
    std::string root;
    CallsConsumer(std::string &o, std::string r) : out(o), root(std::move(r)) {}
    void HandleTranslationUnit(ASTContext &ctx) override { VirtualCalls(ctx, out, root).TraverseDecl(ctx.getTranslationUnitDecl()); }
};

struct CallsAction : ASTFrontendAction {
    std::string &out;
    std::string root;
    CallsAction(std::string &o, std::string r) : out(o), root(std::move(r)) {}
    std::unique_ptr<ASTConsumer> CreateASTConsumer(CompilerInstance &, llvm::StringRef) override {
        return std::make_unique<CallsConsumer>(out, root);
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
    // (the driver's -disable-free leaves a parse's memory to the end of the process; this process goes on)
    inv->getFrontendOpts().DisableFree = false;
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

// argv: clang's driver arguments (-fsyntax-only, the file), root: the checkout's path with its slash; the rows of
// VirtualCalls (malloc'd), or NULL and *err (malloc'd)
extern "C" char *hk_virtual_calls_scan(const char *const *argv, int argc, const char *root, char **err) {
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
    // (the driver's -disable-free leaves a parse's memory to the end of the process; this process goes on)
    inv->getFrontendOpts().DisableFree = false;
    CompilerInstance ci(inv);
    ci.createDiagnostics(new TextDiagnosticPrinter(os, ci.getDiagnosticOpts()), true);
    ci.createVirtualFileSystem(vfs);
    std::string out;
    CallsAction act(out, root);
    if (!ci.ExecuteAction(act) || ci.getDiagnostics().hasErrorOccurred()) {
        *err = dup_str("it does not compile:\n" + text);
        return nullptr;
    }
    return dup_str(out);
}
