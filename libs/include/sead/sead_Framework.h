#pragma once
// The roots of sead's framework classes as the game made them: each has sead's run-time cast (RuntimeTypeInfo's
// checkDerivedRuntimeTypeInfo, which the engine's build makes return the object or null). A cast's type is the class's
// type object, a guarded static of the game's that is only its table of virtual functions: the cast compares its address

#include "engine/engine_Boundary.h"

namespace sead {

/// sead::Framework, the frameworks' root: the game's framework of the window, and the frame's (agl::DisplayFrame)
struct GUEST_CLASS(vt_sead_framework, vt_window_framework, vt_display_frame) Framework {
    /// The object as the class of the type object (that class or one derived from it), else null (+0x0)
    GUEST_VIRTUAL(0x0) void* Cast(const void* pType) const;
};

/// sead::FrameBuffer, the frame buffers' root: agl's render buffers and the window's frame buffer (agl::RenderBuffer)
struct GUEST_CLASS(vt_sead_frame_buffer, vt_render_buffer, vt_render_buffer_b, vt_window_frame_buffer) FrameBuffer {
    /// The object as the class of the type object, else null (+0x0)
    GUEST_VIRTUAL(0x0) void* Cast(const void* pType) const;
};

/// sead::TaskBase, the tasks' root: the frame's draw tree (agl::DisplayFrame's) is one
struct GUEST_CLASS(vt_sead_task_base, vt_sead_root_task) TaskBase {
    /// The object as the class of the type object, else null (+0x0)
    GUEST_VIRTUAL(0x0) void* Cast(const void* pType) const;
};

}  // namespace sead
