// What fog does to things that aren't meshes (TODO 9.4, D-448): particles, hair and unlit sprites in 3D. As mesh_pbr.slang's throughFog.

module air;

import common;
import mist;

public bool foggy(FrameData frame) { return frame.reflect.w > 0.0 && frame.fogColor.w > 0.0; }

// mist.slang's mistBefore with two samples in place of eight: smoke and hair have no wide, even surface to show the boxes' steps, and lie over each other many times.
float4 mistNear(Texture2D gathered, SamplerState smooth, float2 uv, float depth, float range) {
    const float at = mistLayer(depth, range) * float(kMistBoxes.z) - 1.0;
    if (at <= 0.0) return lerp(float4(0.0, 0.0, 0.0, 1.0), inMistLayer(gathered, smooth, uv, 0), saturate(at + 1.0));
    const int first = min(int(at), kMistBoxes.z - 2);
    return lerp(inMistLayer(gathered, smooth, uv, first), inMistLayer(gathered, smooth, uv, first + 1), saturate(at - float(first)));
}

// `added`: 1 for what's added to the picture, which only gets fainter, as the fog is there already.
public float3 throughAir(FrameData frame, Texture2D mistPicture, SamplerState smooth, float3 worldPos, float3 color, float added) {
    if (!foggy(frame)) return color;
    const float3 from = worldPos - frame.cameraPos.xyz, ahead = -frame.view[2].xyz;
    const bool flat = frame.cameraPos.w > 0.5;
    const float away = max(flat ? dot(from, ahead) : length(from), 0.0);
    const float3 dir = flat ? ahead : from / max(away, 1e-4);
    if (frame.mist.x > 0.0) { // lit, up to its range; from there on the plain one
        const float depth = max(dot(from, ahead), 1e-4);
        const float4 h = mul(frame.viewProj, float4(worldPos, 1.0));
        const float4 near = mistNear(mistPicture, smooth, h.xy / h.w * float2(0.5, -0.5) + 0.5, depth, frame.mist.y);
        const float4 far = fogBetween(frame, dir, away, away * frame.mist.y / depth);
        return lerp(color, far.rgb * (1.0 - added), far.w) * near.a + near.rgb * (1.0 - added);
    }
    const float4 fog = fogBetween(frame, dir, away);
    return lerp(color, fog.rgb * (1.0 - added), fog.w);
}

// The place in the world that a pixel shows, from SV_Position.
public float3 placeOfPixel(FrameData frame, float4 position) {
    const float4 w = mul(frame.invViewProj, float4((position.xy / frame.params.yz * 2.0 - 1.0) * float2(1.0, -1.0), position.z, 1.0));
    return w.xyz / w.w;
}
