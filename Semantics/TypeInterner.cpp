#include "TypeInterner.hpp"

#include <string>
#include <unordered_map>
#include "../Core/type.hpp"
#include "../Core/AstBaseForward.hpp"

ReferenceType* TypeInterner::getReferenceType(Type* referent, bool exclusive) {
    const ReferenceKey key{referent, exclusive};
    auto it = referenceCache.find(key);
    if (it != referenceCache.end()) return it->second;

    auto* reference = new ReferenceType(referent, exclusive);
    referenceCache[key] = reference;
    return reference;
}

PointerType* TypeInterner::getPointerType(Type* pointee) {
    auto it = pointerCache.find(pointee);
    if (it != pointerCache.end()) return it->second;

    auto* pointer = new PointerType(pointee);
    pointerCache[pointee] = pointer;
    return pointer;
}

SharedType* TypeInterner::getSharedType(Type* innerType) {
    auto it = sharedCache.find(innerType);
    if (it != sharedCache.end()) return it->second;

    auto* shared = new SharedType(innerType);
    sharedCache[innerType] = shared;
    return shared;
}

ArrayType* TypeInterner::getArrayType(Type* elementType, std::optional<size_t> fixedLength) {
    ArrayKey key{elementType, fixedLength};
    auto it = arrayCache.find(key);
    if (it != arrayCache.end()) {
        return it->second;
    }

    // New element type for array.
    ArrayType* newArrType = new ArrayType(elementType, fixedLength);
    arrayCache[key] = newArrType;

    return newArrType;
}

FunctionType* TypeInterner::getFunctionType(
    std::vector<Type*> paramTypes, 
    Type* returnType,
    std::optional<ReturnRefSource> retRefSrc
) {
    // Derive the contract before lookup so declarations and written types share a key.
    if (!retRefSrc && returnType->kind == TypeKind::REFERENCE) {
        std::vector<std::size_t> indices;
        for (std::size_t i = 0; i < paramTypes.size(); ++i) {
            if (paramTypes[i]->kind == TypeKind::REFERENCE) indices.push_back(i);
        }

        if (indices.empty())
            // If it returns a reference but has no ref param, default to static ref.
            retRefSrc = StaticRef{};
        else
            retRefSrc = FromParams{std::move(indices)};
    }

    FunctionKey fnKey{paramTypes, returnType, retRefSrc};

    auto it = fnCache.find(fnKey);
    if (it != fnCache.end()) {
        return it->second;
    }

    FunctionType* newFnType = new FunctionType(paramTypes, returnType);
    // Return and call checks read the contract from the type carried by HIR.
    newFnType->retRefSrc = std::move(retRefSrc);
    fnCache[fnKey] = newFnType;

    return newFnType;
}

StructualType* TypeInterner::getStructualType(std::unordered_map<std::string, Type*> raw) {
    // IMPORTANT: {x:int, y:int} and {y:int, x:int} are considered the SAME types!
    RecordKey recordKey = makeKey(raw);

    auto it = recordCache.find(recordKey);
    if (it != recordCache.end()) {
        return it->second;
    }

    // New element type for record.
    StructualType* newRecordType = new StructualType();
    int offset = 0;
    for (auto& [name, type] : raw) {
        newRecordType->fieldTypes[name] = type;
        newRecordType->layout[name] = offset++;
    }
    recordCache[recordKey] = newRecordType;

    return newRecordType;
}


RecordKey TypeInterner::makeKey(std::unordered_map<std::string, Type*> raw) {
    std::vector<FieldKey> fields;

    for (auto& [name, type] : raw) {
        fields.push_back({name, type});
    }

    std::sort(fields.begin(), fields.end(),
        [](const FieldKey& a, const FieldKey& b) {
            return a.name < b.name;
        });

    return {fields};
}
