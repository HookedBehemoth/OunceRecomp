// (dlist_view_f.comp, dlist_view_u.comp, dlist_view_i.comp: the display-list viewer's view, vk_overlay.cpp) One level and
// layer of a texture the held frame writes or reads, drawn for the eye into an RGBA8 image: a region of the panel's view
// (zoomed and panned) or a thumbnail's cell. Each output pixel takes the texel under its centre (no filtering), as a float
// (a depth view, a float, unorm or snorm format) or as the integer its format holds (SAMPLER; BITS: a
// texel's bits, so that a NaN equals itself: the file that includes this one). The value is scaled: times mul (2^exposure), then lo..hi to 0..1; a depth (or stencil) value shows as grey; the
// channels not chosen are left out, one chosen alone shows as grey; float formats can be encoded as sRGB for the screen.
// With the before image (the same texture as it was before the step's command, its own copy) the pixels that differ are
// tinted magenta and the rest darkened, or the before image is shown instead. The stats: the chosen value's least and
// greatest (as float bits, non-negative), and with the before image the pixels that differ and their box; one invocation
// writes the pixel under the pointer as it is and as it was.
#extension GL_KHR_shader_subgroup_arithmetic : require
#extension GL_KHR_shader_subgroup_basic : require
layout(local_size_x = 8, local_size_y = 8) in;

layout(set = 0, binding = 0) uniform SAMPLER src;
layout(set = 0, binding = 1) uniform SAMPLER before;
layout(set = 0, binding = 2, rgba8) uniform writeonly image2D dst;
layout(set = 0, binding = 3, std430) buffer Out {
    uint lo, hi, changed, pad;
    ivec4 box;   // (x0, y0, x1, y1 of the pixels that differ)
    vec4 val;    // (the picked pixel now)
    vec4 bval;   // (and before)
} o;

layout(push_constant) uniform P {
    ivec4 rect;      // (the output region: x, y, w, h)
    vec4 map;        // (source pixel = map.xy + (output pixel + 0.5) * map.zw)
    ivec2 size;      // (the source's)
    ivec2 pick;      // (the picked pixel, -1: none)
    float lo, hi, mul, pad;
    uint flags;
} p;

const uint F_CHAN = 15u, F_GREY = 16u, F_DIFF = 32u, F_BEFORE = 64u, F_STATS = 128u, F_SRGB = 256u, F_NOIMAGE = 512u,
           F_PICK = 1024u;

vec4 fetch_src(ivec2 at) { return vec4(texelFetch(src, at, 0)); }
vec4 fetch_before(ivec2 at) { return vec4(texelFetch(before, at, 0)); }
bool differs(ivec2 at) { return any(notEqual(BITS(texelFetch(src, at, 0)), BITS(texelFetch(before, at, 0)))); }

vec3 srgb(vec3 c) { return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, greaterThan(c, vec3(0.0031308))); }

void main() {
    const ivec2 d = ivec2(gl_GlobalInvocationID.xy);
    if ((p.flags & F_PICK) != 0u && d == ivec2(0) && p.pick.x >= 0 && p.pick.y >= 0 && p.pick.x < p.size.x && p.pick.y < p.size.y) {
        o.val = fetch_src(p.pick);
        o.bval = fetch_before(p.pick);
    }
    if (d.x >= p.rect.z || d.y >= p.rect.w) return;
    const ivec2 s = ivec2(floor(p.map.xy + (vec2(d) + 0.5) * p.map.zw));
    const bool inside = s.x >= 0 && s.y >= 0 && s.x < p.size.x && s.y < p.size.y;
    vec4 v = vec4(0);
    bool diff = false;
    float stat = -1.0;
    if (inside) {
        v = (p.flags & F_BEFORE) != 0u ? fetch_before(s) : fetch_src(s);
        if ((p.flags & F_DIFF) != 0u) diff = differs(s);
        const uint ch = p.flags & F_CHAN;
        if ((p.flags & F_GREY) != 0u) stat = v.r;
        else {
            stat = -1e30;
            for (int c = 0; c < 4; c++)
                if ((ch & (1u << c)) != 0u) stat = max(stat, v[c]);
        }
    }
    if ((p.flags & F_STATS) != 0u) {
        const bool ok = inside && !isnan(stat) && !isinf(stat);
        const uint bits = ok ? floatBitsToUint(max(stat, 0.0)) : 0u;
        const uint lo = subgroupMin(ok ? bits : 0xffffffffu), hi = subgroupMax(bits);
        const uint n = subgroupAdd(diff ? 1u : 0u);
        const int x0 = subgroupMin(diff ? s.x : 0x7fffffff), y0 = subgroupMin(diff ? s.y : 0x7fffffff);
        const int x1 = subgroupMax(diff ? s.x : -1), y1 = subgroupMax(diff ? s.y : -1);
        if (subgroupElect()) {
            if (lo != 0xffffffffu) atomicMin(o.lo, lo);
            atomicMax(o.hi, hi);
            if (n != 0u) {
                atomicAdd(o.changed, n);
                atomicMin(o.box.x, x0), atomicMin(o.box.y, y0), atomicMax(o.box.z, x1), atomicMax(o.box.w, y1);
            }
        }
    }
    if ((p.flags & F_NOIMAGE) != 0u) return;
    vec3 c;
    if (!inside) {
        c = vec3(((d.x >> 3) + (d.y >> 3)) % 2 == 0 ? 0.10 : 0.14);   // (a checker outside the source)
    } else {
        const float span = p.hi - p.lo;
        const vec4 m = clamp((v * p.mul - p.lo) / (span != 0.0 ? span : 1.0), 0.0, 1.0);
        const uint ch = p.flags & F_CHAN;
        if ((p.flags & F_GREY) != 0u) c = vec3(m.r);
        else if (bitCount(ch) == 1) c = vec3(m[findLSB(ch)]);
        else c = vec3((ch & 1u) != 0u ? m.r : 0.0, (ch & 2u) != 0u ? m.g : 0.0, (ch & 4u) != 0u ? m.b : 0.0);
        if ((p.flags & F_SRGB) != 0u) c = srgb(c);
        if ((p.flags & F_DIFF) != 0u) c = diff ? mix(c, vec3(1.0, 0.0, 1.0), 0.55) : c * 0.3;
    }
    imageStore(dst, ivec2(p.rect.xy) + d, vec4(c, 1.0));
}
