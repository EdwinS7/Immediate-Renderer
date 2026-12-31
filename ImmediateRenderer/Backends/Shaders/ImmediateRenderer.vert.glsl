#version 450

// The 16-byte GpuVertex: float2 position, raw (unnormalized) sint2 texture
// coordinate and raw uint4 color. Vulkan vertex formats for UNORM16/UBYTE4
// are not guaranteed to be vertex-buffer compatible, so the raw integers are
// converted here instead (the same fold-back the Direct3D 9 backend uses).

layout(location = 0) in vec2 aPosition;
layout(location = 1) in ivec2 aTexCoordRaw;
layout(location = 2) in uvec4 aColorRaw;

layout(location = 0) out vec2 vTexCoord;
layout(location = 1) out vec4 vColor;

layout(push_constant) uniform PushConstants
{
    vec4 Transform; // xy = scale, zw = translate
} push;

void main()
{
    vec2 TexCoord = vec2(aTexCoordRaw);
    TexCoord.x = TexCoord.x < 0.0 ? TexCoord.x + 65536.0 : TexCoord.x;
    TexCoord.y = TexCoord.y < 0.0 ? TexCoord.y + 65536.0 : TexCoord.y;
    vTexCoord = TexCoord / 65535.0;

    vColor = vec4(aColorRaw) / 255.0;

    gl_Position = vec4(aPosition * push.Transform.xy + push.Transform.zw, 0.0, 1.0);
}