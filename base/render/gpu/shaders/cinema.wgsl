// Optional cinematic HDR post-processing passes (zr_cinema.cpp): physical HDR depth-of-field bokeh
// and compact anamorphic lens flare. Each program is a section of this file, from the line that
// names it (four dashes, the word program and its name) to the next such line, placed after the
// shared header before the first section. All programs share uniform block 0
// (ZR_GPU_IMAGE_UNIFORM_BYTES = 16 vec4f) and linear clamp sampler at 1.

struct Params {
    p: array<vec4f, 16>,
}
@group(0) @binding(0) var<uniform> u: Params;
@group(0) @binding(1) var linear_clamp: sampler;

const PI: f32 = 3.14159265;
const TAU: f32 = 6.28318530;

// Interleaved gradient noise (Jimenez 2014): 0 to 1.
fn gradient_noise(p: vec2f) -> f32 {
    return fract(52.9829189 * fract(dot(floor(p), vec2f(0.06711056, 0.00583715))));
}

fn luma_rec709(c: vec3f) -> f32 {
    return dot(c, vec3f(0.2126, 0.7152, 0.0722));
}

fn finite_clamp(v: f32, hi: f32) -> f32 {
    if (!(v >= 0.0) || !(v < hi)) {
        return select(0.0, hi, v >= hi);
    }
    return v;
}

fn sanitize_rgb(c: vec3f) -> vec3f {
    return vec3f(finite_clamp(c.r, 64.0), finite_clamp(c.g, 64.0), finite_clamp(c.b, 64.0));
}

fn sanitize_alpha(a: f32) -> f32 {
    return finite_clamp(a, 1.0);
}

// Extended sRGB <-> linear light conversions (handles HDR values > 1.0 smoothly) so additive
// lens flare and HDR tone mapping operate physically without lifting dark shadows.
fn srgb_to_linear_ext(c: vec3f) -> vec3f {
    let x = max(c, vec3f(0.0));
    return select(pow((x + vec3f(0.055)) / 1.055, vec3f(2.4)), x * (1.0 / 12.92), x <= vec3f(0.04045));
}

fn linear_to_srgb_ext(c: vec3f) -> vec3f {
    let x = max(c, vec3f(0.0));
    return select(1.055 * pow(x, vec3f(1.0 / 2.4)) - vec3f(0.055), x * 12.92, x <= vec3f(0.0031308));
}

// Linear view distance from stored reversed-Z depth (D / 2^24): k / (D - c), 0 for sky/far.
fn view_distance(stored: f32, k: f32, c: f32) -> f32 {
    let d = stored * 16777216.0 - c;
    if (abs(d) < 1e-3) {
        return 0.0;
    }
    let z = k / d;
    return select(0.0, z, z > 0.0);
}

// Physical thin-lens Circle of Confusion in half-res pixels (far background only, >= 0).
// Controlled characters, mechas, near-camera geometry, nearby speakers, and everything within
// max(f_dist * 2.2, f_dist + 3.0, 4.5) stay 100% razor sharp; blur ramps gently only in the
// distant background so close-up cutscenes never blur nearby subjects or walls right behind them.
fn signed_coc(z: f32, focus_dist: f32, max_coc: f32, aperture_scale: f32, strength: f32) -> f32 {
    if (strength <= 1e-4 || focus_dist <= 1e-3) {
        return 0.0;
    }
    if (z <= 0.0) {
        // Sky / far background: softly blurred when focusing on near or mid-range subjects.
        let sky_fade = 1.0 - smoothstep(14.0, 38.0, focus_dist);
        return max_coc * 0.55 * sky_fade * strength;
    }
    let f_dist = max(focus_dist, 0.20);
    let sharp_end = max(max(f_dist * 2.2, f_dist + 3.0), 4.5);
    if (z <= sharp_end) {
        return 0.0;
    }
    let excess = (z - sharp_end) / max(z, 1.0);
    return clamp(excess * aperture_scale * strength, 0.0, max_coc);
}

// ---- program cs_dof_autofocus
// Single-workgroup (8x8) center-weighted smart auto-focus prioritizing character/object pixels
// (base.a > 0.75) with temporal smoothing across frames in a 1x1 RGBA16F state texture.
// p[0]: (k, c, full_w, full_h)
// p[1]: (region.x0, region.y0, region.x1, region.y1)
// p[2]: (cut, dt, dof_mode, cutscene_hint)
@group(0) @binding(2) var depth_full: texture_2d<f32>;
@group(0) @binding(3) var base_full: texture_2d<f32>;
@group(0) @binding(4) var focus_prev: texture_2d<f32>;
@group(0) @binding(5) var focus_out: texture_storage_2d<rgba16float, write>;

var<workgroup> sh_in_z: array<f32, 64>;
var<workgroup> sh_in_char: array<f32, 64>;
var<workgroup> sh_out_z: array<f32, 64>;
var<workgroup> sh_out_char: array<f32, 64>;
var<workgroup> sh_in_mean: array<f32, 64>;
var<workgroup> sh_in_cnt: array<f32, 64>;
var<workgroup> sh_out_mean: array<f32, 64>;
var<workgroup> sh_out_cnt: array<f32, 64>;

