#include "agl/agl_Parameter.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"

namespace agl::utl {

const void* CastParameterObject(const void* pObject, const ParameterTypeId& type) {
    if (type.ppType == nullptr) engine::Fatal("CastParameterObject: a parameter class without its type object");
    return ParameterObjHeader::Of(pObject).Cast(engine::MakeTypeObject(*type.ppType, type.pTypeVtable));
}

}  // namespace agl::utl
