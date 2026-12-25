// Matches ParamsData in Gpu::ToneRenderer. Lengths in pixels.
struct Params {
    size : vec2f,
    origin : vec2f,             // top left in the destination
    lowX : f32,
    highX : f32,
    zeroY : f32,                // 0 dB of the contour
    zeroHalfWidth : f32,
    lineHalfWidth : f32,
    lineCount : f32,            // points
    bandEdge : f32,
    outlineHalfWidth : f32,     // negative = no outline
    difference : f32,           // 1 = fill between input and output
    padding0 : f32,
    padding1 : f32,
    padding2 : f32,
    colours : array<vec4f, 8>,  // background, input, output, band, band edge, 0 dB line, contour, outline
    points : array<vec4f, 8>,   // 16 points, two per element
    levels : array<vec4f, 180>, // input, output, reduction: 240 values each
}
@group(0) @binding(0) var<uniform> params : Params;

@vertex
fn vs(@builtin(vertex_index) i : u32) -> @builtin(position) vec4f {
    return vec4f(f32(i & 1u) * 4.0 - 1.0, f32(i >> 1u) * 4.0 - 1.0, 0.0, 1.0);
}

fn level(curve : i32, i : i32) -> f32 { return params.levels[curve * 60 + i / 4][i % 4]; }

fn levelAt(curve : i32, x : f32) -> f32 {
    let position = clamp(x / params.size.x, 0.0, 1.0) * 239.0;
    let i = min(i32(position), 238);
    return mix(level(curve, i), level(curve, i + 1), position - f32(i));
}

fn linePoint(i : i32) -> vec2f {
    let pair = params.points[i / 2];
    return select(pair.xy, pair.zw, (i & 1) == 1);
}

// Kept inside at the top and bottom so the line is not cut
fn lineDistance(p : vec2f) -> f32 {
    let h = params.lineHalfWidth;
    let count = i32(params.lineCount);
    var nearest = 1.0e9;
    var a = linePoint(0);
    for (var i = 1; i < count; i++) {
        let b = linePoint(i);
        let ab = b - a;
        let t = clamp(dot(p - a, ab) / max(dot(ab, ab), 1.0e-6), 0.0, 1.0);
        nearest = min(nearest, distance(p, a + ab * t));
        if (p.x >= a.x && p.x < b.x) {
            let y = a.y + ab.y * (p.x - a.x) / ab.x;
            let edge = clamp(y, h, params.size.y - h);
            if (y != edge) { nearest = min(nearest, abs(p.y - edge)); }
        }
        a = b;
    }
    return nearest;
}

// Distance to the curve, corrected for slope
fn curveDistance(curve : i32, p : vec2f) -> f32 {
    let slope = 0.5 * (levelAt(curve, p.x + 1.0) - levelAt(curve, p.x - 1.0));
    return abs(p.y - levelAt(curve, p.x)) / sqrt(1.0 + slope * slope);
}

fn below(p : vec2f, y : f32) -> f32 { return clamp(p.y - y + 0.5, 0.0, 1.0); }
fn above(p : vec2f, y : f32) -> f32 { return clamp(y - p.y + 0.5, 0.0, 1.0); }

@fragment
fn fs(@builtin(position) pos : vec4f) -> @location(0) vec4f {
    let p = pos.xy - params.origin;
    let band = levelAt(2, p.x);

    var c = params.colours[0].rgb;
    c = mix(c, params.colours[1].rgb, below(p, levelAt(0, p.x)));
    let entered = levelAt(0, p.x);
    let left = levelAt(1, p.x);
    c = mix(c, params.colours[2].rgb, below(p, left));
    c = mix(c, params.colours[3].rgb, params.difference * below(p, min(entered, left)) * above(p, max(entered, left)));
    c = mix(c, params.colours[7].rgb, clamp(params.outlineHalfWidth + 0.5 - curveDistance(0, p), 0.0, 1.0));
    c = mix(c, params.colours[4].rgb, above(p, band));
    c = mix(c, params.colours[3].rgb, above(p, band - params.bandEdge));
    c = mix(c, params.colours[5].rgb, clamp(params.zeroHalfWidth + 0.5 - abs(p.y - params.zeroY), 0.0, 1.0));

    let inside = clamp(p.x - params.lowX + 0.5, 0.0, 1.0) * clamp(params.highX - p.x + 0.5, 0.0, 1.0);
    c *= mix(0.45, 1.0, inside);    // ToneScale::outsideRangeGain

    c = mix(c, params.colours[6].rgb, clamp(params.lineHalfWidth + 0.5 - lineDistance(p), 0.0, 1.0));
    return vec4f(c, 1.0);
}
