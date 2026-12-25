// One axis-aligned rect per instance. Destination pixels, premultiplied colours.
struct Globals {
    viewport : vec2f,
    padding : vec2f,
}
@group(0) @binding(0) var<uniform> globals : Globals;
@group(0) @binding(1) var glyphs : texture_2d<f32>;     // coverage (R8)

// Matches Gpu::Instance
struct VertexIn {
    @builtin(vertex_index) index : u32,
    @location(0) rect : vec4f,      // left, top, right, bottom
    @location(1) clip : vec4f,
    @location(2) colour : vec4f,
    // glyph: atlas position. rounded: radius. taper: half heights and alphas of both ends.
    @location(3) data : vec4f,
    @location(4) kind : u32,        // 0 rect, 1 glyph, 2 rounded, 3 taper
}

struct VertexOut {
    @builtin(position) position : vec4f,
    @location(0) @interpolate(flat) rect : vec4f,
    @location(1) @interpolate(flat) colour : vec4f,
    @location(2) @interpolate(flat) data : vec4f,
    @location(3) @interpolate(flat) kind : u32,
}

@vertex
fn vs(in : VertexIn) -> VertexOut {
    // Grow to cover fractional edges; the clip trims it
    let low = max(floor(in.rect.xy), in.clip.xy);
    let high = max(min(ceil(in.rect.zw), in.clip.zw), low);
    let p = mix(low, high, vec2f(f32(in.index & 1u), f32(in.index >> 1u)));

    var out : VertexOut;
    out.position = vec4f(p / globals.viewport * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0), 0.0, 1.0);
    out.rect = in.rect;
    out.colour = in.colour;
    out.data = in.data;
    out.kind = in.kind;
    return out;
}

@fragment
fn fs(in : VertexOut) -> @location(0) vec4f {
    let p = in.position.xy;
    if (in.kind == 1u) {
        return in.colour * textureLoad(glyphs, vec2i(floor(p - in.rect.xy) + in.data.xy), 0).r;
    }
    let centre = 0.5 * (in.rect.xy + in.rect.zw);
    let size = in.rect.zw - in.rect.xy;
    if (in.kind == 2u) {
        let radius = min(in.data.x, 0.5 * min(size.x, size.y));
        let q = abs(p - centre) - 0.5 * size + radius;
        let outside = length(max(q, vec2f(0.0))) + min(max(q.x, q.y), 0.0) - radius;
        return in.colour * clamp(0.5 - outside, 0.0, 1.0);
    }
    if (in.kind == 3u) {
        let t = clamp((p.x - in.rect.x) / size.x, 0.0, 1.0);
        let half = mix(in.data.x, in.data.y, t);
        let across = clamp(min(p.x + 0.5, in.rect.z) - max(p.x - 0.5, in.rect.x), 0.0, 1.0);
        return in.colour * across * clamp(half + 0.5 - abs(p.y - centre.y), 0.0, 1.0) * mix(in.data.z, in.data.w, t);
    }
    // Pixel coverage
    let covered = clamp(min(p + 0.5, in.rect.zw) - max(p - 0.5, in.rect.xy), vec2f(0.0), vec2f(1.0));
    return in.colour * covered.x * covered.y;
}
