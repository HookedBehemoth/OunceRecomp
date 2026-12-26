// (vk_draw.cpp clear_draw) the clear's colour, in the channels of the write mask
#version 460
layout(push_constant) uniform P { vec4 color; } p;
layout(location = 0) out vec4 color;

void main() {
    color = p.color;
}
