# Runtime allocation and cleanup audit

**Status:** The current compiler-managed allocation paths have been reviewed across the C and LLVM backends. This documents the existing runtime policy; it does not establish a general VEX ownership or allocator model.

## Allocation classes

| Allocation | C backend | LLVM backend | Lifetime tracking |
|---|---|---|---|
| Dynamic-array header | Zero-initialized `calloc(1, sizeof(vex_array))` with a null check | Allocation size is derived from the target layout of `%vex.array`, with a null check and explicit field initialization | Header is linked into the array registry only after successful allocation |
| Dynamic-array element buffer | `realloc` with checked element-size multiplication and a null check | `realloc` with checked unsigned multiplication and a null check | Owned by its registered header; successful reallocation updates the header |
| Concatenated/joined string | One allocation for tracking node plus byte payload | One allocation for tracking node plus byte payload | Separate string registry |
| Fixed array / fixed nested aggregate | Inline value aggregate | Inline LLVM aggregate / guarded stack slot | No heap registry entry |

A failed `realloc` leaves the old buffer pointer valid under the C allocation contract. Both generated runtimes terminate immediately on failure, so they do not continue with a partially updated header. Capacity and length are changed only after successful allocation and copying.

## Self-aliasing append and reallocation

A dynamic-array append may grow the backing buffer with `realloc`. The element argument must therefore be a value snapshot before the runtime helper can move that buffer. This makes `push(values, values[0])` valid even when the array is full and the append forces growth.

The C backend emits a typed temporary for every `ArrayPush` element. The LLVM backend passes the operand's SSA value slot; an `ArrayGet` has already loaded the element into that slot before the append helper runs. Neither backend passes a pointer into the old element buffer as the append source. Copying an element preserves its normal VEX semantics: fixed aggregates copy inline, while dynamic-array and string descriptors keep their shared references.

The dedicated `dynamic_array_self_append.vex` integration fixture fills each outer array to its initial capacity before self-appending a scalar, a dynamic row, a fixed row, and a structure containing a dynamic-array field. It then checks the expected copy/alias behavior after growth in both C and LLVM.

## Normal completion and traps

- The generated entry wrapper releases every registered dynamic-array header and its current element buffer exactly once.
- It then releases every tracked concatenation/join string block.
- C and LLVM perform the same cleanup before returning a valid process status and before trapping on an integer `main` result outside 0 through 255.
- Nested dynamic arrays do not require recursive destruction: each header is independently registered. Releasing an outer buffer does not dereference its elements; each inner header is later released from the same registry. This also handles shared aliases and recursive dynamic-array fields without double-free traversal.
- The native structure fixture now constructs both a self-referential `Node` graph and a two-node cycle. It reserves a cyclic node's child array, mutates through a copied alias, and pops one edge before normal entry return. C and LLVM both complete registry cleanup without recursively traversing the object graph. This verifies cleanup against cyclic topology; it does not measure retained memory in a long-running process.
- A runtime trap does not run VEX cleanup or unwind lexical scopes. The C runtime exits the process; the LLVM runtime emits a trap. The operating system reclaims process memory. Runtime trap wording and process-level termination details are not specified as a portable user-facing error API.

## Deliberate retention policy

Array headers and string blocks live until the generated entry returns. Popping an inner array, overwriting an element, leaving a block, or losing the last source-level alias does not release the allocation. This is currently deliberate: dynamic arrays are shared header references, but VEX has no reference counting, borrowing checker, ownership transfer, or destructor semantics. The policy avoids freeing storage still reachable through an alias, at the cost of retaining unreachable allocations in long-running programs.

Do not add recursive frees or scope-exit cleanup as a nested-array patch. Any earlier release requires a language-level lifetime model that accounts for copied structures, nested fixed arrays, dynamic aliases, recursive data, function arguments/returns, and control-flow exits.

## Failure coverage and limits

The runtime checks:
- header, buffer-growth, reservation, concatenation, and join allocation results;
- element-count multiplication and string-length / allocation-size addition overflow;
- negative reservation, capacity and length bounds, array index bounds, and empty pop.

Existing native integration tests exercise overflow, negative reservation, empty pop, bounds failures, nested aliasing, reserve/growth, and both backends. Backend tests also inspect the generated allocation-failure branches and cleanup operations.

