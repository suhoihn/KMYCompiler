#include "Place.hpp"

#include "../Core/Ast.hpp"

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
