#include "BorrowChecker.hpp"

#include <utility>
#include <queue>
#include <assert.h>
#include <unordered_set>
#include "../Core/errorhandler.hpp"

BorrowChecker::BorrowChecker(std::vector<HIRFunction*> functions)
    : functions(std::move(functions)) {}


void BorrowChecker::inspectBlock(const HIRBlock* block, BorrowIds& mayCreated) {
    for (const auto& instr : block->code) {
        switch (instr.op) {
            case IROp::BORROW: {
                const int borrowId = instr.dst->id;
                localOrigins[borrowId] = {borrowId}; // The borrow's origin is itself.
                const int slot = static_cast<int>(instr.imm.value());
                references[slot].insert(borrowId);
                mayCreated.insert(borrowId);
                places[borrowId] = &instr.place.value();
                if (static_cast<ReferenceType*>(instr.dst->type)->exclusive) {
                    exclusiveBorrowIds.insert(borrowId);
                }
                break;
            }

            case IROp::STORE_LOCAL: {
                const int slot = static_cast<int>(instr.imm.value());
                const auto& value = std::get<IRValue>(instr.args[0]);
                const auto origin = localOrigins.find(value.id);
                if (origin != localOrigins.end())
                    slotOrigins[slot] = origin->second;
                else
                    slotOrigins.erase(slot);
                break;
            }

            case IROp::LOAD_LOCAL: {
                const int slot = static_cast<int>(instr.imm.value());
                const auto origin = slotOrigins.find(slot);
                if (origin != slotOrigins.end())
                    localOrigins[instr.dst->id] = origin->second;
                break;
            }

            case IROp::CALL: {
                // For a call, if it is stored somewhere, we use the potential localOrigins of its returning ref
                // If a func doesn't return a ref or that ref isn't from a local (e.g., ref of a global)
                // then noop.

                /*
                Example
                v0 = CONST_INT 42
                v1 = BORROW v0
                v2 = CALL v?(f returns ref, which is arg1), v1(arg1, v1 is a reference to a local v0)
            
                Thus, v2 is a reference of borrow 0. (U see why, right? bc its a relay from v1)
                */

                // If the function's return value doesn't exist, we just ignore.
                if (!instr.dst) break;

                Type* arg0Type = std::get<IRValue>(instr.args[0]).type;
                if (arg0Type->kind != TypeKind::FUNCTION) throw KMYCompileError("[SERIOUS] What? this cannot happen!!!");
                FunctionType* funcType = static_cast<FunctionType*>(arg0Type);

                // Return type isn't a reference.
                if (!funcType->retRefSrc) break;

                std::visit([&](const auto& source) {
                    using Source = std::decay_t<decltype(source)>;

                    if constexpr (std::is_same_v<Source, FromParams>) {
                        // source.indices is available here.
                        for (size_t idx : source.indices) {
                            // +1 since args[0] is the function itself.
                            if (idx >= instr.args.size() - 1)
                                throw KMYCompileError("Reference-returning call is missing a source argument.");
                            const auto& arg = std::get<IRValue>(instr.args[idx + 1]);
                            const auto origin = localOrigins.find(arg.id);

                            // arg v_x is a reference but not in local origins?
                            // Later queue visit can potentially fill this, so we just skip this time.
                            if (origin == localOrigins.end()) continue;

                            const auto& argumentOrigins = origin->second;
                            auto& resultOrigins = localOrigins[instr.dst->id];
                            resultOrigins.insert(argumentOrigins.begin(), argumentOrigins.end());
                        }
                    } else if constexpr (std::is_same_v<Source, StaticRef>) {
                        // Track the call result as a new static borrow origin in the caller.
                        const int borrowId = instr.dst->id;
                        localOrigins[borrowId] = {borrowId};
                        staticOrigins.insert(borrowId);
                    } else if constexpr (std::is_same_v<Source, UnsupportedRefReturn>) {
                        throw KMYCompileError("Reference return must be tied to a reference parameter.");
                    }
                }, *funcType->retRefSrc);
                break;
            }
            case IROp::GET_GLOBAL_ADDR: {
                // If it is used as r = &global, then we need to mark its dst as the localOrigin of the reference,
                // since &global is technically also a borrow instruction.
                // So that aliasing like (smthElse) = r; can also maintain localOrigins[smthElse value] = global's value id (global slot)
                if (instr.dst->type->kind != TypeKind::REFERENCE) break;
                
                const int borrowId = instr.dst->id;
                localOrigins[borrowId] = {borrowId};
                
                const int slot = static_cast<int>(instr.imm.value());
                staticOrigins.insert(borrowId); // v_bid is the origin of this borrow.
            }

            default:
                break;
        }
    }
}

