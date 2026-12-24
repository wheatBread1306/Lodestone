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
    @location(3) atlas : vec2f,
    @location(4) isGlyph : u32,
}

struct VertexOut {
    @builtin(position) position : vec4f,
    @location(0) @interpolate(flat) rect : vec4f,
    @location(1) @interpolate(flat) colour : vec4f,
    @location(2) @interpolate(flat) atlas : vec2f,
    @location(3) @interpolate(flat) isGlyph : u32,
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
    out.atlas = in.atlas;
    out.isGlyph = in.isGlyph;
    return out;
}

@fragment
fn fs(in : VertexOut) -> @location(0) vec4f {
    let p = in.position.xy;
    if (in.isGlyph != 0u) {
        return in.colour * textureLoad(glyphs, vec2i(floor(p - in.rect.xy) + in.atlas), 0).r;
    }
    // Pixel coverage
    let covered = clamp(min(p + 0.5, in.rect.zw) - max(p - 0.5, in.rect.xy), vec2f(0.0), vec2f(1.0));
    return in.colour * covered.x * covered.y;
}