@compute @workgroup_size(8, 8, 1)
fn cs_dof_autofocus(@builtin(local_invocation_id) lid: vec3u) {
    let idx = lid.y * 8u + lid.x;
    let full_size = vec2i(u.p[0].zw);
    let reg_min = u.p[1].xy;
    let reg_max = u.p[1].zw;
    let reg_mid = (reg_min + reg_max) * 0.5;
    let reg_span = max(reg_max - reg_min, vec2f(1.0));
    let base_dims = vec2i(textureDimensions(base_full));
    let base_scale = vec2f(base_dims) / max(u.p[0].zw, vec2f(1.0));

    // 8x8 coordinates sampled on TWO grids:
    // 1. Center/lower-center AF grid (u in [0.36, 0.64], v in [0.32, 0.80]) covering where the
    //    controlled character / mecha sits in 3rd-person fields, battles, and cutscenes.
    // 2. Wide rule-of-thirds frame (94% W x 72% H) to catch off-center close-up speakers.
    let g_unit = (vec2f(f32(lid.x), f32(lid.y)) + 0.5) / 8.0;
    let g = g_unit * 2.0 - 1.0;

    let inner_uv = vec2f(mix(0.36, 0.64, g_unit.x), mix(0.32, 0.80, g_unit.y));
    let pos_in = reg_min + inner_uv * reg_span;
    let at_in = clamp(vec2i(pos_in), vec2i(0), full_size - vec2i(1));
    let z_in = view_distance(textureLoad(depth_full, at_in, 0).r, u.p[0].x, u.p[0].y);
    let bat_in = clamp(vec2i(vec2f(at_in) * base_scale), vec2i(0), base_dims - vec2i(1));
    let ba_in = textureLoad(base_full, bat_in, 0).a;
    let ok_in = z_in > 0.75 && z_in < 500.0;
    sh_in_z[idx] = select(0.0, z_in, ok_in);
    sh_in_char[idx] = select(0.0, 1.0, ok_in && ba_in > 0.75);

    let pos_out = reg_mid + g * (reg_span * vec2f(0.47, 0.36));
    let at_out = clamp(vec2i(pos_out), vec2i(0), full_size - vec2i(1));
    let z_out = view_distance(textureLoad(depth_full, at_out, 0).r, u.p[0].x, u.p[0].y);
    let bat_out = clamp(vec2i(vec2f(at_out) * base_scale), vec2i(0), base_dims - vec2i(1));
    let ba_out = textureLoad(base_full, bat_out, 0).a;
    let ok_out = z_out > 0.75 && z_out < 500.0;
    sh_out_z[idx] = select(0.0, z_out, ok_out);
    sh_out_char[idx] = select(0.0, 1.0, ok_out && ba_out > 0.75);
    workgroupBarrier();

    // Parallelize the 64x64 cluster scans across all 64 workgroup threads.
    var my_in_cnt = 0.0;
    var my_in_mean = 1e6;
    if (sh_in_char[idx] >= 0.5) {
        let zi = sh_in_z[idx];
        let tol = zi * 0.20 + 0.20;
        var zsum = 0.0;
        for (var j = 0u; j < 64u; j = j + 1u) {
            if (sh_in_char[j] >= 0.5 && abs(sh_in_z[j] - zi) <= tol) {
                my_in_cnt = my_in_cnt + 1.0;
                zsum = zsum + sh_in_z[j];
            }
        }
        my_in_mean = zsum / max(my_in_cnt, 1.0);
    }
    sh_in_cnt[idx] = my_in_cnt;
    sh_in_mean[idx] = my_in_mean;

    var my_out_cnt = 0.0;
    var my_out_mean = 1e6;
    if (sh_out_char[idx] >= 0.5) {
        let zi = sh_out_z[idx];
        let tol = zi * 0.22 + 0.20;
        var zsum = 0.0;
        for (var j = 0u; j < 64u; j = j + 1u) {
            if (sh_out_char[j] >= 0.5 && abs(sh_out_z[j] - zi) <= tol) {
                my_out_cnt = my_out_cnt + 1.0;
                zsum = zsum + sh_out_z[j];
            }
        }
        my_out_mean = zsum / max(my_out_cnt, 1.0);
    }
    sh_out_cnt[idx] = my_out_cnt;
    sh_out_mean[idx] = my_out_mean;
    workgroupBarrier();

    if (idx == 0u) {
        let prev = textureLoad(focus_prev, vec2i(0, 0), 0);
        let prev_valid = prev.w > 0.5 && u.p[2].x < 0.5;

        var in_cluster_z = 1e6;
        var in_cluster_cnt = 0.0;
        var in_cluster_found = false;
        var in_single_z = 1e6;
        var out_cluster_z = 1e6;
        var out_cluster_cnt = 0.0;
        var out_cluster_found = false;
        var out_single_z = 1e6;
        for (var i = 0u; i < 64u; i = i + 1u) {
            if (sh_in_char[i] >= 0.5) {
                in_single_z = min(in_single_z, sh_in_z[i]);
                if (sh_in_cnt[i] >= 2.0 && sh_in_mean[i] < in_cluster_z) {
                    in_cluster_z = sh_in_mean[i];
                    in_cluster_cnt = sh_in_cnt[i];
                    in_cluster_found = true;
                }
            }
            if (sh_out_char[i] >= 0.5) {
                out_single_z = min(out_single_z, sh_out_z[i]);
                if (sh_out_cnt[i] >= 2.0 && sh_out_mean[i] < out_cluster_z) {
                    out_cluster_z = sh_out_mean[i];
                    out_cluster_cnt = sh_out_cnt[i];
                    out_cluster_found = true;
                }
            }
        }

        var best_z = 0.0;
        var has_focus = false;
        if (in_cluster_found) {
            best_z = in_cluster_z;
            has_focus = true;
            if (in_cluster_cnt < 3.0 && out_cluster_found && out_cluster_cnt >= 4.0 &&
                out_cluster_z < in_cluster_z * 0.70) {
                best_z = out_cluster_z;
            }
        } else if (out_cluster_found) {
            best_z = out_cluster_z;
            has_focus = true;
        } else if (in_single_z < 500.0) {
            best_z = in_single_z;
            has_focus = true;
        } else if (out_single_z < 500.0) {
            best_z = out_single_z;
            has_focus = true;
        } else {
            // Zone 3: Center/lower-center scenery fallback when no character is present.
            var cnt = 0.0;
            var zsum = 0.0;
            for (var i = 0u; i < 64u; i = i + 1u) {
                let zi = sh_in_z[i];
                if (zi > 0.0) {
                    cnt = cnt + 1.0;
                    zsum = zsum + zi;
                }
            }
            if (cnt > 0.0) {
                best_z = zsum / cnt;
                has_focus = true;
            }
        }

        has_focus = has_focus && best_z > 0.35;
        let raw_focus = select(0.0, best_z, has_focus);

        let dt = clamp(u.p[2].y, 0.001, 0.25);
        let smooth_k = 1.0 - exp(-dt * 6.0);
        var focus_dist = raw_focus;
        if (has_focus && prev_valid && prev.x > 0.05) {
            focus_dist = mix(prev.x, raw_focus, smooth_k);
        } else if (!has_focus && prev_valid) {
            focus_dist = prev.x;
        }

        var target_active = 0.0;
        if (has_focus) {
            if (u.p[2].z >= 1.5) {
                // ZR_DOF_ON: always active.
                target_active = 1.0;
            } else {
                // ZR_DOF_CUTSCENES: letterbox/narrow cutscene FOV hint OR true close-up (< 2.2 units);
                // never activates on standard field (3.5..10m) or battle cameras.
                let close_up = 1.0 - smoothstep(1.6, 2.3, focus_dist);
                target_active = max(u.p[2].w, close_up);
            }
        }

        var active_strength = target_active;
        if (!has_focus && prev_valid) {
            active_strength = prev.y * 0.85;
            if (active_strength < 0.005) {
                active_strength = 0.0;
            }
        } else if (prev_valid) {
            active_strength = mix(prev.y, target_active, 1.0 - exp(-dt * 5.0));
        }

        let out_valid = has_focus || (prev_valid && active_strength > 0.0);
        textureStore(focus_out, vec2i(0, 0),
                     vec4f(finite_clamp(focus_dist, 500.0),
                           finite_clamp(active_strength, 1.0),
                           finite_clamp(raw_focus, 500.0),
                           select(0.0, 1.0, out_valid)));
    }
}

