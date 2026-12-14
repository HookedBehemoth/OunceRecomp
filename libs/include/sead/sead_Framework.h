#pragma once
// The roots of sead's framework classes as the game made them: each has sead's run-time cast (RuntimeTypeInfo's
// checkDerivedRuntimeTypeInfo, which the engine's build makes return the object or null). A cast's type is the class's
// type object, a guarded static of the game's that is only its table of virtual functions: the cast compares its address

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace sead {

/// sead::Framework, the frameworks' root: the game's framework of the window, and the frame's (agl::DisplayFrame)
struct GUEST_CLASS(vt_sead_framework, vt_window_framework, vt_display_frame) Framework {
    /// The object as the class of the type object (that class or one derived from it), else null (+0x0)
    GUEST_VIRTUAL(0x0) void* Cast(const void* pType) const;
    /// A method's frame buffer (getMethodFrameBuffer, +0x38: the window's, methods 2 to 4: its frame buffer at +0x118;
    /// the root asks +0x30), else null
    GUEST_VIRTUAL(0x38) void* GetMethodFrameBuffer(s32 method) const;
};

/// sead::GameFramework, the two frameworks with a frame: the window's and the frame's (agl::DisplayFrame)
struct GUEST_CLASS(vt_window_framework, vt_display_frame) GameFramework : Framework {
    /// One frame (procFrame, +0xe0: the frame's agl::DisplayFrame::RunFrame, the window's its own)
    GUEST_VIRTUAL(0xe0) void ProcFrame();

    /// The main loop (mainLoop, +0xd8 of both): procFrame for ever
    [[noreturn]] GUEST_REPLACE(frame_main_loop) void RunLoop();
};

/// sead::TaskMgr, the tasks' manager (the frame's +0x38)
struct TaskMgr {
    /// Before a frame's calc: its pre method tree under its lock, then its destroy and create requests
    GUEST_CALL(frame_task_mgr_pre) void BeforeFrame();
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
