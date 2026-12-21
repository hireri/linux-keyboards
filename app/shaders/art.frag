#version 440
// Galaxy 70 art keyboard: physically-inspired under-keycap RGB glow using a smooth
// blurred optical lightmap (zero Voronoi seams), normal-mapped skirt bounce, and soft rolloff.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(binding = 1) uniform sampler2D baseTex;
layout(binding = 2) uniform sampler2D slotTex;         // R = slot index of the keycap under this pixel (0 = none)
layout(binding = 3) uniform sampler2D lightmapTex;     // 160x64 blurred RGB light field (current)
layout(binding = 4) uniform sampler2D glowTex;         // R = tight gap core, G = wide bloom, B = cap edge wrap
layout(binding = 5) uniform sampler2D normalTex;       // tangent-space normal map
layout(binding = 6) uniform sampler2D lutTex;          // 144x1, rgb = current key colour
layout(binding = 7) uniform sampler2D lutPrevTex;      // 144x1, rgb = previous colour (for smooth transitions)
layout(binding = 8) uniform sampler2D lightmapPrevTex; // 160x64 blurred RGB light field (previous)

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float mixT;          // 0..1 transition between prev and current
    float brightnessL;   // 0..1 (brightness / 5)
    float hoverSlot;     // slot under the cursor, 0 = none
    vec2 texSize;
};

vec3 lutAt(sampler2D t, float slot) {
    if (slot < 0.5) return vec3(0.0);
    float x = (slot + 0.5) / 144.0;
    return texture(t, vec2(x, 0.5)).rgb;
}

vec3 keyColor(float slot) {
    return mix(lutAt(lutPrevTex, slot), lutAt(lutTex, slot), mixT);
}

void main() {
    vec2 uv = qt_TexCoord0;
    vec2 uvSnap = (floor(qt_TexCoord0 * texSize) + 0.5) / texSize;

    vec4 base = texture(baseTex, uv);
    float s = floor(texture(slotTex, uvSnap).r * 255.0 + 0.5);

    vec3 kcol = keyColor(s);
    // Smoothly blurred continuous light field (bilinearly filtered by GPU, zero mask seams)
    vec3 gcol = mix(texture(lightmapPrevTex, uv).rgb, texture(lightmapTex, uv).rgb, mixT);

    vec3 glowData = texture(glowTex, uv).rgb;
    float gapCore = glowData.r;
    float bloom = glowData.g;
    float edgeWrap = glowData.b;

    vec3 N = normalize(texture(normalTex, uv).rgb * 2.0 - 1.0);
    float slope = clamp(length(N.xy) * 1.15, 0.0, 1.0);
    float spec = pow(max(dot(N, normalize(vec3(0.0, -0.35, 0.94))), 0.0), 14.0);

    float face = step(0.5, s);
    float gLum = max(gcol.r, max(gcol.g, gcol.b));
    float b = brightnessL;

    // Studio-dimmed base render: completely smooth across gaps and keycap edges (no binary face cut)
    float ambient = mix(0.72, 0.58, gapCore);
    vec3 rgb = base.rgb * ambient;

    // 1. Direct LED light peeking out of the gaps beneath the keycaps (smooth, zero binary step)
    rgb += gcol * gapCore * 0.54 * b;
    // Tiny warm lift only in the deepest lit gap core
    rgb += vec3(1.0) * gLum * pow(gapCore, 3.0) * 0.05 * b;

    // 2. Subtle optical bloom spilling onto the inner case walls and keycap skirts (smooth)
    rgb += gcol * bloom * (0.15 + 0.14 * slope) * b;

    // 3. Keycap lighting: edgeWrap smoothly ramps from 0 at the outer cap edge so there is
    // never a 1px cliff along the keycap boundary.
    float baseLum = dot(base.rgb, vec3(0.2126, 0.7152, 0.0722));
    float legendKeep = smoothstep(0.12, 0.45, baseLum);
    vec3 capTint = kcol * base.rgb * (0.04 + 0.18 * edgeWrap + 0.42 * slope * edgeWrap) * legendKeep;
    rgb += capTint * face * b;
    // Subtle specular sheen along the curved cap edges
    rgb += kcol * spec * (0.03 + 0.08 * edgeWrap) * face * b;

    // 4. Hover highlight: gentle rim + top lift so hovered key is obvious
    if (abs(s - hoverSlot) < 0.5 && s > 0.5) {
        rgb += vec3(0.07 + 0.08 * edgeWrap);
    }

    // 5. Soft filmic highlight rolloff: prevents harsh neon clipping
    vec3 over = max(rgb - vec3(0.78), vec3(0.0));
    rgb = min(rgb, vec3(0.78)) + over / (1.0 + over * 1.45);

    fragColor = vec4(rgb, base.a * qt_Opacity);
}