// ---- program cs_dof_coc
// Adaptive-res HDR color + signed Circle-of-Confusion preparation with foreground-safe full-block
// downsampling across all ddiv x ddiv pixels (prevents motion aliasing at 1440p/4K).
// p[0]: (k, c, full_w, full_h)
// p[1]: (region.x0, region.y0, region.x1, region.y1)
// p[2]: (max_coc, aperture_scale, dof_div, res_scale)
@group(0) @binding(2) var src_color: texture_2d<f32>;
@group(0) @binding(3) var depth_full: texture_2d<f32>;
@group(0) @binding(4) var focus_tex: texture_2d<f32>;
@group(0) @binding(5) var coc_out: texture_storage_2d<rgba16float, write>;

@compute @workgroup_size(16, 16, 1)
fn cs_dof_coc(@builtin(global_invocation_id) gid: vec3u) {
    let h_dims = vec2i(textureDimensions(coc_out));
    let q = vec2i(gid.xy);
    if (q.x >= h_dims.x || q.y >= h_dims.y) {
        return;
    }
    let focus = textureLoad(focus_tex, vec2i(0, 0), 0);
    let strength = focus.y;
    if (strength < 0.005) {
        return;
    }
    let ddiv = clamp(i32(u.p[2].z + 0.5), 2, 4);
    let center = vec2f(q * ddiv) + vec2f(f32(ddiv) * 0.5);
    if (u.p[1].z <= u.p[1].x || u.p[1].w <= u.p[1].y ||
        center.x < u.p[1].x || center.y < u.p[1].y ||
        center.x > u.p[1].z || center.y > u.p[1].w) {
        textureStore(coc_out, q, vec4f(0.0, 0.0, 0.0, 0.0));
        return;
    }

    let full_last = vec2i(u.p[0].zw) - vec2i(1);
    let reg_min = clamp(vec2i(floor(u.p[1].xy)), vec2i(0), full_last);
    let reg_max = clamp(vec2i(ceil(u.p[1].zw)) - vec2i(1), reg_min, full_last);
    let focus_dist = focus.x;
    let max_coc = u.p[2].x;
    let aperture = u.p[2].y;
    let res_scale = select(max(max_coc / 2.6, 0.5), u.p[2].w, u.p[2].w > 0.0);

    var cocs: array<f32, 16>;
    var max_c = 0.0;
    let base = q * ddiv;
    let inv_count = 1.0 / f32(ddiv * ddiv);
    for (var j = 0; j < ddiv; j = j + 1) {
        for (var i = 0; i < ddiv; i = i + 1) {
            let idx = j * ddiv + i;
            let p = clamp(base + vec2i(i, j), reg_min, reg_max);
            let z = view_distance(textureLoad(depth_full, p, 0).r, u.p[0].x, u.p[0].y);
            let coc = signed_coc(z, focus_dist, max_coc, aperture, strength);
            cocs[idx] = coc;
            max_c = max(max_c, coc);
        }
    }
    if (max_c <= 0.0) {
        // All samples in the block are in the sharp focus zone: box-average for clean anti-aliased
        // downsampling without point-sampling shimmer in motion.
        var s_sum = vec3f(0.0);
        for (var j = 0; j < ddiv; j = j + 1) {
            for (var i = 0; i < ddiv; i = i + 1) {
                let p = clamp(base + vec2i(i, j), reg_min, reg_max);
                s_sum = s_sum + sanitize_rgb(textureLoad(src_color, p, 0).rgb);
            }
        }
        textureStore(coc_out, q, vec4f(sanitize_rgb(s_sum * inv_count), 0.0));
        return;
    }

    var c_sum = vec3f(0.0);
    var w_sum = 0.0;
    var coc_sum = 0.0;
    var coc_w_sum = 0.0;
    for (var j = 0; j < ddiv; j = j + 1) {
        for (var i = 0; i < ddiv; i = i + 1) {
            let idx = j * ddiv + i;
            let p = clamp(base + vec2i(i, j), reg_min, reg_max);
            let col = sanitize_rgb(textureLoad(src_color, p, 0).rgb);
            let coc = cocs[idx];
            let norm_c = coc / res_scale;
            // Inverse-luma Karis-like weight prevents extreme single-pixel HDR fireflies while
            // preserving genuine HDR bokeh highlights; resolution-independent CoC affinity blocks
            // sharp foreground bleed into background cells.
            let karis = 1.0 / (1.0 + luma_rec709(col) * 0.12);
            let aff = smoothstep(0.0, 1.0, norm_c) + 0.002;
            let w = karis * aff;
            c_sum = c_sum + col * w;
            w_sum = w_sum + w;
            coc_sum = coc_sum + coc * aff;
            coc_w_sum = coc_w_sum + aff;
        }
    }
    let rgb = sanitize_rgb(c_sum / max(w_sum, 1e-5));
    let out_coc = coc_sum / max(coc_w_sum, 1e-5);
    textureStore(coc_out, q, vec4f(rgb, clamp(out_coc, 0.0, max_coc)));
}

