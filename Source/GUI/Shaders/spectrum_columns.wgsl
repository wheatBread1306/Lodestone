struct Params {
    size : vec2f,
    binHz : f32,
    lastBin : f32,
    lowX : f32,
    highX : f32,
    lineHalfWidth : f32,
    sidechainActive : f32,
    origin : vec2f,
    padding : vec2f,
    lineAlpha : vec4f,
    lineCount : vec4f,          // points
    colours : array<vec4f, 9>,
    points : array<vec4f, 24>,
}
@group(0) @binding(0) var<uniform> params : Params;

@vertex
fn vs(@builtin(vertex_index) i : u32) -> @builtin(position) vec4f {
    return vec4f(f32(i & 1u) * 4.0 - 1.0, f32(i >> 1u) * 4.0 - 1.0, 0.0, 1.0);
}

@group(0) @binding(1) var<storage, read> bins : array<f32>;

const stride = 8200u;
const floorGain = 1.0e-7;
const maxBinsPerPixel = 64;

fn toDb(gain : vec4f) -> vec4f { return 6.0205999 * log2(max(gain, vec4f(floorGain))); }

fn levels(i : u32) -> vec4f {
    let input = bins[i];
    return vec4f(input, input * bins[3u * stride + i], bins[stride + i],
                 select(0.0, bins[2u * stride + i], params.sidechainActive > 0.5));
}

fn gains(i : u32) -> vec4f { return vec4f(bins[4u * stride + i]); }

fn levelsAt(b : f32) -> vec4f {
    let i = u32(b);
    return mix(toDb(levels(i)), toDb(levels(min(i + 1u, u32(params.lastBin)))), fract(b));
}

fn gainsAt(b : f32) -> vec4f {
    let i = u32(b);
    return mix(toDb(gains(i)), toDb(gains(min(i + 1u, u32(params.lastBin)))), fract(b));
}

fn binAt(x : f32) -> f32 { return 20.0 * exp2(x / params.size.x * 9.9657843) / params.binHz; }

@fragment
fn fs(@builtin(position) pos : vec4f) -> @location(0) vec4f {
    let wantLevels = pos.y < 1.0;
    let begin = binAt(floor(pos.x));
    if (params.binHz <= 0.0 || begin > params.lastBin) {
        return select(vec4f(0.0), vec4f(-140.0), wantLevels);
    }

    let end = min(binAt(floor(pos.x) + 1.0), params.lastBin);
    let first = i32(ceil(begin));
    let last = min(i32(floor(end)), first + maxBinsPerPixel - 1);
    if (wantLevels) {
        var peak = vec4f(0.0);
        for (var i = first; i <= last; i++) { peak = max(peak, levels(u32(i))); }
        return max(toDb(peak), max(levelsAt(begin), levelsAt(end)));
    }
    var lowest = vec4f(1.0);
    for (var i = first; i <= last; i++) { lowest = min(lowest, gains(u32(i))); }
    return -min(toDb(lowest), min(gainsAt(begin), gainsAt(end)));
}
