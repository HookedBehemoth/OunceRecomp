#include "nn/gfx/gfx_CommandList.h"

#include "vk_CommandList.h"

namespace nn::gfx {

CommandListRef::CommandListRef(const CommandListRef& other) : m_pList(other.m_pList) {
    if (m_pList != nullptr) vk::HoldList(m_pList);
}

void CommandListRef::Reset() {
    if (m_pList == nullptr) return;
    vk::ReleaseList(m_pList);
    m_pList = nullptr;
}

}  // namespace nn::gfx