// ---- program cs_dof_bokeh
// Adaptive-res physical circular Vogel-disk bokeh gather with foreground silhouette protection,
// smooth onset out of center_rgb, and CoC preservation in alpha for bilateral composite upsampling.
// p[0]: (hw, hh, max_coc, radius_scale)
// p[1]: (reg_u0, reg_v0, reg_u1, reg_v1) inset sub-res UV bounds inside the active viewport
// p[2]: (res_scale, 0, 0, 0)
@group(0) @binding(2) var coc_tex: texture_2d<f32>;
@group(0) @binding(3) var focus_tex: texture_2d<f32>;
@group(0) @binding(4) var bokeh_out: texture_storage_2d<rgba16float, write>;

const BOKEH_TAPS: i32 = 24;
const BOKEH_DISK = array<vec3f, 24>(
    vec3f( 0.0523043,  0.1345273, 0.1443376),
    vec3f(-0.2241957, -0.1106177, 0.2500000),
    vec3f( 0.3098853, -0.0902095, 0.3227486),
    vec3f(-0.1982646,  0.3263809, 0.3818813),
    vec3f(-0.0842176, -0.4247439, 0.4330127),
    vec3f( 0.3858449,  0.2833556, 0.4787136),
    vec3f(-0.5173730,  0.0562004, 0.5204165),
    vec3f( 0.3690125, -0.4199164, 0.5590170),
    vec3f( 0.0122971,  0.5949920, 0.5951190),
    vec3f(-0.4344820, -0.4550371, 0.6291529),
    vec3f( 0.6599594,  0.0441992, 0.6614378),
    vec3f(-0.5405251,  0.4324341, 0.6922187),
    vec3f( 0.1109936, -0.7131015, 0.7216878),
    vec3f( 0.4155362,  0.6243634, 0.7500000),
    vec3f(-0.7546418, -0.1862320, 0.7772816),
    vec3f( 0.7053809, -0.3850599, 0.8036376),
    vec3f(-0.2682784,  0.7845551, 0.8291562),
    vec3f(-0.3420560, -0.7824093, 0.8539126),
    vec3f( 0.8027281,  0.3556135, 0.8779711),
    vec3f(-0.8543139,  0.2874852, 0.9013878),
    vec3f( 0.4467845, -0.8090428, 0.9242114),
    vec3f( 0.2222866,  0.9200120, 0.9464847),
    vec3f(-0.8034231, -0.5403807, 0.9682458),
    vec3f( 0.9784863, -0.1474152, 0.9895285),
);

const BOKEH_TAPS_8: i32 = 8;
const BOKEH_DISK_8 = array<vec3f, 8>(
    vec3f( 0.2500000,  0.0000000, 0.2500000),
    vec3f(-0.3192901,  0.2924959, 0.4330127),
    vec3f( 0.0488725, -0.5568765, 0.5590170),
    vec3f( 0.4024445,  0.5249176, 0.6614378),
    vec3f(-0.7385351, -0.1306365, 0.7500000),
    vec3f( 0.6996049, -0.4450314, 0.8291562),
    vec3f(-0.2340042,  0.8704838, 0.9013878),
    vec3f(-0.4462713, -0.8592682, 0.9682458),
);

const BOKEH_TAPS_16: i32 = 16;
const BOKEH_DISK_16 = array<vec3f, 16>(
    vec3f( 0.1767767,  0.0000000, 0.1767767),
    vec3f(-0.2257722,  0.2068258, 0.3061862),
    vec3f( 0.0345581, -0.3937712, 0.3952847),
    vec3f( 0.2845712,  0.3711728, 0.4677072),
    vec3f(-0.5222232, -0.0923739, 0.5303301),
    vec3f( 0.4946954, -0.3146847, 0.5863020),
    vec3f(-0.1654659,  0.6155250, 0.6373774),
    vec3f(-0.3155615, -0.6075944, 0.6846532),
    vec3f( 0.6846422,  0.2500302, 0.7288690),
    vec3f(-0.7122561,  0.2940090, 0.7705518),
    vec3f( 0.3433545, -0.7337286, 0.8100926),
    vec3f( 0.2537302,  0.8089320, 0.8477912),
    vec3f(-0.7647459, -0.4431859, 0.8838835),
    vec3f( 0.8971340, -0.1972324, 0.9185587),
    vec3f(-0.5475069,  0.7787722, 0.9519716),
    vec3f(-0.1264868, -0.9760897, 0.9842510),
);

