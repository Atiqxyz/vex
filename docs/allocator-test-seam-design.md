# Internal allocator test seam design

**Status:** the internal callable-output prerequisite is implemented and tested in both backends. The per-execution allocator context and deterministic allocation-failure seam remain design-only; no allocator callbacks or runtime-context ABI have been added.

## Goal and non-goals

Provide deterministic native tests for allocation failure in both generated backends without environment-variable behavior, a mutable test counter in production output, or separate allocator semantics in C and LLVM.

This is not a VEX source-level allocator API. It does not decide ownership, borrowing, collection destruction, allocator selection, or recoverable out-of-memory errors. Current allocation failure remains a process trap.

## Current allocation inventory

| Runtime operation | Current C path | Current LLVM path |
|---|---|---|
| Dynamic-array header | `calloc` in `vex_array_new` | `malloc` in `vex_array_new`, followed by explicit field stores |
| Dynamic-array element buffer | `realloc` in reserve and push growth | `realloc` in reserve and push growth |
| `byte_slice` | Creates a header and reserves a byte buffer through array helpers | Same helper path |
| `read_file` | Grows the destination through array reserve | Same helper path |
| String concatenation | `malloc` for one tracking node plus payload | `malloc` for one tracking node plus payload |
| `join(string[])` | `malloc` for one tracking node plus payload | `malloc` for one tracking node plus payload |
| Cleanup | `free` for array buffers, headers, and string nodes | `free` for array buffers, headers, and string nodes |
| Fixed arrays / fixed nested aggregates | Inline C values / stack objects | Inline LLVM aggregates / guarded stack slots |

File handles use the host file API and are closed by the file operations; they are not VEX allocator objects. No other runtime heap-allocation class was found in the audited C and LLVM backend sources.

## Selected boundary: per-execution runtime context

Use one internal allocator record with an opaque context pointer and callbacks that preserve the size/alignment contract already recorded in `low-level-foundations.md`:

~~~c
typedef struct vex_allocator {
    void *context;
    void *(*allocate)(void *context, size_t size, size_t alignment);
    void *(*resize)(void *context, void *pointer, size_t old_size,
                    size_t new_size, size_t alignment);
    void (*deallocate)(void *context, void *pointer, size_t size,
                       size_t alignment);
} vex_allocator;
~~~

The generated runtime state contains a copy of that allocator record plus the current dynamic-array-header and string-allocation registry heads. The existing mutable registry heads should move into this per-execution state; adding a callback table while retaining process-global registries would leave the test seam needlessly global and would prevent independent runtime instances.

Each dynamic-array header must retain its element size and required element alignment so later growth uses the same allocation contract. Each string-allocation node must retain its total allocation size for matching deallocation. The C backend must explicitly initialize every array-header field after allocation so it no longer depends on `calloc` while LLVM initializes fields individually.

Every generated VEX function receives a hidden runtime-state pointer as its first backend parameter. Allocation-bearing helpers receive the same pointer. This is a generated-code ABI detail: the VEX parser, semantic type system, source function signatures, and typed IR do not gain an allocator value. The C and LLVM emitters must use the same field order and callback calling convention.

An internal entry such as `vex_run_with_allocator(vex_allocator *)` initializes one runtime state, calls the VEX entry function, and performs the existing normal-return cleanup. The ordinary native `main` adapter constructs the default callbacks around host `malloc`, `realloc`, and `free`, then calls that entry. The entry is a test/embedding seam for generated code, not a stable public ABI or a user-visible language feature.

## Callback contract

- `allocate(context, size, alignment)` returns a suitably aligned block or null. Runtime callers request non-zero sizes and target-derived alignments.
- `resize(context, pointer, old_size, new_size, alignment)` preserves the original allocation and alignment on failure; a null input behaves like allocation. Runtime callers request non-zero new sizes.
- `deallocate(context, pointer, size, alignment)` releases through the same allocator instance using the size/alignment associated with the allocation; null is accepted.
- Existing checked multiplication and addition must run before callbacks. No capacity, length, header pointer, or registry link is updated until allocation succeeds.
- A null allocation result keeps the current immediate-trap behavior. The runtime does not attempt lexical cleanup or recover from OOM.
- The default host adapter may use `malloc`/`realloc`/`free` only while requested alignments fit `max_align_t`; generated backends should assert that all currently supported runtime allocation alignments fit that bound. Over-aligned user types require a later allocator design.

## Deterministic test harness

Use one C harness ABI for both generated backends. The harness owns a stack-local state object containing a failure index, allocation-call count, and live-block bookkeeping. Its callbacks consult the context pointer; no production global or environment variable is involved.

Run separate processes with failure injected at each allocation point:

1. Dynamic-array header creation.
2. Initial element-buffer allocation.
3. `push` growth reallocation.
4. Explicit `reserve` reallocation.
5. `byte_slice` header and buffer allocations.
6. `read_file` destination-buffer growth.
7. String concatenation.
8. Non-empty `join(string[])`.

Each injected failure should produce a non-zero process result in both C and LLVM. A successful control run should complete normal registry cleanup and leave the harness's live-block count at zero. Reallocation tests must use a callback that preserves the old block when it returns null, matching the host `realloc` contract.

The same VEX fixture and callback ABI should drive both backends. Backend-specific code is limited to how the hidden runtime context is represented and passed; allocation ordering, failure semantics, and cleanup accounting must match.

## Alternatives rejected

- Environment variables: make program behavior depend on ambient process state and can leak into ordinary builds.
- A mutable fail-after counter in generated production code: adds hidden global state and complicates reentrancy.
- Linker wrapping or weak-symbol overrides: platform support and symbol semantics differ across the preserved Windows/macOS/Linux matrix.
- Separate C-only and LLVM-only test hooks: would not establish one backend-neutral contract.
- A user-visible allocator API now: premature before ownership, lifetime, and allocator identity semantics are designed.

An explicit context pointer is a familiar systems-programming pattern, but VEX should keep this internal boundary smaller than any reference language's public allocator model.

## Implementation boundary

The next implementation patch should update both emitters together, thread the runtime context through generated function signatures/calls and allocation-bearing helpers, move mutable allocation registries into the runtime state, preserve size/alignment through array growth and string cleanup, add the shared harness and C/LLVM failure cases, and then update the runtime audit. It should not change VEX source syntax, the program-lifetime allocation policy, trap semantics, or the four-platform CI matrix.


## Implemented prerequisite: callable backend output

The shared backend API now accepts an internal `BackendOptions` value with two output modes:

- `StandaloneExecutable` (default) retains the existing `main` wrapper.
- `Callable` emits an externally linkable `vex_run()` wrapper and omits the process `main`.

The CLI exposes this only on the code-emission commands as `emit-c --callable` and `emit-llvm --callable`. It is an internal integration/embedding seam, not VEX source syntax and not a stable public ABI.

Both backend integration suites compile the generated output together with the same C harness. The harness calls `vex_run()` twice in one process and checks the same output on each invocation. This verifies that the existing normal-return cleanup resets both registries sufficiently for repeated calls. It does **not** establish per-execution allocator isolation: the current registries are still process-global, and no allocation-failure callback can be injected yet.

The next runtime-context patch should preserve the callable mode and replace the temporary zero-argument `vex_run()` ABI with the designed `vex_run_with_allocator(vex_allocator *)` entry, while threading one runtime-state pointer through all generated functions and helpers.
