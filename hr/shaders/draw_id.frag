// The comparator's draw ids (a check aid, ZOO-ONLY: the game has no such pass): the main view's prepass replayed with
// depth EQUAL and no depth write, each draw writing its trace number + 1 (pushed at byte 252) where its fragment lands on
// the prepass's final depth. The last draw to pass a pixel owns it, as the prepass's last writer there does
#version 460

layout(push_constant) uniform P {
    layout(offset = 252) uint id;
} p;

layout(location = 0) out uint id;

void main() { id = p.id; }
