# The functions hr/port/tests/replay.sh can replay from a state snapshot, by name.
#
#   entry    the engine function's address (the snapshot's pc; a --call replay starts here)
#   range    [start, end): the instructions counted for the coverage (the port's header names them)
#   hooks    the engine callees the port reaches through hooks: address -> (name, ins). The engine replay records
#            each call (x0..x7, d0..d7, the bytes at the `ins` pointers [(register, size)] at entry, every byte it
#            writes outside its own frame, x0 / x1 / q0..q3 at its return); the host's hook (the adapter) takes the
#            next record of that name, compares its arguments and applies the writes (hr/port/tests/replay/host.h)
#   host     host (HLE) functions the engine calls: their symbol -> name; replay.py does their work (HOST_WORK) and
#            records the call like a hook's
#   sources  the .cpp files linked with the host and hr/port/tests/replay/<adapter>
#   objects  the objects a difference is named in: (label, address: a register or "[register+offset]" (a pointer
#            read from the snapshot), the C++ type whose clang record layout names the fields, its header under hr/
#            or None for a scalar); an address past the type's size is an array element (it runs to the next object)
FUNCTIONS = {
    'cull_grid_occluder': dict(
        entry=0x80822260,
        range=(0x80822260, 0x808226c8),
        adapter='cull_grid_occluder.cpp',
        sources=['hr/port/cull/occluder_build.cpp', 'hr/port/math/logf.cpp'],
        hooks={
            0x8035d5a0: ('mtx34_inverse', [('x0', 0x30), ('x1', 0x30)]),
            0x80360a60: ('frustum_from_projection', [('x0', 0x270), ('x1', 0x40), ('x2', 8)]),
            0x83335b80: ('os_ticks_to_microseconds', []),
        },
        host={'nnosGetSystemTick': 'os_get_system_tick'},
        objects=[('O', 'x1', 'hr::port::cull::grid::GridOccluder', 'port/cull/occluder_build.h'),
                 ('O.cells', '[x1+0x668]', 'hr::port::cull::grid::Cell', 'port/cull/occluder_build.h'),
                 ('O.grid_abs', '[x1+0x650]', 'float', None),
                 ('O.grid_negative', '[x1+0x658]', 'uint8_t', None),
                 ('O.pyramid', '[x1+0x6b8]', 'hr::port::cull::grid::PyramidCell', 'port/cull/occluder_build.h'),
                 ('O.levels', '[x1+0x6c8]', 'hr::port::cull::grid::Level', 'port/cull/occluder_build.h'),
                 ('O.rects', '[x1+0x6f0]', 'hr::port::cull::grid::DebugRect', 'port/cull/occluder_build.h'),
                 ('O.producer_proj.columns', '[x1+0x4f8]', 'hr::port::cull::grid::ProjEntry', 'port/cull/occluder_build.h'),
                 ('O.producer_proj.rows', '[x1+0x508]', 'hr::port::cull::grid::ProjEntry', 'port/cull/occluder_build.h'),
                 ('O.current_proj.columns', '[x1+0x5a8]', 'hr::port::cull::grid::ProjEntry', 'port/cull/occluder_build.h'),
                 ('O.current_proj.rows', '[x1+0x5b8]', 'hr::port::cull::grid::ProjEntry', 'port/cull/occluder_build.h')],
    ),
    'tera_view_mask_build': dict(
        entry=0x8043d720,
        range=(0x8043d720, 0x8043e080),
        adapter='tera_view_mask_build.cpp',
        sources=['hr/port/terrain/view_mask.cpp', 'hr/port/render/cull_cpu_shapes.cpp'],
        hooks={},
        objects=[('mask', 'x0', 'uint64_t', None)],
    ),
    # (no adapter: the port has no whole-function entry that runs in place (hr/port/render/cull_cpu_shapes.h: regions
    # A, E1, F, E2, G on host copies, wired by hr/cull_shapes_port.cpp); replay.sh runs the engine side only: the
    # coverage, the writes and the direct callees. range: the function's area up to cull_occluder_rect_points.)
    'cull_cpu_shapes': dict(
        entry=0x8009bb80,
        range=(0x8009bb80, 0x800a7f00),
        adapter=None,
        sources=[],
        hooks={
            0x8051f560: ('model_shape_pass_bits_build', []),
            0x800ac0c0: ('event_listener_default', []),
            0x83c61ca0: ('cxa_guard_acquire', []),
            0x83c61cb0: ('cxa_guard_release', []),
            0x80828170: ('model_world_matrix_set_full', []),
            0x80a3dfc0: ('instance_member0_write', []),
            0x835b2450: ('instance_member_write', []),
            0x814e7dc0: ('shape_weights_write', []),
            0x8361fde0: ('cull_geometry_slot_alloc', []),
            0x8008f840: ('draw_elements_instanced', []),
            0x8051b050: ('model_scene_b90_update', []),
            0x8051b130: ('cull_occluder_aabb_test', []),
            0x83607670: ('item_part_box', []),
        },
        objects=[],
    ),
}
