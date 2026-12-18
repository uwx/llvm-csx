//===-- llvm-csx.cpp - LLVM to s&box C#/CSX translator ---------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Translates an LLVM module into a single C# source file for s&box's Breen
// scripting runtime (.csx).
//
//===----------------------------------------------------------------------===//

#include "CSXTargetMachine.h"
#include "CSXWriter.h"
#include "llvm/ADT/SmallString.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/LegacyPassManager.h"
#include "llvm/IR/Module.h"
#include "llvm/IRReader/IRReader.h"
#include "llvm/InitializePasses.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/PassRegistry.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/ErrorHandling.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/SourceMgr.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Support/ToolOutputFile.h"
#include "llvm/Target/TargetMachine.h"
#include "llvm/TargetParser/Triple.h"

#include <memory>

using namespace llvm;

extern "C" void LLVMInitializeCSXTargetInfo();
extern "C" void LLVMInitializeCSXTarget();

/// Print a fatal diagnostic as one line and exit, with no crash banner, stack
/// dump or dialog: a rejection names the symbol or type that caused it.
static void reportAsDiagnostic(void *, const char *Reason, bool) {
  errs() << "llvm-csx: error: " << Reason << "\n";
  exit(1);
}

static cl::opt<std::string> InputFilename(cl::Positional, cl::desc("<input>"),
                                          cl::init("-"));

static cl::opt<std::string> OutputFilename("o", cl::desc("Output filename"),
                                          cl::value_desc("filename"));

static cl::opt<uint64_t> MemoryBytes(
    "csx-memory-bytes",
    cl::desc("End of the globals image, i.e. the byte offset where the stack "
             "region begins"),
    cl::init(1u << 20));

static cl::opt<uint64_t> HeapBytes(
    "csx-heap-bytes",
    cl::desc("Bytes of malloc heap between the globals image and the stack; "
             "0 for a program that never calls malloc"),
    cl::init(0));

static cl::opt<uint64_t> StackBytes(
    "csx-stack-bytes", cl::desc("Bytes of alloca stack region"),
    cl::init(1u << 16));

static cl::opt<std::string> ComponentName(
    "csx-component-name",
    cl::desc("Name of the generated Component class (default: input stem)"),
    cl::value_desc("name"), cl::init(""));

static cl::opt<std::string> TypePrefix(
    "csx-prefix",
    cl::desc("Prefix for the generated type names (default: from input)"),
    cl::value_desc("name"), cl::init(""));

static cl::opt<bool> NoComponent(
    "csx-no-component",
    cl::desc("Do not emit the s&box Component wrapper"), cl::init(false));

/// Validate the size flags before anything is written, so a bad flag is one
/// line rather than a program that compiles and then misbehaves.
static bool validateOptions() {
  if (MemoryBytes == 0 || MemoryBytes % 16 != 0) {
    errs() << "llvm-csx: error: -csx-memory-bytes must be a positive multiple "
              "of 16\n";
    return false;
  }
  if (HeapBytes % 16 != 0) {
    errs() << "llvm-csx: error: -csx-heap-bytes must be a multiple of 16\n";
    return false;
  }
  if (StackBytes == 0 || StackBytes % 16 != 0) {
    errs() << "llvm-csx: error: -csx-stack-bytes must be a positive multiple "
              "of 16\n";
    return false;
  }
  return true;
}

/// A C# identifier from a file stem: every char outside [A-Za-z0-9_] becomes
/// `_`, and a leading digit gets an `_` prefix.
static std::string sanitizeIdentifier(StringRef In) {
  std::string Out;
  for (char C : In)
    Out.push_back((C >= 'A' && C <= 'Z') || (C >= 'a' && C <= 'z') ||
                          (C >= '0' && C <= '9') || C == '_'
                      ? C
                      : '_');
  if (Out.empty())
    Out = "Generated";
  if (Out[0] >= '0' && Out[0] <= '9')
    Out.insert(Out.begin(), '_');
  if (Out[0] >= 'a' && Out[0] <= 'z')
    Out[0] = static_cast<char>(Out[0] - 'a' + 'A');
  return Out;
}