@compute @workgroup_size(16, 16, 1)
fn cs_dof_bokeh(@builtin(global_invocation_id) gid: vec3u) {
    let h_dims = vec2i(textureDimensions(bokeh_out));
    let q = vec2i(gid.xy);
    if (q.x >= h_dims.x || q.y >= h_dims.y) {
        return;
    }
    let strength = textureLoad(focus_tex, vec2i(0, 0), 0).y;
    if (strength < 0.005) {
        return;
    }
    let inv_size = 1.0 / max(u.p[0].xy, vec2f(1.0));
    let uv = (vec2f(q) + 0.5) * inv_size;
    let reg_uv_min = u.p[1].xy;
    let reg_uv_max = max(reg_uv_min, u.p[1].zw);
    if (uv.x < reg_uv_min.x - 0.25 * inv_size.x || uv.y < reg_uv_min.y - 0.25 * inv_size.y ||
        uv.x > reg_uv_max.x + 0.25 * inv_size.x || uv.y > reg_uv_max.y + 0.25 * inv_size.y) {
        textureStore(bokeh_out, q, vec4f(0.0, 0.0, 0.0, 0.0));
        return;
    }

    let center = textureLoad(coc_tex, q, 0);
    let center_rgb = center.rgb;
    let center_coc = center.a;

    let max_coc = u.p[0].z;
    let res_scale = select(max(max_coc / 2.6, 0.5), u.p[2].x, u.p[2].x > 0.0);
    let norm_coc = center_coc / res_scale;
    let gather_r = min(center_coc * 1.15, max_coc + 0.5 * res_scale);
    let radius_scale = select(1.0, u.p[0].w, u.p[0].w > 0.0);
    let texel_r = gather_r * radius_scale;
    let stored_coc = clamp(center_coc, 0.0, max_coc);
    if (norm_coc <= 0.05 || texel_r <= 0.12) {
        textureStore(bokeh_out, q, vec4f(sanitize_rgb(center_rgb), stored_coc));
        return;
    }

    let angle_off = gradient_noise(vec2f(q)) * TAU;
    let ca = cos(angle_off);
    let sa = sin(angle_off);
    let scale_uv = texel_r * inv_size;
    let coc_thresh = center_coc - 0.6 * res_scale;
    let cover_half = 0.85 * res_scale;
    var bg_acc = center_rgb * 0.5;
    var bg_w = 0.5;

    if (texel_r <= 1.5) {
        for (var i = 0; i < BOKEH_TAPS_8; i = i + 1) {
            let d = BOKEH_DISK_8[i];
            let tap_r = d.z * gather_r;
            let offset_uv = vec2f(d.x * ca - d.y * sa, d.x * sa + d.y * ca) * scale_uv;
            let tap_uv = clamp(uv + offset_uv, reg_uv_min, reg_uv_max);
            let s = textureSampleLevel(coc_tex, linear_clamp, tap_uv, 0.0);
            let s_coc = s.a;
            if (s_coc >= coc_thresh) {
                let cover = smoothstep(tap_r - cover_half, tap_r + cover_half, s_coc);
                let w = cover * smoothstep(0.0, res_scale, s_coc);
                bg_acc = bg_acc + s.rgb * w;
                bg_w = bg_w + w;
            }
        }
    } else if (texel_r <= 4.0) {
        for (var i = 0; i < BOKEH_TAPS_16; i = i + 1) {
            let d = BOKEH_DISK_16[i];
            let tap_r = d.z * gather_r;
            let offset_uv = vec2f(d.x * ca - d.y * sa, d.x * sa + d.y * ca) * scale_uv;
            let tap_uv = clamp(uv + offset_uv, reg_uv_min, reg_uv_max);
            let s = textureSampleLevel(coc_tex, linear_clamp, tap_uv, 0.0);
            let s_coc = s.a;
            if (s_coc >= coc_thresh) {
                let cover = smoothstep(tap_r - cover_half, tap_r + cover_half, s_coc);
                let w = cover * smoothstep(0.0, res_scale, s_coc);
                bg_acc = bg_acc + s.rgb * w;
                bg_w = bg_w + w;
            }
        }
    } else {
        for (var i = 0; i < BOKEH_TAPS; i = i + 1) {
            let d = BOKEH_DISK[i];
            let tap_r = d.z * gather_r;
            let offset_uv = vec2f(d.x * ca - d.y * sa, d.x * sa + d.y * ca) * scale_uv;
            let tap_uv = clamp(uv + offset_uv, reg_uv_min, reg_uv_max);
            let s = textureSampleLevel(coc_tex, linear_clamp, tap_uv, 0.0);
            let s_coc = s.a;
            if (s_coc >= coc_thresh) {
                let cover = smoothstep(tap_r - cover_half, tap_r + cover_half, s_coc);
                let w = cover * smoothstep(0.0, res_scale, s_coc);
                bg_acc = bg_acc + s.rgb * w;
                bg_w = bg_w + w;
            }
        }
    }

    let bg_rgb = bg_acc / max(bg_w, 1e-5);
    let onset = smoothstep(0.05, 0.65, norm_coc) * smoothstep(0.12, 0.75, texel_r);
    let out_rgb = mix(center_rgb, bg_rgb, onset);
    textureStore(bokeh_out, q, vec4f(sanitize_rgb(out_rgb), stored_coc));
}

// ---- program cs_dof_composite
// Full-res DoF composite preserving sharp foreground silhouettes and exact alpha.
// p[0]: (k, c, full_w, full_h)
// p[1]: (region.x0, region.y0, region.x1, region.y1)
// p[2]: (max_coc, aperture_scale, res_scale, 0)
@group(0) @binding(2) var src_color: texture_2d<f32>;
@group(0) @binding(3) var depth_full: texture_2d<f32>;
@group(0) @binding(4) var bokeh_tex: texture_2d<f32>;
@group(0) @binding(5) var focus_tex: texture_2d<f32>;
@group(0) @binding(6) var dst_color: texture_storage_2d<rgba16float, write>;

