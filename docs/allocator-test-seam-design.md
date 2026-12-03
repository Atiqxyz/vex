# Internal allocator test seam

**Status: implemented on `dev`.** Generated C and LLVM now share one per-execution allocator contract. The generated entry point accepts an allocator record, every generated VEX function receives a hidden runtime-state pointer, and both backends use the same callbacks for array and string runtime allocations. The callable integration harness injects failure at every allocation/reallocation call and checks normal-return cleanup.

## Scope

This remains an internal generated-runtime/test boundary, not a VEX source-level allocator API. It does not decide ownership, borrowing, collection destruction, allocator selection from VEX source, or recoverable out-of-memory errors. A null allocation result still traps immediately; lexical scopes are not unwound on traps.

## Runtime allocator record

The generated C ABI uses the following record:

```c
typedef struct vex_allocator {
    void *context;
    void *(*allocate)(void *context, size_t size, size_t alignment);
    void *(*resize)(void *context, void *pointer, size_t old_size,
                    size_t new_size, size_t alignment);
    void (*deallocate)(void *context, void *pointer, size_t size,
                       size_t alignment);
} vex_allocator;
```

The LLVM backend represents the same four pointer-sized fields in the same order. Sizes and alignments are passed as 64-bit values in LLVM IR on the supported 64-bit targets.

## Per-execution runtime state

Each call to `vex_run_with_allocator(const vex_allocator *)` copies the allocator record into a fresh runtime state. That state also owns the active dynamic-array and string-allocation registry heads. The ordinary native `main` wrapper uses the default host adapter around `malloc`, `realloc`, and `free`; callable output exposes the allocator-taking entry for tests and embedding experiments.

A hidden runtime-state pointer is passed first to every generated VEX function and to allocation-bearing helpers. Source function signatures, semantic types, parser syntax, and typed IR are unchanged. This removes process-global mutable allocation registries and allows multiple invocations to hold independent runtime states.

Dynamic-array headers retain element size and element alignment. Buffer growth calls `resize` with old and new byte counts and the recorded alignment. String allocation nodes retain their total allocation size so cleanup can call `deallocate` with the same size and alignment used at allocation. The C runtime explicitly initializes all array-header fields instead of depending on `calloc`.

## Callback contract

- Allocation requests have non-zero size and non-zero required alignment. `allocate` returns an aligned block or null.
- `resize` receives the original pointer, old size, new size, and required alignment. On failure it must preserve the old allocation, matching `realloc`-style failure behavior. A null input behaves like allocation.
- `deallocate` receives the same allocator context, pointer, size, and alignment associated with that allocation. Null pointers are accepted and ignored by the generated runtime.
- Existing arithmetic/overflow checks run before callbacks. Runtime metadata is updated only after a successful allocation/reallocation.
- A null result traps immediately in both backends. No recovery or lexical cleanup is promised.
- The default C adapter rejects alignments greater than `_Alignof(vex_default_alignment)`, where the generated union combines the fundamental long-double, pointer, and 64-bit integer alignment requirements. This avoids relying on the optional library typedef `max_align_t`, which is not consistently exposed by MSVC's C compiler. Over-aligned user types require a future allocator design.

## Deterministic integration coverage

The same C harness ABI is linked with generated C and generated LLVM output. Its callback context is stack-owned and records callback count, one failure index, and live-block count. It tests a successful invocation twice in one process, confirms all tracked blocks are released after each return, obtains the allocation-call count, then runs separate processes that fail each callback index in turn.

The shared VEX fixture exercises:
1. Dynamic-array header allocation.
2. Explicit initial reserve.
3. `push`-triggered growth reallocation.
4. Byte-array allocation and `byte_slice` header/buffer creation.
5. `read_file` buffer growth.
6. String concatenation.
7. Non-empty `join(string[])` allocation.

The C and LLVM integration scripts each require that every reported allocation/reallocation index is reached and fails the process rather than returning through the fixture. A normal run must produce the same output in both backends and leave zero live blocks. These checks verify the callback boundary and cleanup accounting; they do not establish recoverable OOM, reference counting, scope-exit destruction, or a stable public embedding ABI.

## Allocation inventory and non-goals

| Runtime operation | Allocator callback |
|---|---|
| Dynamic-array header | `allocate` |
| Dynamic-array element buffer reserve/growth | `resize` |
| `byte_slice` | Delegates to array header allocation and buffer reserve |
| `read_file` | Delegates buffer growth to array reserve |
| String concatenation | `allocate` |
| `join(string[])` | `allocate` |
| Normal-return cleanup | `deallocate` |

File handles remain managed by the host file API, not this allocator. Fixed arrays and fixed nested aggregates remain inline/stack values. Allocations remain live until normal entry return; popping, overwriting, leaving a block, or losing the last source alias does not release them.

This implementation is narrower than a public VEX allocator feature. A future design still needs to address allocator selection in source, ownership and borrowing, explicit deallocation, lifetime/resource cleanup, and over-aligned types. Do not infer those features from this test seam.
