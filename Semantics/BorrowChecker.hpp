#pragma once

#include <vector>
#include "../CodegenIR/CommonDef.hpp"

// Detects returns of references to the current function's locals in HIR.
class BorrowChecker {
public:
    explicit BorrowChecker(std::vector<HIRFunction*> functions);
    void inspect();

private:
    std::vector<HIRFunction*> functions;
};