@compute @workgroup_size(8, 8, 1)
fn cs_dof_composite(@builtin(global_invocation_id) gid: vec3u) {
    let dims = vec2i(textureDimensions(dst_color));
    let p = vec2i(gid.xy);
    if (p.x >= dims.x || p.y >= dims.y) {
        return;
    }
    let own = textureLoad(src_color, p, 0);
    let own_rgb = sanitize_rgb(own.rgb);
    let own_a = sanitize_alpha(own.a);

    let focus = textureLoad(focus_tex, vec2i(0, 0), 0);
    let strength = focus.y;
    let t = vec2f(p) + 0.5;
    if (strength < 0.005 || t.x < u.p[1].x || t.y < u.p[1].y || t.x > u.p[1].z || t.y > u.p[1].w) {
        textureStore(dst_color, p, vec4f(own_rgb, own_a));
        return;
    }

    let z = view_distance(textureLoad(depth_full, p, 0).r, u.p[0].x, u.p[0].y);
    let full_coc = signed_coc(z, focus.x, u.p[2].x, u.p[2].y, strength);
    let res_scale = select(max(u.p[2].x / 2.6, 0.5), u.p[2].z, u.p[2].z > 0.0);
    let norm_coc = full_coc / res_scale;
    // Far-background-only blur strictly gated by resolution-independent full-res CoC so controlled
    // characters, mechas, and near-camera geometry stay 100% razor sharp with zero halos.
    let bg_blend = smoothstep(0.40, 2.55, norm_coc);
    if (bg_blend <= 1e-4) {
        textureStore(dst_color, p, vec4f(own_rgb, own_a));
        return;
    }
    let h_dims_i = vec2i(textureDimensions(bokeh_tex));
    let h_last = max(h_dims_i - vec2i(1), vec2i(0));
    let q_min = clamp(vec2i(ceil((u.p[1].xy - vec2f(1.0)) * 0.5)), vec2i(0), h_last);
    let q_max = clamp(vec2i(floor((u.p[1].zw - vec2f(1.0)) * 0.5)), q_min, h_last);
    let b_pos = clamp(t * 0.5 - vec2f(0.5), vec2f(q_min), vec2f(q_max));
    let b0 = vec2i(floor(b_pos));
    let bf = clamp(b_pos - vec2f(b0), vec2f(0.0), vec2f(1.0));
    var b_sum = vec3f(0.0);
    var bw_sum = 0.0;
    for (var j = 0; j < 2; j = j + 1) {
        let wy = select(1.0 - bf.y, bf.y, j == 1);
        for (var i = 0; i < 2; i = i + 1) {
            let wx = select(1.0 - bf.x, bf.x, i == 1);
            let c = clamp(b0 + vec2i(i, j), q_min, q_max);
            let s = textureLoad(bokeh_tex, c, 0);
            let s_norm = s.a / res_scale;
            let coc_diff = abs(s_norm - norm_coc);
            let w_coc = exp(-coc_diff * coc_diff * 1.5) * (smoothstep(0.0, 0.25, s_norm) + 0.005);
            let w = (wx * wy) * (w_coc + 1e-4);
            b_sum = b_sum + sanitize_rgb(s.rgb) * w;
            bw_sum = bw_sum + w;
        }
    }
    let bokeh_rgb = sanitize_rgb(b_sum / max(bw_sum, 1e-5));

    let out_rgb = sanitize_rgb(mix(own_rgb, bokeh_rgb, bg_blend));
    textureStore(dst_color, p, vec4f(out_rgb, own_a));
}

// ---- program cs_flare_extract
// Quarter-res HDR highlight extraction for compact anamorphic lens flare (luma_lin > threshold).
// p[0]: (qw, qh, threshold, max_clamp)
// p[1]: (reg_u0, reg_v0, reg_u1, reg_v1)
@group(0) @binding(2) var src_color: texture_2d<f32>;
@group(0) @binding(3) var flare_out: texture_storage_2d<rgba16float, write>;

@compute @workgroup_size(8, 8, 1)
fn cs_flare_extract(@builtin(global_invocation_id) gid: vec3u) {
    let q_dims = vec2i(textureDimensions(flare_out));
    let q = vec2i(gid.xy);
    if (q.x >= q_dims.x || q.y >= q_dims.y) {
        return;
    }
    let inv_q = 1.0 / max(u.p[0].xy, vec2f(1.0));
    let base_uv = (vec2f(q) + 0.5) * inv_q;
    let reg_min = u.p[1].xy;
    let reg_max = u.p[1].zw;
    if (reg_max.x <= reg_min.x || reg_max.y <= reg_min.y ||
        any(base_uv < reg_min) || any(base_uv > reg_max)) {
        textureStore(flare_out, q, vec4f(0.0));
        return;
    }
    let duv = inv_q * 0.25;
    let thresh = u.p[0].z;
    let hi_cap = u.p[0].w;
    let srgb_thresh = u.p[2].x;

    var acc = vec3f(0.0);
    for (var j = -1; j <= 1; j = j + 2) {
        for (var i = -1; i <= 1; i = i + 2) {
            let uv = clamp(base_uv + vec2f(f32(i) * duv.x, f32(j) * duv.y), reg_min, reg_max);
            let c_srgb = sanitize_rgb(textureSampleLevel(src_color, linear_clamp, uv, 0.0).rgb);
            if (max(c_srgb.r, max(c_srgb.g, c_srgb.b)) <= srgb_thresh) {
                continue;
            }
            let c_lin = srgb_to_linear_ext(c_srgb);
            let y = luma_rec709(c_lin);
            if (y > thresh) {
                let excess = pow(y - thresh, 1.15);
                acc = acc + min(c_lin * (excess / max(y, 1e-4)), vec3f(hi_cap));
            }
        }
    }
    textureStore(flare_out, q, vec4f(sanitize_rgb(acc * 0.25), 0.0));
}

// ---- program cs_flare_streak
// Quarter-res compact localized horizontal sci-fi anamorphic glint blur (no wide ghosts).
// p[0]: (qw, qh, stride, pass_idx)
// p[1]: (reg_u0, reg_v0, reg_u1, reg_v1)
@group(0) @binding(2) var flare_in: texture_2d<f32>;
@group(0) @binding(3) var flare_out: texture_storage_2d<rgba16float, write>;

@compute @workgroup_size(32, 2, 1)
fn cs_flare_streak(@builtin(global_invocation_id) gid: vec3u) {
    let q_dims = vec2i(textureDimensions(flare_out));
    let q = vec2i(gid.xy);
    if (q.x >= q_dims.x || q.y >= q_dims.y) {
        return;
    }
    let inv_q = 1.0 / max(u.p[0].xy, vec2f(1.0));
    let uv = (vec2f(q) + 0.5) * inv_q;
    let reg_min = u.p[1].xy;
    let reg_max = u.p[1].zw;
    if (reg_max.x <= reg_min.x || reg_max.y <= reg_min.y ||
        any(uv < reg_min) || any(uv > reg_max)) {
        textureStore(flare_out, q, vec4f(0.0));
        return;
    }
    let dx = inv_q.x * u.p[0].z;

    // Compact exponential horizontal glint kernel localized around bright HDR light sources.
    let is_pass2 = u.p[0].w >= 0.5;
    let radius = select(6, 8, is_pass2);
    let decay = select(0.44, 0.36, is_pass2);
    let step_w = exp(-decay);
    var acc = textureSampleLevel(flare_in, linear_clamp, uv, 0.0).rgb;
    var w_sum = 1.0;
    var w = step_w;
    for (var i = 1; i <= radius; i = i + 1) {
        let off = f32(i) * dx;
        let sl = textureSampleLevel(flare_in, linear_clamp, vec2f(clamp(uv.x - off, reg_min.x, reg_max.x), uv.y), 0.0).rgb;
        let sr = textureSampleLevel(flare_in, linear_clamp, vec2f(clamp(uv.x + off, reg_min.x, reg_max.x), uv.y), 0.0).rgb;
        acc = acc + (sl + sr) * w;
        w_sum = w_sum + 2.0 * w;
        w = w * step_w;
    }
    var streak = acc / max(w_sum, 1e-5);

    if (!is_pass2) {
        // First pass: apply tasteful sci-fi anamorphic blue-cyan tint.
        let tint = vec3f(0.55, 0.85, 1.32);
        streak = mix(streak, streak * tint, 0.50);
    }
    textureStore(flare_out, q, vec4f(sanitize_rgb(streak), 0.0));
}