void BorrowChecker::inspect() {
    for (const auto* func : functions) {
        incomingMap.clear();
        localOrigins.clear();
        staticOrigins.clear();
        slotOrigins.clear();
        references.clear();
        liveIn.clear();
        exclusiveBorrowIds.clear();
        places.clear();

        // PARAM result IDs travel through the same loads and stores as BORROW IDs.
        // Keep their parameter indices here so RETURN can distinguish the two.
        // This records v_x is Param i, and records localOrigins[x] = {x} at the start.
        ReferenceParams referenceParams;
        for (const auto& instr : func->entry->code) {
            if (instr.op == IROp::PARAM && instr.dst->type->kind == TypeKind::REFERENCE) {
                const int id = instr.dst->id;
                referenceParams.emplace(id, static_cast<std::size_t>(instr.imm.value()));
                localOrigins[id] = {id};
            }
        }

        // Borrow IDs whose creation can reach each block's **entry**, even after their last use.
        // (Just to be sure, borrowIds are x where vx = BORROW slot, not their aliases! The original & and &mut)
        // This is easy to calculate:
        // - For all preds, UNION all the BORROWs made in those blocks. (We don't care its last use.)
        // - also union all mayCreatedIn[pred]
        // - So mayCreatedIn[curr] = Union of mayCreatedIn[pred] + borrowIds made IN the preds
        // - But in the code, we do mayCreatedIn[succ] += (borrowIds introduced in curr) + mayCreatedIn[curr]
        //   since this is much easier to compute. 
        BlockBorrowIds mayCreatedIn;

        forward(func, mayCreatedIn);
        checkReturns(func, referenceParams);
        backward(func, referenceParams, mayCreatedIn);
    }
}

void BorrowChecker::forward(const HIRFunction* func, BlockBorrowIds& mayCreatedIn) {
    // Forward queue: follow stored references and borrow creations from
    // the entry block to its successors. Revisit a block when its facts grow.
    //
    // then: r = &x (#2) --+
    //                     +--> join: slotOrigins[rSlot] = {2, 5}
    // else: r = &y (#5) --+
    //
    // The union keeps both possible origins when r is loaded at the join.

    // IOW, we are computing all possible origins of a local reference (which borrow(s) did this come from?)
    std::queue<const HIRBlock*> q;
    incomingMap.try_emplace(func->entry);
    q.push(func->entry);
    while (!q.empty()) {
        const auto* curr = q.front();
        q.pop();

        slotOrigins = incomingMap.at(curr);
        BorrowIds mayCreated = mayCreatedIn[curr];

        // Read the block's code and fill mayCreated (set of BorrowIds that could reach curr block)
        inspectBlock(curr, mayCreated);

        for (const auto* succ : curr->succs) {
            // If incomingMap[] didn't have succ as an entry, insert it.
            // If it did insert, changed is true.
            // Simply, it stores slotOrigins of each block at the beginning.
            auto [entry, changed] = incomingMap.try_emplace(succ);

            // At a join, either predecessor can supply the slot's value.
            // So we union curr's slotOrigin and succ's slotOrigin and stores back to succ's slotOrigin.
            // We insert for each slot.
            // A demo here could be helpful since this is quite a mess to understand lol.
            for (const auto& [slot, outgoingIds] : slotOrigins) {
                auto& incomingIds = entry->second[slot];
                const auto previousSize = incomingIds.size();
                incomingIds.insert(outgoingIds.begin(), outgoingIds.end());
                if (incomingIds.size() != previousSize) changed = true;
            }

            // Here's where we do mayCreatedIn[succ] += mayCreatedIn[curr] + (borrowIds introduced in curr block).
            // mayCreated = mayCreatedIn[curr] (value copy), and is updated in place.
            // So, mayCreated = mayCreatedIn[curr] + (borrowIds introduced in curr block)
            // Thus, after mayCreatedIn[succ] += mayCreated, if its size changed 
            // (new possible borrowId could reach succ), 
            // we have to traverse to succ again since mayCreatedIn[succ] changed,
            // and succ needs to propagate that yet again.
            const auto previousSize = mayCreatedIn[succ].size();
            mayCreatedIn[succ].insert(mayCreated.begin(), mayCreated.end());
            if (mayCreatedIn[succ].size() != previousSize) changed = true;

            if (changed) q.push(succ);
        }
    }
}

