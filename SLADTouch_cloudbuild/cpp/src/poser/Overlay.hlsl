// Fabulous Poser: the interaction points and the cursor, drawn as soft glowing discs over the finished frame.
// One quad per disc; everything is in the vertex data (premultiplied alpha out).
//   uv      the quad corner, -1..1 (1 = the outer edge of the glow)
//   color   rgb of the point
//   shape.x core alpha (0.30 = the 70%-transparent body of a point)
//   shape.y glow alpha (the halo around it)
//   shape.z ring radius in uv (0 = no ring), shape.w ring alpha (white rim: hovered / dragged / the cursor)
//   extra.x centre dot alpha (a locked point), extra.y ring width, extra.z dark outline alpha (the cursor), extra.w core radius

cbuffer Screen : register(b0)
{
    float4 screen;   // 2 / width, 2 / height, 0, 0
};

struct VSIn
{
    float2 pos : POSITION;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
    float4 shape : TEXCOORD1;
    float4 extra : TEXCOORD2;
};

struct PSIn
{
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
    float4 shape : TEXCOORD1;
    float4 extra : TEXCOORD2;
};

PSIn VSMain(VSIn i)
{
    PSIn o;
    o.pos = float4(i.pos.x * screen.x - 1.0, 1.0 - i.pos.y * screen.y, 0.0, 1.0);
    o.uv = i.uv;
    o.color = i.color;
    o.shape = i.shape;
    o.extra = i.extra;
    return o;
}

float4 PSMain(PSIn i) : SV_Target
{
    const float d = length(i.uv);
    if (d > 1.0)
        discard;
    const float aa = max(fwidth(d), 1e-3);
    const float core = i.extra.w;
    const float body = 1.0 - smoothstep(core - aa, core + aa, d);
    float glow = 1.0 - smoothstep(core * 0.6, 1.0, d);
    glow = glow * glow;
    float ring = 0.0;
    if (i.shape.z > 0.0)
        ring = 1.0 - smoothstep(i.extra.y * 0.5 - aa, i.extra.y * 0.5 + aa, abs(d - i.shape.z));
    float outline = 0.0;
    if (i.extra.z > 0.0)
        outline = 1.0 - smoothstep(i.extra.y * 1.4 - aa, i.extra.y * 1.4 + aa, abs(d - i.shape.z));
    const float centre = 1.0 - smoothstep(core * 0.32 - aa, core * 0.32 + aa, d);

    const float bodyA = body * i.shape.x;
    const float glowA = glow * i.shape.y;
    // the halo lights more than it covers (a glow), and over the body it only adds light: the body stays exactly as
    // see-through as shape.x says (0.30 = 70% transparent)
    float3      rgb = i.color.rgb * (bodyA + glowA * (1.0 - body * 0.5));
    float       a = bodyA + glowA * 0.55 * (1.0 - body);
    // dark outline under the rim (the cursor stays visible on light skin)
    rgb = rgb * (1.0 - outline * i.extra.z);
    a = a + outline * i.extra.z * (1.0 - a);
    // white rim and centre dot on top
    const float rimA = ring * i.shape.w;
    rgb = rgb * (1.0 - rimA) + float3(1.0, 1.0, 1.0) * rimA;
    a = a + rimA * (1.0 - a);
    const float dotA = centre * i.extra.x;
    rgb = rgb * (1.0 - dotA) + float3(1.0, 1.0, 1.0) * dotA;
    a = a + dotA * (1.0 - a);
    return float4(rgb, a) * i.color.a;   // color.a = the overlay's fade in / out
}
