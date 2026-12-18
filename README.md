# CSX backend

`llvm-csx` translates an LLVM module into one C# source file (`.csx`) for
s&box's Breen scripting runtime. It is an out-of-tree LLVM project, discovered
by `llvm/projects/CMakeLists.txt` the same way as `llvm-cbe` and `llvm-msil`.

## Layout

```
llvm/projects/llvm-csx/
  lib/Target/CSX/       target machine, IR normalization, C# writer
  tools/llvm-csx/       the driver
  tools/Csx.Harness/    Roslyn compile/run harness used by the lit suite
  test/                 lit suite
```

## Building

The build is dual-mode: in-tree with an LLVM source build, or standalone
against an installed LLVM. The build type must match LLVM's, or linking fails
with `LNK2038`; it is read from LLVM's config rather than defaulted.

```
cmake -S . -B build -G Ninja \
      -DLLVM_INCLUDE_TESTS=ON \
      -DLLVM_DIR=<llvm-build>/lib/cmake/llvm
cmake --build build -j 8
```

On Windows, run this from a Visual Studio developer prompt (or any shell with
`vcvars64.bat` loaded): CMake finds MSVC through that environment.

## Tests

```
dotnet build tools/Csx.Harness -c Debug
lit build/test
```

The harness needs the .NET 9 SDK (`global.json` pins 9.0.102 with
`latestFeature` roll-forward) and references the SDK's Roslyn assemblies, so
no NuGet restore is needed. `lit` comes from `pip install lit`. `FileCheck`
and `not` are LLVM utilities that release archives do not ship; build them
from the tagged sources, or point `LLVM_TOOLS_DIR` at a directory containing
them.

## Usage

```
llvm-csx prog.ll -o prog.csx
```

| Option | Default | Meaning |
|---|---|---|
| `-o <path>` | input stem + `.csx` | output file, `-` for stdout |
| `-csx-memory-bytes=N` | `1 << 20` | end of the globals image |
| `-csx-heap-bytes=N` | `0` | malloc arena between globals and stack |
| `-csx-stack-bytes=N` | `1 << 16` | alloca stack region |
| `-csx-component-name=<name>` | `<stem>Component` | generated `Component` class |
| `-csx-no-component` | off | omit the `Component` wrapper |
| `-csx-prefix=<name>` | `__Csx_<stem>_` | prefix on the shared helper types |

The output declares a module-unique set of helper types (`<prefix>Program`,
`<prefix>Rt`, `<prefix>State`, `<prefix>HaltException`) and, unless
`-csx-no-component`, one `Component` subclass. Two entry-point conventions are
recognized:

* `main` maps to `OnStart`.
* `csx_event_<name>` maps to the matching lifecycle override (`awake`,
  `enabled`, `start`, `update`, `fixedupdate`, `disabled`, `destroy`).

A global named `csx_export_<name>` becomes a `[Property]` on the component;
its value is copied into script memory before each event and back out after.

## Limitations

* The input must be little-endian with 32-bit pointers (the wasm32 layout).
  Other layouts are rejected with a diagnostic.
* A pointer is a byte offset into one flat `byte[]`; the backend never emits
  `unsafe` code. Values that provably do not escape are promoted to ordinary
  C# locals and arrays, but an arbitrary pointer stays in the flat memory.
* IR exception handling, inline asm, variadic functions, `blockaddress`,
  `indirectbr`, aggregate SSA values, and `half`/`fp128`/`x86_fp80` are
  rejected by name. Vectors are scalarized; aggregates are supported in
  memory only.
* `i128` is rejected: the Breen compiler reports `Int128` as an unavailable
  type even though the engine's access rules list it.
* Only a small extern surface is mapped: `memcpy`/`memmove`/`memset`/
  `memcmp`, `malloc`/`calloc`/`realloc`/`free`, C math functions, `abort` and
  `puts`. The `printf` family and unknown declarations are rejected.
* Atomics are lowered to ordinary loads and stores; the memory model assumes
  a single thread.
* The s&box script access rules apply to the output: only allowlisted .NET
  APIs are emitted. `[Sync]`/RPC attributes require a regular C# component
  base class, so the generated component derives from `Component` only.
* Mutable static fields are illegal in Breen script classes, so all program
  state lives on one instance held by a `static readonly` field.
* RyuJIT does not auto-vectorize the generated loops, and the sandbox does not
  expose hardware SIMD intrinsics. `memcmp` is word-at-a-time; other memory
  accesses are bounds-checked scalar operations.
