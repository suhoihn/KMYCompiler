#include "BorrowChecker.hpp"

#include <unordered_map>
#include <utility>
#include "../Core/Symbol.hpp"
#include "../Core/errorhandler.hpp"

BorrowChecker::BorrowChecker(std::vector<HIRFunction*> functions)
    : functions(std::move(functions)) {}

void BorrowChecker::inspect() {
    using Origins = std::unordered_map<int, const VarSymbol*>;

    for (const auto* func : functions) {
        Origins localOrigins; // Value ID to a local it can reference.
        std::unordered_map<const HIRBlock*, Origins> incomingSlots;
        incomingSlots.try_emplace(func->entry);

        const auto originOf = [&](const HIROperand& operand) -> const VarSymbol* {
            const auto& value = std::get<IRValue>(operand);
            const auto it = localOrigins.find(value.id);
            return it == localOrigins.end() ? nullptr : it->second;
        };

        // Keep one local origin as evidence. At a join, a local origin on
        // any incoming path is enough to make returning the reference unsafe.
        bool changed;
        do {
            changed = false;
            for (const auto* block : func->blocks) {
                const auto entry = incomingSlots.find(block);
                if (entry == incomingSlots.end()) continue;
                Origins slotOrigins = entry->second;

                const auto recordOrigin = [&](const IRInstr& instr, const VarSymbol* origin) {
                    if (origin && localOrigins.try_emplace(instr.dst.value().id, origin).second)
                        changed = true;
                };

                for (const auto& instr : block->code) {
                    switch (instr.op) {
                        case IROp::BORROW:
                            recordOrigin(instr, instr.place.value().sym);
                            break;

                        case IROp::STORE_LOCAL: {
                            const int slot = static_cast<int>(instr.imm.value());
                            if (const auto* origin = originOf(instr.args[0]))
                                slotOrigins[slot] = origin;
                            else
                                slotOrigins.erase(slot);
                            break;
                        }

                        case IROp::LOAD_LOCAL: {
                            const int slot = static_cast<int>(instr.imm.value());
                            const auto origin = slotOrigins.find(slot);
                            if (origin != slotOrigins.end()) recordOrigin(instr, origin->second);
                            break;
                        }

                        case IROp::MOVE:
                        case IROp::FORCE_UNWRAP:
                            recordOrigin(instr, originOf(instr.args[0]));
                            break;

                        case IROp::PHI:
                            for (const auto& incoming : instr.phis) {
                                if (incomingSlots.count(incoming.pred))
                                    recordOrigin(instr, originOf(incoming.value));
                            }
                            break;

                        default:
                            break;
                    }
                }

                if (block->term) {
                    const auto* ret = std::get_if<ReturnTerm>(&block->term.value());
                    if (ret && ret->value) {
                        if (const auto* origin = originOf(ret->value.value()))
                            throw KMYCompileError("Cannot return a reference to local '" + origin->name + "'.");
                    }
                }

                for (const auto* successor : block->succs) {
                    auto [next, reached] = incomingSlots.try_emplace(successor);
                    if (reached) changed = true;
                    for (const auto& [slot, origin] : slotOrigins) {
                        if (next->second.try_emplace(slot, origin).second) changed = true;
                    }
                }
            }
        } while (changed);
    }
}
