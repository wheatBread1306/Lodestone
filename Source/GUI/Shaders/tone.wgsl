// Matches ParamsData in Gpu::ToneRenderer. Lengths in pixels.
struct Params {
    size : vec2f,
    origin : vec2f,             // top left in the destination
    lowX : f32,
    highX : f32,
    zeroHalfWidth : f32,
    tint : f32,
    selected : vec4f,
    lineHalfWidth : vec4f,
    lineCount : vec4f,          // points
    colours : array<vec4f, 6>,
    points : array<vec4f, 24>,
    levels : array<vec4f, 60>,
}
@group(0) @binding(0) var<uniform> params : Params;

@vertex
fn vs(@builtin(vertex_index) i : u32) -> @builtin(position) vec4f {
    return vec4f(f32(i & 1u) * 4.0 - 1.0, f32(i >> 1u) * 4.0 - 1.0, 0.0, 1.0);
}

fn level(i : i32) -> f32 { return params.levels[i / 4][i % 4]; }

fn levelAt(x : f32) -> f32 {
    let position = clamp(x / params.size.x, 0.0, 1.0) * 239.0;
    let i = min(i32(position), 238);
    return mix(level(i), level(i + 1), position - f32(i));
}

fn linePoint(line : i32, i : i32) -> vec2f {
    let pair = params.points[line * 8 + i / 2];
    return select(pair.xy, pair.zw, (i & 1) == 1);
}

fn contour(p : vec2f, line : i32) -> vec2f {
    let count = i32(params.lineCount[line]);
    var nearest = 1.0e9;
    var height = linePoint(line, 0).y;
    var a = linePoint(line, 0);
    for (var i = 1; i < count; i++) {
        let b = linePoint(line, i);
        let ab = b - a;
        let t = clamp(dot(p - a, ab) / max(dot(ab, ab), 1.0e-6), 0.0, 1.0);
        nearest = min(nearest, distance(p, a + ab * t));
        if (p.x >= a.x && b.x > a.x) { height = a.y + ab.y * min((p.x - a.x) / ab.x, 1.0); }
        a = b;
    }
    return vec2f(nearest, height);
}

fn below(p : vec2f, y : f32) -> f32 { return clamp(p.y - y + 0.5, 0.0, 1.0); }

@fragment
fn fs(@builtin(position) pos : vec4f) -> @location(0) vec4f {
    let p = pos.xy - params.origin;
    let selected = i32(params.selected.x);
    let line = contour(p, selected);
    let middle = 0.5 * params.size.y;
    let shape = levelAt(p.x);

    var tinted = 0.0;
    if (params.tint < 0.5) { tinted = 1.0 - below(p, line.y); }
    else if (params.tint < 1.5) { tinted = clamp(shape - line.y + 0.5, 0.0, 1.0); }
    else { tinted = 1.0 - below(p, middle); }

    var c = params.colours[0].rgb;
    c = mix(c, mix(params.colours[1].rgb, params.colours[2].rgb, tinted), below(p, shape));
    c = mix(c, params.colours[3].rgb, clamp(params.zeroHalfWidth + 0.5 - abs(p.y - middle), 0.0, 1.0));

    let inside = clamp(p.x - params.lowX + 0.5, 0.0, 1.0) * clamp(params.highX - p.x + 0.5, 0.0, 1.0);
    c *= mix(0.45, 1.0, inside);    // ToneScale::outsideRangeGain

    for (var i = 0; i < 3; i++) {
        if (i != selected) {
            c = mix(c, params.colours[4].rgb, clamp(params.lineHalfWidth[i] + 0.5 - contour(p, i).x, 0.0, 1.0));
        }
    }
    c = mix(c, params.colours[5].rgb, clamp(params.lineHalfWidth[selected] + 0.5 - line.x, 0.0, 1.0));
    return vec4f(c, 1.0);
}
