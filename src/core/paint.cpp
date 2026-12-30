// Facts: docs/runtime.md "Pictures and text".
// MAP: kShader | LoadPicture / SavePicture (WIC), Loader (pictures read on their own thread) |
//      Impl: Image, Font, Shape / Break (lines), Glyph / Distance (letters), Group (render to texture) | Start, Measure, Draw
#include "paint.h"
#include "text.h"
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#undef GetGlyphIndices
#include <dwrite_1.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <tuple>
#include <unordered_map>

#include <ft2build.h>
#include FT_FREETYPE_H

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

using Microsoft::WRL::ComPtr;

namespace codlui
{
    namespace
    {
        constexpr UINT kMaxQuads = 4096, kAtlas = 2048;
        constexpr int kField = 64, kBorder = 16, kFiner = 4;   // distance letters: pixels high, pixels around, samples a pixel
        constexpr int kMaxCuts = 4;

        bool IsFile(const std::wstring& f) { const DWORD a = GetFileAttributesW(f.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }

        ComPtr<IWICImagingFactory> Wic()
        {
            ComPtr<IWICImagingFactory> f;
            if (CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)) == CO_E_NOTINITIALIZED)
            {
                CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
            }
            return f;
        }

        const char kShader[] = R"(
cbuffer Effect : register(b0)
{
    float4 v[6];
    float4 how;        // kind, seconds, boxes that cut
    float4 edge;       // the part of the texture in use
    float4 step;       // xy: a pixel of the texture for color shifts, zw: the same for the ghost
    float4 port;       // xy: the target's corner on the picture in pixels, zw: 1 / the picture's size
    float4 cut[12];    // three rows each: a pixel to the box, inside is 0 to 1
};
struct V { float4 p : SV_Position; float2 uv : TEXCOORD0; float4 c : COLOR0; };
V vs(float3 p : POSITION, float2 uv : TEXCOORD0, float4 c : COLOR0) { V o; o.p = float4(p.xy, 0, p.z); o.uv = uv; o.c = c; return o; }
Texture2D t : register(t0); Texture2D ramp : register(t1); Texture2D noise : register(t2); SamplerState s : register(s0); SamplerState round : register(s1);
float2 soft(float2 x) { x = saturate(x); return x * x * (3 - 2 * x); }
float share(float x, float to, float feather, float steps)                  // 0..to is filled, below 0 it fills from the far end
{
    float2 span = to < 0 ? float2(to, 0) : float2(0, to); if (steps > 0) span = ceil(span * steps) / steps; feather = max(feather, 1e-4);
    return soft((x - span.x) * 10000).x * (1 - soft((x - span.y + feather) / feather).x);
}
float between(float x, float2 span, float3 feather)
{
    span = float2(min(span.x, span.y), max(span.x, span.y)); if (feather.z > 0) span = ceil(span * feather.z) / feather.z; feather = max(feather, 1e-4);
    return soft((x - span.x) / feather.x).x * (1 - soft((x - span.y + feather.y) / feather.y).x);
}
float nine(float x, float corner, float inner)                              // corners keep their size, the middle stretches
{
    float from = 0.5 - inner, low = max(corner, 1e-20) * from * 2;
    return x <= low ? x / low * from : x >= 1 - low ? 1 - (1 - x) / low * from : low < 0.5 ? (x - low) / (1 - 2 * low) * 2 * inner + from : 0;
}
float step2(float x, float to) { return 1 - soft((x - to + 0.0005) * 2000).x; }
float3 group(float2 uv) { return t.SampleLevel(s, uv, 0).rgb; }
float3 ghost(float2 uv, float2 at, int kind)
{
    float2 o = v[2].xy * 1.333333 * step.zw * float2(at.x > 0.5 ? -1 : 1, at.y < 0.5 ? -1 : 1), by = 2 * v[3].xy * step.xy; float3 sum = 0;
    if (kind == 6) sum = group(clamp(uv + o, edge.xy, edge.zw));
    if (kind == 13)
    {
        const float w[4] = { 0.073269, 0.058669, 0.030122, 0.009916 }; float all = 0;
        [loop] for (int y = -3; y <= 3; ++y) [loop] for (int x = -3; x <= 3; ++x) { float k = w[abs(x)] * w[abs(y)] / w[0]; sum += k * group(clamp(uv + o + by * float2(x, y), edge.xy, edge.zw)); }
    }
    if (kind == 14) [loop] for (int y = -5; y <= 5; ++y) [loop] for (int x = -5; x <= 5; ++x) sum += group(clamp(uv + o + by * float2(x, y), edge.xy, edge.zw)) / 121;
    return sum * v[1].x;
}
float3 toLight(float3 c) { return c <= 0.04045 ? c / 12.92 : pow(abs(c + 0.055) / 1.055, 2.4); }
float3 toColor(float3 c) { c = saturate(c); return c <= 0.0031308 ? c * 12.92 : 1.055 * pow(c, 1 / 2.4) - 0.055; }
float chance(float a, float b) { return frac(sin(a * 12.9898 + b * 78.233) * 43758.5453); }
// Smoke of twelve soft discs. Each middle is a sum of 1, sin, cos and sin * cos of the time, then come the inner radius squared, the slope, the gray and the alpha
static const float4 kDiscX[12] = { {.5,.05,0,0}, {.1,-.1,0,0}, {.8,-.02,0,0}, {.14,-.1,0,0}, {.8,-.02,0,0}, {.95,0,.02,0}, {.8,-.05,0,0}, {.2,0,.05,0}, {0,0,0,.25}, {.6,0,0,-.15}, {.1,-.1,0,0}, {.4,0,-.03,0} };
static const float4 kDiscY[12] = { {.5,.05,0,0}, {0,0,0,.09}, {.1,.1,0,0}, {1,-.04,0,0}, {.9,0,-.1,0}, {.9,-.1,0,0}, {.3,-.02,0,0}, {.23,0,.05,0}, {.25,0,.2,0}, {.1,.12,0,0}, {.6,0,0,.07}, {.9,.1,0,0} };
static const float4 kDisc[12] = { {0,2.5,0,.8}, {.03,3.7037,0,.85}, {.03,2.12766,.1,.85}, {.02,2.63158,.05,.85}, {.03,2.12766,.1,.9}, {.03,2.12766,.3,.6}, {.02,2.63158,.3,.65}, {.1,2,.2,.35}, {.1,3.33333,.3,.5}, {.05,4,.2,.4}, {.05,2.22222,.2,.8}, {0,2.5,.4,.5} };
float4 smoke(float2 uv, float time)
{
    float4 wave = float4(1, sin(time), cos(time), sin(time) * cos(time)); float2 o = 0.1;
    for (int n = 0; n < 12; ++n) { float2 d = uv - float2(dot(kDiscX[n], wave), dot(kDiscY[n], wave)); o += (1 - o) * kDisc[n].zw * (1 - soft((dot(d, d) - kDisc[n].x) * kDisc[n].y).x); }
    return float4(o.xxx, o.y);
}
// a jammed map: six shifted copies in grain, torn row by row, 15 times a second. `hard` is 1 for the full effect
float4 jam(float2 uv, float2 at, float hard, float time)
{
    float tick = floor(time * 15), row = chance(at.y, tick) - 0.5; float4 c = t.SampleLevel(s, uv, 0); c.rgb = toLight(c.rgb);
    float grain = chance(tick * uv.x, uv.y); float2 tear = float2(frac(uv.y * 2) < 0.5 ? 0 : -row, row) * hard * 0.004;
    [loop] for (int n = 0; n < 6; ++n)
    {
        float r = chance(tick, n); float4 q = t.SampleLevel(s, uv + tear * n + (r - 0.5) * hard * float2(0.1, 0.077), 0); q.rgb = toLight(q.rgb);
        c = lerp(c, q * (0.7 + r * 0.5), r < uv.x ? 1 - (1 - grain) * (1 - grain) : grain);
    }
    // half of the rows are darker, in bands of 6 that run
    if ((frac(time * 15) * 12 + at.y) % 12 <= 6) c.rgb *= 1 - (row + 0.5) * 0.95 * min(1, hard * 10);
    float w, h; t.GetDimensions(w, h); float2 o = frac(time) < 0.5 ? 0 : float2(0.59, 0.08) * hard * 0.5;
    c.rgb += (toLight(t.SampleLevel(s, frac(at / float2(w, h) + o), 0).rgb) * 2 - 1) * hard * 0.06;
    return float4(toColor(saturate(c.rgb) * 1.5), saturate(c.a * 1.5));
}
float4 look(V i, bool lit)
{
    float2 uv = i.uv; int kind = (int)how.x; float2 at = i.p.xy + port.xy;
    [unroll] for (int n = 0; n < 4; ++n) { float3 q = float3(dot(cut[n * 3], float4(at, 1, 0)), dot(cut[n * 3 + 1], float4(at, 1, 0)), dot(cut[n * 3 + 2], float4(at, 1, 0))); if (n < (int)how.z) clip(q.z > 0 && all(q.xy >= 0) && all(q.xy <= q.z) ? 1 : -1); }
    if (kind >= 20 && kind < 30)
    {
        // letters: 20 coverage, 21 distance, 22 distance with a glow, 23 with a glow of another color, 24 with an outline
        float a = t.Sample(s, uv).r; if (kind == 20) return float4(i.c.rgb, i.c.a * a);
        a = a * 2 - 1; float w = length(float2(ddx(a), ddy(a))), core = soft((a + w) / (2 * w)).x; if (kind == 21) return float4(i.c.rgb, i.c.a * core);
        if (kind == 24) { float line2 = soft((a + v[0].x + w) / (2 * w)).x; return float4(lerp(v[1].rgb, i.c.rgb, core), i.c.a * lerp(line2 * v[1].a, 1, core)); }
        float band = saturate(soft((a + w + v[0].x) / (2 * w + v[0].x)).x / (1 - v[1].x));
        if (kind == 23)
        {
            float halo = (1 - core) * band * v[2].a, all = core + halo; if (!lit) return float4((core * i.c.rgb + halo * v[2].rgb) / max(all, 1e-4), i.c.a * all);
            return float4((core * toLight(i.c.rgb) + (1 - core) * toLight(band * v[2].a * v[2].rgb)) / max(all, 1e-4), i.c.a * all);   // the glow becomes light with its strength in it
        }
        return float4(i.c.rgb, i.c.a * ((1 - core) * band + core * v[2].x));
    }
    if (kind == 6 || kind == 13 || kind == 14)
    {
        // green and blue are printed a little to the side, blue takes some of all
        float2 by = v[0].x * float2(12.288, 6.72) * step.xy; float3 o = float3(group(uv).r, group(uv - by).g, group(uv - by * 2.666667).b); o.b = max(o.b, 0.2 * dot(group(uv - by / 3), 1));
        float light = max(o.r, dot(o, float3(0.35, 0.5, 0.15))); float4 tint = ramp.SampleLevel(round, float2(1 - saturate(light), 0), 0); o = lerp(o, tint.rgb, 0.2 * v[0].y * tint.a);
        float3 g = ghost(uv, at * port.zw, kind); o += g * float3(0.7, 0.7, 1); float a = saturate(max(2 * light, dot(g, float3(0.35, 0.5, 0.15))));
        if (v[4].x != 0) { float2 seed = frac(how.y * float2(81.2395, 17.348)); float3 grain = noise.Load(int3((int2)(at / max(v[4].y, 1e-3) + seed * 128) & 127, 0)).rgb; o += o * v[4].x * (2 * grain - 1); }
        return float4(saturate(o), a * i.c.a);
    }
    if (kind == 34)
    {
        // the soft scene behind, grayer by v0.x and tinted by v0.y, where the picture is
        float3 sum = 0; [loop] for (int y = -2; y <= 2; ++y) [loop] for (int x = -2; x <= 2; ++x) sum += ramp.SampleLevel(s, (at + 2 * float2(x, y) * step.xy) * port.zw, 0).rgb / 25;
        sum = lerp(sum, dot(sum, float3(0.2627, 0.678, 0.0593)), v[0].x); return float4(lerp(sum, i.c.rgb, v[0].y), i.c.a * t.SampleLevel(s, uv, 0).a);
    }
    if (kind == 15 || kind == 16 || kind == 8)
    {
        // the scene behind through the picture's alpha, the second pass on what the first has drawn
        float2 by = kind == 8 ? 2 * v[1].xy : v[0].xy; if (kind == 8) uv = float2(nine(uv.x, v[0].x, v[0].z), nine(uv.y, v[0].y, v[0].w));
        float4 mine = t.SampleLevel(s, uv, 0); float3 sum = 0;
        if (kind != 16) { for (int k = 0; k < 4; ++k) sum += ramp.SampleLevel(s, (at + by * step.xy * k / 6) * port.zw, 0).rgb; return float4(i.c.rgb * sum / 4, i.c.a * mine.a); }
        for (int k = -3; k <= 3; ++k) { float4 c = t.SampleLevel(s, clamp(uv + v[0].xy * step.xy * k / 6, edge.xy, edge.zw), 0); sum += lerp(mine.rgb, c.rgb, c.a); }
        return float4(sum / 7, mine.a);
    }
    if (kind == 44) return v[0].x > 0 ? smoke(uv, how.y) * i.c * float4(1, 1, 1, v[0].x) : 0;
    float share2 = 1;
    if (kind == 1) share2 = share(uv.x, v[0].x, v[1].x, v[1].y) * share(uv.y, v[2].x, v[3].x, v[3].y);
    if (kind == 2)
    {
        float2 d = uv - float2(v[1].x, v[2].x); float a = atan2(d.x, d.y); if (v[0].z != 0) a = (frac(a / 6.2831853 + 0.5 - v[0].z) - 0.5) * 6.2831853;   // v0.z turns it
        float w = v[3].x <= -1e-4 ? v[3].x : max(v[3].x, 1e-4); float2 e = 3.14159265 - 6.2831853 * v[0].xy;
        share2 = soft((a - e.x + w) / (2 * w)).x * soft((e.y - a + w) / (2 * w)).x;
        if (abs(v[3].y) >= 1e-4) share2 *= soft((a - e.x + v[3].y * 2) / (2 * v[3].y)).x;
    }
    if (kind == 39 && v[0].x > 1) { float f = floor(how.y * v[0].z) % (v[0].x * v[0].y); uv = (uv + float2(f % v[0].x, floor(f / v[0].x))) / v[0].xy; }
    if (kind == 3 || kind == 10) { float2 n = max(1, v[0].xy); float f = floor(frac((kind == 3 ? how.y : 1) * v[1].x / (n.x * n.y)) * n.x * n.y); uv = (uv + float2(f % n.x, floor(f / n.x))) / n; }
    if (kind == 4) uv = (uv - 0.5) * v[0].xy + 0.5 + v[1].xy * how.y;
    if (kind == 9)
    {
        float2 d = abs(uv - 0.5) * 2, low = float2(v[1].x, v[3].x), high = float2(v[1].y, v[3].y); float2 f = low < high ? 1 - soft((d - low) / (high - low)) : d < high ? 1 : 0; share2 = min(f.x, f.y);
        uv = (uv - 0.5) * v[4].xy + 0.5 + float2(v[0].x, v[2].x);
    }
    if (kind == 5) { float4 e = float4(uv, 1 - uv) / max(v[0], 1e-6); float2 a = soft(e.xy) * soft(e.zw); share2 = a.x * a.y; }
    if (kind == 7) share2 = between(uv.x, v[0].xy, v[1].xyz) * between(uv.y, v[2].xy, v[3].xyz);
    if (kind == 11) uv = float2(nine(uv.x, v[0].x, v[0].z), nine(uv.y, v[0].y, v[0].w));
    if (kind == 17)
    {
        // a texel of fade above and below
        float w, h; t.GetDimensions(w, h); float d = ddy(uv.y); float2 e = soft(float2((uv.y + d - 1) * h, (uv.y - d) * h + 1)); share2 = max(0, 1 - sqrt(0.5 * max(e.x, 1 - e.y)));
    }
    if (kind == 18)
    {
        // a hand about v1 going round, 0.5 is half the way
        float2 d = v[1].yx - uv.yx; float2 a = float2(atan2(abs(d.x), abs(d.y)), atan2(1 - abs(d.x), 1 - abs(d.y))); a = soft((a - v[0].x * 1.57079637 + 1e-4) * 5000); share2 = v[0].x < 0.5 ? 1 - a.x * a.y : (1 - a.x) * (1 - a.y);
    }
    if (kind == 30) { share2 = soft((uv.x - v[1].x) * 2000).x * soft((uv.y - v[1].z) * 2000).x * step2(uv.x, v[1].y) * step2(uv.y, v[1].w); uv = frac(uv * v[0].xy); }
    if (kind == 32) uv = frac(uv / max(v[0].xy, 1e-6));
    if (kind == 33)
    {
        // the picture several times over, each with corners that keep their size, and only a part of the row
        float2 px = max(fwidth(uv), 1e-6), a = soft((uv - v[2].xz) / px) * soft((v[2].yw - uv) / px); share2 = a.x * a.y;
        float2 many = max(v[1].xy, 1), one = frac(uv * many), corner = min(v[0].xy * many, 0.4999); uv = float2(nine(one.x, corner.x, v[0].z), nine(one.y, corner.y, v[0].w));
    }
    if (kind == 35)
    {
        // a ring v0.x wide and v0.y from the edge, v1 is the box, v2 the fade inside and outside
        float2 one = (uv - edge.xy) / max(edge.zw - edge.xy, 1e-6), at2 = (one - 0.5) * v[1].xy, high = abs(v[1].xy * 0.5 - v[0].y), low = abs(v[1].xy * 0.5 - v[0].y - v[0].x); float o2 = dot(at2 * at2 / max(high * high, 1e-6), 1), i2 = min(low.x, low.y) < 1e-3 ? 1e6 : dot(at2 * at2 / (low * low), 1);   // a hole without height is none
        share2 = o2 > 1 || i2 < 1 ? 0 : (1 - soft((o2 - 1 + v[2].y) / max(v[2].y, 1e-6)).x) * soft((i2 - 1) / max(v[2].x, 1e-6)).x;
    }
    if (kind == 36)
    {
        // a frame of v0 in the color v1 around the element's own
        float2 px = max(fwidth(uv), 1e-6), a = soft((uv - v[0].xy) / px) * soft((1 - v[0].xy - uv) / px); float mid = a.x * a.y; return lerp(float4(v[1].rgb, v[1].a * i.c.a), i.c, mid);
    }
    if (kind == 38 || kind == 40)
    {
        // a map about the point v0.xy, v0.zw of it for a unit, turned by the cosine and sine v1.xy, in a box of v1.z cut to the radius v1.w
        float2 at2 = (uv - 0.5) * v[1].z; share2 = saturate((v[1].w - length(at2)) / max(fwidth(at2.x) + fwidth(at2.y), 1e-4) * 2 + 0.5);
        uv = v[0].xy + float2(v[1].x * at2.x + v[1].y * at2.y, v[1].x * at2.y - v[1].y * at2.x) * v[0].zw;
    }
    if (kind == 41)
    {
        // a map as above in a box of v1.zw, v2.xy of it cut off at each side with a fade of v2.zw
        float2 at2 = (uv - 0.5) * v[1].zw; float4 e = (float4(uv, 1 - uv) - v[2].xyxy) / v[2].zwzw + 0.5; float2 a = soft(e.xy) * soft(e.zw);
        uv = v[0].xy + float2(v[1].x * at2.x + v[1].y * at2.y, v[1].x * at2.y - v[1].y * at2.x) * v[0].zw; share2 = any(uv < 0) || any(uv > 1) ? 0 : a.x * a.y;
    }
    if (kind == 43) { share2 = 1 - abs(uv.x - 0.5) * 2; uv.x = frac(uv.x * v[0].x + v[1].x); }   // a strip that goes round, faded to both ends
    if (kind == 37) uv = float2(nine(uv.x, v[0].x, v[0].z), nine(uv.y, v[0].y, v[0].w));
    float4 c = (kind == 4 || kind == 9 || kind == 2 ? t.Sample(round, uv) : kind == 30 || kind == 32 || kind == 33 || kind == 43 ? t.SampleLevel(s, uv, 0) : t.Sample(s, uv)) * i.c;
    if (kind == 31) c *= v[0].x; if (kind == 37) c *= v[1].x;
    if (kind == 12) c.rgb += (1 - v[0].x) * (dot(c.rgb, float3(0.299, 0.587, 0.114)) - c.rgb);
    if (kind == 19) { float x = clamp(uv.x, 0.01, 0.99), m = v[2].x; c *= lerp(v[0], v[1], x < m ? 0.5 * x / m : 0.5 + 0.5 * (x - m) / (1 - m)); }
    if (kind == 38 && v[3].x > 0) c = jam(uv, at, v[3].x, how.y) * float4(1, 1, 1, i.c.a);
    if (kind == 38 && (any(uv < 0) || any(uv > 1))) c.rgb = v[2].rgb;
    if (kind == 40) c.rgb = pow(max(c.rgb, 0), 1 / 2.2);   // its picture holds light
    if (kind == 39) { float4 q = t.Sample(s, uv); c.rgb = q.g + (q.r - q.g) * (v[1].w > 0 && uv.x > 0.5 ? v[1].rgb : i.c.rgb); if (v[0].w > 0) c.a *= 1 - abs(frac(how.y) * 2 - 1); }   // red stands for the team's color
    if (kind == 42) c.a *= 1 - abs(frac(how.y) * 2 - 1);
    c.a *= share2; if (how.w > 0) c.rgb = lerp(1, c.rgb, c.a); if (how.w < 0) c.rgb *= c.a;
    return c;
}
float4 ps(V i) : SV_Target { return look(i, false); }
float4 light(V i) : SV_Target                                               // for a target that turns light into color itself
{
    float4 c = look(i, true); if ((int)how.x != 23) c.rgb = toLight(c.rgb); return c;
}
)";
        struct Vertex { float x, y, w, u, v, c[4]; };
        struct Effect { float v[6][4], how[4], edge[4], step[4], port[4], cut[kMaxCuts * 3][4]; };
        // The console's color codes ^0 to ^7
        constexpr float kInk = 0.08f;                          // the letter on a key, assumed
        const float kCodes[8][3] = { { 0, 0, 0 }, { 1, 0.2f, 0.2f }, { 0, 1, 0 }, { 1, 1, 0.5f }, { 0, 0, 1 }, { 0, 1, 1 }, { 1, 0.36f, 1 }, { 1, 1, 1 } };
    }

    bool LoadPicture(const std::wstring& file, Bitmap& out)
    {
        const auto wic = Wic(); if (!wic) return false;
        ComPtr<IWICBitmapDecoder> decoder; ComPtr<IWICBitmapFrameDecode> frame; ComPtr<IWICFormatConverter> convert; UINT w = 0, h = 0;
        if (FAILED(wic->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) || FAILED(decoder->GetFrame(0, &frame)) || FAILED(wic->CreateFormatConverter(&convert)) ||
            FAILED(convert->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) || FAILED(convert->GetSize(&w, &h)) || !w || !h || w > 8192 || h > 8192) return false;
        out.w = int(w); out.h = int(h); out.rgba.resize(size_t(w) * h * 4); return SUCCEEDED(convert->CopyPixels(nullptr, w * 4, UINT(out.rgba.size()), out.rgba.data()));
    }

    bool SavePicture(const std::wstring& file, const Bitmap& picture)
    {
        const auto wic = Wic(); if (!wic) return false;
        ComPtr<IWICStream> stream; ComPtr<IWICBitmapEncoder> encoder; ComPtr<IWICBitmapFrameEncode> frame; ComPtr<IWICBitmap> bitmap; WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
        return SUCCEEDED(wic->CreateBitmapFromMemory(UINT(picture.w), UINT(picture.h), GUID_WICPixelFormat32bppRGBA, UINT(picture.w * 4), UINT(picture.rgba.size()), const_cast<BYTE*>(picture.rgba.data()), &bitmap)) &&
            SUCCEEDED(wic->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE)) && SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
            SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) && SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) &&
            SUCCEEDED(frame->SetPixelFormat(&format)) && SUCCEEDED(frame->WriteSource(bitmap.Get(), nullptr)) && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
    }

    // Smaller copies, colour weighted by alpha so edges keep their colour
    void Shrink(Bitmap& b)
    {
        auto& levels = b.levels; levels.clear(); const uint8_t* up = b.rgba.data(); int w = b.w, h = b.h;
        while (w > 1 || h > 1)
        {
            const int nw = (std::max)(1, w / 2), nh = (std::max)(1, h / 2); std::vector<uint8_t> n(size_t(nw) * nh * 4);
            for (int y = 0; y < nh; ++y) for (int x = 0; x < nw; ++x)
            {
                const uint8_t* p[4]; int a = 0; for (int q = 0; q < 4; ++q) { p[q] = up + (size_t((std::min)(h - 1, y * 2 + q / 2)) * w + (std::min)(w - 1, x * 2 + q % 2)) * 4; a += p[q][3]; }
                uint8_t* o = &n[(size_t(y) * nw + x) * 4]; o[3] = uint8_t((a + 2) / 4); for (int k = 0; k < 3; ++k) o[k] = uint8_t(a ? (p[0][k] * p[0][3] + p[1][k] * p[1][3] + p[2][k] * p[2][3] + p[3][k] * p[3][3]) / a : (p[0][k] + p[1][k] + p[2][k] + p[3][k]) / 4);
            }
            levels.push_back(std::move(n)); up = levels.back().data(); w = nw; h = nh;
        }
    }

    // Reads pictures on a thread of its own, the drawing never waits for the disk
    class Loader
    {
    public:
        const Game* game = nullptr; std::wstring root; std::vector<std::wstring> folders;
        ~Loader() { { std::lock_guard<std::mutex> l(m_lock); m_stop = true; } m_wake.notify_all(); if (m_thread.joinable()) m_thread.join(); }
        void Want(const std::string& name) { { std::lock_guard<std::mutex> l(m_lock); m_want.push_back(name); } if (!m_thread.joinable()) m_thread = std::thread([this] { Work(); }); m_wake.notify_all(); }
        std::vector<std::pair<std::string, Bitmap>> Done() { std::vector<std::pair<std::string, Bitmap>> out; std::lock_guard<std::mutex> l(m_lock); out.swap(m_done); return out; }   // no size = no source has it
        bool Read(const std::string& name, Bitmap& b)
        {
            if (!m_pictures) m_pictures = game->pictures(root, folders);
            const bool have = m_pictures->Read(name, b); if (have) Shrink(b); return have;
        }

    private:
        void Work()
        {
            CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            for (;;)
            {
                std::string name;
                { std::unique_lock<std::mutex> l(m_lock); m_wake.wait(l, [this] { return m_stop || !m_want.empty(); }); if (m_stop) break; name = m_want.front(); m_want.pop_front(); }
                Bitmap b; try { if (!Read(name, b)) b = Bitmap(); } catch (...) { b = Bitmap(); }
                std::lock_guard<std::mutex> l(m_lock); m_done.emplace_back(name, std::move(b));
            }
            CoUninitialize();
        }
        std::unique_ptr<Pictures> m_pictures; std::thread m_thread; std::mutex m_lock; std::condition_variable m_wake; std::deque<std::string> m_want; std::vector<std::pair<std::string, Bitmap>> m_done; bool m_stop = false;
    };

    struct Painter::Impl
    {
        float meant = 1.5f;   // pixels of a unit where letters and effects are measured
        struct Face { std::string file; ComPtr<IDWriteFontFace1> face; float up = 0, down = 0, em = 1, drop = 0; FT_Face game = nullptr; std::shared_ptr<std::vector<BYTE>> bytes; };
        struct Texture { ComPtr<ID3D11ShaderResourceView> view; float w = 0, h = 0; };
        struct Sign { Icon icon; std::string key; float wide = 0; };        // a picture in a text, `key` stands on it
        struct Glyph { float x = 0, y = 0, w = 0, h = 0, u = 0, v = 0; };   // its box from the pen on the line's top left, and its corner in the atlas
        struct Pen { uint32_t point; UINT16 glyph; float at; int color; bool boxed = false; float x = 0, y = 0, w = 0, h = 0; const Sign* sign = nullptr; const Face* face = nullptr; };
        struct Row { std::vector<Pen> pens; float wide = 0; };
        struct Target { ComPtr<ID3D11Texture2D> texture; ComPtr<ID3D11RenderTargetView> into; ComPtr<ID3D11ShaderResourceView> view; UINT w = 0, h = 0; uint64_t used = 0; bool taken = false; };
        struct Letter { int color; uint32_t point; const Sign* sign = nullptr; };
        std::map<std::string, std::unique_ptr<Sign>> signs;

        Painter* own = nullptr; Loader loader; uint64_t frame = 0;
        ComPtr<ID3D11Device> device; ComPtr<IDWriteFactory> write;
        ComPtr<ID3D11VertexShader> vs; ComPtr<ID3D11PixelShader> ps, light; ComPtr<ID3D11InputLayout> layout; ComPtr<ID3D11Buffer> vertices, effect;
        ComPtr<ID3D11SamplerState> sampler, round; ComPtr<ID3D11BlendState> blends[2][Blends]; ComPtr<ID3D11DepthStencilState> depth; ComPtr<ID3D11RasterizerState> raster;
        FT_Library type = nullptr; std::map<std::string, Face> faces; std::unordered_map<std::string, Texture> images; std::vector<std::string> unknown; 
        std::map<std::tuple<const Face*, UINT16, int>, Glyph> glyphs; ComPtr<ID3D11Texture2D> atlas, behind, canvas; ComPtr<ID3D11RenderTargetView> canvasInto; ComPtr<ID3D11ShaderResourceView> atlasView, behindView; UINT penX = 1, penY = 1, tall = 0; bool full = false; std::vector<std::unique_ptr<Target>> targets;

        Texture Upload(const Bitmap& b) const
        {
            Texture t; t.w = float(b.w); t.h = float(b.h); ComPtr<ID3D11Texture2D> texture;
            D3D11_TEXTURE2D_DESC d{}; d.Width = UINT(b.w); d.Height = UINT(b.h); d.ArraySize = 1; d.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = 1; d.Usage = D3D11_USAGE_IMMUTABLE; d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            std::vector<D3D11_SUBRESOURCE_DATA> data{ { b.rgba.data(), UINT(b.w * 4), 0 } }; for (const auto& l : b.levels) data.push_back({ l.data(), UINT((std::max)(1, b.w >> data.size()) * 4), 0 });
            d.MipLevels = UINT(data.size());
            if (SUCCEEDED(device->CreateTexture2D(&d, data.data(), &texture))) device->CreateShaderResourceView(texture.Get(), nullptr, &t.view);
            return t;
        }

        const Texture& Image(const std::string& raw)
        {
            const std::string name = Lower(raw); const auto it = images.find(name); if (it != images.end()) return it->second;
            Bitmap b; b.w = b.h = 1;
            if (name == "$white" || name == "white") b.rgba.assign(4, 255);
            else if (name == "$black" || name == "black") b.rgba = { 0, 0, 0, 255 };
            else if (name.empty() || name == "blacktransparent" || name == "$blacktransparent" || name == "blacktransparent_") b.rgba.assign(4, 0);
            if (!b.rgba.empty()) return images[name] = Upload(b);
            if (!loader.game) { loader.game = &own->game; loader.root = own->root; loader.folders = own->stockImages; }   // before its thread starts
            if (own->wait) { if (loader.Read(name, b)) return images[name] = Upload(b); unknown.push_back(name); }
            else loader.Want(name);
            return images[name] = Texture();
        }

        void Collect() { for (auto& p : loader.Done()) if (p.second.w) images[p.first] = Upload(p.second); else unknown.push_back(p.first); }

        const Face& Font(const std::string& raw)
        {
            const std::string name = Lower(raw); const auto it = faces.find(name); if (it != faces.end()) return it->second;
            Face f; if (own->game.drop) f.drop = own->game.drop(name);
            // the game's files, its default font as the engine does, then one of Windows
            std::vector<std::wstring> tries = own->game.fonts(*own, name); const size_t real = tries.size();
            for (const std::wstring& f : own->stockFonts) tries.push_back(f + L"\\default.ttf");
            wchar_t windows[MAX_PATH] = {}; GetWindowsDirectoryW(windows, MAX_PATH); tries.push_back(std::wstring(windows) + L"\\Fonts\\framd.ttf"); tries.push_back(std::wstring(windows) + L"\\Fonts\\arial.ttf");
            for (size_t n = 0; n < tries.size(); ++n)
            {
                const std::wstring& t = tries[n]; if (!IsFile(t)) continue;
                ComPtr<IDWriteFontFile> ff; BOOL ok = FALSE; DWRITE_FONT_FILE_TYPE ft; DWRITE_FONT_FACE_TYPE kind; UINT32 count = 0; ComPtr<IDWriteFontFace> face;
                if (FAILED(write->CreateFontFileReference(t.c_str(), nullptr, &ff)) || FAILED(ff->Analyze(&ok, &ft, &kind, &count)) || !ok || !count) continue;
                IDWriteFontFile* one = ff.Get(); if (FAILED(write->CreateFontFace(kind, 1, &one, 0, DWRITE_FONT_SIMULATIONS_NONE, &face)) || FAILED(face.As(&f.face))) continue;
                f.file = n < real ? "" : "? "; for (wchar_t c : t) f.file += char(c < 128 ? c : '?');
                DWRITE_FONT_METRICS m; face->GetMetrics(&m); f.em = m.designUnitsPerEm; f.up = m.ascent; f.down = m.descent;
                if (type || !FT_Init_FreeType(&type))
                {
                    std::ifstream in(t, std::ios::binary); f.bytes = std::make_shared<std::vector<BYTE>>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
                    if (FT_New_Memory_Face(type, f.bytes->data(), FT_Long(f.bytes->size()), 0, &f.game)) f.game = nullptr;
                }
                // the game's FreeType takes the `hhea` table's line
                const void* data = nullptr; UINT32 size = 0; void* hold = nullptr; BOOL there = FALSE;
                if (SUCCEEDED(face->TryGetFontTable(DWRITE_MAKE_OPENTYPE_TAG('h', 'h', 'e', 'a'), &data, &size, &hold, &there)) && there)
                {
                    const uint8_t* p = static_cast<const uint8_t*>(data); if (size >= 8) { const int up = int16_t(p[4] << 8 | p[5]), down = -int16_t(p[6] << 8 | p[7]); if (up + down > 0) { f.up = float(up); f.down = float(down); } }
                    face->ReleaseFontTable(hold);
                }
                break;
            }
            return faces[name] = f;
        }

        // A glyph as the game loads it: small letters through FreeType's own hinter, which changes their widths too
        static bool Hinted(const Face& f, UINT16 glyph, float height, bool own)
        {
            if (!f.game) return false;
            FT_Size_RequestRec line{ FT_SIZE_REQUEST_TYPE_REAL_DIM, 0, FT_Long(height) << 6, 0, 0 };
            return !FT_Request_Size(f.game, &line) && !FT_Load_Glyph(f.game, glyph, own || height >= kField || FT_IS_FIXED_WIDTH(f.game) ? FT_LOAD_NO_BITMAP : FT_LOAD_NO_BITMAP | FT_LOAD_FORCE_AUTOHINT);
        }

        // The game's font for a letter that the text's own font does not have, or that font again
        const Face& Has(const Face& f, UINT32 point, UINT16& glyph)
        {
            for (const char* const* n = own->game.others; n && *n; ++n) { const Face& o = Font(*n); UINT16 g = 0; if (o.face && o.file[0] != '?' && SUCCEEDED(o.face->GetGlyphIndices(&point, 1, &g)) && g) { glyph = g; return o; } }
            return f;
        }

        // Pen places of a line in pixels, whole steps as the game's FreeType gives them
        void Shape(const Face& f, const std::vector<Letter>& text, float height, float letters, bool field, Row& row)
        {
            row.pens.clear(); row.wide = 0; if (!f.face || text.empty()) return;
            const UINT32 n = UINT32(text.size()); std::vector<UINT32> points; for (const Letter& l : text) points.push_back(l.point); std::vector<UINT16> g(n); std::vector<INT32> wide(n), kern(n);
            f.face->GetGlyphIndices(points.data(), n, g.data()); f.face->GetDesignGlyphAdvances(n, g.data(), wide.data(), FALSE); if (f.face->HasKerningPairs()) f.face->GetKerningPairAdjustments(n, g.data(), kern.data());
            const float scale = height / (f.up + f.down); float pen = 0;
            for (UINT32 i = 0; i < n; ++i)
            {
                const Face& o = g[i] || text[i].sign || !own->game.others ? f : Has(f, points[i], g[i]); if (&o != &f) { o.face->GetDesignGlyphAdvances(1, &g[i], &wide[i], FALSE); kern[i] = 0; }
                const float by = &o == &f ? scale : height / (o.up + o.down); float step = (field ? std::floor(wide[i] * by) : std::floor(wide[i] * by + 0.5f)) + std::floor(kern[i] * scale + 0.5f);
                Pen p{ points[i], g[i], pen, text[i].color }; p.face = &o; if (Hinted(o, g[i], height, field)) { FT_Vector pair{}; if (i + 1 < n && &o == &f) FT_Get_Kerning(f.game, g[i], g[i + 1], FT_KERNING_DEFAULT, &pair); step = float(o.game->glyph->advance.x / 64 + pair.x / 64); }
                // a distance letter fills whole pixels, plus its border
                if (field && height < kField && o.game) { const FT_Glyph_Metrics& b = o.game->glyph->metrics; const float edge = height / kField * kBorder; p.boxed = b.width > 0; p.x = float(b.horiBearingX >> 6) - edge; p.y = float((o.game->size->metrics.ascender >> 6) - (b.horiBearingY >> 6)) - edge; p.w = float(b.width >> 6) + 2 * edge; p.h = float(b.height >> 6) + 2 * edge; }
                if ((p.sign = text[i].sign) != nullptr) { step = std::floor(p.sign->icon.wide * height + 0.5f); if (!p.sign->key.empty()) { const Icon& k = p.sign->icon; const float wide = Lay(Font(k.font), p.sign->key, std::floor(height * k.letter), 0, 0, false)[0].wide + height * k.high / 2; step = (std::max)(step, std::floor(wide)); } p.w = step; }
                row.pens.push_back(p); pen += step + letters;
            }
            row.wide = pen - letters;
        }

        const Sign* Find(const std::string& name, bool key)
        {
            std::unique_ptr<Sign>& s = signs[(key ? "key " : "") + name]; if (!s) { s = std::make_unique<Sign>(); if (key) s->key = name; if (!own->game.icon(key ? "" : name, s->icon)) s->icon.picture.clear(); }
            return s->icon.picture.empty() ? nullptr : s.get();
        }

        // Lines as the game breaks them: at spaces, when a word passes the width. Widths are those of plain letters, a wrapped line keeps its last spacing
        std::vector<Row> Lay(const Face& f, const std::string& raw, float height, float letters, float width, bool field)
        {
            std::vector<Row> out; std::vector<Letter> line, word; const std::wstring all = Wide(raw); int color = 7; const auto close = [&] { Row r; while (!line.empty() && line.back().point == L' ' && width > 0) line.pop_back(); Shape(f, line, height, letters, field, r); if (field && height < kField) { Row plain; Shape(f, line, height, letters, false, plain); r.wide = plain.wide; } if (width > 0 && own->game.lastSpace && !r.pens.empty()) r.wide += letters; out.push_back(std::move(r)); line.clear(); };
            const auto put = [&] { if (!line.empty() && width > 0) { std::vector<Letter> both = line; both.insert(both.end(), word.begin(), word.end()); Row r; Shape(f, both, height, letters, height >= kField, r); if (int(r.wide + 0.5f) > int(width + 0.5f)) close(); } line.insert(line.end(), word.begin(), word.end()); word.clear(); };
            for (size_t i = 0; i < all.size(); ++i)
            {
                uint32_t c = all[i];
                if (const bool key = c == kKeyBegin; own->game.icon && (key || (c == L'^' && i + 1 < all.size() && all[i + 1] == L'B')))
                    if (const size_t end = all.find(key ? wchar_t(kKeyEnd) : L'^', i + 1); end != std::wstring::npos)
                    {
                        const Sign* s = Find(Narrow(all.substr(i + (key ? 1 : 2), end - i - (key ? 1 : 2))), key); i = end; if (s) word.push_back({ color, 0xFFFC, s }); continue;
                    }
                if (c == L'^' && i + 1 < all.size() && iswalnum(all[i + 1])) { if (all[i + 1] >= L'0' && all[i + 1] <= L'9') color = (std::min)(int(all[i + 1] - L'0'), 7); ++i; continue; }
                if (c >= 0xD800 && c < 0xDC00 && i + 1 < all.size()) c = 0x10000 + ((c - 0xD800) << 10) + (all[++i] - 0xDC00);
                if (c == L'\n') { put(); close(); } else if (c == L' ') { put(); line.push_back({ color, c }); } else word.push_back({ color, c });
            }
            put(); close(); return out;
        }

        // How much of each pixel a glyph covers, its corner from the pen on the line's top
        bool Cover(const Face& f, UINT16 glyph, float height, std::vector<BYTE>& cover, RECT& r) const
        {
            if (height < kField && Hinted(f, glyph, height, false) && !FT_Render_Glyph(f.game->glyph, FT_RENDER_MODE_NORMAL))
            {
                const FT_GlyphSlot g = f.game->glyph; const FT_Bitmap& b = g->bitmap; if (b.width <= 0 || b.rows <= 0) return false;
                r.left = g->bitmap_left; r.top = (f.game->size->metrics.ascender >> 6) - g->bitmap_top; r.right = r.left + LONG(b.width); r.bottom = r.top + LONG(b.rows); cover.resize(size_t(b.width) * b.rows);
                for (int y = 0; y < int(b.rows); ++y) std::copy(b.buffer + y * b.pitch, b.buffer + y * b.pitch + b.width, &cover[size_t(y) * b.width]); return true;
            }
            const float zero = 0; DWRITE_GLYPH_RUN run{}; run.fontFace = f.face.Get(); run.fontEmSize = height * f.em / (f.up + f.down); run.glyphCount = 1; run.glyphIndices = &glyph; run.glyphAdvances = &zero; ComPtr<IDWriteGlyphRunAnalysis> a;
            if (FAILED(write->CreateGlyphRunAnalysis(&run, 1, nullptr, DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC, DWRITE_MEASURING_MODE_NATURAL, 0, height * f.up / (f.up + f.down), &a)) || FAILED(a->GetAlphaTextureBounds(DWRITE_TEXTURE_CLEARTYPE_3x1, &r)) || r.right <= r.left || r.bottom <= r.top) return false;
            const int w = r.right - r.left, h = r.bottom - r.top; if (w > 1800 || h > 1800) return false; std::vector<BYTE> alpha(size_t(w) * h * 3); if (FAILED(a->CreateAlphaTexture(DWRITE_TEXTURE_CLEARTYPE_3x1, &r, alpha.data(), UINT32(alpha.size())))) return false;
            cover.resize(size_t(w) * h); for (size_t i = 0; i < cover.size(); ++i) cover[i] = BYTE((alpha[i * 3] + alpha[i * 3 + 1] + alpha[i * 3 + 2]) / 3); return true;
        }

        // Squared distance to the nearest 0 along one line, Felzenszwalb and Huttenlocher
        static void Nearest(const float* f, int n, float* d, std::vector<int>& v, std::vector<float>& z)
        {
            int k = 0; v[0] = 0; z[0] = -1e20f; z[1] = 1e20f;
            for (int q = 1; q < n; ++q)
            {
                float s; for (;;) { const int p = v[k]; s = ((f[q] + float(q) * q) - (f[p] + float(p) * p)) / (2.0f * (q - p)); if (s > z[k] || !k) break; --k; }
                if (s <= z[k]) { v[0] = q; z[1] = 1e20f; k = 0; continue; }
                v[++k] = q; z[k] = s; z[k + 1] = 1e20f;
            }
            k = 0; for (int q = 0; q < n; ++q) { while (z[k + 1] < q) ++k; d[q] = float(q - v[k]) * (q - v[k]) + f[v[k]]; }
        }
        static std::vector<float> Far(const std::vector<BYTE>& in, int w, int h, bool to)
        {
            std::vector<float> g(size_t(w) * h), f((std::max)(w, h)), d(f.size()), z(f.size() + 1); std::vector<int> v(f.size()); for (size_t i = 0; i < g.size(); ++i) g[i] = (in[i] > 127) == to ? 0.0f : 1e12f;
            for (int x = 0; x < w; ++x) { for (int y = 0; y < h; ++y) f[y] = g[size_t(y) * w + x]; Nearest(f.data(), h, d.data(), v, z); for (int y = 0; y < h; ++y) g[size_t(y) * w + x] = d[y]; }
            for (int y = 0; y < h; ++y) { std::copy(&g[size_t(y) * w], &g[size_t(y) * w] + w, f.begin()); Nearest(f.data(), w, d.data(), v, z); for (int x = 0; x < w; ++x) g[size_t(y) * w + x] = std::sqrt(d[x]); }
            return g;
        }

        // A letter in the atlas. size 0 = a distance letter: 128 at the edge, 8 more for each pixel inside of a 64 pixel line
        const Glyph* Letters(ID3D11DeviceContext* c, const Face& f, UINT16 glyph, int size)
        {
            const auto key = std::make_tuple(&f, glyph, size); const auto it = glyphs.find(key); if (it != glyphs.end()) return &it->second;
            std::vector<BYTE> cover; RECT r{}; Glyph g; if (!Cover(f, glyph, size ? float(size) : float(kField * kFiner), cover, r)) return &(glyphs[key] = g);
            int w = r.right - r.left, h = r.bottom - r.top; g.x = float(r.left); g.y = float(r.top);
            if (!size)
            {
                const int left = int(std::floor(float(r.left) / kFiner)) - kBorder, top = int(std::floor(float(r.top) / kFiner)) - kBorder, nw = int(std::ceil(float(r.right) / kFiner)) + kBorder - left, nh = int(std::ceil(float(r.bottom) / kFiner)) + kBorder - top;
                std::vector<BYTE> wide(size_t(nw) * nh * kFiner * kFiner); for (int y = 0; y < h; ++y) std::copy(&cover[size_t(y) * w], &cover[size_t(y) * w] + w, &wide[size_t(r.top - top * kFiner + y) * nw * kFiner + (r.left - left * kFiner)]);
                const std::vector<float> in = Far(wide, nw * kFiner, nh * kFiner, false), out = Far(wide, nw * kFiner, nh * kFiner, true); cover.assign(size_t(nw) * nh, 0);
                for (int y = 0; y < nh; ++y) for (int x = 0; x < nw; ++x) { float d = 0; for (int q = 0; q < 4; ++q) { const size_t at = size_t(y * kFiner + kFiner / 2 - q / 2) * nw * kFiner + x * kFiner + kFiner / 2 - q % 2; d += (in[at] - out[at]) / 4; } cover[size_t(y) * nw + x] = BYTE((std::min)((std::max)(128 + 8 * d / kFiner, 0.0f), 255.0f)); }
                w = nw; h = nh; g.x = float(left); g.y = float(top);
            }
            if (penX + w + 1 > kAtlas) { penX = 1; penY += tall + 1; tall = 0; }
            if (penY + h + 1 > kAtlas) { full = true; return nullptr; }
            const D3D11_BOX box{ penX, penY, 0, penX + UINT(w), penY + UINT(h), 1 }; c->UpdateSubresource(atlas.Get(), 0, &box, cover.data(), UINT(w), 0);
            g.w = float(w); g.h = float(h); g.u = float(penX); g.v = float(penY); penX += w + 1; tall = (std::max)(tall, UINT(h)); return &(glyphs[key] = g);
        }

        // A texture for a group, kept while something of that size is drawn
        Target* Group(UINT w, UINT h)
        {
            w = (w + 127) / 128 * 128; h = (h + 127) / 128 * 128; for (auto& t : targets) if (!t->taken && t->w == w && t->h == h) { t->taken = true; t->used = frame; return t.get(); }
            auto t = std::make_unique<Target>(); t->w = w; t->h = h; t->taken = true; t->used = frame; D3D11_TEXTURE2D_DESC d{}; d.Width = w; d.Height = h; d.MipLevels = d.ArraySize = 1; d.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS; d.SampleDesc.Count = 1; d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            const CD3D11_RENDER_TARGET_VIEW_DESC in(D3D11_RTV_DIMENSION_TEXTURE2D, own->game.light ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM); const CD3D11_SHADER_RESOURCE_VIEW_DESC out(D3D11_SRV_DIMENSION_TEXTURE2D, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 1);
            if (FAILED(device->CreateTexture2D(&d, nullptr, &t->texture)) || FAILED(device->CreateRenderTargetView(t->texture.Get(), &in, &t->into)) || FAILED(device->CreateShaderResourceView(t->texture.Get(), &out, &t->view))) return nullptr;
            targets.push_back(std::move(t)); return targets.back().get();
        }

        // A copy of the target that blends light, false when the target cannot be copied so
        bool Canvas(ID3D11DeviceContext* c, ID3D11RenderTargetView* into, ComPtr<ID3D11Texture2D>& from)
        {
            ComPtr<ID3D11Resource> r; if (!into) return false; into->GetResource(&r); if (FAILED(r.As(&from))) return false; D3D11_TEXTURE2D_DESC d{}, was{}; from->GetDesc(&d); D3D11_RENDER_TARGET_VIEW_DESC v{}; into->GetDesc(&v);
            const bool red = v.Format == DXGI_FORMAT_R8G8B8A8_UNORM, blue = v.Format == DXGI_FORMAT_B8G8R8A8_UNORM; if ((!red && !blue) || d.SampleDesc.Count > 1 || d.ArraySize > 1 || v.Texture2D.MipSlice) return false;
            d.Format = red ? DXGI_FORMAT_R8G8B8A8_TYPELESS : DXGI_FORMAT_B8G8R8A8_TYPELESS; if (canvas) canvas->GetDesc(&was);
            if (!canvas || was.Width != d.Width || was.Height != d.Height || was.Format != d.Format)
            {
                d.MipLevels = 1; d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_RENDER_TARGET; d.CPUAccessFlags = d.MiscFlags = 0; canvas.Reset(); canvasInto.Reset(); const CD3D11_RENDER_TARGET_VIEW_DESC view(D3D11_RTV_DIMENSION_TEXTURE2D, red ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_B8G8R8A8_UNORM_SRGB);
                if (FAILED(device->CreateTexture2D(&d, nullptr, &canvas)) || FAILED(device->CreateRenderTargetView(canvas.Get(), &view, &canvasInto))) { canvas.Reset(); return false; }
            }
            c->CopySubresourceRegion(canvas.Get(), 0, 0, 0, 0, from.Get(), 0, nullptr); return true;
        }

        // The picture as it is before the HUD, for the materials that blur it
        ID3D11ShaderResourceView* Behind(ID3D11DeviceContext* c)
        {
            ComPtr<ID3D11RenderTargetView> into; c->OMGetRenderTargets(1, &into, nullptr); if (!into) return nullptr; ComPtr<ID3D11Resource> r; into->GetResource(&r); ComPtr<ID3D11Texture2D> t; if (FAILED(r.As(&t))) return nullptr;
            D3D11_TEXTURE2D_DESC d{}, was{}; t->GetDesc(&d); D3D11_RENDER_TARGET_VIEW_DESC v{}; into->GetDesc(&v); if (d.SampleDesc.Count > 1 || d.ArraySize > 1) return nullptr; if (behind) behind->GetDesc(&was);
            if (!behind || was.Width != d.Width || was.Height != d.Height || was.Format != d.Format)
            {
                d.MipLevels = 1; d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_SHADER_RESOURCE; d.CPUAccessFlags = d.MiscFlags = 0; behind.Reset(); behindView.Reset(); D3D11_SHADER_RESOURCE_VIEW_DESC s{}; s.Format = v.Format; s.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; s.Texture2D.MipLevels = 1;
                if (FAILED(device->CreateTexture2D(&d, nullptr, &behind)) || FAILED(device->CreateShaderResourceView(behind.Get(), &s, &behindView))) return nullptr;
            }
            c->CopySubresourceRegion(behind.Get(), 0, 0, 0, 0, t.Get(), 0, nullptr); return behindView.Get();
        }
    };

    Painter::Painter(const Game& of) : game(of), m(new Impl) { m->own = this; }
    Painter::~Painter() { if (m && m->type) FT_Done_FreeType(m->type); }
    const std::vector<std::string>& Painter::Unknown() const { return m->unknown; }
    std::map<std::string, std::string> Painter::Fonts() const { std::map<std::string, std::string> out; for (const auto& f : m->faces) out[f.first] = f.second.file; return out; }
    size_t Painter::Textures() const { return m->images.size() + m->targets.size(); }

    bool Painter::Start(ID3D11Device* device, std::string& error)
    {
        m->device = device; ComPtr<ID3DBlob> v, p, l, why;
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(m->write.GetAddressOf())))) { error = "DirectWrite did not start"; return false; }
        if (FAILED(D3DCompile(kShader, sizeof kShader - 1, nullptr, nullptr, nullptr, "vs", "vs_4_0", 0, 0, &v, &why)) || FAILED(D3DCompile(kShader, sizeof kShader - 1, nullptr, nullptr, nullptr, "ps", "ps_4_0", 0, 0, &p, &why)) || FAILED(D3DCompile(kShader, sizeof kShader - 1, nullptr, nullptr, nullptr, "light", "ps_4_0", 0, 0, &l, &why)))
        { error = why ? static_cast<const char*>(why->GetBufferPointer()) : "the shaders did not compile"; return false; }
        const D3D11_INPUT_ELEMENT_DESC in[] = { { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 }, { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 }, { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0 } };
        D3D11_BUFFER_DESC b{}; b.ByteWidth = kMaxQuads * 6 * sizeof(Vertex); b.Usage = D3D11_USAGE_DYNAMIC; b.BindFlags = D3D11_BIND_VERTEX_BUFFER; b.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        D3D11_SAMPLER_DESC s{}; s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; s.MaxLOD = D3D11_FLOAT32_MAX;
        const auto blend = [&](bool alpha, Blend how)
        {
            D3D11_BLEND_DESC d{}; auto& t = d.RenderTarget[0]; t.BlendEnable = TRUE; t.BlendOp = t.BlendOpAlpha = D3D11_BLEND_OP_ADD; t.RenderTargetWriteMask = alpha ? 15 : 7;
            t.SrcBlend = how == Times || how == Less ? D3D11_BLEND_ZERO : how == Replace ? D3D11_BLEND_ONE : D3D11_BLEND_SRC_ALPHA; t.DestBlend = how == Times ? D3D11_BLEND_SRC_COLOR : how == Less ? D3D11_BLEND_INV_SRC_COLOR : how == Replace ? D3D11_BLEND_ZERO : how == Add ? D3D11_BLEND_ONE : D3D11_BLEND_INV_SRC_ALPHA;
            t.SrcBlendAlpha = how == Times || how == Less || how == Replace ? D3D11_BLEND_ONE : D3D11_BLEND_SRC_ALPHA; t.DestBlendAlpha = how == Times || how == Less || how == Replace ? D3D11_BLEND_ZERO : how == Add ? D3D11_BLEND_ONE : D3D11_BLEND_INV_SRC_ALPHA; return SUCCEEDED(device->CreateBlendState(&d, &m->blends[alpha][how]));
        };
        D3D11_BUFFER_DESC e = b; e.ByteWidth = sizeof(Effect); e.BindFlags = D3D11_BIND_CONSTANT_BUFFER; D3D11_DEPTH_STENCIL_DESC z{}; z.DepthFunc = D3D11_COMPARISON_ALWAYS; D3D11_SAMPLER_DESC wrap = s; wrap.AddressU = wrap.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
        D3D11_TEXTURE2D_DESC a{}; a.Width = a.Height = kAtlas; a.MipLevels = a.ArraySize = 1; a.Format = DXGI_FORMAT_R8_UNORM; a.SampleDesc.Count = 1; a.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        for (int alpha = 0; alpha < 2; ++alpha) for (int how = 0; how < Blends; ++how) if (!blend(alpha != 0, Blend(how))) { error = "a blend state was refused"; return false; }
        D3D11_RASTERIZER_DESC r{}; r.FillMode = D3D11_FILL_SOLID; r.CullMode = D3D11_CULL_NONE; r.ScissorEnable = TRUE;
        const bool ok = SUCCEEDED(device->CreateVertexShader(v->GetBufferPointer(), v->GetBufferSize(), nullptr, &m->vs)) && SUCCEEDED(device->CreatePixelShader(p->GetBufferPointer(), p->GetBufferSize(), nullptr, &m->ps)) && SUCCEEDED(device->CreatePixelShader(l->GetBufferPointer(), l->GetBufferSize(), nullptr, &m->light)) &&
            SUCCEEDED(device->CreateInputLayout(in, 3, v->GetBufferPointer(), v->GetBufferSize(), &m->layout)) && SUCCEEDED(device->CreateBuffer(&b, nullptr, &m->vertices)) && SUCCEEDED(device->CreateSamplerState(&s, &m->sampler)) &&
            SUCCEEDED(device->CreateSamplerState(&wrap, &m->round)) && SUCCEEDED(device->CreateTexture2D(&a, nullptr, &m->atlas)) && SUCCEEDED(device->CreateShaderResourceView(m->atlas.Get(), nullptr, &m->atlasView)) && SUCCEEDED(device->CreateBuffer(&e, nullptr, &m->effect)) && SUCCEEDED(device->CreateDepthStencilState(&z, &m->depth)) && SUCCEEDED(device->CreateRasterizerState(&r, &m->raster));
        if (!ok) error = "a Direct3D object was refused"; return ok;
    }

    float Painter::Measure(const std::string& font, const std::string& text, float height, float letters)
    {
        m->meant = lines / game.height; if (!m->write || height <= 0) return 0; const float size = float(int(height * m->meant + game.textUp)); float most = 0; if (size < 1) return 0;
        for (const Impl::Row& r : m->Lay(m->Font(font), text, size, letters * m->meant, 0, size >= kField)) most = (std::max)(most, r.wide); return most / m->meant;
    }

    bool Painter::Size(const std::string& picture, float& w, float& h) { const Impl::Texture& t = m->Image(picture); w = t.w; h = t.h; return w > 0; }

    void Painter::Draw(ID3D11DeviceContext* c, const std::vector<Item>& items, float x, float y, float w, float h)
    {
        if (!m->vs || w < 1 || h < 1) return;
        ++m->frame; m->Collect(); m->meant = lines / game.height; const float k = h / game.height, fine = h / lines; std::vector<Vertex> out;
        if (m->full) { m->glyphs.clear(); m->penX = m->penY = 1; m->tall = 0; m->full = false; }
        for (auto& t : m->targets) t->taken = false;
        m->targets.erase(std::remove_if(m->targets.begin(), m->targets.end(), [&](const auto& t) { return t->used + 120 < m->frame; }), m->targets.end());
        struct Batch { ID3D11ShaderResourceView* view; ID3D11ShaderResourceView* second; Blend blend; int into; UINT first; Effect effect; }; std::vector<Batch> batches; std::vector<ComPtr<ID3D11ShaderResourceView>> hold;
        // where each group is drawn: its corner on the picture in pixels and its size, two pixels in from the texture's edge
        struct Room { Impl::Target* target = nullptr; float x = 0, y = 0; int w = 0, h = 0; }; std::vector<Room> rooms(1); constexpr float kIn = 2; ID3D11ShaderResourceView* scene = nullptr; bool asked = false;
        for (const Item& i : items) if (i.of > 0)
        {
            Room r; r.x = i.m[2] * k; r.y = i.m[5] * k; r.w = (std::min)((std::max)(int(i.w * k + 0.5f), 1), 3072); r.h = (std::min)((std::max)(int(i.h * k + 0.5f), 1), 1680); r.target = m->Group(UINT(r.w) + 4, UINT(r.h) + 4); if (rooms.size() <= size_t(i.of)) rooms.resize(size_t(i.of) + 1); rooms[size_t(i.of)] = r;
        }
        // a quad in the item's units, px and py are the texture's corners
        const auto quad = [&](const Item& i, const Material& by, ID3D11ShaderResourceView* view, const float* box, const float* uv, const float* color)
        {
            if (!view || out.size() + 6 > kMaxQuads * 6 || size_t(i.into) >= rooms.size() || (i.into && !rooms[size_t(i.into)].target)) return;
            const Room& in = rooms[size_t(i.into)]; const float tw = i.into ? float(in.target->w) : w, th = i.into ? float(in.target->h) : h, dx = i.into ? kIn - in.x : 0, dy = i.into ? kIn - in.y : 0; ID3D11ShaderResourceView* second = nullptr;
            Effect fx{}; const bool group = i.of > 0; fx.how[0] = float(by.kind); fx.edge[2] = fx.edge[3] = 1; fx.how[3] = by.blend == Times ? 1.0f : by.blend == Less ? -1.0f : 0.0f; if (by.kind) memcpy(fx.v, i.shader, sizeof fx.v); if (by.kind == 3 || by.kind == 4 || by.kind == 38 || by.kind == 39 || by.kind == 42 || by.kind == 44 || (by.kind >= 6 && by.kind <= 14 && i.shader[4][0] != 0)) fx.how[1] = float(time);
            fx.port[0] = (i.into ? 0 : -x) - dx; fx.port[1] = (i.into ? 0 : -y) - dy; fx.port[2] = 1 / w; fx.port[3] = 1 / h;
            if (group)
            {
                // shifts are shares of the game's 3072 x 1680 texture, the ghost counts pixels of the screen in it
                const Room& mine = rooms[size_t(i.of)]; const float gw = float(mine.target->w), gh = float(mine.target->h), edge[4] = { kIn / gw, kIn / gh, (kIn + mine.w) / gw, (kIn + mine.h) / gh }; std::copy(edge, edge + 4, fx.edge); fx.step[0] = fine / gw; fx.step[1] = fine / gh; fx.step[2] = 1.6f * fx.step[0]; fx.step[3] = 1.5556f * fx.step[1];
                if (by.kind == 6 || by.kind == 13 || by.kind == 14) second = m->Image(game.tint).view.Get();
            }
            if (by.kind == 15 || by.kind == 8 || by.kind == 34)
            {
                if (!asked) { asked = true; scene = m->Behind(c); } if (!scene) return; second = scene; D3D11_TEXTURE2D_DESC d; m->behind->GetDesc(&d); fx.port[2] = 1.0f / d.Width; fx.port[3] = 1.0f / d.Height; fx.port[0] += x; fx.port[1] += y; fx.step[0] = fx.step[1] = fine;
            }
            // the boxes that cut, the innermost first. Points come in as pixels of the target
            int cuts = 0; for (const Clip* cut = i.mask.get(); cut && cuts < kMaxCuts; cut = cut->up.get(), ++cuts) for (int row = 0; row < 3; ++row)
            {
                const float ox = second && second == scene ? x : 0, oy = second && second == scene ? y : 0; float* o = fx.cut[cuts * 3 + row]; o[0] = cut->m[row * 3] / k; o[1] = cut->m[row * 3 + 1] / k; o[2] = cut->m[row * 3 + 2] - o[0] * ox - o[1] * oy;
            }
            fx.how[2] = float(cuts);
            const auto at = [&](float px, float py, float u, float v) { const float d = i.m[6] * px + i.m[7] * py + i.m[8]; Vertex o{ ((i.m[0] * px + i.m[1] * py + i.m[2]) * k + dx * d) / tw * 2 - d, d - ((i.m[3] * px + i.m[4] * py + i.m[5]) * k + dy * d) / th * 2, d, u, v, { color[0], color[1], color[2], color[3] } }; return o; };
            const auto same = [&](const Batch& b) { return b.view == view && b.second == second && b.blend == by.blend && b.into == i.into && !memcmp(&b.effect, &fx, sizeof fx); };
            if (batches.empty() || !same(batches.back())) { batches.push_back({ view, second, by.blend, i.into, UINT(out.size()), fx }); hold.push_back(view); }
            const Vertex a = at(box[0], box[1], uv[0], uv[1]), b = at(box[2], box[1], uv[2], uv[1]), d = at(box[0], box[3], uv[0], uv[3]), e = at(box[2], box[3], uv[2], uv[3]); out.insert(out.end(), { a, b, d, d, b, e });
        };
        const std::function<void(const Item&)> show = [&](const Item& i)
        {
            const Material by = game.material(i.effect); const float all[4] = { 0, 0, i.w, i.h }, whole[4] = { 0, 0, 1, 1 };
            if (i.of > 0) { const Room& r = rooms[size_t(i.of)]; if (r.target) { const float gw = float(r.target->w), gh = float(r.target->h), uv[4] = { kIn / gw, kIn / gh, (kIn + r.w) / gw, (kIn + r.h) / gh }; quad(i, by, r.target->view.Get(), all, uv, i.rgba); } return; }
            if (i.text.empty()) { quad(i, by, m->Image(i.image).view.Get(), all, whole, i.rgba); return; }
            // steps are measured on a screen of 1080 lines, letters are made as high as the element is on this one
            float high = i.size > 0 ? i.size : i.h; const Impl::Face& f = m->Font(i.font);
            if (i.shrink && !i.wrap && i.w > 0) if (const float wide = Measure(i.font, i.text, high, i.letters); wide > i.w) high *= i.w / wide;
            const float meant = float(int(high * m->meant + game.textUp)); const int size = int(high * k + game.textUp); if (meant < 1 || size < 2 || size > 1500) return; const bool glow = by.kind >= 22 && by.kind < 30, field = glow || meant >= kField; const Material how{ "", glow ? by.kind : field ? 21 : 20, glow || by.kind ? Over : by.blend }; const float made = field ? high / kField : high / size;
            const auto rows = m->Lay(f, i.text, meant, i.letters * m->meant, i.wrap ? i.w * m->meant : 0, field); const float step = high + i.lines, rest = i.h - high - step * (rows.size() - 1); float top = i.align & 16 ? rest / 2 : i.align & 32 ? rest : 0;
            // a line begins on a whole pixel when nothing scales or turns it
            const auto snap = [&](float at) { const float p = at / i.m[8] * k; return (std::floor(p + 0.4987f) - p) / k; };
            const bool plain = i.m[8] && std::fabs(i.m[0] / i.m[8] - 1) < 1e-3f && std::fabs(i.m[4] / i.m[8] - 1) < 1e-3f && std::fabs(i.m[1]) + std::fabs(i.m[3]) + std::fabs(i.m[6]) + std::fabs(i.m[7]) < 1e-4f; const float over = plain ? snap(i.m[2]) : 0; if (plain) top += snap(i.m[5]); if (f.drop) top += std::floor(f.drop * size + 0.5f) / k;
            for (const Impl::Row& row : rows)
            {
                const float wide = row.wide / m->meant, left = over + (i.align & 2 ? (i.w - wide) / 2 : i.align & 4 ? i.w - wide : 0);
                for (const Impl::Pen& p : row.pens)
                {
                    if (p.sign)
                    {
                        const Icon& n = p.sign->icon; const float tall = high * n.high, sx = left + p.at / m->meant, sy = top - f.drop * high + (high - tall) / 2, sw = p.w / m->meant, white[4] = { 1, 1, 1, i.rgba[3] }; const auto view = m->Image(n.picture).view.Get(); const bool key = !p.sign->key.empty();
                        const float x[4] = { sx, sx + tall / 4, sx + sw - tall / 4, sx + sw }, u[4] = { 0, 0.25f, 0.75f, 1 };
                        for (int part = 0; part < (key ? 3 : 1); ++part) { const float box[4] = { x[part], sy, x[key ? part + 1 : 3], sy + tall }, uv[4] = { u[part], 0, u[key ? part + 1 : 3], 1 }; quad(i, { "", 0, Over }, view, box, uv, white); }
                        if (!key) continue;
                        Item on = i; on.text = p.sign->key; on.font = n.font; on.size = high * n.letter; on.letters = 0; on.w = sw; on.h = tall; on.align = 2 | 16; on.wrap = on.shrink = false; on.rgba[0] = on.rgba[1] = on.rgba[2] = kInk;
                        for (int row = 0; row < 9; row += 3) on.m[row + 2] += on.m[row] * sx + on.m[row + 1] * sy;
                        show(on); continue;
                    }
                    const Impl::Face& o = *p.face; const Impl::Glyph* g = m->Letters(c, o, p.glyph, field ? 0 : size); if (!g || !g->w) continue;
                    const float line = &o == &f ? 0 : std::floor((f.up / (f.up + f.down) - o.up / (o.up + o.down)) * size + 0.5f) / k;   // both fonts stand on one line
                    const float gx = left + p.at / m->meant + (p.boxed ? p.x / m->meant : g->x * made), gy = top + line + (p.boxed ? p.y / m->meant : g->y * made), box[4] = { gx, gy, gx + (p.boxed ? p.w / m->meant : g->w * made), gy + (p.boxed ? p.h / m->meant : g->h * made) }, uv[4] = { g->u / kAtlas, g->v / kAtlas, (g->u + g->w) / kAtlas, (g->v + g->h) / kAtlas };
                    const float color[4] = { i.rgba[0] * kCodes[p.color][0], i.rgba[1] * kCodes[p.color][1], i.rgba[2] * kCodes[p.color][2], i.rgba[3] }; quad(i, how, m->atlasView.Get(), box, uv, color);
                }
                top += step;
            }
        };
        for (const Item& i : items) show(i);
        if (batches.empty()) return;

        // what the pass changes, as it was
        struct { ComPtr<ID3D11InputLayout> layout; ComPtr<ID3D11Buffer> vb, constants; UINT stride = 0, offset = 0; D3D11_PRIMITIVE_TOPOLOGY top; ComPtr<ID3D11VertexShader> vs; ComPtr<ID3D11PixelShader> ps; ComPtr<ID3D11GeometryShader> gs; ComPtr<ID3D11HullShader> hs; ComPtr<ID3D11DomainShader> ds;
            ID3D11ShaderResourceView* view[3]; ID3D11SamplerState* sampler[2]; ID3D11RenderTargetView* into[8]; ComPtr<ID3D11DepthStencilView> z; ComPtr<ID3D11BlendState> blend; float factor[4]; UINT mask = 0; ComPtr<ID3D11DepthStencilState> depth; UINT ref = 0; ComPtr<ID3D11RasterizerState> raster; UINT scissors = 16, ports = 16; D3D11_RECT rect[16]; D3D11_VIEWPORT port[16]; } was;
        c->IAGetInputLayout(&was.layout); c->IAGetVertexBuffers(0, 1, &was.vb, &was.stride, &was.offset); c->IAGetPrimitiveTopology(&was.top); c->VSGetShader(&was.vs, nullptr, nullptr); c->PSGetShader(&was.ps, nullptr, nullptr); c->GSGetShader(&was.gs, nullptr, nullptr); c->HSGetShader(&was.hs, nullptr, nullptr); c->DSGetShader(&was.ds, nullptr, nullptr);
        c->PSGetConstantBuffers(0, 1, &was.constants); c->PSGetShaderResources(0, 3, was.view); c->PSGetSamplers(0, 2, was.sampler); c->OMGetRenderTargets(8, was.into, &was.z); c->OMGetBlendState(&was.blend, was.factor, &was.mask); c->OMGetDepthStencilState(&was.depth, &was.ref); c->RSGetState(&was.raster); c->RSGetScissorRects(&was.scissors, was.rect); c->RSGetViewports(&was.ports, was.port);

        D3D11_MAPPED_SUBRESOURCE map; ID3D11ShaderResourceView* const grain = m->Image(game.grain).view.Get();
        if (SUCCEEDED(c->Map(m->vertices.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &map)))
        {
            memcpy(map.pData, out.data(), out.size() * sizeof(Vertex)); c->Unmap(m->vertices.Get(), 0);
            const UINT stride = sizeof(Vertex), zero = 0; ID3D11SamplerState* samplers[] = { m->sampler.Get(), m->round.Get() }; ID3D11ShaderResourceView* const none[3] = {}; ComPtr<ID3D11Texture2D> under; const bool light = game.light && m->Canvas(c, was.into[0], under);
            c->IASetInputLayout(m->layout.Get()); c->IASetVertexBuffers(0, 1, m->vertices.GetAddressOf(), &stride, &zero); c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); c->VSSetShader(m->vs.Get(), nullptr, 0); c->PSSetShader((game.light ? m->light : m->ps).Get(), nullptr, 0);
            c->PSSetConstantBuffers(0, 1, m->effect.GetAddressOf()); c->GSSetShader(nullptr, nullptr, 0); c->HSSetShader(nullptr, nullptr, 0); c->DSSetShader(nullptr, nullptr, 0); c->PSSetSamplers(0, 2, samplers); c->OMSetDepthStencilState(m->depth.Get(), 0); c->RSSetState(m->raster.Get());
            // inner groups have higher numbers, the screen is 0
            for (int into = int(rooms.size()) - 1; into >= 0; --into)
            {
                const Room& room = rooms[size_t(into)]; if (into && !room.target) continue; c->PSSetShaderResources(0, 3, none);
                D3D11_VIEWPORT port{ x, y, w, h, 0, 1 }; D3D11_RECT box{ LONG(std::floor(x)), LONG(std::floor(y)), LONG(std::ceil(x + w)), LONG(std::ceil(y + h)) };
                if (into)
                {
                    const float clear[4] = {}; c->ClearRenderTargetView(room.target->into.Get(), clear); c->OMSetRenderTargets(1, room.target->into.GetAddressOf(), nullptr); port = { 0, 0, float(room.target->w), float(room.target->h), 0, 1 }; box = { LONG(kIn), LONG(kIn), LONG(kIn) + room.w, LONG(kIn) + room.h };
                }
                else if (light) { c->OMSetRenderTargets(1, m->canvasInto.GetAddressOf(), nullptr); } else { c->OMSetRenderTargets(8, was.into, was.z.Get()); c->PSSetShader(m->ps.Get(), nullptr, 0); }
                c->RSSetViewports(1, &port); c->RSSetScissorRects(1, &box);
                for (size_t n = 0; n < batches.size(); ++n)
                {
                    const Batch& b = batches[n]; if (b.into != into) continue; const UINT end = n + 1 < batches.size() ? batches[n + 1].first : UINT(out.size()); ID3D11ShaderResourceView* views[] = { b.view, b.second, grain };
                    if (SUCCEEDED(c->Map(m->effect.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) { memcpy(map.pData, &b.effect, sizeof b.effect); c->Unmap(m->effect.Get(), 0); }
                    c->OMSetBlendState(m->blends[into ? 1 : 0][b.blend].Get(), nullptr, 0xffffffff); c->PSSetShaderResources(0, 3, views); c->Draw(end - b.first, b.first);
                }
            }
            c->PSSetShaderResources(0, 3, none); c->OMSetRenderTargets(8, was.into, was.z.Get()); if (light) c->CopySubresourceRegion(under.Get(), 0, 0, 0, 0, m->canvas.Get(), 0, nullptr);
        }
        c->IASetInputLayout(was.layout.Get()); c->IASetVertexBuffers(0, 1, was.vb.GetAddressOf(), &was.stride, &was.offset); c->IASetPrimitiveTopology(was.top); c->VSSetShader(was.vs.Get(), nullptr, 0); c->PSSetShader(was.ps.Get(), nullptr, 0); c->GSSetShader(was.gs.Get(), nullptr, 0); c->HSSetShader(was.hs.Get(), nullptr, 0); c->DSSetShader(was.ds.Get(), nullptr, 0);
        c->PSSetConstantBuffers(0, 1, was.constants.GetAddressOf()); c->PSSetShaderResources(0, 3, was.view); c->PSSetSamplers(0, 2, was.sampler); c->OMSetBlendState(was.blend.Get(), was.factor, was.mask); c->OMSetDepthStencilState(was.depth.Get(), was.ref); c->RSSetState(was.raster.Get()); c->RSSetScissorRects(was.scissors, was.rect); c->RSSetViewports(was.ports, was.port);
        const auto let = [](auto** p, int n) { for (int i = 0; i < n; ++i) if (p[i]) p[i]->Release(); }; let(was.view, 3); let(was.sampler, 2); let(was.into, 8);
    }
}
