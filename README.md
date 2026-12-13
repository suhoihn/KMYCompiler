# KMY

KMY is a work-in-progress programming language implemented in C++. It has a
shared front end, a stack-based VM backend, and an experimental native x86-64
backend for Windows/MinGW.

## Pipeline

```text
.kmy source
  -> lexer / Pratt parser
  -> scope and type resolution
  -> closure analysis and slot allocation
  -> HIR -> SSA -> MIR
  -> x86-64 assembly -> GCC/MinGW executable
```

The native backend defaults to 64-bit Windows using the MinGW toolchain.
Use `--linux` for Linux x86-64 ELF output with the System V calling convention.
It supports integer arithmetic, functions, closures, mutable captured values,
conditionals, `while`, parser-lowered `for`, `break`, and `continue`. Arrays,
records/classes, and several type-system features are still incomplete in the
native backend.

Enum variants are represented as ordinal integer constants on x86, matching
the VM behavior; enum payloads and pattern matching are not implemented yet.

Bindings are immutable by default. Use `let` for an immutable binding and
`var` when reassignment or `++`/`--` is required:

```kmy
let answer = 42;
var counter = 0;
counter++;

fun accumulate(value: int, var total: int): int {
    total += value;
    return total;
}
```

Rust-style native-width aliases are accepted: `i64` and `u64` currently map to
KMY's existing integer representation, `f64` maps to `double`, and `byte` maps
to the current integer representation. True width-specific and unsigned
arithmetic will require a later backend/layout update.

## Ownership and memory model

The current design uses unique/move ownership for ordinary objects and arrays,
explicit `shared T` for shared objects, and shareable callable values whose
captured environments are intended to use non-atomic RC. Raw/manual allocation
remains available. Ownership checking is partial; automatic destruction and
source-level retain/release insertion are not yet integrated.

See the single [memory-model specification and implementation plan](docs/ownership-implementation-plan.md)
for settled rules, open capture decisions, actual implementation status, and
small next steps. Strong RC cycles can leak; current KMY is not memory-safe or
leak-free.

## Current native x86 limitations

- Pointer types, raw address-of (`&raw x`), dereference (`*`), pointer parameters, and
  pointer return values are supported. C-style scaled pointer arithmetic is
  not: `pointer + 1` and `pointer += 1` do not mean “next element.” Use array
  indexing instead. On x86, `&x` can borrow an uncaptured stack local. `&T`
  permits reads and rejects assignment and increment/decrement through the
  reference. Checking where a borrow can escape and when the borrowed local can
  be written is still pending.
- The native backend supports `++` and `--` on writable integer locations.
- Default parameter values are parsed and represented semantically, but native
  calls do not yet insert omitted arguments. Pass every argument explicitly.
- Varargs (`...items`) are parsed and represented in function signatures, but
  native x86 does not yet implement argument packing or a vararg calling
  convention. Pass an array when a variable-size input is needed.

## Prerequisites

- A C++20-capable `g++`
- MinGW `gcc` for assembling/linking x86 output
- PowerShell 7+ for the automated x86 test runner

## Build and run

The batch files are historical helpers. The reproducible command used by the
test suite is in `tests/run-x86-tests.ps1`.

To run one program after building `kmyc.exe`:

```powershell
.\kmyc.exe .\Examples\SimpleASMTest.kmy -asm -o .\build\simpleasm.exe
.\build\simpleasm.exe
```

`-asm` writes an adjacent `.s` assembly file and invokes GCC unless
`--no-run` is supplied. `-o` selects the executable path.

### Linux x86-64 target

```powershell
# Windows host: link an ELF executable using GCC in your default WSL distribution.
.\kmyc.exe .\Examples\SimpleASMTest.kmy --linux -o .\build\simpleasm-linux

# No Linux toolchain needed for assembly-only output.
.\kmyc.exe .\Examples\SimpleASMTest.kmy --linux --no-run -o .\build\simpleasm-linux
```

`--linux` implies `--asm`; it builds but does not execute the generated binary.
On Linux the linker is native `gcc`. On Windows, linking requires working WSL
with `gcc` in its default distribution; paths are translated with `wslpath`.
The Linux link compiles `runtime.c`, never reuses the Windows `runtime.o`.
Run the resulting executable on Linux/WSL, not directly on Windows.

Both targets use aligned calls and support integer/pointer stack arguments
beyond their argument-register limits, including the hidden closure environment.
This does not add floating-point ABI support or native varargs.
To build KMY itself on Linux/WSL and run the Linux regression suite:

```bash
bash tests/run-linux-tests.sh        # Build compiler and link ELF tests only.
bash tests/run-linux-tests.sh --run  # Also execute tests with time/memory limits.
```

Windows remains the default even when the compiler runs on Linux; linking that
target there requires `x86_64-w64-mingw32-gcc`.

## Source modules

KMY supports compile-time source modules in the native x86 pipeline. The
syntax is `import "path/to/file.kmy" as Alias;`,
followed by references such as `Alias::Type`. Imports will be compile-time
dependencies, not runtime values or C-style text inclusion. They will be
allowed only at the start of a file, before other statements. See
[`grammar.md`](grammar.md) for the rule.

There is no `export` keyword yet: module-level type declarations and functions
are visible to an importing module by default. Native x86 imports currently
support imported types, enum variants, and functions such as
`math::triple(7)`. Imported module variables are deliberately not supported
yet: `let x = 3;` in `math.kmy` cannot currently be read as `math::x`.
Supporting that requires a real module-global storage and initialization model,
which is separate from compiling callable functions. The stack-VM backend does
not yet compile imports. Consequently, an imported function must not capture a
top-level module variable until that storage/initialization model exists.
The planned unified global-slot and module-initialization model is documented
in [`MODULES.md`](MODULES.md).

Import paths will resolve relative to the **file containing the import**,
regardless of where `kmyc` is launched. For example, an import of
`"lib/math.kmy"` in `src/main.kmy` will find `src/lib/math.kmy`. An import
inside that library will resolve relative to `src/lib/` in turn. Use `/` in
source paths for portability.

## Automated native tests

Run the x86 suite from the repository root:

```powershell
pwsh -File .\tests\run-x86-tests.ps1
```

The runner builds the compiler and runtime, then for each test it compiles with
`-asm`, runs the native executable, and compares its standard output with the
matching `.expected` file. Artifacts are placed under `build\x86-tests`.

Current native coverage includes:

- nested `if` / `else if` / `else`
- `while` and parser-lowered `for` loops, including nested branches and `%`
- nested closures, multiple independent closures, and mutation of captured
  locals and upvalues

The existing `Examples/SimpleASMTest.kmy` also exercises `continue`. More
complex `break`/`continue` paths that require loop-carried SSA values still
need work in the SSA renamer and are not yet part of the automated suite.

## Project layout

- `Core/` — AST, tokens, lexer, parser, symbols, and common data structures
- `Semantics/` — symbol scopes, types, resolution, method lowering, closures
- `CodegenIR/`, `SSA/`, `MachineIR/` — native-backend intermediate forms
- `X86Codegen/` — x86-64 assembly emitter
- `BytecodeVM/` — VM runtime and bytecode execution
- `Compiler/` — compiler command-line entry point and VM code generator
- `Runtime C Functions/` — native runtime functions called by generated code
- `Examples/` — exploratory language programs
- `tests/x86/` — native regression programs and expected output

## Status

This is an actively evolving compiler. Treat the test suite as the supported
native-backend contract; a successful compile of an untested language feature
does not yet guarantee correct native code.
