#version 450
// The display-list viewer's highlight (libs/src/vk/vk_draw.cpp draw_flat): a draw's coverage in flat magenta
layout(location = 0) out vec4 color;
void main() { color = vec4(1.0, 0.0, 1.0, 1.0); }
