# How the HIR borrow checker works

The checker runs before SSA. Its origin maps let it follow a reference through local variables. That information serves two checks. Returning a value with a local origin can leave a dangling reference. Using a borrow later can make a write to its referent illegal now.

## Follow one borrow through the maps

Suppose `x` lives in stack slot 0 and `r` lives in slot 1. Here's a simplified HIR trace for `let r = &x` followed by a read of `r`.

```text
v2 = BORROW x@0       localOrigins[2] = {2}   references[0] = {2}
STORE_LOCAL 1, v2     slotOrigins[1]  = {2}
v3 = LOAD_LOCAL 1     localOrigins[3] = {2}

borrow #2 ──stored in──> slot 1 ──loaded as──> v3
    │
    └──points to──> x in slot 0
```

| Map | Question it answers |
| --- | --- |
| `slotOrigins[1]` | Which borrow IDs might be stored in the slot for `r`? |
| `localOrigins[3]` | Which borrow IDs might the HIR value `v3` carry? |
| `references[0]` | Which borrow instructions take a reference to `x`? |

`RETURN v3` triggers the escape check because `localOrigins[3]` contains a borrow of this function's local. `LOAD_INDIRECT v3` or `CALL [read, v3]` instead marks borrow #2 as needed at that instruction. When the backward scan reaches an earlier write to slot 0, `references[0]` tells it to check borrow #2. A missing entry in `localOrigins` means the pass has no tracked local origin for that value.

## Forward queue

Start at the function entry. When visiting a block, copy its incoming slot map and its `mayCreatedIn` set. The latter holds borrow IDs whose creation could already have happened on a path into this block, including borrows whose last use has passed.

1. Scan instructions in order. `BORROW` creates an origin and adds its ID to the creation set. `STORE_LOCAL` replaces the slot's candidate set or clears it. `LOAD_LOCAL` copies the slot's candidates into the result value's origins.
2. Merge the outgoing slot map and creation set into each successor. If one arm assigns `r = &x` and the other assigns `r = &y`, the slot for `r` can carry either ID at the join.
3. Queue a successor when it is first discovered or either of its incoming facts grows. This lets facts propagate through loops. Once the queue settles, check the reachable return operands for local origins.

## Backward queue

Start with every reachable block. Union its successors' `liveIn` sets to get the borrows needed after the block. Scan backward, adding origin IDs at dereferences and calls and removing an ID when crossing its `BORROW` definition. If the set at the start of the block changes, save it as `liveIn[block]` and requeue the predecessors.

A write is rejected when a borrow of its target **may be needed later** and **could already have been created before the write**. To track the second fact at instruction granularity, the reverse scan starts with `mayCreatedIn[block]` plus the borrows created in the block. It removes each creation as it crosses the corresponding `BORROW`, unless the same ID could already have reached the block on entry, for example through a loop.

```text
then: r = &x ────┐
                 ├── print(*r) may use the borrow of x
else: x = 4 ─────┘
      │
      └── needed later? possibly, from the merged use
          created here already? no, this arm skipped &x
```

The write in the `else` arm passes. Move it after the join and a path can both create the borrow and use it later, so the write fails. [Sibling-arm regression](../tests/x86/borrow_branch_local.kmy)

## Compile-time cost

For one function, let `B` be its number of reachable blocks, `E` its control-flow edges, `S` its tracked slots, and `K` its distinct `BORROW` instructions. These are upper bounds on queue visits.

| Queue | Worst-case visits | Why |
| --- | --- | --- |
| Forward | O(B(1 + (S + 1)K)) | After discovery, each push adds a slot-origin pair or a created borrow ID. A block can gain at most SK slot-origin pairs and K creation IDs. |
| Backward | O(B + EK) | Each block starts in the queue. Its entry liveness can grow at most K times, and each growth queues its predecessors. |

A visit scans the block and copies or merges its facts. With maximum forward and backward visit costs `Cf` and `Cb`, a loose bound on total time is `O(B(1 + (S + 1)K) × Cf + (B + EK) × Cb)`. Copies and unions work through the entries in the hash sets. Each backward write check also scans the target slot's set of distinct borrow IDs. Loops and joins with many possible origins can therefore cost more than a single scan of the HIR. These bounds describe compiler work. Generated programs pay no cost for these queues.

## Next goal — carry reference origins through calls

Returning an incoming reference parameter already works. Returning a reference to a local directly is rejected. The gap is what the **caller** knows about the result of a call that returns a reference.

```kmy
fun identity(input: &int): &int {
    return input;
}

fun bad(): &int {
    let x = 3;
    return identity(&x);
}
```

The checker counts `&x` as a use at `identity(&x)`, but the call's result currently has no recorded origin. This example compiles today, even though it returns a reference to `bad`'s local. The same gap lets a caller write to `x` before dereferencing a reference returned by `identity(&x)`.

Start with direct calls to a function that returns one of its reference parameters. Record which parameter supplies the result, then give the call result that argument's origins in the caller. Test three cases separately. A caller-owned reference passed through `identity` should work, a local passed through `identity` and returned should fail, and an overwrite before the final use of the returned reference should fail.