**A deterministic out-of-memory integration test is not yet present.** The generated runtimes call the host allocator directly and have no injectable boundary. An environment-variable switch or mutable production test counter would add ambient, process-wide behavior. The selected design is a per-execution runtime context with allocator callbacks and an explicit context pointer; the full proposal and test plan are in [allocator test seam design](allocator-test-seam-design.md). Until that boundary is implemented, allocation-failure branches are verified structurally, not by forcing the host allocator to fail.

## Proposed backend-neutral allocator test seam

The source audit found a small, complete set of runtime heap operations: array-header allocation, array-buffer growth/reservation, tracked string-block allocation, and matching cleanup. `byte_slice` delegates to array creation/reservation; `read_file` delegates buffer growth to reservation. File handles use the host file API and are not VEX allocator objects. Fixed arrays and fixed nested aggregates remain inline/stack values.

The smallest sound seam is a **per-execution runtime context**, not a process-global allocator hook:

- Define one generated-runtime allocator record containing an opaque context pointer and `allocate`, `resize`, and `deallocate` callbacks. Each callback receives the requested size and required alignment; `resize` also receives the old size and new size, and `deallocate` receives the matching size/alignment.
- Define runtime state containing a copy of that allocator record plus the dynamic-array-header and string-allocation registry heads. Move the current mutable registry heads into this state rather than adding another global.
- Store each dynamic array's element alignment alongside its element size, so later growth uses the same required alignment. Store the total allocation size in each string-allocation node so cleanup can call the matching deallocator.
- Pass a hidden runtime-state pointer as the first argument to every generated VEX function and to allocation-bearing runtime helpers. This allows allocation from any call depth without thread-local or process-global state. It is a backend ABI detail; VEX source syntax, semantic types, and typed IR need not gain a user-visible allocator value.
- Expose an internal generated entry such as `vex_run_with_allocator`, while the ordinary native `main` adapter constructs the default host allocator and calls it. The internal entry is for the cross-backend test harness, not a stable public embedding API.
- Keep the C and LLVM record field order and callback signatures identical. C uses `size_t` for sizes; LLVM uses the target's `i64` size representation on the supported 64-bit targets.

The callback contract must be explicit: `allocate(context, size, alignment)` returns null on failure; `resize(context, pointer, old_size, new_size, alignment)` follows `realloc`-style failure preservation and keeps the allocation's alignment; `deallocate(context, pointer, size, alignment)` releases through the same allocator instance. Runtime callers request non-zero sizes and valid target-derived alignments. All existing overflow and bounds checks remain before the callback. No capacity, length, header pointer, or registry link is updated until allocation succeeds. A null result keeps the current behavior: immediate runtime trap, with no lexical cleanup or recovery.

The C backend must explicitly initialize every array-header field after allocation so it no longer depends on `calloc` while LLVM uses `malloc` plus field stores. The default host adapter may use `malloc`/`realloc`/`free` only for alignments supported by `max_align_t`; the backend should assert that all currently supported runtime allocation alignments fit that bound. Over-aligned user types remain a separate future design.

A shared C harness can provide callbacks whose failure counter and live-allocation bookkeeping live in a stack-owned context object. The same callback ABI can be used with generated C and generated LLVM code. Run separate processes for deterministic failures at: array-header creation; initial buffer allocation; `push` growth; explicit `reserve`; `byte_slice` header/buffer allocation; `read_file` buffer growth; string concatenation; and `join`. Also run a success case and assert that normal entry cleanup returns the harness's live-allocation count to zero. Each injected failure should terminate non-zero in both backends; the current runtime does not promise recoverable OOM.

This is intentionally narrower than a VEX allocator feature. It does not select allocators in VEX source, change collection ownership, free allocations at `pop` or scope exit, or settle a future allocator identity/type model. The explicit-context shape is informed by systems-language allocator patterns, but VEX should not copy another language's public allocator API.

## Remaining memory-model work

- user-visible allocator interface and allocator selection;
- scope/resource cleanup and deterministic destruction;
- ownership, borrowing, and explicit deallocation;
- a general stack/heap policy beyond nested fixed aggregate budgets;
- internal per-execution allocator context and deterministic allocation-failure tests (design recorded; implementation pending);
- sanitizer-enabled CI and stress tests for long-running allocation retention.

This audit does not mark those broader items complete.
