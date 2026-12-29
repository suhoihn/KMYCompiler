#pragma once

#include <vector>
#include <unordered_map>
#include <unordered_set>
#include "../CodegenIR/CommonDef.hpp"

using BorrowIds = std::unordered_set<int>;
using Origins = std::unordered_map<int, BorrowIds>;

// Checks HIR for local borrows that escape on return or survive a write to their referent.
class BorrowChecker {
public:
    explicit BorrowChecker(std::vector<HIRFunction*> functions);
    void inspect();

private:
    using ReferenceParams = std::unordered_map<int, std::size_t>;
    using BlockBorrowIds = std::unordered_map<const HIRBlock*, BorrowIds>;

    std::vector<HIRFunction*> functions;

    // Possible borrow IDs carried by an HIR value. RETURN uses these to detect
    // escaping locals. LOAD_INDIRECT and CALL use them to mark borrows live.
    Origins localOrigins;

    // Possible borrow IDs held in each stack slot during a forward visit.
    // A store replaces the slot's candidates. A load copies them to its result.
    /*
    For let r = &x, suppose x is in slot 0 and r is in slot 1.
    v2 = BORROW x@0   ; localOrigins[2] = {2}, references[0] = {2}
    STORE_LOCAL 1, v2 ; slotOrigins[1] = {2}
    v3 = LOAD_LOCAL 1 ; localOrigins[3] = {2}

    A use of v3 is a use of borrow #2. At a write to x, references[0]
    tells the checker which borrows of x to check.
    */
    Origins slotOrigins;
    // Origins at each block's entry, merged from its predecessors' slot maps.
    std::unordered_map<const HIRBlock*, Origins> incomingMap;

    // Borrow result IDs that point to each slot. The backward scan looks up the
    // slot being written to see which borrows of that slot could conflict.
    // i.e., slot to {Borrow Ids to that slot}
    Origins references;

    std::unordered_map<int, const Place*> places; // BorrowId <-> its Place object.

    BorrowIds staticOrigins; // Stores borrowIds (v_i = GET_GLOBAL_ADDR for REFERENCEs)

    // Set of exclusive borrow Ids, just to know borrow Id v is exclusive or not.
    BorrowIds exclusiveBorrowIds;

    // Borrow IDs that may be needed on entry to each block. The backward queue
    // passes these sets to predecessors so uses can affect earlier writes.
    BlockBorrowIds liveIn;

    void forward(const HIRFunction* func, BlockBorrowIds& mayCreatedIn);
    void checkReturns(const HIRFunction* func, const ReferenceParams& referenceParams) const;
    void backward(const HIRFunction* func, const ReferenceParams& referenceParams,
                  const BlockBorrowIds& mayCreatedIn);

    void inspectBlock(const HIRBlock* block, BorrowIds& mayCreated);
    void inspectBlockBackward(const HIRBlock* block, const ReferenceParams& referenceParams,
                              const BorrowIds& createdOnEntry, BorrowIds& live) const;
};
