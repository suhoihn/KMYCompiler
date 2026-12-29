#include <iostream>
#include <string_view>

#include "../Core/errorhandler.hpp"
#include "../Core/Symbol.hpp"
#include "../Semantics/BorrowChecker.hpp"

// Exercise field projections directly until source-level &p.x reaches HIR.
static bool checkPair(const char* name, Place a, bool exclusiveA, Place b, bool exclusiveB,
                      bool expectConflict) {
    ReferenceType firstType(a.type, exclusiveA);
    ReferenceType secondType(b.type, exclusiveB);
    IRValue first{1, &firstType};
    IRValue second{2, &secondType};
    HIRBlock entry{};
    entry.code = {
        {.op = IROp::BORROW, .dst = first, .imm = 0, .place = a},
        {.op = IROp::BORROW, .dst = second, .imm = 0, .place = b},
        // Both borrows must still be live when the second one is created.
        {.op = IROp::LOAD_INDIRECT, .dst = IRValue{3, a.type}, .args = {first}},
        {.op = IROp::LOAD_INDIRECT, .dst = IRValue{4, b.type}, .args = {second}}
    };
    entry.term = ReturnTerm{};
    HIRFunction function{};
    function.entry = &entry;
    function.blocks = {&entry};
    try {
        BorrowChecker({&function}).inspect();
    } catch (const KMYCompileError& error) {
        if (expectConflict && std::string_view(error.what()) == "Conflicting borrows of the same local.")
            return true;
        std::cerr << name << ": " << error.what() << '\n';
        return false;
    }
    if (expectConflict) std::cerr << name << ": expected a conflict\n";
    return !expectConflict;
}

int main() {
    InstanceType point;
    VarSymbol p("p", true);
    p.type = &point;
    Place whole{&p, &point, {}};
    Place x{&p, &Types::INT_TYPE, {FieldProjection{0, &Types::INT_TYPE}}};
    Place y{&p, &Types::INT_TYPE, {FieldProjection{1, &Types::INT_TYPE}}};
    if (!checkPair("two writers on distinct fields", x, true, y, true, false) ||
        !checkPair("writer and reader on distinct fields", y, true, x, false, false) ||
        !checkPair("two readers on x", x, false, x, false, false) ||
        !checkPair("two writers on x", x, true, x, true, true) ||
        !checkPair("read then write x", x, false, x, true, true) ||
        !checkPair("write then read x", x, true, x, false, true) ||
        !checkPair("read p then write x", whole, false, x, true, true) ||
        !checkPair("write y then read p", y, true, whole, false, true))
        return 1;

    HIRBlock entry{};
    // A return operand must be an IRValue at the point the checker runs.
    entry.term = ReturnTerm{HIROperand{VarRef{nullptr}}};
    HIRFunction function{};
    function.entry = &entry;
    function.blocks = {&entry};

    try {
        BorrowChecker({&function}).inspect();
    } catch (const KMYCompileError& error) {
        if (std::string_view(error.what()) == "RetTerm has VarRef!!!") return 0;
        std::cerr << error.what() << '\n';
        return 1;
    }

    std::cerr << "Borrow checker accepted a VarRef return operand\n";
    return 1;
}
