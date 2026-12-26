# Uniform data

How the pools are backed is in [memory](../graphics/memory.md).

- **Object blocks** (`agl::UniformBlock`): the owner flips to its other copy right before it writes, so it never writes the
  copy bound last frame. Static models have one copy. The flips and writes are inlined in hundreds of the game's functions:
  no patch on one method sees them all.
- **The ring** (`agl::UniformRing`, 16 MB): data is complete when the call returns. Nothing fences it against the GPU; it
  lasts several hundred frames.
- **Inline updates:** the 2D's.

**Blocks are written after their binds are recorded** (camera, shape and skeleton), up to the frame's gate. Code that reads a
uniform's contents when a bind is recorded gets them wrong. About ten blocks a frame change between the submit and the gate's
signal, so the GPU must not start before the signal.

**A race in the game:** the next frame's calc jobs write material parameters (`ubo_param_dirty_write`) while the GPU draws,
about one write a frame.

## How far the GPU runs behind

Two copies are enough only while the GPU is at most one frame behind. `agl::DisplayFrame::EndWaitAndGate` ensures it: it waits for the
previous frame's fence, then signals the gate that the next frame's work waits for. Work behind the gate is held on the host
until then.