void BorrowChecker::checkReturns(const HIRFunction* func, const ReferenceParams& referenceParams) const {
    const auto* signature = func->funcType;
    const bool returnsReference = signature && signature->returnType->kind == TypeKind::REFERENCE;
    const auto* fromParams = returnsReference && signature->retRefSrc
        ? std::get_if<FromParams>(&*signature->retRefSrc)
        : nullptr;
    std::unordered_set<std::size_t> allowedParams;
    if (fromParams) allowedParams.insert(fromParams->indices.begin(), fromParams->indices.end());

    // Once the forward facts settle, check which local borrows can escape.
    for (const auto* block : func->blocks) {
        if (incomingMap.find(block) == incomingMap.end()) continue;

        assert(block->term.has_value());
        HIRTerm term = block->term.value();
        if (std::holds_alternative<ReturnTerm>(term)) {
            auto retTerm = std::get<ReturnTerm>(term);
            if (!retTerm.value) {
                if (returnsReference) throw KMYCompileError("You lied in signature. A reference-returning function must return a reference.");
                continue;
            }

            // Return term has value
            HIROperand retValRaw = retTerm.value.value();
            if (std::holds_alternative<VarRef>(retValRaw))
                throw KMYCompileError("RetTerm has VarRef!!!");

            // Must be IRValue
            IRValue retVal = std::get<IRValue>(retValRaw);

            const auto origins = localOrigins.find(retVal.id);
            bool containsStaticRef = false;
            bool containsLocalRef = false;
            if (origins != localOrigins.end()) {
                // Returning value is tied to some reference, either borrow itself or an alias.
                for (const int origin : origins->second) {
                    if (staticOrigins.contains(origin)) {
                        // This value originates from some global borrow! (either alias or borrow itself)
                        containsStaticRef = true;
                    } else {
                        // This value originates from some LOCAL borrow!
                        // But that local could be from a param or a pure local.
                        containsLocalRef = true;
                        const auto param = referenceParams.find(origin);
                        if (param == referenceParams.end())
                            throw KMYCompileError("Returning reference to local is not allowed.");
                        if (fromParams && !allowedParams.contains(param->second))
                            // TODO, as for now, this never happens since ret cands are ALL ref params.
                            throw KMYCompileError("Returned reference comes from a parameter outside the return contract.");
                    }
                }
            }
            // If the contract said from params, then ok.
            const auto* returnsStatic = returnsReference && signature->retRefSrc
                ? std::get_if<StaticRef>(&*signature->retRefSrc)
                : nullptr;

            // If the signature says it returns from a param
            // Here, ref returns are all valid param refs or static.
            // Either case, it is safe.

            // A static return needs a proven static origin and no non-static candidates.
            if (returnsStatic && (!containsStaticRef || containsLocalRef)) {
                throw KMYCompileError("Returned reference must come from static storage.");
            }

        }
    }
}

void BorrowChecker::backward(const HIRFunction* func, const ReferenceParams& referenceParams,
                             const BlockBorrowIds& mayCreatedIn) {
    // Backward queue: follow future uses from successors to predecessors.
    // Seed every reachable block so loops with uses also get inspected.
    //
    // then: r = &x  --+
    //                 +--> print(*r)
    // else: x = 4   --+
    //
    // At x = 4, liveness alone can report a conflict from the joined read.
    // The creation set allows the write because &x never ran on that arm.

    std::queue<const HIRBlock*> q;
    for (const auto* block : func->blocks) {
        if (incomingMap.contains(block)) q.push(block);
    }
    while (!q.empty()) {
        const auto* curr = q.front();
        q.pop();

        // liveOut: Union of liveIn[succ] for all succs, which represents the borrowIds
        // still alive at the END of this block.
        BorrowIds live;
        for (const auto* succ : curr->succs) {
            live.insert(liveIn[succ].begin(), liveIn[succ].end());
        }

        // Walking back from the block's exit turns liveOut into liveIn.
        inspectBlockBackward(curr, referenceParams, mayCreatedIn.at(curr), live);

        auto& entry = liveIn[curr];
        if (entry != live) {
            entry = std::move(live);
            for (const auto* pred : curr->preds) {
                if (incomingMap.contains(pred)) q.push(pred);
            }
        }
    }
}

