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
                    localOrigins[instr.dst.value().id] = origin->second;
                break;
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
        slotOrigins.clear();
        references.clear();
        liveIn.clear();

        // Borrow IDs whose creation can reach each block's entry, even after their last use.
        std::unordered_map<const HIRBlock*, BorrowIds> mayCreatedIn;

        // Forward queue: follow stored references and borrow creations from
        // the entry block to its successors. Revisit a block when its facts grow.
        //
        // then: r = &x (#2) --+
        //                     +--> join: slotOrigins[rSlot] = {2, 5}
        // else: r = &y (#5) --+
        //
        // The union keeps both possible origins when r is loaded at the join.
        std::queue<const HIRBlock*> q;
        incomingMap.try_emplace(func->entry);
        q.push(func->entry);
        while (!q.empty()) {
            const auto* curr = q.front();
            q.pop();

            slotOrigins = incomingMap.at(curr);
            BorrowIds mayCreated = mayCreatedIn[curr];
            inspectBlock(curr, mayCreated);

            for (const auto* succ : curr->succs) {
                auto [entry, changed] = incomingMap.try_emplace(succ);

                // At a join, either predecessor can supply the slot's value.
                for (const auto& [slot, outgoingIds] : slotOrigins) {
                    auto& incomingIds = entry->second[slot];
                    const auto previousSize = incomingIds.size();
                    incomingIds.insert(outgoingIds.begin(), outgoingIds.end());
                    if (incomingIds.size() != previousSize) changed = true;
                }

                auto& createdOnEntry = mayCreatedIn[succ];
                const auto previousSize = createdOnEntry.size();
                createdOnEntry.insert(mayCreated.begin(), mayCreated.end());
                if (createdOnEntry.size() != previousSize) changed = true;

                if (changed) q.push(succ);
            }
        }

        // Once the forward facts settle, check which local borrows can escape.
        for (const auto* block : func->blocks) {
            if (incomingMap.find(block) == incomingMap.end()) continue;

            assert(block->term.has_value());
            HIRTerm term = block->term.value();
            if (std::holds_alternative<ReturnTerm>(term)) {
                auto retTerm = std::get<ReturnTerm>(term);
                if (!retTerm.value.has_value()) continue;

                // Return term has value
                HIROperand retValRaw = retTerm.value.value();
                if (std::holds_alternative<VarRef>(retValRaw))
                    throw KMYCompileError("RetTerm has VarRef!!!");

                // Must be IRValue
                IRValue retVal = std::get<IRValue>(retValRaw);

                // Any local origin makes the returned reference unsafe.
                if (localOrigins.find(retVal.id) != localOrigins.end()) {
                    // The returned reference can point to a local in this function.
                    throw KMYCompileError("Returning reference to local is not allowed.");
                }
            }
        }
        // Backward queue: follow future uses from successors to predecessors.
        // Seed every reachable block so loops with uses also get inspected.
        //
        // then: r = &x  --+
        //                 +--> print(*r)
        // else: x = 4   --+
        //
        // At x = 4, liveness alone can report a conflict from the joined read.
        // The creation set allows the write because &x never ran on that arm.
        for (const auto* block : func->blocks) {
            if (incomingMap.count(block)) q.push(block);
        }
        while (!q.empty()) {
            const auto* curr = q.front();
            q.pop();

            // Union of liveIn[succ] for all succs, which represents the references
            // still alive at the END of this block.
            std::unordered_set<int> liveOut;
            for (const auto* succ : curr->succs) {
                const auto& next = liveIn[succ];
                liveOut.insert(next.begin(), next.end());
            }

            // Start with the creations that can reach the end of this block.
            const auto& createdOnEntry = mayCreatedIn.at(curr);
            BorrowIds mayCreated = createdOnEntry;
            for (const auto& instr : curr->code) {
                if (instr.op == IROp::BORROW) mayCreated.insert(instr.dst.value().id);
            }

            // Scan backward. Dereferences and call arguments make borrows live.
            // A BORROW ends that borrow's liveness before its definition.
            for (auto it = curr->code.rbegin(); it != curr->code.rend(); ++it) {
                const auto& instr = *it;
                switch (instr.op) {
                    case IROp::LOAD_INDIRECT: {
                        const auto& value = std::get<IRValue>(instr.args[0]);
                        const auto origin = localOrigins.find(value.id);
                        if (origin != localOrigins.end())
                            liveOut.insert(origin->second.begin(), origin->second.end());
                        break;
                    }
                    case IROp::CALL: {
                        // Operand 0 is the callee. The remaining operands are arguments.
                        for (std::size_t i = 1; i < instr.args.size(); ++i) {
                            const auto* value = std::get_if<IRValue>(&instr.args[i]);
                            if (!value) continue;
                            const auto origin = localOrigins.find(value->id);
                            if (origin != localOrigins.end())
                                liveOut.insert(origin->second.begin(), origin->second.end());
                        }
                        break;
                    }
                    case IROp::BORROW: {
                        const int borrowId = instr.dst.value().id;
                        liveOut.erase(borrowId);
                        // Before this instruction, its creation can only come from an earlier visit.
                        if (!createdOnEntry.count(borrowId)) mayCreated.erase(borrowId);
                        break;
                    }
                    case IROp::STORE_LOCAL: {
                        const int slot = static_cast<int>(instr.imm.value());
                        const auto it = references.find(slot);
                        if (it == references.end()) break;

                        // An earlier creation and a later use must both be possible here.
                        for (const int borrowId : it->second) {
                            if (liveOut.count(borrowId) && mayCreated.count(borrowId))
                                throw KMYCompileError("Overwrite of local when its reference is still there");
                        }
                        break;
                    }
                    default:
                        break;
                }
            }

            auto& entry = liveIn[curr];
            if (entry != liveOut) {
                entry = std::move(liveOut);
                for (const auto* pred : curr->preds) {
                    if (incomingMap.count(pred)) q.push(pred);
                }
            }
        }
    }
}