int main(int argc, char **argv) {
  InitLLVM X(argc, argv);
  LLVMInitializeCSXTargetInfo();
  LLVMInitializeCSXTarget();

  PassRegistry &Registry = *PassRegistry::getPassRegistry();
  initializeCore(Registry);
  initializeAnalysis(Registry);
  initializeCodeGen(Registry);
  initializeScalarOpts(Registry);
  initializeTransformUtils(Registry);
  initializeTarget(Registry);

  cl::ParseCommandLineOptions(argc, argv,
                              "LLVM to s&box C#/CSX translator\n");
  install_fatal_error_handler(reportAsDiagnostic);

  if (!validateOptions())
    return 1;

  LLVMContext Context;
  SMDiagnostic Err;
  std::unique_ptr<Module> M = parseIRFile(InputFilename, Err, Context);
  if (!M) {
    Err.print(argv[0], errs());
    return 1;
  }

  // Every access is a byte offset into one flat address space and every width
  // is decoded little-endian. A module built for a big-endian or 64-bit-pointer
  // target would silently miscompile, so check rather than trust.
  std::string Error;
  const Target *TheTarget = TargetRegistry::lookupTarget(Triple("csx"), Error);
  if (!TheTarget) {
    errs() << argv[0] << ": " << Error << "\n";
    return 1;
  }
  std::unique_ptr<TargetMachine> Probe(TheTarget->createTargetMachine(
      Triple(M->getTargetTriple()), "", "", TargetOptions(), std::nullopt));
  if (!Probe) {
    errs() << argv[0] << ": could not create the CSX target machine\n";
    return 1;
  }

  if (!M->getDataLayoutStr().empty()) {
    const DataLayout &Layout = M->getDataLayout();
    if (!Layout.isLittleEndian() || Layout.getPointerSizeInBits() != 32 ||
        Layout.getTypeSizeInBits(Type::getInt64Ty(Context)) != 64) {
      errs() << "llvm-csx: error: module data layout is "
             << M->getDataLayoutStr()
             << ", expected a 32-bit little-endian layout; compile for wasm32 "
                "or a 32-bit target\n";
      return 1;
    }
  }

  // Adopt this target's layout unconditionally: the frontend's 32-bit layout
  // agrees on everything the writer depends on (byte order, pointer width,
  // i32/i64/f32/f64 alignment) but not on entries that only describe IR the
  // frontend already produced.
  M->setDataLayout(Probe->createDataLayout());

  CSXOptions &Opts = csxWriterOptions();
  Opts.MemoryBytes = MemoryBytes;
  Opts.HeapBytes = HeapBytes;
  Opts.StackBytes = StackBytes;
  Opts.EmitComponent = !NoComponent;
  Opts.ComponentName = ComponentName;
  Opts.Prefix = TypePrefix;
  if (Opts.ComponentName.empty() || Opts.Prefix.empty()) {
    StringRef Stem = sys::path::stem(InputFilename == "-" ? "generated.ll"
                                                          : StringRef(InputFilename));
    if (Opts.ComponentName.empty())
      Opts.ComponentName = sanitizeIdentifier(Stem) + "Component";
    if (Opts.Prefix.empty())
      Opts.Prefix = "__Csx_" + sanitizeIdentifier(Stem) + "_";
  }

  std::unique_ptr<TargetMachine> TM(TheTarget->createTargetMachine(
      Triple(M->getTargetTriple()), "", "", TargetOptions(), std::nullopt));
  if (!TM) {
    errs() << argv[0] << ": could not create the CSX target machine\n";
    return 1;
  }

  if (OutputFilename.empty()) {
    if (InputFilename == "-")
      OutputFilename = "-";
    else {
      OutputFilename = InputFilename;
      for (StringRef Ext : {".bc", ".ll"})
        if (StringRef(OutputFilename).ends_with(Ext))
          OutputFilename.resize(OutputFilename.size() - Ext.size());
      OutputFilename += ".csx";
    }
  }

  std::error_code EC;
  ToolOutputFile Out(OutputFilename, EC, sys::fs::OF_Text);
  if (EC) {
    errs() << argv[0] << ": " << EC.message() << "\n";
    return 1;
  }

  // Emit into a buffer, then rename the four shared helper types with the
  // module prefix. The script system registers declarations by simple name
  // across every .csx in a project, so two generated scripts must not both
  // declare `__Program`, `__Rt`, `__State` or `__CsxHaltException`.
  SmallString<0> Buf;
  raw_svector_ostream OS(Buf);
  legacy::PassManager PM;
  if (TM->addPassesToEmitFile(PM, OS, nullptr,
                              CodeGenFileType::AssemblyFile)) {
    errs() << argv[0] << ": CSX cannot emit this file type\n";
    return 1;
  }
  PM.run(*M);

  std::string Text = Buf.str().str();
  auto replaceAll = [](std::string &S, StringRef From, const std::string &To) {
    size_t Pos = 0;
    while ((Pos = S.find(From.str(), Pos)) != std::string::npos) {
      S.replace(Pos, From.size(), To);
      Pos += To.size();
    }
  };
  replaceAll(Text, "__CsxHaltException", Opts.Prefix + "HaltException");
  replaceAll(Text, "__Program", Opts.Prefix + "Program");
  replaceAll(Text, "__State", Opts.Prefix + "State");
  replaceAll(Text, "__Rt", Opts.Prefix + "Rt");
  Out.os() << Text;

  Out.keep();
  return 0;
}
