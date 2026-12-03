# Runtime allocation and cleanup audit

**Status: updated for the per-execution allocator context on `dev`.** This documents the compiler-generated allocation paths and their current lifetime policy. It does not establish a general VEX ownership or public allocator model.

## Allocation classes

| Allocation | C backend | LLVM backend | Lifetime tracking |
|---|---|---|---|
| Dynamic-array header | Runtime `allocate` callback, explicitly initialized | Runtime `allocate` callback, fields initialized explicitly | Linked into this invocation's array registry |
| Dynamic-array element buffer | Runtime `resize` callback after checked byte-count calculation | Runtime `resize` callback after checked multiplication | Owned by its registered header; successful resize updates the header |
| Concatenated/joined string | Runtime `allocate` callback for a tracking node plus payload | Same callback and layout | Linked into this invocation's string registry |
| Fixed array / fixed nested aggregate | Inline value aggregate | Inline LLVM aggregate / guarded stack slot | No heap registry entry |

The C and LLVM backends use the same allocator record layout and callback order: opaque context, allocate, resize, deallocate. Every generated VEX function receives a hidden runtime-state pointer. That state copies the allocator record and owns the array and string registry heads. `vex_run_with_allocator` creates a fresh state for each invocation; the default native `main` adapter supplies host `malloc`, `realloc`, and `free` callbacks.

Dynamic-array headers store element size and alignment. Reserve and push growth preserve that alignment and pass old/new buffer sizes to `resize`. String allocation nodes store the total size required by matching deallocation. The C backend explicitly initializes array headers and no longer relies on zero-initialized allocation.

## Normal completion and traps

- The generated entry wrapper releases every registered dynamic-array header and its current element buffer exactly once through `deallocate`.
- It then releases every tracked concatenation/join string block through the same allocator instance.
- C and LLVM perform the same cleanup before returning a valid process status.
- Nested dynamic arrays do not require recursive destruction: each header is independently registered. Releasing an outer buffer does not dereference its elements; each inner header is later released from the same registry. This also handles shared aliases and recursive dynamic-array fields without double-free traversal.
- Cleanup is per invocation, not process-global. The callable runtime tests invoke one generated program repeatedly in a single process and verify that each invocation returns the test allocator's live-block count to zero.
- A runtime trap does not run VEX cleanup or unwind lexical scopes. The C runtime exits the process; the LLVM runtime emits a trap. The operating system reclaims process memory. This is still not recoverable OOM or scope-exit destruction.

## Deliberate retention policy

Array headers and string blocks live until the generated entry returns. Popping an inner array, overwriting an element, leaving a block, or losing the last source-level alias does not release the allocation. This remains deliberate: dynamic arrays are shared header references, but VEX has no reference counting, borrowing checker, ownership transfer, explicit deallocation, or destructor semantics. The policy avoids freeing storage still reachable through an alias, at the cost of retaining unreachable allocations in long-running programs.

Do not add recursive frees or scope-exit cleanup as a nested-array patch. Any earlier release requires a language-level lifetime model that accounts for copied structures, nested fixed arrays, dynamic aliases, recursive data, function arguments/returns, and control-flow exits.

## Deterministic failure testing

Both backend integration suites link the same C callback harness with generated code. The harness owns a stack-local allocator context with a callback-call counter, a selectable fail index, and live-block accounting. It checks successful execution twice in one process, zero live blocks after each normal return, and a separate process for each allocation/reallocation failure index.

The VEX fixture exercises array header allocation, explicit reserve, push growth, byte-slice header and buffer creation, file-read buffer growth, string concatenation, and non-empty string joining. The integration scripts first discover the callback count, then inject failure at every index and reject any run that unexpectedly returns through the harness. A null allocation result retains the existing immediate-trap behavior; these tests do not require or imply recoverable failure.

Callback sizes and alignments are passed on both allocate/resize/deallocate paths. The resize callback follows `realloc`-style failure preservation; the allocator that created a block remains responsible for resizing and releasing it. The default host adapter checks against a generated union combining long-double, pointer, and 64-bit integer alignment requirements; over-aligned user types remain future work.

## Remaining memory-model work

- user-visible allocator interface and allocator selection;
- ownership, borrowing, and explicit deallocation;
- scope/resource cleanup and deterministic destruction;
- a general stack/heap policy beyond current fixed aggregate storage;
- recoverable allocation failure and error propagation;
- over-aligned user types and allocator-specific alignment support;
- sanitizer-enabled CI and stress tests for long-running allocation retention.

This allocator context and failure seam are internal runtime infrastructure, not evidence that those broader memory-management capabilities are implemented.
