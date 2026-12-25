#include "nn/gfx/gfx_CommandList.h"

#include "vk_list_api.h"

namespace nn::gfx {

CommandListRef::CommandListRef(const CommandListRef& other) : m_pList(other.m_pList) {
    if (m_pList != nullptr) gpu_list_hold(m_pList);
}

void CommandListRef::Reset() {
    if (m_pList == nullptr) return;
    gpu_list_released(m_pList);
    m_pList = nullptr;
}

}  // namespace nn::gfx