void BorrowChecker::inspectBlockBackward(const HIRBlock* block, const ReferenceParams& referenceParams,
                                         const BorrowIds& createdOnEntry, BorrowIds& live) const {
    // Start with the creations that can reach the end of this block.
    BorrowIds mayCreated = createdOnEntry;
    for (const auto& instr : block->code) {
        if (instr.op == IROp::BORROW) mayCreated.insert(instr.dst->id);
    }

    // Scan backward. Dereferences and call arguments make borrows live.
    // A BORROW ends that borrow's liveness before its definition.
    /*
    localOrigins can hold IDs from PARAM, BORROW, and static addresses.
    Suppose a branch join gives us localOrigins[12] = {2, 9}:

        v2 = PARAM 0         ; referenceParams[2] = 0
        v9 = BORROW x@slot 1 ; references[1] contains 9
        LOAD_INDIRECT v12    ; could use either origin

    Walking backward from the use, add #9 to liveOut. An earlier write
    to x's slot can now see that borrow #9 is still needed.

    Skip #2 because it points to storage supplied by the caller. There
    is no BORROW of a local in this function for #2. Keep it in
    localOrigins so RETURN can verify that v12 might come from parameter
    0. The caller tracks its own borrow ID for that argument.

    Static origins also stay out of liveOut because their storage
    lasts for the whole program.

    In simple words, ignore that's not really local like references from a param.
    */
    auto markLocalBorrowsLive = [&](const IRValue& value) {
        const auto origins = localOrigins.find(value.id);
        if (origins == localOrigins.end()) return;
        for (const int origin : origins->second) {
            if (!referenceParams.contains(origin) && !staticOrigins.contains(origin))
                live.insert(origin);
        }
    };
    for (auto it = block->code.rbegin(); it != block->code.rend(); ++it) {
        const auto& instr = *it;
        switch (instr.op) {
            case IROp::STORE_INDIRECT: // *r = 2 also uses r as the destination address.
            case IROp::LOAD_INDIRECT: {
                markLocalBorrowsLive(std::get<IRValue>(instr.args[0]));
                break;
            }
            case IROp::CALL: {
                // Operand 0 is the callee. The remaining operands are arguments.
                for (std::size_t i = 1; i < instr.args.size(); ++i) {
                    const auto* value = std::get_if<IRValue>(&instr.args[i]);
                    if (value) markLocalBorrowsLive(*value);
                }
                break;
            }
            case IROp::BORROW: {
                const int borrowId = instr.dst->id;
                const auto slot = instr.imm.value();
                live.erase(borrowId);
                // Before this instruction, its creation can only come from an earlier visit.
                if (!createdOnEntry.contains(borrowId)) mayCreated.erase(borrowId);

                const bool exclusive = static_cast<const ReferenceType*>(instr.dst->type)->exclusive;
                for (int other : references.at(slot)) {
                    // references[slot] includes itself, so we need to skip.
                    if (other == borrowId) continue;

                    // If the borrow isn't created earlier OR the borrow isn't used anywhere after, skip.
                    if (!mayCreated.contains(other) || !live.contains(other)) continue;

                    // Distinct places can be borrowed independently.
                    if (!placesOverlap(places.at(borrowId), places.at(other))) continue;

                    if (exclusive || exclusiveBorrowIds.contains(other))
                        throw KMYCompileError("Conflicting borrows of the same local.");
                }
                break;
            }
            case IROp::LOAD_LOCAL: {
                // v = LOAD_LOCAL slot
                // If that slot has exclusive borrow, then its original read should be banned.
                const auto slot = instr.imm.value();
                const auto borrows = references.find(slot);
                if (borrows == references.end()) break;

                for (int borrowId : borrows->second) {
                    if (!mayCreated.contains(borrowId) || !live.contains(borrowId)) continue;
                    if (exclusiveBorrowIds.contains(borrowId)) {
                        // READ ORIGINAL WHILE EXCLUSIVE BORROW ACTIVE!
                        throw KMYCompileError("Hey, you just read the original value when its exclusive borrow is active. You know what exclusive means?");
                    }
                }
                break;
            }
            case IROp::STORE_LOCAL: {
                const int slot = static_cast<int>(instr.imm.value());
                const auto it = references.find(slot);
                if (it == references.end()) break;

                // An earlier creation and a later use must both be possible here.
                for (const int borrowId : it->second) {
                    if (live.contains(borrowId) && mayCreated.contains(borrowId))
                        throw KMYCompileError("Overwrite of local when its reference is still there");
                }
                break;
            }
            default:
                break;
        }
    }
}
