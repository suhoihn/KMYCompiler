#include "Place.hpp"

#include "../Core/Ast.hpp"

namespace {
    // Combine lambdas into one visitor for std::visit on two projections.
    template<typename... Cases>
    struct Overloaded : Cases... {
        using Cases::operator()...;
    };
}

std::optional<Place> resolvePlace(const ExprPtr& expr) {
    switch (expr->kind) {
        case ExprKind::Variable: {
            auto variable = std::static_pointer_cast<Variable>(expr);
            return Place {
                .sym = variable->symbol,
                .type = variable->type,
                .projections = {}
            };
        }
        case ExprKind::ThisExpr: {
            auto receiver = std::static_pointer_cast<ThisExpr>(expr);
            return Place{.sym = receiver->symbol, .type = receiver->type, .projections = {}};
        }
        case ExprKind::ScopeAccess: {
            auto access = std::static_pointer_cast<ScopeAccessExpr>(expr);
            if (!access->symbol) return std::nullopt; // Enum constant, not storage.
            // Imported aliases share the same binding identity as ordinary reads.
            return Place{.sym = access->symbol, .type = access->type, .projections = {}};
        }
        case ExprKind::Index: {
            // e.g. obj.x[3]
            auto index = std::static_pointer_cast<Index>(expr);

            // e.g. Place {.sym = obj, .proj = {FieldProj(...)}}
            auto objPlace = resolvePlace(index->obj);

            // The base may be a temporary, such as makeArray(), which this
            // helper does not yet represent as a place.
            if (!objPlace) return std::nullopt;

            // Append this projection info.
            // e.g. Place {.sym = obj, .proj = {FieldProj(...), IndexProj(...)}}
            objPlace->projections.push_back(IndexProjection{
                .indexExpression = index->index,
                .resultType = index->type
            });

            objPlace->type = index->type;
            return objPlace;
        }
        case ExprKind::Get: {
            // e.g. objs[2].x
            auto get = std::static_pointer_cast<Get>(expr);

            // Methods do not designate field storage and have no fieldIdx.
            if (get->resolvedMethod) return std::nullopt;

            // e.g. Place {.sym = objs, .proj = {IndexProj(...)}}
            auto objPlace = resolvePlace(get->obj);

            // Computed object bases, such as makeObject(), are not yet supported.
            if (!objPlace) return std::nullopt;

            // Append this projection info.
            // e.g. Place {.sym = objs, .proj = {IndexProj(...), FieldProj(...)}}
            objPlace->projections.push_back(FieldProjection{
                .fieldIndex = get->fieldIdx,
                .resultType = get->type
            });

            objPlace->type = get->type;
            return objPlace;
        }
        case ExprKind::UnaryExpr: {
            auto unaryExpr = std::static_pointer_cast<UnaryExpr>(expr);
            if (unaryExpr->op != UnaryOp::Dereference)
                return std::nullopt;
            
            // Check for *(&raw x) form which is just x
            if (unaryExpr->operand->kind == ExprKind::UnaryExpr) {
                const auto& inner = std::static_pointer_cast<UnaryExpr>(unaryExpr->operand);
                if (inner->op == UnaryOp::AddressOf)
                    return resolvePlace(inner->operand);
            }

            // e.g. *(arr[2].x)
            // e.g. Place {.sym = arr, .proj = {IndexProj(...), FieldProj(...)}}
            auto opPlace = resolvePlace(unaryExpr->operand);

            // Computed pointer bases, such as getPointer(), are not yet supported.
            if (!opPlace) return std::nullopt;

            // Append this projection info.
            // e.g. Place {.sym = arr, .proj = {IndexProj(...), FieldProj(...), DerefProj(...)}}
            opPlace->projections.push_back(DereferenceProjection{
                .resultType = unaryExpr->type
            });

            opPlace->type = unaryExpr->type;
            return opPlace;
        }
        default:
            return std::nullopt;
    }
}

bool placesOverlap(const Place* a, const Place* b) {
    /*
     * Checks if Place a overlaps Place b.
     * 
     * Example
     * pos.x and pos            : true
     * pos.x and pos.y          : false
     * pos.x.hello and cnt      : false
     * 
     * arr and arr[0]           : true
     * arr[0] and arr[1]        : false (definitely not overlapping)
     * arr[i] and arr[j]        : true (might overlap)
     * arr[f()] and arr[f()]    : true (might overlap)
     */
    if (!a || !b || !a->sym || !b->sym) return true;

    // If symbol is different, they overlap when any one has projection.
    if (a->sym != b->sym) return !a->projections.empty() || !b->projections.empty();

    // Walk through the projection list.
    bool matched = true;
    int i = 0;
    while (i < a->projections.size() && i < b->projections.size()) {
        std::visit(Overloaded{
            [&](const FieldProjection& x, const FieldProjection& y) { 
                // Since we are only dealing with subset where fields are ints,
                // If they have the different field index, 
                if (x.fieldIndex == y.fieldIndex) return;
                matched = false;
            },
            [&](const IndexProjection& x, const IndexProjection& y) { 
                // The only way we are sure about indexes are when they are constant.
                if (x.indexExpression->kind == ExprKind::Literal && y.indexExpression->kind == ExprKind::Literal) {
                    if (std::static_pointer_cast<Literal>(x.indexExpression)->value == 
                        std::static_pointer_cast<Literal>(y.indexExpression)->value) return;
                    matched = false;
                } 
            },
            [&](const auto&, const auto&) { /* fallback */ }
        }, a->projections[i], b->projections[i]);
        if (!matched) return false;
        ++i;
    }
    return true;

}
