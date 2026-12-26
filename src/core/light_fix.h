// Hytale's clustered lights are sorted into a grid laid over its own camera's
// view. Drawn for an eye, a pixel would look itself up in that grid by where
// it sits in the eye's view, landing in the wrong cell, and compare itself
// with lights placed in the camera's view space: lights go missing or show up
// in the wrong places. This rewrites the two functions every lit shader uses
// so that, while hvrLightFix is on, both work in the camera's view instead.
#pragma once

#include <string>

namespace hvr {

inline bool insert_after_brace(std::string& source, const char* signature, const char* code) {
    const size_t at = source.find(signature);
    if (at == std::string::npos) return false;
    const size_t brace = source.find('{', at);
    if (brace == std::string::npos) return false;
    source.insert(brace + 1, code);
    return true;
}

// Hytale's shadow and lighting passes find a pixel's place in the world by
// following a ray from its camera out to the pixel's depth. An eye's rays start
// at the eye, which sits beside the camera and moves around it with your head,
// so shadows would slide over the ground as you move. This adds where the eye
// is. Returns true when the shader had that code and was changed.
inline bool add_position_fix(std::string& source) {
    const char* input = "in vec3 fragFrustumRay;";
    const char* position = "vec3 positionFromCameraWS = fragFrustumRay * depth";
    if (source.find("hvrEyePosition") != std::string::npos) return false;
    const size_t input_at = source.find(input), position_at = source.find(position);
    if (input_at == std::string::npos || position_at == std::string::npos || position_at < input_at) return false;
    source.insert(position_at + std::string(position).size(), " + hvrEyePosition");
    // Zero by default, so the shader is unchanged until we set it per eye.
    source.insert(input_at, "uniform vec3 hvrEyePosition;\n");
    return true;
}

// Replaces every copy of `from`.
inline bool replace_all(std::string& source, const std::string& from, const std::string& to) {
    bool changed = false;
    for (size_t at = source.find(from); at != std::string::npos; at = source.find(from, at + to.size())) {
        source.replace(at, from.size(), to);
        changed = true;
    }
    return changed;
}

// Hytale's water works out its reflections, glints, light patterns and shore
// foam from positions that assume the view sits exactly at its camera. An eye
// sits beside it, so both eyes got the same reflection and all of it slid with
// your head. InvViewMatrix, which we already set per eye, says where the eye is
// (its offset is zero for Hytale's own camera, so nothing changes outside VR).
// Returns true when the shader had that code and was changed. Works on the
// vertex and the fragment shader alike.
inline bool add_water_fix(std::string& source) {
    if (source.find("mat4 InvViewMatrix;") == std::string::npos) return false;
    // Built without the scene's matrices (for icons), so InvViewMatrix is in the text but not in the shader.
    if (source.find("#define USE_SCENE_DATA_OVERRIDE 1") != std::string::npos) return false;
    bool changed = replace_all(source, "fragPositionVS = mat3(ViewMatrix) * positionWS.xyz;",
                               "fragPositionVS = (ViewMatrix * vec4(positionWS.xyz, 1.0)).xyz;");
    changed |= replace_all(source, "cameraToFragment = normalize(fragPositionWS);",
                           "cameraToFragment = normalize(fragPositionWS - InvViewMatrix[3].xyz);");
    changed |= replace_all(source, "const vec3 vCameraPositionWS = vec3(0.0);",
                           "vec3 vCameraPositionWS = InvViewMatrix[3].xyz;");
    changed |= replace_all(source, "positionFromCameraWS = mat3(InvViewMatrix) * positionFromCameraWS;",
                           "positionFromCameraWS = (InvViewMatrix * vec4(positionFromCameraWS, 1.0)).xyz;");
    return changed;
}

// The ripple over the whole picture underwater follows the picture's own
// coordinates. An eye's picture isn't centered on straight ahead, and the two
// eyes' differ, so the same spot rippled one way in one eye and another way in
// the other. This measures the ripple from straight ahead instead.
inline bool add_ripple_fix(std::string& source) {
    const char* amplitude = "uniform float uDistortionAmplitude";
    const std::string x = "cos(texCoords.x * uDistortionFrequency", y = "sin(texCoords.y * uDistortionFrequency";
    if (source.find("hvrViewCenter") != std::string::npos) return false;
    const size_t at = source.find(amplitude);
    if (at == std::string::npos || source.find(x) == std::string::npos || source.find(y) == std::string::npos) return false;
    replace_all(source, x, "cos((texCoords.x + hvrViewCenter.x) * uDistortionFrequency");
    replace_all(source, y, "sin((texCoords.y + hvrViewCenter.y) * uDistortionFrequency");
    // Zero by default, so the shader is unchanged until we set it per eye.
    source.insert(at, "uniform vec3 hvrViewCenter;\n");
    return true;
}

// Hytale's contact shadows (the darkening in corners) read how far off center
// the view is from the wrong side of the projection matrix. That is always zero,
// which is right for its own centered camera but not for an eye: each sample
// around a pixel landed to one side, darkening the wrong places.
inline bool add_occlusion_fix(std::string& source) {
    // One shader that isn't about lighting mirrors x; leave it as it is.
    if (source.find("vec4 ProjInfo = vec4( 2.0f / uProjectionMatrix[0][0]") != std::string::npos) return false;
    const bool x = replace_all(source, "1.0f - uProjectionMatrix[0][2])", "1.0f - uProjectionMatrix[2][0])");
    const bool y = replace_all(source, "1.0f + uProjectionMatrix[1][2])", "1.0f - uProjectionMatrix[2][1])");
    return x || y;
}

// Lets the darkening in corners be turned off: hvrFlatCorners 1 leaves it out.
inline bool add_corner_switch(std::string& source) {
    const char* map = "uniform sampler2D uSSAOCacheTexture;";
    const size_t at = source.find(map);
    if (at == std::string::npos || source.find("hvrFlatCorners") != std::string::npos) return false;
    if (!replace_all(source, "outColor.r = ao;", "outColor.r = max(ao, hvrFlatCorners);")) return false;
    source.insert(at, "uniform float hvrFlatCorners;\n");
    return true;
}

// Hytale's block shaders drop faces that point away from its camera. Lean past
// the edge of a block and your eye is in front of a face its camera is behind:
// the face was dropped, and you looked into the block through the hole. This
// asks from the eye instead (see add_water_fix about InvViewMatrix).
inline bool add_face_fix(std::string& source) {
    if (source.find("mat4 InvViewMatrix;") == std::string::npos) return false;
    if (source.find("#define USE_SCENE_DATA_OVERRIDE 1") != std::string::npos) return false;
    return replace_all(source, "processBackfaceCulling(positionWS.xyz, fragNormalWS)",
                       "processBackfaceCulling(positionWS.xyz - InvViewMatrix[3].xyz, fragNormalWS)");
}

// Hytale skips chunks and models hidden behind nearer blocks, going by a small
// depth map drawn from its camera. An eye beside the camera sees a little past
// the edges of whatever is near, so things it could see were skipped. hvrCull.xy
// widens what each box is compared with, and depths nearer than hvrCull.z, where
// the eye sees past the edges by more than that, hide nothing.
inline bool add_culling_fix(std::string& source) {
    const char* map = "uniform sampler2D uHiZBuffer;";
    const char* clamp = "boundingRect[0].x = clamp(";
    const char* farthest = "maxDepth = max(depth, maxDepth);";
    if (source.find("hvrCull") != std::string::npos) return false;
    const size_t map_at = source.find(map), clamp_at = source.find(clamp), farthest_at = source.find(farthest);
    if (map_at == std::string::npos || clamp_at == std::string::npos || farthest_at == std::string::npos ||
        clamp_at < map_at || farthest_at < clamp_at)
        return false;
    replace_all(source, farthest, "maxDepth = max(depth < hvrCull.z ? 1.0 : depth, maxDepth);");
    source.insert(clamp_at, "boundingRect[0] -= hvrCull.xy;\n    boundingRect[1] += hvrCull.xy;\n    ");
    // Zero by default, so the shader is unchanged until we set it.
    source.insert(map_at, "uniform vec3 hvrCull;\n");
    return true;
}

// Returns true when the shader had Hytale's light cluster code and was changed.
inline bool add_light_fix(std::string& source) {
    const char* fetch = "void fetchClusterData(vec2 screenUV, float depthVS, isampler3D lightGridTexture";
    const char* compute = "vec3 computeClusteredLighting(vec3 positionVS,";
    if (source.find("hvrLightFix") != std::string::npos) return false;
    const size_t fetch_at = source.find(fetch), compute_at = source.find(compute);
    if (fetch_at == std::string::npos || compute_at == std::string::npos || compute_at < fetch_at) return false;
    std::string out = source;
    // Off by default (0), so the shader is unchanged until we turn it on per eye.
    out.insert(fetch_at,
               "uniform float hvrLightFix;\n"
               "uniform mat4 hvrEyeToCamera;\n"   // eye view space to the camera's
               "uniform mat4 hvrEyeProjection;\n"
               "uniform mat4 hvrCameraProjection;\n");
    if (!insert_after_brace(out, fetch,
                            "\n    if (hvrLightFix > 0.5) {\n"
                            "        vec2 hvrNdc = screenUV * 2.0 - 1.0;\n"
                            "        vec4 hvrP = vec4((hvrNdc.x + hvrEyeProjection[2][0]) / hvrEyeProjection[0][0] * depthVS,\n"
                            "                         (hvrNdc.y + hvrEyeProjection[2][1]) / hvrEyeProjection[1][1] * depthVS,\n"
                            "                         -depthVS, 1.0);\n"
                            "        hvrP = hvrEyeToCamera * hvrP;\n"
                            "        vec4 hvrClip = hvrCameraProjection * hvrP;\n"
                            "        screenUV = clamp(hvrClip.xy / max(hvrClip.w, 1e-4) * 0.5 + 0.5, 0.0, 1.0);\n"
                            "        depthVS = max(-hvrP.z, 1e-4);\n"
                            "    }\n"))
        return false;
    if (!insert_after_brace(out, compute,
                            "\n    if (hvrLightFix > 0.5) positionVS = (hvrEyeToCamera * vec4(positionVS, 1.0)).xyz;\n"))
        return false;
    source = out;
    return true;
}

}  // namespace hvr
