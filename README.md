# VEX

**An experimental systems programming language**

VEX is an independent language and compiler project exploring a statically typed systems language with readable syntax, local type inference, and native executable generation. The compiler is implemented in C++20; the language and compiler remain under active development.

VEX is experimental. Its current implementation is a deliberately limited subset, and language semantics may evolve.

## Current implementation

The compiler currently includes:

- Source management with immutable source buffers, byte-based spans, and structured diagnostics.
- Lexing, recursive-descent parsing, an abstract syntax tree, and semantic checking for the supported language subset.
- A typed, backend-independent SSA intermediate representation, control-flow lowering, and an IR verifier.
- C11 source generation and a textual LLVM IR backend.
- Native build and run commands using the LLVM path. Release archives include a pinned Zig toolchain that supplies the bundled Clang/LLVM driver.
- A command-line interface for token and AST inspection, semantic checking, IR inspection, source emission, building, and execution.
- A first-party Visual Studio Code extension with syntax highlighting, snippets, checking, C preview, building, and running.
- Unit and integration tests, with CI coverage for Windows and macOS/Linux targets.

The supported language subset includes functions, local bindings, primitive values (`int`, `float`, `bool`, `string`, and `void` returns), arithmetic and logical expressions, conditionals, counted repetition, output through `say`, and a small set of mathematical built-ins.

## Current limitations

VEX is not yet a complete systems-language implementation. Collections and iterable types, structures, source-level modules, generics, a complete runtime and standard library, and a fully specified ownership and borrowing model are not part of the current supported subset. The parser may recognize syntax that semantic analysis does not yet accept; the language specification identifies those boundaries.

## Example

```vex
make main() {
    let message = "Hello, VEX!"
    say(message)
}
```

## Install a release

Prebuilt archives and per-user installation scripts are available from the [GitHub Releases page](https://github.com/Atiqxyz/vex/releases).

- Windows: download and run `install.ps1` in PowerShell.
- Linux and macOS: download and run `install.sh` from a terminal.

The scripts verify release archives, install the bundled toolchain, configure the user PATH, and install the VS Code extension when the `code` command is available. See the [installation guide](docs/installation.md) for complete instructions and manual installation steps.

Native MSI/EXE, macOS PKG, and Linux DEB/RPM packages are not currently published.

## Build from source

Requirements: CMake 3.20+ and a C++20 compiler (GCC, Clang, or MSVC). A C11 compiler is optional and is needed only for the C backend build/run commands.

```sh
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build --config Release --output-on-failure
```

## Command-line usage

On Windows, use the corresponding `build\Release\vex.exe` path for a multi-configuration CMake generator. On Linux and macOS, the executable is `build/vex`.

```sh
./build/vex --help
./build/vex --version
./build/vex check examples/hello.vex
./build/vex ir examples/hello.vex
./build/vex emit-c examples/hello.vex
./build/vex emit-llvm examples/hello.vex
./build/vex build examples/hello.vex
./build/vex run examples/hello.vex
./build/vex build-c examples/hello.vex
./build/vex run-c examples/hello.vex
```

- `check` performs semantic validation for the supported language subset.
- `ir` lowers a valid program into typed SSA IR, verifies it, and prints it.
- `emit-c` and `emit-llvm` emit C11 source and textual LLVM IR.
- `build` and `run` use the LLVM backend and the packaged Clang/LLVM toolchain in release distributions.
- `build-c` and `run-c` use the optional C11 backend.

## Project documentation

- [Language specification](SPEC.md)
- [Compiler architecture](docs/architecture.md)
- [Installation guide](docs/installation.md)
- [Standard-library reference](docs/standard-library.md)
- [Visual Studio Code extension](editors/vscode/README.md)

## License

VEX is distributed under the MIT License. See [LICENSE](LICENSE). Release packages also retain the upstream Zig toolchain files and license notices.