// ---- program cs_flare_apply
// Full-res additive HDR lens flare composite with smooth vertical softening.
// p[0]: (full_w, full_h, intensity, 0)
// p[1]: (region.x0, region.y0, region.x1, region.y1)
@group(0) @binding(2) var src_color: texture_2d<f32>;
@group(0) @binding(3) var flare_tex: texture_2d<f32>;
@group(0) @binding(4) var dst_color: texture_storage_2d<rgba16float, write>;

@compute @workgroup_size(8, 8, 1)
fn cs_flare_apply(@builtin(global_invocation_id) gid: vec3u) {
    let dims = vec2i(textureDimensions(dst_color));
    let p = vec2i(gid.xy);
    if (p.x >= dims.x || p.y >= dims.y) {
        return;
    }
    let own = textureLoad(src_color, p, 0);
    let own_rgb = sanitize_rgb(own.rgb);
    let own_a = sanitize_alpha(own.a);

    let t = vec2f(p) + 0.5;
    if (u.p[1].z <= u.p[1].x || u.p[1].w <= u.p[1].y ||
        t.x < u.p[1].x || t.y < u.p[1].y ||
        t.x > u.p[1].z || t.y > u.p[1].w) {
        textureStore(dst_color, p, vec4f(own_rgb, own_a));
        return;
    }

    let inv_full = 1.0 / max(u.p[0].xy, vec2f(1.0));
    let uv = t * inv_full;
    let dy = 1.0 / max(f32(textureDimensions(flare_tex).y), 1.0);
    let reg_v0 = u.p[1].y * inv_full.y;
    let reg_v1 = max(reg_v0, u.p[1].w * inv_full.y);

    let f0 = sanitize_rgb(textureSampleLevel(flare_tex, linear_clamp, uv, 0.0).rgb);
    let fu = sanitize_rgb(textureSampleLevel(flare_tex, linear_clamp, vec2f(uv.x, clamp(uv.y - dy, reg_v0, reg_v1)), 0.0).rgb);
    let fd = sanitize_rgb(textureSampleLevel(flare_tex, linear_clamp, vec2f(uv.x, clamp(uv.y + dy, reg_v0, reg_v1)), 0.0).rgb);
    let flare = (f0 * 0.5 + (fu + fd) * 0.25) * u.p[0].z;
    // Composite linear HDR flare into extended sRGB target so streaks glow without lifting blacks.
    let out_rgb = linear_to_srgb_ext(srgb_to_linear_ext(own_rgb) + flare);
    textureStore(dst_color, p, vec4f(sanitize_rgb(out_rgb), own_a));
}

// ---- program cs_cinema_composite
// Single fused full-res compute pass combining DoF bokeh composite, vertically softened anamorphic
// lens flare, and optional AgX/ACES HDR tone mapping. Shares one full-res color load and one
// sRGB <-> linear round-trip.
// p[0]: (k, c, full_w, full_h)
// p[1]: (region.x0, region.y0, region.x1, region.y1)
// p[2]: (max_coc, aperture_scale, flare_intensity, flags_mask: bit0=dof, bit1=flare)
// p[3]: (tonemap_mode: 0=classic, 1=agx, 2=aces; hdr_peak; res_scale; 0)
// p[4]: (dof_uv_lo.x, dof_uv_lo.y, dof_uv_hi.x, dof_uv_hi.y)
// p[5]: (inv_full.x, inv_full.y, flare_half_dy, 0)
// p[6]: (reg_v0, reg_v1, 0, 0)
// p[7]: (inv_bokeh_full_w, inv_bokeh_full_h, 0, 0)
@group(0) @binding(2) var src_color: texture_2d<f32>;
@group(0) @binding(3) var depth_full: texture_2d<f32>;
@group(0) @binding(4) var bokeh_tex: texture_2d<f32>;
@group(0) @binding(5) var focus_tex: texture_2d<f32>;
@group(0) @binding(6) var flare_tex: texture_2d<f32>;
@group(0) @binding(7) var dst_color: texture_storage_2d<rgba16float, write>;

fn cinema_tonemap_agx(color: vec3f, peak: f32) -> vec3f {
    const agx_mat = mat3x3f(
        vec3f(0.842479062253094, 0.0423282422610123, 0.0423756549057051),
        vec3f(0.0784335999999992, 0.878468636469772, 0.0784336),
        vec3f(0.0792237451477643, 0.0791661274605434, 0.879142973793104),
    );
    const agx_mat_inv = mat3x3f(
        vec3f(1.19687900512017, -0.0528968517574562, -0.0529716355144438),
        vec3f(-0.0980208811401368, 1.15190312990417, -0.0980434501171241),
        vec3f(-0.0990297440797205, -0.0989611768448433, 1.15107367264116),
    );
    const start: f32 = 0.65;
    let d = max(peak - start, 1e-4);
    let inset = max(agx_mat * max(color, vec3f(0.0)), vec3f(0.0));
    let compressed = select(inset, vec3f(peak) - vec3f(d * d) / (inset + vec3f(d - start)), inset > vec3f(start));
    return clamp(agx_mat_inv * compressed, vec3f(0.0), vec3f(peak));
}

