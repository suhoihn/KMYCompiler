#include <iostream>
#include <string_view>

#include "../Core/errorhandler.hpp"
#include "../Semantics/BorrowChecker.hpp"

int main() {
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
