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

@group(0) @binding(2) var columns : texture_2d<f32>;

fn toY(db : f32) -> f32 { return db / -120.0 * params.size.y; }

fn pointAt(x : i32, channel : i32) -> vec2f {
    let c = clamp(x, 0, i32(params.size.x) - 1);
    return vec2f(f32(x) + 0.5, toY(textureLoad(columns, vec2i(c, 0), 0)[channel]));
}

fn trace(p : vec2f, channel : i32) -> f32 {
    let x = i32(p.x);
    var nearest = 1.0e9;
    var a = pointAt(x - 3, channel);
    for (var k = -2; k <= 3; k++) {
        let b = pointAt(x + k, channel);
        let ab = b - a;
        let t = clamp(dot(p - a, ab) / dot(ab, ab), 0.0, 1.0);
        nearest = min(nearest, distance(p, a + ab * t));
        a = b;
    }
    return clamp(params.lineHalfWidth + 0.5 - nearest, 0.0, 1.0);
}

fn linePoint(line : i32, i : i32) -> vec2f {
    let pair = params.points[line * 8 + i / 2];
    return select(pair.xy, pair.zw, (i & 1) == 1);
}

fn contour(p : vec2f, line : i32) -> f32 {
    let h = params.lineHalfWidth;
    let count = i32(params.lineCount[line]);
    var nearest = 1.0e9;
    var a = linePoint(line, 0);
    for (var i = 1; i < count; i++) {
        let b = linePoint(line, i);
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
    return clamp(h + 0.5 - nearest, 0.0, 1.0) * params.lineAlpha[line];
}

@fragment
fn fs(@builtin(position) pos : vec4f) -> @location(0) vec4f {
    let p = pos.xy - params.origin;
    let values = textureLoad(columns, vec2i(i32(p.x), 0), 0);
    let reduction = textureLoad(columns, vec2i(i32(p.x), 1), 0).x;

    let underInput = clamp(p.y - toY(values.x) + 0.5, 0.0, 1.0);
    let underGated = clamp(p.y - toY(values.y) + 0.5, 0.0, 1.0);
    var c = params.colours[0].rgb;
    c = mix(c, params.colours[2].rgb, underInput);
    c = mix(c, params.colours[1].rgb, underGated);
    c = mix(c, params.colours[5].rgb, clamp(-toY(reduction) - p.y + 0.5, 0.0, 1.0));
    if (params.sidechainActive > 0.5) { c = mix(c, params.colours[3].rgb, trace(p, 3)); }
    c = mix(c, params.colours[4].rgb, trace(p, 2));

    let inside = clamp(p.x - params.lowX + 0.5, 0.0, 1.0) * clamp(params.highX - p.x + 0.5, 0.0, 1.0);
    c *= mix(0.35, 1.0, inside);

    for (var i = 0; i < 3; i++) {
        if (params.lineAlpha[i] > 0.0) { c = mix(c, params.colours[6 + i].rgb, contour(p, i)); }
    }
    return vec4f(c, 1.0);
}