fn cinema_tonemap_aces(color: vec3f, peak: f32) -> vec3f {
    const aces_input = mat3x3f(
        vec3f(0.59719, 0.07600, 0.02840),
        vec3f(0.35458, 0.90834, 0.13383),
        vec3f(0.04823, 0.01566, 0.83777),
    );
    const aces_output = mat3x3f(
        vec3f(1.60475, -0.10208, -0.00327),
        vec3f(-0.53108, 1.10813, -0.07276),
        vec3f(-0.07367, -0.00605, 1.07602),
    );
    const toe_pivot: f32 = 0.22;
    const start: f32 = 0.58;
    let d = max(peak - start, 1e-4);
    let raw = max(aces_input * max(color, vec3f(0.0)), vec3f(0.0));
    var shaped = raw;
    if (any(raw < vec3f(toe_pivot))) {
        let toe = vec3f(toe_pivot) * pow(max(raw / toe_pivot, vec3f(0.0)), vec3f(1.10));
        shaped = select(raw, toe, raw < vec3f(toe_pivot));
    }
    let mapped = select(shaped, vec3f(peak) - vec3f(d * d) / (shaped + vec3f(d - start)), shaped > vec3f(start));
    return clamp(aces_output * mapped, vec3f(0.0), vec3f(peak));
}

@compute @workgroup_size(16, 16, 1)
fn cs_cinema_composite(@builtin(global_invocation_id) gid: vec3u) {
    let dims = vec2i(textureDimensions(dst_color));
    let p = vec2i(gid.xy);
    if (p.x >= dims.x || p.y >= dims.y) {
        return;
    }
    let own = textureLoad(src_color, p, 0);
    var rgb = sanitize_rgb(own.rgb);
    let own_a = sanitize_alpha(own.a);

    let flags = u32(u.p[2].w + 0.5);
    let dof_on = (flags & 1u) != 0u;
    let flare_on = (flags & 2u) != 0u;
    let tm_mode = u.p[3].x;
    let tm_on = tm_mode > 0.5;

    let t = vec2f(p) + 0.5;
    let in_region = u.p[1].z > u.p[1].x && u.p[1].w > u.p[1].y &&
                    t.x >= u.p[1].x && t.y >= u.p[1].y &&
                    t.x <= u.p[1].z && t.y <= u.p[1].w;

    var flare = vec3f(0.0);

    if (in_region) {
        if (dof_on) {
            let focus = textureLoad(focus_tex, vec2i(0, 0), 0);
            if (focus.y >= 0.005) {
                let z = finite_clamp(view_distance(textureLoad(depth_full, p, 0).r, u.p[0].x, u.p[0].y), 65000.0);
                let full_coc = signed_coc(z, focus.x, u.p[2].x, u.p[2].y, focus.y);
                let res_scale = select(max(u.p[2].x / 2.6, 0.5), u.p[3].z, u.p[3].z > 0.0);
                let norm_coc = full_coc / res_scale;
                let bg_blend = smoothstep(0.40, 2.55, norm_coc);
                if (bg_blend > 1e-4) {
                    // CoC-aware 2x2 bilateral upsample from bokeh_tex (alpha holds sub-res CoC)
                    // to keep foreground silhouettes crisp and avoid motion shimmering.
                    let b_dims = vec2i(textureDimensions(bokeh_tex));
                    let b_dims_f = vec2f(b_dims);
                    let b_last = max(b_dims - vec2i(1), vec2i(0));
                    let q_min = clamp(vec2i(floor(u.p[4].xy * b_dims_f)), vec2i(0), b_last);
                    let q_max = clamp(vec2i(floor(u.p[4].zw * b_dims_f)), q_min, b_last);
                    let uv_b = clamp(t * u.p[7].xy, u.p[4].xy, u.p[4].zw);
                    let b_pos = uv_b * b_dims_f - vec2f(0.5);
                    let b0 = vec2i(floor(b_pos));
                    let bf = clamp(b_pos - vec2f(b0), vec2f(0.0), vec2f(1.0));
                    var b_sum = vec3f(0.0);
                    var bw_sum = 0.0;
                    for (var j = 0; j < 2; j = j + 1) {
                        let wy = select(1.0 - bf.y, bf.y, j == 1);
                        for (var i = 0; i < 2; i = i + 1) {
                            let wx = select(1.0 - bf.x, bf.x, i == 1);
                            let c = clamp(b0 + vec2i(i, j), q_min, q_max);
                            let s = textureLoad(bokeh_tex, c, 0);
                            let s_norm = s.a / res_scale;
                            let coc_diff = abs(s_norm - norm_coc);
                            let w_coc = exp(-coc_diff * coc_diff * 1.5) * (smoothstep(0.0, 0.25, s_norm) + 0.005);
                            let w = (wx * wy) * (w_coc + 1e-4);
                            b_sum = b_sum + s.rgb * w;
                            bw_sum = bw_sum + w;
                        }
                    }
                    let bokeh_rgb = b_sum / max(bw_sum, 1e-5);
                    rgb = mix(rgb, bokeh_rgb, bg_blend);
                }
            }
        }

        if (flare_on) {
            let uv = t * u.p[5].xy;
            let half_dy = u.p[5].z;
            let reg_v0 = u.p[6].x;
            let reg_v1 = u.p[6].y;
            // Two bilinear taps at +-0.5 quarter-res texels reproduce the exact 0.25/0.5/0.25 kernel.
            let fu = textureSampleLevel(flare_tex, linear_clamp, vec2f(uv.x, clamp(uv.y - half_dy, reg_v0, reg_v1)), 0.0).rgb;
            let fd = textureSampleLevel(flare_tex, linear_clamp, vec2f(uv.x, clamp(uv.y + half_dy, reg_v0, reg_v1)), 0.0).rgb;
            flare = (fu + fd) * (0.5 * u.p[2].z);
        }
    }

    let has_flare = any(flare > vec3f(1e-6));
    if (tm_on || has_flare) {
        var lin = min(srgb_to_linear_ext(rgb) + flare, vec3f(65504.0));
        if (tm_on) {
            let hdr_peak = u.p[3].y;
            let peak = select(1.0, hdr_peak, hdr_peak > 1.01);
            if (tm_mode > 1.5) {
                lin = cinema_tonemap_aces(lin, peak);
            } else {
                lin = cinema_tonemap_agx(lin, peak);
            }
        }
        rgb = linear_to_srgb_ext(lin);
    }

    textureStore(dst_color, p, vec4f(sanitize_rgb(rgb), own_a));
}
