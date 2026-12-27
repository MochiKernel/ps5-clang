// Clang (LLVM 18) as a function. dread-ps5 (GPL-3.0, Copyright its authors) was the first to do this in a PS5 app; the points marked
// with (dread-ps5) were learned from its compile.cpp.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "compiler.h"

#include "clang/CodeGen/CodeGenAction.h"
#include "clang/Frontend/CompilerInstance.h"
#include "clang/Frontend/CompilerInvocation.h"
#include "clang/Frontend/TextDiagnosticBuffer.h"
#include "clang/Frontend/TextDiagnosticPrinter.h"
#include "llvm/ADT/SmallString.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/ErrorHandling.h"
#include "llvm/Support/TargetSelect.h"

#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

static void (*give_up)(const char *);
static void fatal_error(void *, const char *reason, bool) { give_up(reason); }

void compiler_begin(const char *const *args, int count, void (*fatal)(const char *why)) {
    give_up = fatal;
    llvm::install_fatal_error_handler(fatal_error);
    llvm::install_bad_alloc_error_handler(fatal_error);
    LLVMInitializeX86TargetInfo();
    LLVMInitializeX86Target();
    LLVMInitializeX86TargetMC();
    LLVMInitializeX86AsmPrinter();
    LLVMInitializeX86AsmParser();
    std::vector<const char *> own{"clang"};
    for (int i = 0; i + 1 < count; i++)
        if (!strcmp(args[i], "-mllvm")) own.push_back(args[++i]);
    llvm::cl::ParseCommandLineOptions((int)own.size(), own.data());
}

int compiler_run(const char *const *args, int count, const char *source, const char *text, size_t text_size, char **object, size_t *size, char *why, size_t why_size) {
    std::vector<const char *> all(args, args + count);
    all.insert(all.end(), {"-x", "c", source});
    std::string said;
    llvm::raw_string_ostream messages(said);

    clang::CompilerInstance compiler;
    auto *early = new clang::TextDiagnosticBuffer;
    clang::DiagnosticsEngine parsing(new clang::DiagnosticIDs, new clang::DiagnosticOptions, early);
    bool ok = clang::CompilerInvocation::CreateFromArgs(compiler.getInvocation(), all, parsing, "clang");
    compiler.createDiagnostics(new clang::TextDiagnosticPrinter(messages, new clang::DiagnosticOptions));
    early->FlushDiagnostics(compiler.getDiagnostics());

    llvm::SmallString<0> made;
    if (ok) {
        if (text)
            compiler.getFrontendOpts().Inputs.assign(
                1, clang::FrontendInputFile(llvm::MemoryBufferRef(llvm::StringRef(text, text_size), source), clang::InputKind(clang::Language::C)));
        // Clang leaves much of its memory to the end of its process. This process goes on (dread-ps5).
        compiler.getFrontendOpts().DisableFree = false;
        compiler.getCodeGenOpts().DisableFree = false;
        // Clang's own way to write the object is a temporary file and signal handlers (dread-ps5).
        compiler.setOutputStream(std::make_unique<llvm::raw_svector_ostream>(made));
        clang::EmitObjAction action;
        ok = compiler.ExecuteAction(action) && !compiler.getDiagnostics().hasErrorOccurred();
    }
    if (ok) {
        *size = made.size();
        *object = (char *)malloc(made.size() ? made.size() : 1);
        ok = *object != nullptr;
        if (ok) memcpy(*object, made.data(), made.size());
        else messages << "no memory for the object";
    }
    messages.flush();
    if (!ok) snprintf(why, why_size, "%s", said.empty() ? "no reason given" : said.c_str());
    return ok;
}

void compiler_free(char *object) { free(object); }
