#pragma once

#include <cstdint>
#include <optional>
#include <vector>
#include <variant>
#include "../Semantics/Place.hpp"
#include "IROp.hpp"
#include "IRValue.hpp"
#include "BasicBlock.hpp"

struct IRInstr;
using HIRBlock = BasicBlock<IRInstr>;


struct IncomingPhi {
    HIRBlock* pred;
    HIROperand value;
};

struct IRInstr {
    IROp op;

    std::optional<IRValue> dst;

    std::vector<HIROperand> args;
    //std::optional<IRValue> env;

    ConstValue literal; // For actual literals

    std::optional<int64_t> imm; // For arguments of ints (e.g, env slot, func id, param id)

    std::vector<IncomingPhi> phis;

    VarSymbol* defSym = nullptr; // The symbol it defines (if any)
    VarSymbol* phiVar = nullptr; // Used for SSA renaming

    // For borrow operations
    std::optional<Place> place;
};

inline void printDefSym(std::ostream& os, const IRInstr& instr) {
    if (instr.defSym != nullptr) {
        os << " [def " << instr.defSym->name << "]";
    }
}

inline std::ostream& operator<<(std::ostream& os, const IRInstr& instr) {
    if (instr.dst) {
        os << instr.dst.value();
        printDefSym(os, instr);
        os << " = ";
    }
    os << toString(instr.op);

    switch (instr.op) {
        case IROp::CONST_INT:
        case IROp::PARAM:
        case IROp::UPVALUE:
        case IROp::LOAD_LOCAL:
        case IROp::LOAD_GLOBAL:
            return os << " " << instr.imm.value();

        case IROp::CONST_STRING:
            return os << " #" << instr.imm.value();

        case IROp::PHI:
            for (size_t i = 0; i < instr.phis.size(); ++i) {
                const auto& incoming = instr.phis[i];
                os << (i == 0 ? " " : ", ") << incoming.value
                   << "(B" << incoming.pred->id << ")";
            }
            return os;

        case IROp::BIND:
            if (!instr.dst) printDefSym(os, instr);
            break;

        case IROp::FUNC_LABEL:
            os << " (func id: " << instr.imm.value() << ")";
            break;

        case IROp::ALLOC_ENV:
            return os << " of size " << instr.imm.value();

        case IROp::ALLOC_SHARED:
            return os << " " << instr.imm.value() << " bytes";

        case IROp::SET_ENV:
            return os << " " << instr.args[0] << ", " << instr.imm.value()
                      << ", " << instr.args[1];

        case IROp::GET_ENV:
            return os << " " << instr.args[0] << ", " << instr.imm.value();

        case IROp::BORROW:
            if (instr.place && instr.place->sym)
                os << " " << instr.place->sym->name;
            return os;

        case IROp::STORE_LOCAL:
        case IROp::STORE_GLOBAL:
            return os << " " << instr.imm.value() << ", " << instr.args[0];

        default:
            break;
    }

    for (size_t i = 0; i < instr.args.size(); ++i) {
        os << (i == 0 ? " " : ", ") << instr.args[i];
    }
    return os;
}
