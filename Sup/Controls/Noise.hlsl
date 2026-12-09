// Sup's living background (Controls/NoiseRenderer): Perlin noise in the
// palette's four colours, cross-faded between two palettes, inside a reveal
// circle; one triangle covers the buffer.
//
// The field is MeeTube's PerlinBackground: point x (0.75 / width), drifting by
// (t*0.5, t*0.35) with z = t*0.2; n = pow((n + 1) / 2, 3.5) - mostly dark, rare
// bright spots; four colours along n*3. Feature level 9_3 has no integers, no
// table lookups, no SV_VertexID and no SV_Position in the pixel shader: the
// noise hashes with mod 289 (period 289 on each axis), the corners come from a
// vertex buffer, the pixel's place from the uv.
//
// Compiled ahead of time by tools/build-shaders.cmd into NoiseVs.h / NoisePs.h
// (vs_4_0_level_9_3 / ps_4_0_level_9_3); the headers are committed.

cbuffer Frame : register(b0)
{
    float4 g_size;    // x, y: buffer, pixels; z: field time; w: circle edge, pixels
    float4 g_circle;  // x, y: centre; z: radius (buffer pixels)
    float4 g_mix;     // x: 0 palette A, 1 palette B
    float4 g_a[4];
    float4 g_b[4];
};

struct VsOut
{
    float4 pos : SV_POSITION;
    float2 uv : TEXCOORD0;
};

VsOut vs_main(float2 pos : POSITION)
{
    VsOut o;
    o.pos = float4(pos, 0.0, 1.0);
    o.uv = float2(pos.x * 0.5 + 0.5, 0.5 - pos.y * 0.5);
    return o;
}

// ---- Classic 3D Perlin noise ------------------------------------------------
// webgl-noise, Copyright (C) 2011 Stefan Gustavson, Ashima Arts. MIT License
// (https://github.com/ashima/webgl-noise). Ported from GLSL to HLSL.

float3 mod289(float3 x) { return x - floor(x * (1.0 / 289.0)) * 289.0; }
float4 mod289(float4 x) { return x - floor(x * (1.0 / 289.0)) * 289.0; }
float4 permute(float4 x) { return mod289(((x * 34.0) + 1.0) * x); }
float4 taylorInvSqrt(float4 r) { return 1.79284291400159 - 0.85373472095314 * r; }
float3 fade(float3 t) { return t * t * t * (t * (t * 6.0 - 15.0) + 10.0); }

float cnoise(float3 P)
{
    float3 Pi0 = floor(P);
    float3 Pi1 = Pi0 + 1.0;
    Pi0 = mod289(Pi0);
    Pi1 = mod289(Pi1);
    float3 Pf0 = frac(P);
    float3 Pf1 = Pf0 - 1.0;
    float4 ix = float4(Pi0.x, Pi1.x, Pi0.x, Pi1.x);
    float4 iy = float4(Pi0.y, Pi0.y, Pi1.y, Pi1.y);
    float4 iz0 = Pi0.zzzz;
    float4 iz1 = Pi1.zzzz;

    float4 ixy = permute(permute(ix) + iy);
    float4 ixy0 = permute(ixy + iz0);
    float4 ixy1 = permute(ixy + iz1);

    float4 gx0 = ixy0 * (1.0 / 7.0);
    float4 gy0 = frac(floor(gx0) * (1.0 / 7.0)) - 0.5;
    gx0 = frac(gx0);
    float4 gz0 = 0.5 - abs(gx0) - abs(gy0);
    float4 sz0 = step(gz0, 0.0);
    gx0 -= sz0 * (step(0.0, gx0) - 0.5);
    gy0 -= sz0 * (step(0.0, gy0) - 0.5);

    float4 gx1 = ixy1 * (1.0 / 7.0);
    float4 gy1 = frac(floor(gx1) * (1.0 / 7.0)) - 0.5;
    gx1 = frac(gx1);
    float4 gz1 = 0.5 - abs(gx1) - abs(gy1);
    float4 sz1 = step(gz1, 0.0);
    gx1 -= sz1 * (step(0.0, gx1) - 0.5);
    gy1 -= sz1 * (step(0.0, gy1) - 0.5);

    float3 g000 = float3(gx0.x, gy0.x, gz0.x);
    float3 g100 = float3(gx0.y, gy0.y, gz0.y);
    float3 g010 = float3(gx0.z, gy0.z, gz0.z);
    float3 g110 = float3(gx0.w, gy0.w, gz0.w);
    float3 g001 = float3(gx1.x, gy1.x, gz1.x);
    float3 g101 = float3(gx1.y, gy1.y, gz1.y);
    float3 g011 = float3(gx1.z, gy1.z, gz1.z);
    float3 g111 = float3(gx1.w, gy1.w, gz1.w);

    float4 norm0 = taylorInvSqrt(float4(dot(g000, g000), dot(g010, g010), dot(g100, g100), dot(g110, g110)));
    g000 *= norm0.x;
    g010 *= norm0.y;
    g100 *= norm0.z;
    g110 *= norm0.w;
    float4 norm1 = taylorInvSqrt(float4(dot(g001, g001), dot(g011, g011), dot(g101, g101), dot(g111, g111)));
    g001 *= norm1.x;
    g011 *= norm1.y;
    g101 *= norm1.z;
    g111 *= norm1.w;

    float n000 = dot(g000, Pf0);
    float n100 = dot(g100, float3(Pf1.x, Pf0.y, Pf0.z));
    float n010 = dot(g010, float3(Pf0.x, Pf1.y, Pf0.z));
    float n110 = dot(g110, float3(Pf1.x, Pf1.y, Pf0.z));
    float n001 = dot(g001, float3(Pf0.x, Pf0.y, Pf1.z));
    float n101 = dot(g101, float3(Pf1.x, Pf0.y, Pf1.z));
    float n011 = dot(g011, float3(Pf0.x, Pf1.y, Pf1.z));
    float n111 = dot(g111, Pf1);

    float3 fxyz = fade(Pf0);
    float4 nz = lerp(float4(n000, n100, n010, n110), float4(n001, n101, n011, n111), fxyz.z);
    float2 nyz = lerp(nz.xy, nz.zw, fxyz.y);
    return 2.2 * lerp(nyz.x, nyz.y, fxyz.x);
}

// ---- Sup ----------------------------------------------------------------------

// Four colours along s = n*3 (constants cannot be indexed on 9_3).
float4 shade(float4 p0, float4 p1, float4 p2, float4 p3, float s)
{
    float4 c = lerp(p0, p1, saturate(s));
    c = lerp(c, p2, saturate(s - 1.0));
    return lerp(c, p3, saturate(s - 2.0));
}

float4 ps_main(VsOut i) : SV_TARGET
{
    float2 p = i.uv * g_size.xy;
    float t = g_size.z;
    float n = cnoise(float3(p * (0.75 / g_size.x) + float2(t * 0.5, t * 0.35), t * 0.2));
    n = pow(saturate((n + 1.0) * 0.5), 3.5);
    float s = n * 3.0;
    float3 c = lerp(shade(g_a[0], g_a[1], g_a[2], g_a[3], s), shade(g_b[0], g_b[1], g_b[2], g_b[3], s), g_mix.x).rgb;
    // Outside the circle transparent, edge smoothed over g_size.w pixels; premultiplied.
    float alpha = saturate((g_circle.z - distance(p, g_circle.xy)) / g_size.w + 0.5);
    return float4(c * alpha, alpha);
}
