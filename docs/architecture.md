# VEX compiler architecture

The VEX compiler translates supported source programs through a frontend, a typed intermediate representation, and one of two code-generation backends. The frontend is implemented in C++20 and is independent of the selected backend.

## Compilation pipeline

```text
Source files
    |
    v
Source management and diagnostics
    |
    v
Lexer
    |
    v
Parser and AST
    |
    v
Semantic analysis
    |
    v
Typed SSA IR lowering
    |
    v
IR verification
    |
    +---------------------> C11 source backend
    |
    +---------------------> LLVM IR backend
                                  |
                                  v
                            Native executable
```

## Frontend

### Source management and diagnostics

`SourceFile` owns an immutable source buffer and its path. `SourceSpan` stores a half-open byte range into that buffer. Line starts are indexed so token and diagnostic locations can be recovered without copying token spelling.

Diagnostics carry a severity, stable code, message, and source span. The command-line renderer displays the relevant source line and a caret. Lexer, parser, and semantic diagnostics share the same representation.

### Lexing and parsing

The lexer converts source characters into token kinds and source spans. Newline tokens are preserved because newlines separate VEX statements, including newlines inside block comments.

The parser uses recursive descent for declarations and statements, and precedence climbing for expressions. AST nodes retain source spans rather than copying every identifier or literal spelling.

The AST represents functions, bindings, returns, blocks, conditionals, loops, expression statements, literals, names, unary and binary operations, assignments, calls, grouping, and explicit multiline expressions.

### Semantic analysis

Semantic analysis runs as a separate pass over the AST. It registers top-level function signatures before checking function bodies, which allows forward function calls, and resolves names in lexical scopes.

The current primitive type model covers `int`, `float`, `bool`, `string`, and `void` returns. Local bindings can infer their type from an initializer. The checker validates supported annotations, assignments, operators, conditions, repeat counts, function arguments and returns, duplicate declarations, and undefined names. Numeric widening from `int` to `float` is supported; narrowing is rejected. Nested blocks have lexical scopes, and `const` bindings cannot be reassigned.

The compiler recognizes `say(value)` and the mathematical built-ins `sqrt`, `sin`, `cos`, `pow`, and `abs`. Collection and iterable types are not part of the current semantic model; consequently, parsed `for-in` loops are not accepted for compilation.

## Typed intermediate representation

Semantic analysis produces a `SemanticModel` containing expression types, resolved bindings, direct-call names, and function signatures. The lowering pass consumes this information rather than repeating name resolution or type inference.

The intermediate representation is backend-independent and uses static single assignment (SSA) values. Functions contain basic blocks with explicit terminators. Block parameters receive values from incoming control-flow edges and represent control-flow merge points. Source spans are retained for diagnostics.

The lowerer handles the supported primitive expressions, function calls, assignments, conditionals, short-circuit logical expressions, and counted `repeat` loops. The independent verifier checks instruction and call types, SSA definitions and uses, branch targets and block arguments, terminators, reachability, and dominance.

## Code-generation backends

### C11 backend

The C backend consumes verified IR and emits portable C11 source. VEX primitive values map to fixed-width C types where available; strings use a pointer-plus-length representation, preserving embedded NUL bytes. Generated function symbols use a private namespace, prototypes precede definitions, and control-flow edges use temporaries for parallel copies.

Integer arithmetic uses checked helper functions so overflow and invalid integer division or remainder produce a runtime failure rather than relying on C signed-overflow behavior.

`vex emit-c` writes generated C11 source to standard output. `vex build-c` and `vex run-c` use the optional C11 compiler fallback.

### LLVM backend

The LLVM backend translates verified IR into textual LLVM IR. It maps VEX primitive values to LLVM types, represents strings as pointer-plus-length values, and uses explicit edge blocks for control-flow transfers. Checked integer operations use LLVM overflow intrinsics and trap paths.

`vex emit-llvm` prints the generated LLVM IR. The default `vex build` and `vex run` commands use the LLVM path. Release archives include a pinned Zig toolchain whose bundled Clang/LLVM driver compiles the generated IR into a native executable. The toolchain can also be overridden through the documented environment variables in the installation guide.

## Current scope

The compiler supports a small, explicitly defined language subset. Collections, structures, source-level modules, generic types, a complete runtime and standard library, and a finalized ownership and borrowing model are outside the current implementation. The [language specification](../SPEC.md) describes the supported syntax and semantic boundaries.
