#include "agl/agl_ParameterIO.h"

namespace agl::utl {

void ParameterBase::initializeParameter(const char* pName, const char* pLabel, const char* pMeta,
                                        IParameterObj* pObj) {
    m_pNext = nullptr;
    m_NameHash = CalcParameterNameHash(pName);
    if (pObj == nullptr) return;

    if (pObj->m_pLastParameter == nullptr) {
        pObj->m_pFirstParameter = this;
    } else {
        pObj->m_pLastParameter->m_pNext = this;
    }
    pObj->m_pLastParameter = this;
    pObj->m_ParameterCount = pObj->m_ParameterCount + 1;
}

ParameterBase* IParameterObj::findParameter(u32 nameHash) const {
    for (ParameterBase* p = m_pFirstParameter; p != nullptr; p = p->getNext()) {
        if (p->getNameHash() == nameHash) return p;
    }
    return nullptr;
}

void ParameterList::addObj(IParameterObj* pObj, const char* pName) {
    pObj->m_pNameEntry = nullptr;
    pObj->m_NameHash = CalcParameterNameHash(pName);
    if (m_pLastObj == nullptr) {
        m_pFirstObj = pObj;
    } else {
        m_pLastObj->m_pNext = pObj;
    }
    m_pLastObj = pObj;
}

IParameterObj* ParameterList::findObj(u32 nameHash) const {
    for (IParameterObj* p = m_pFirstObj; p != nullptr; p = p->m_pNext) {
        if (p->m_NameHash == nameHash) return p;
    }
    return nullptr;
}

}  // namespace agl::utl
