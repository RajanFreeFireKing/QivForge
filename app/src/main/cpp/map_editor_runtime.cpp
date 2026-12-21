#include "map_editor_runtime.h"

#include <android/log.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <sstream>

#define LOG_TAG "QivMapEditor"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace qivforge::mapeditor {

namespace {

constexpr float kPi = 3.1415926535f;
constexpr float kDegToRad = kPi / 180.0f;

std::array<float, 16> IdentityMat4() {
    return {
        1, 0, 0, 0,
        0, 1, 0, 0,
        0, 0, 1, 0,
        0, 0, 0, 1
    };
}

std::array<float, 16> MulMat4(const std::array<float, 16>& a, const std::array<float, 16>& b) {
    std::array<float, 16> out{};
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            out[col * 4 + row] =
                a[0 * 4 + row] * b[col * 4 + 0] +
                a[1 * 4 + row] * b[col * 4 + 1] +
                a[2 * 4 + row] * b[col * 4 + 2] +
                a[3 * 4 + row] * b[col * 4 + 3];
        }
    }
    return out;
}

std::array<float, 16> LookAtMat4(const float eye[3], const float center[3], const float up[3]) {
    float fx = center[0] - eye[0];
    float fy = center[1] - eye[1];
    float fz = center[2] - eye[2];
    float fl = std::sqrt(fx * fx + fy * fy + fz * fz);
    if (fl < 1e-6f) fl = 1.0f;
    fx /= fl; fy /= fl; fz /= fl;

    float sx = fy * up[2] - fz * up[1];
    float sy = fz * up[0] - fx * up[2];
    float sz = fx * up[1] - fy * up[0];
    float sl = std::sqrt(sx * sx + sy * sy + sz * sz);
    if (sl < 1e-6f) { sx = 1.0f; sy = 0.0f; sz = 0.0f; sl = 1.0f; }
    sx /= sl; sy /= sl; sz /= sl;

    float ux = sy * fz - sz * fy;
    float uy = sz * fx - sx * fz;
    float uz = sx * fy - sy * fx;

    std::array<float, 16> m{};
    m[0] = sx;  m[1] = ux;  m[2] = -fx; m[3] = 0.0f;
    m[4] = sy;  m[5] = uy;  m[6] = -fy; m[7] = 0.0f;
    m[8] = sz;  m[9] = uz;  m[10] = -fz; m[11] = 0.0f;
    m[12] = -(sx * eye[0] + sy * eye[1] + sz * eye[2]);
    m[13] = -(ux * eye[0] + uy * eye[1] + uz * eye[2]);
    m[14] = (fx * eye[0] + fy * eye[1] + fz * eye[2]);
    m[15] = 1.0f;
    return m;
}

std::array<float, 16> PerspectiveMat4(float fovDeg, float aspect, float nearZ, float farZ) {
    float f = 1.0f / std::tan(fovDeg * 0.5f * kDegToRad);
    std::array<float, 16> m{};
    m[0] = f / std::max(0.1f, aspect);
    m[5] = f;
    m[10] = (farZ + nearZ) / (nearZ - farZ);
    m[11] = -1.0f;
    m[14] = (2.0f * farZ * nearZ) / (nearZ - farZ);
    return m;
}

std::array<float, 16> ComposeEulerTRS(const float pos[3], const float rotDeg[3], const float scale[3]) {
    float rx = rotDeg[0] * kDegToRad;
    float ry = rotDeg[1] * kDegToRad;
    float rz = rotDeg[2] * kDegToRad;
    float cx = std::cos(rx), sx = std::sin(rx);
    float cy = std::cos(ry), sy = std::sin(ry);
    float cz = std::cos(rz), sz = std::sin(rz);

    std::array<float, 16> m{};
    m[0] = (cy * cz + sy * sx * sz) * scale[0];
    m[1] = (cx * sz) * scale[0];
    m[2] = (-sy * cz + cy * sx * sz) * scale[0];
    m[3] = 0.0f;

    m[4] = (-cy * sz + sy * sx * cz) * scale[1];
    m[5] = (cx * cz) * scale[1];
    m[6] = (sy * sz + cy * sx * cz) * scale[1];
    m[7] = 0.0f;

    m[8]  = (sy * cx) * scale[2];
    m[9]  = (-sx) * scale[2];
    m[10] = (cy * cx) * scale[2];
    m[11] = 0.0f;

    m[12] = pos[0];
    m[13] = pos[1];
    m[14] = pos[2];
    m[15] = 1.0f;
    return m;
}

bool InvertMat4(const std::array<float, 16>& m, std::array<float, 16>& invOut) {
    float inv[16];
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] +
             m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] -
             m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] +
             m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] -
              m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];

    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] -
             m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] +
             m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] -
             m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] +
              m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];

    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] +
             m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] -
             m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] +
              m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] -
              m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];

    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] -
             m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] +
             m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] -
              m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] +
              m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];

    float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    if (std::abs(det) < 1e-12f) return false;
    det = 1.0f / det;
    for (int i = 0; i < 16; ++i) invOut[i] = inv[i] * det;
    return true;
}

GLuint CompileShader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    if (!s) return 0;
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        LOGE("Shader compile error: %s", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

GLuint LinkProgram(const char* vsSrc, const char* fsSrc) {
    GLuint vs = CompileShader(GL_VERTEX_SHADER, vsSrc);
    GLuint fs = CompileShader(GL_FRAGMENT_SHADER, fsSrc);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetProgramInfoLog(prog, sizeof(log), nullptr, log);
        LOGE("Program link error: %s", log);
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

float Hash2D(int x, int y, int seed) {
    uint32_t h = static_cast<uint32_t>(x * 374761393 + y * 668265263 + seed * 1442695041);
    h = (h ^ (h >> 13)) * 1274126177u;
    h = h ^ (h >> 16);
    return static_cast<float>(h & 0xFFFFu) / 65535.0f;
}

float TileableNoise(float u, float v, int period, int seed) {
    float x = u * period;
    float y = v * period;
    int x0 = static_cast<int>(std::floor(x)) % period; if (x0 < 0) x0 += period;
    int y0 = static_cast<int>(std::floor(y)) % period; if (y0 < 0) y0 += period;
    int x1 = (x0 + 1) % period;
    int y1 = (y0 + 1) % period;
    float fx = x - std::floor(x);
    float fy = y - std::floor(y);
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    float a = Hash2D(x0, y0, seed);
    float b = Hash2D(x1, y0, seed);
    float c = Hash2D(x0, y1, seed);
    float d = Hash2D(x1, y1, seed);
    return (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy;
}

bool RayIntersectsSphere(const float o[3], const float d[3], const float c[3], float radius, float& outT) {
    float lx = o[0] - c[0];
    float ly = o[1] - c[1];
    float lz = o[2] - c[2];
    float b = lx * d[0] + ly * d[1] + lz * d[2];
    float cVal = lx * lx + ly * ly + lz * lz - radius * radius;
    float disc = b * b - cVal;
    if (disc < 0.0f) return false;
    float t = -b - std::sqrt(disc);
    if (t < 0.0f) t = -b + std::sqrt(disc);
    if (t < 0.0f) return false;
    outT = t;
    return true;
}

bool RayClosestParamOnAxis(const float ro[3], const float rd[3],
                           const float axisOrigin[3], const float axisDir[3],
                           float& outAxisT) {
    float w0[3] = {axisOrigin[0] - ro[0], axisOrigin[1] - ro[1], axisOrigin[2] - ro[2]};
    float b = axisDir[0] * rd[0] + axisDir[1] * rd[1] + axisDir[2] * rd[2];
    float d = axisDir[0] * w0[0] + axisDir[1] * w0[1] + axisDir[2] * w0[2];
    float e = rd[0] * w0[0] + rd[1] * w0[1] + rd[2] * w0[2];
    float denom = 1.0f - b * b;
    if (denom < 1e-4f) return false;
    outAxisT = (b * e - d) / denom;
    return true;
}

float RayDistanceToSegment(const float ro[3], const float rd[3],
                           const float p0[3], const float p1[3]) {
    float u[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]};
    float len = std::sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
    if (len < 1e-5f) return 1e9f;
    u[0] /= len; u[1] /= len; u[2] /= len;
    float axisT = 0.0f;
    if (!RayClosestParamOnAxis(ro, rd, p0, u, axisT)) axisT = len * 0.5f;
    axisT = std::clamp(axisT, 0.0f, len);
    float q[3] = {p0[0] + u[0] * axisT, p0[1] + u[1] * axisT, p0[2] + u[2] * axisT};
    float s = std::max(0.0f, (q[0] - ro[0]) * rd[0] + (q[1] - ro[1]) * rd[1] + (q[2] - ro[2]) * rd[2]);
    float rPt[3] = {ro[0] + rd[0] * s, ro[1] + rd[1] * s, ro[2] + rd[2] * s};
    float dx = rPt[0] - q[0], dy = rPt[1] - q[1], dz = rPt[2] - q[2];
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

float RayDistanceToRing3D(const float ro[3], const float rd[3],
                          const float center[3], int axisIdx, float radius) {
    constexpr int kSegs = 20;
    float best = 1e9f;
    for (int i = 0; i < kSegs; ++i) {
        float a0 = (2.0f * kPi * i) / kSegs;
        float a1 = (2.0f * kPi * (i + 1)) / kSegs;
        float c0 = std::cos(a0) * radius, s0 = std::sin(a0) * radius;
        float c1 = std::cos(a1) * radius, s1 = std::sin(a1) * radius;
        float p0[3], p1[3];
        if (axisIdx == 1) {
            p0[0] = center[0]; p0[1] = center[1] + c0; p0[2] = center[2] + s0;
            p1[0] = center[0]; p1[1] = center[1] + c1; p1[2] = center[2] + s1;
        } else if (axisIdx == 2) {
            p0[0] = center[0] + c0; p0[1] = center[1]; p0[2] = center[2] + s0;
            p1[0] = center[0] + c1; p1[1] = center[1]; p1[2] = center[2] + s1;
        } else {
            p0[0] = center[0] + c0; p0[1] = center[1] + s0; p0[2] = center[2];
            p1[0] = center[0] + c1; p1[1] = center[1] + s1; p1[2] = center[2];
        }
        best = std::min(best, RayDistanceToSegment(ro, rd, p0, p1));
    }
    return best;
}

int32_t PickGizmoAxis(EditorToolMode mode, const float ro[3], const float rd[3],
                      const float pivot[3], const float eye[3]) {
    float dx = eye[0] - pivot[0], dy = eye[1] - pivot[1], dz = eye[2] - pivot[2];
    float camDist = std::sqrt(dx * dx + dy * dy + dz * dz);
    float armLen = std::clamp(camDist * 0.17f, 2.5f, 240.0f);
    float threshold = armLen * 0.25f;

    int32_t bestAxis = 0;
    float bestDist = threshold;
    for (int axis = 1; axis <= 3; ++axis) {
        float d = 1e9f;
        if (mode == EditorToolMode::PROPS_ROTATE) {
            d = RayDistanceToRing3D(ro, rd, pivot, axis, armLen * 0.85f);
        } else {
            float dir[3] = {
                axis == 1 ? 1.0f : 0.0f,
                axis == 2 ? 1.0f : 0.0f,
                axis == 3 ? 1.0f : 0.0f
            };
            float p0[3] = {
                pivot[0] + dir[0] * (armLen * 0.1f),
                pivot[1] + dir[1] * (armLen * 0.1f),
                pivot[2] + dir[2] * (armLen * 0.1f)
            };
            float p1[3] = {
                pivot[0] + dir[0] * armLen,
                pivot[1] + dir[1] * armLen,
                pivot[2] + dir[2] * armLen
            };
            d = RayDistanceToSegment(ro, rd, p0, p1);
        }
        if (d < bestDist) {
            bestDist = d;
            bestAxis = axis;
        }
    }
    return bestAxis;
}

void BuildWireIndices(const std::vector<uint32_t>& triIndices, std::vector<uint32_t>& outLineIndices) {
    outLineIndices.clear();
    outLineIndices.reserve(triIndices.size() * 2);
    for (size_t i = 0; i + 2 < triIndices.size(); i += 3) {
        uint32_t a = triIndices[i + 0];
        uint32_t b = triIndices[i + 1];
        uint32_t c = triIndices[i + 2];
        outLineIndices.push_back(a); outLineIndices.push_back(b);
        outLineIndices.push_back(b); outLineIndices.push_back(c);
        outLineIndices.push_back(c); outLineIndices.push_back(a);
    }
}

// ---------------------------------------------------------------------------
// Shaders (OpenGL ES 3.0)
// ---------------------------------------------------------------------------
const char* kSkyVS = R"(#version 300 es
precision highp float;
layout(location = 0) in vec2 aPos;
out vec2 vUv;
void main() {
    vUv = aPos * 0.5 + 0.5;
    gl_Position = vec4(aPos, 0.9999, 1.0);
}
)";

const char* kSkyFS = R"(#version 300 es
precision highp float;
in vec2 vUv;
uniform vec3 uSkyHorizon;
uniform vec3 uSkyZenith;
out vec4 FragColor;
void main() {
    float t = clamp(vUv.y, 0.0, 1.0);
    FragColor = vec4(mix(uSkyHorizon, uSkyZenith, pow(t, 0.72)), 1.0);
}
)";

const char* kTerrainVS = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNorm;
layout(location = 2) in vec2 aUV;

uniform mat4 uViewProj;
uniform vec2 uChunkOffset;
uniform float uWorldSize;

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vWorldUV;

void main() {
    vec3 wp = vec3(aPos.x + uChunkOffset.x, aPos.y, aPos.z + uChunkOffset.y);
    vWorldPos = wp;
    vNormal = aNorm;
    vWorldUV = wp.xz / max(1.0, uWorldSize);
    gl_Position = uViewProj * vec4(wp, 1.0);
}
)";

const char* kTerrainFS = R"(#version 300 es
precision highp float;

in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vWorldUV;

uniform sampler2D uSplatTex;
uniform sampler2D uGrassTex;
uniform sampler2D uSandTex;
uniform sampler2D uRockTex;
uniform sampler2D uRoadTex;

uniform vec3 uSunDir;
uniform vec3 uCamPos;
uniform vec3 uBrushPos;
uniform float uBrushRadius;
uniform int uBrushActive;
uniform vec3 uBrushColor;
uniform int uCollisionHeatmap;
uniform float uMaxWalkCos;
uniform float uFogDensity;
uniform vec3 uFogColor;

out vec4 FragColor;

void main() {
    vec4 splat = texture(uSplatTex, clamp(vWorldUV, 0.001, 0.999));
    float wSum = splat.r + splat.g + splat.b + splat.a;
    if (wSum < 0.001) {
        splat = vec4(1.0, 0.0, 0.0, 0.0);
    } else {
        splat /= wSum;
    }

    vec2 uvNear = vWorldPos.xz * 0.085;
    vec2 uvFar  = vWorldPos.xz * 0.017;

    vec3 cGrass = mix(texture(uGrassTex, uvNear).rgb, texture(uGrassTex, uvFar).rgb, 0.35);
    vec3 cSand  = mix(texture(uSandTex, uvNear).rgb,  texture(uSandTex, uvFar).rgb, 0.35);
    vec3 cRock  = mix(texture(uRockTex, uvNear).rgb,  texture(uRockTex, uvFar).rgb, 0.40);
    vec3 cRoad  = mix(texture(uRoadTex, uvNear * 1.4).rgb, texture(uRoadTex, uvFar * 1.4).rgb, 0.25);

    vec3 albedo = cGrass * splat.r + cSand * splat.g + cRock * splat.b + cRoad * splat.a;

    vec3 N = normalize(vNormal);
    float steep = clamp((0.78 - N.y) * 2.5, 0.0, 0.45);
    albedo = mix(albedo, cRock * 0.9, steep * (1.0 - splat.a));

    vec3 L = normalize(-uSunDir);
    float ndotl = max(dot(N, L), 0.0);
    float hemi = 0.5 + 0.5 * N.y;
    vec3 ambient = mix(vec3(0.20, 0.22, 0.26), vec3(0.42, 0.50, 0.60), hemi);
    vec3 lit = albedo * (ambient + vec3(1.02, 0.97, 0.88) * ndotl * 0.95);

    // Collision Heatmap Overlay (Green walkable vs Red steep slope)
    if (uCollisionHeatmap != 0) {
        float walkable = smoothstep(uMaxWalkCos - 0.06, uMaxWalkCos + 0.03, N.y);
        vec3 heatColor = mix(vec3(0.95, 0.16, 0.14), vec3(0.14, 0.88, 0.28), walkable);
        lit = mix(lit, heatColor, 0.58);
    }

    // Subtle 50m world scale grid
    vec2 grid = abs(fract(vWorldPos.xz / 50.0 - 0.5) - 0.5) / fwidth(vWorldPos.xz / 50.0);
    float line = 1.0 - min(min(grid.x, grid.y), 1.0);
    lit = mix(lit, lit * 0.84 + vec3(0.06), line * 0.20);

    float dist = length(uCamPos - vWorldPos);
    float fogFactor = clamp((dist - 900.0) / 3400.0 * uFogDensity, 0.0, 0.78);
    vec3 finalCol = mix(lit, uFogColor, fogFactor);

    if (uBrushActive != 0 && uBrushRadius > 0.1) {
        float bd = length(vWorldPos.xz - uBrushPos.xz);
        float ringWidth = max(0.8, uBrushRadius * 0.045);
        float ring = 1.0 - smoothstep(0.0, ringWidth, abs(bd - uBrushRadius));
        float innerGlow = (bd < uBrushRadius) ? 0.12 : 0.0;
        finalCol = mix(finalCol, uBrushColor, clamp(ring * 0.9 + innerGlow, 0.0, 0.92));
    }

    FragColor = vec4(finalCol, 1.0);
}
)";

const char* kPropVS = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNorm;
layout(location = 2) in vec2 aUV;
layout(location = 3) in vec4 aColor;

uniform mat4 uMVP;
uniform mat4 uModel;

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vUV;
out vec4 vColor;

void main() {
    vec4 wp = uModel * vec4(aPos, 1.0);
    vWorldPos = wp.xyz;
    vNormal = mat3(uModel) * aNorm;
    vUV = aUV;
    vColor = aColor;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

const char* kPropFS = R"(#version 300 es
precision highp float;
in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUV;
in vec4 vColor;

uniform vec4 uBaseColor;
uniform sampler2D uAlbedoTex;
uniform int uHasTexture;
uniform int uSelected;
uniform int uLocked;
uniform vec3 uSunDir;
uniform vec3 uCamPos;
uniform float uFogDensity;
uniform vec3 uFogColor;

out vec4 FragColor;

void main() {
    vec4 texCol = (uHasTexture != 0) ? texture(uAlbedoTex, vUV) : vec4(1.0);
    if (texCol.a < 0.2) discard;

    vec3 albedo = uBaseColor.rgb * vColor.rgb * texCol.rgb;
    vec3 N = normalize(vNormal);
    vec3 L = normalize(-uSunDir);
    float ndotl = abs(dot(N, L)) * 0.7 + max(dot(N, L), 0.0) * 0.35;
    vec3 lit = albedo * (vec3(0.36, 0.40, 0.46) + vec3(1.0, 0.96, 0.88) * ndotl * 0.85);

    if (uSelected != 0) {
        vec3 V = normalize(uCamPos - vWorldPos);
        float rim = pow(1.0 - max(abs(dot(N, V)), 0.0), 2.0);
        vec3 selCol = (uLocked != 0) ? vec3(1.0, 0.65, 0.15) : vec3(0.15, 0.92, 1.0);
        lit = mix(lit, selCol, 0.18 + rim * 0.55);
    }

    float dist = length(uCamPos - vWorldPos);
    float fogFactor = clamp((dist - 900.0) / 3400.0 * uFogDensity, 0.0, 0.76);
    vec3 finalCol = mix(lit, uFogColor, fogFactor);
    FragColor = vec4(finalCol, 1.0);
}
)";

const char* kWireVS = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
uniform mat4 uMVP;
void main() {
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

const char* kWireFS = R"(#version 300 es
precision highp float;
uniform vec4 uColor;
out vec4 FragColor;
void main() {
    FragColor = uColor;
}
)";

const char* kRoadVS = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUv;
uniform mat4 uViewProj;
out vec3 vWorldPos;
out vec2 vUv;
void main() {
    vWorldPos = aPos;
    vUv = aUv;
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
)";

const char* kRoadFS = R"(#version 300 es
precision highp float;
in vec3 vWorldPos;
in vec2 vUv;
uniform vec3 uSunDir;
uniform vec3 uCamPos;
uniform float uFogDensity;
uniform vec3 uFogColor;
out vec4 FragColor;
void main() {
    float grit = fract(sin(dot(floor(vWorldPos.xz * 2.5), vec2(12.9898, 78.233))) * 43758.5453);
    vec3 col = mix(vec3(0.16, 0.17, 0.20), vec3(0.21, 0.22, 0.25), grit * 0.45);
    float centerDist = abs(vUv.x - 0.5);
    float dash = step(0.45, fract(vUv.y * 0.10));
    if (centerDist < 0.032 && dash > 0.5) {
        col = vec3(0.92, 0.78, 0.26);
    } else if (vUv.x < 0.065 || vUv.x > 0.935) {
        col = vec3(0.76, 0.78, 0.80);
    }
    vec3 L = normalize(-uSunDir);
    float ndotl = max(L.y, 0.25);
    col *= (0.45 + 0.65 * ndotl);
    float dist = length(uCamPos - vWorldPos);
    float fogFactor = clamp((dist - 900.0) / 3400.0 * uFogDensity, 0.0, 0.78);
    FragColor = vec4(mix(col, uFogColor, fogFactor), 1.0);
}
)";

const char* kWaterVS = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 1) in float aDepth;
uniform mat4 uViewProj;
out vec3 vWorldPos;
out float vDepth;
void main() {
    vWorldPos = aPos;
    vDepth = aDepth;
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
)";

const char* kWaterFS = R"(#version 300 es
precision highp float;
in vec3 vWorldPos;
in float vDepth;
uniform float uTime;
uniform vec3 uSunDir;
uniform vec3 uCamPos;
uniform float uFogDensity;
uniform vec3 uFogColor;
out vec4 FragColor;
void main() {
    if (vDepth < -0.22) discard;
    float w1 = sin(vWorldPos.x * 0.14 + uTime * 1.9 + cos(vWorldPos.z * 0.11));
    float w2 = cos(vWorldPos.z * 0.17 - uTime * 1.45 + sin(vWorldPos.x * 0.09));
    vec3 N = normalize(vec3(w1 * 0.09, 1.0, w2 * 0.09));
    vec3 V = normalize(uCamPos - vWorldPos);
    vec3 L = normalize(-uSunDir);
    vec3 H = normalize(L + V);

    float fresnel = pow(1.0 - max(dot(N, V), 0.0), 3.0);
    float spec = pow(max(dot(N, H), 0.0), 72.0) * 0.85;
    float depthT = clamp(vDepth / 14.0, 0.0, 1.0);
    vec3 shallowCol = vec3(0.08, 0.58, 0.66);
    vec3 deepCol    = vec3(0.02, 0.17, 0.36);
    vec3 waterCol   = mix(shallowCol, deepCol, depthT);

    // Subtle sky Fresnel sheen + sun highlight + shoreline foam
    vec3 skyReflect = mix(uFogColor, vec3(0.35, 0.62, 0.88), 0.45);
    vec3 lit = mix(waterCol, skyReflect, clamp(fresnel * 0.55, 0.0, 0.65)) + vec3(1.0, 0.96, 0.84) * spec;
    float shoreWave = 1.0 - smoothstep(0.0, 0.95, abs(vDepth - (0.18 + 0.12 * sin(uTime * 2.1 + vWorldPos.x * 0.08))));
    lit = mix(lit, vec3(0.88, 0.95, 0.98), shoreWave * 0.65);

    float dist = length(uCamPos - vWorldPos);
    float fogFactor = clamp((dist - 900.0) / 3400.0 * uFogDensity, 0.0, 0.78);
    vec3 finalCol = mix(lit, uFogColor, fogFactor);
    float alpha = clamp(0.28 + clamp(vDepth, 0.0, 4.0) * 0.15 + fresnel * 0.25, 0.24, 0.92);
    FragColor = vec4(finalCol, alpha);
}
)";

} // namespace

// ---------------------------------------------------------------------------
// Helpers & Lifecycle
// ---------------------------------------------------------------------------
std::string MapEditorRuntime::InferCategoryForAsset(const std::string& assetId) {
    if (assetId == "house") return "Houses";
    if (assetId == "tree" || assetId == "grass") return "Trees";
    if (assetId.rfind("marker_", 0) == 0) return "Markers";
    return "Props";
}

float MapEditorRuntime::SnapValueIfEnabled(float v) const noexcept {
    if (!m_visual.gridSnapEnabled || m_visual.gridSnapMeters <= 0.01f) return v;
    float s = m_visual.gridSnapMeters;
    return std::round(v / s) * s;
}

MapEditorRuntime& MapEditorRuntime::Instance() {
    static MapEditorRuntime s_instance;
    return s_instance;
}

MapEditorRuntime::MapEditorRuntime() {
    InitializeDefaultMap();
}

MapEditorRuntime::~MapEditorRuntime() {
    ReleaseGlResourcesLocked();
}

void MapEditorRuntime::InitializeDefaultMap() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_terrain.GenerateSampleTerrain(2450.0f);
    RegisterPresetAssets();

    m_props.clear();
    m_nextPropId = 1;
    m_undoTimeline.clear();
    m_redoTimeline.clear();

    auto placeQuiet = [&](const std::string& asset, float x, float z, float yaw, float sc) {
        auto it = m_models.find(asset);
        if (it == m_models.end()) return;
        PropInstance inst;
        inst.id = m_nextPropId++;
        inst.assetId = asset;
        inst.name = it->second.displayName + "_" + std::to_string(inst.id);
        inst.category = InferCategoryForAsset(asset);
        float groundY = m_terrain.GetHeightAt(x, z);
        float minY = it->second.model.minBounds[1];
        inst.pos[0] = x;
        inst.pos[1] = groundY - (minY < 0.0f ? minY * sc : 0.0f);
        inst.pos[2] = z;
        inst.rot[1] = yaw;
        inst.scale[0] = inst.scale[1] = inst.scale[2] = sc;
        inst.activeAnimIndex = (asset == "character") ? 1 : 0;
        inst.animPlaying = true;
        m_props.push_back(inst);
    };

    placeQuiet("house", 1210.0f, 1215.0f, 25.0f, 2.2f);
    placeQuiet("tree", 1236.0f, 1205.0f, 15.0f, 2.5f);
    placeQuiet("tree", 1192.0f, 1235.0f, 95.0f, 2.1f);
    placeQuiet("rock", 1245.0f, 1236.0f, 40.0f, 2.0f);
    placeQuiet("character", 1222.0f, 1228.0f, 180.0f, 2.4f);
    m_selectedPropId = m_props.empty() ? 0 : m_props.back().id;

    FocusCameraOnCenter();
    m_stats.loadedChunks = static_cast<uint32_t>(m_terrain.GetLoadedChunkCount());
    m_stats.propCount = static_cast<uint32_t>(m_props.size());
}

void MapEditorRuntime::ReleaseGlResourcesLocked() {
    if (!m_glReady) return;
    if (m_terrainProgram) { glDeleteProgram(m_terrainProgram); m_terrainProgram = 0; }
    if (m_propProgram)    { glDeleteProgram(m_propProgram);    m_propProgram = 0; }
    if (m_wireProgram)    { glDeleteProgram(m_wireProgram);    m_wireProgram = 0; }
    if (m_skyProgram)     { glDeleteProgram(m_skyProgram);     m_skyProgram = 0; }
    if (m_roadProgram)    { glDeleteProgram(m_roadProgram);    m_roadProgram = 0; }
    if (m_waterProgram)   { glDeleteProgram(m_waterProgram);   m_waterProgram = 0; }
    if (m_splatTex)       { glDeleteTextures(1, &m_splatTex);  m_splatTex = 0; }
    for (int i = 0; i < 4; ++i) {
        if (m_layerTextures[i]) { glDeleteTextures(1, &m_layerTextures[i]); m_layerTextures[i] = 0; }
    }
    if (m_dynamicSkinVbo) { glDeleteBuffers(1, &m_dynamicSkinVbo); m_dynamicSkinVbo = 0; }
    if (m_wireBoxVbo)     { glDeleteBuffers(1, &m_wireBoxVbo);     m_wireBoxVbo = 0; }
    if (m_skyVbo)         { glDeleteBuffers(1, &m_skyVbo);         m_skyVbo = 0; }
    if (m_roadVbo)        { glDeleteBuffers(1, &m_roadVbo);        m_roadVbo = 0; }
    if (m_roadIbo)        { glDeleteBuffers(1, &m_roadIbo);        m_roadIbo = 0; }
    if (m_waterVbo)       { glDeleteBuffers(1, &m_waterVbo);       m_waterVbo = 0; }
    if (m_waterIbo)       { glDeleteBuffers(1, &m_waterIbo);       m_waterIbo = 0; }
    m_roadMeshDirty = true;
    m_waterMeshDirty = true;

    for (auto& [_, chunk] : m_gpuChunks) {
        if (chunk.vbo) glDeleteBuffers(1, &chunk.vbo);
        if (chunk.ibo) glDeleteBuffers(1, &chunk.ibo);
        if (chunk.wireIbo) glDeleteBuffers(1, &chunk.wireIbo);
    }
    m_gpuChunks.clear();

    for (auto& [_, reg] : m_models) {
        for (auto& gm : reg.gpuMeshes) {
            if (gm.vbo) glDeleteBuffers(1, &gm.vbo);
            if (gm.ibo) glDeleteBuffers(1, &gm.ibo);
            if (gm.wireIbo) glDeleteBuffers(1, &gm.wireIbo);
            gm.vbo = 0; gm.ibo = 0; gm.wireIbo = 0; gm.hasGpuBuffers = false;
        }
        for (auto& dt : reg.decodedTextures) {
            if (dt.glTexId) { glDeleteTextures(1, &dt.glTexId); dt.glTexId = 0; }
            dt.needsUpload = !dt.rgba.empty();
        }
    }
    m_glReady = false;
}

bool MapEditorRuntime::InitGlShadersLocked() {
    m_skyProgram = LinkProgram(kSkyVS, kSkyFS);
    m_terrainProgram = LinkProgram(kTerrainVS, kTerrainFS);
    m_propProgram = LinkProgram(kPropVS, kPropFS);
    m_wireProgram = LinkProgram(kWireVS, kWireFS);
    m_roadProgram = LinkProgram(kRoadVS, kRoadFS);
    m_waterProgram = LinkProgram(kWaterVS, kWaterFS);
    return m_skyProgram && m_terrainProgram && m_propProgram &&
           m_wireProgram && m_roadProgram && m_waterProgram;
}

void MapEditorRuntime::CreateProceduralTerrainTexturesLocked() {
    const int size = m_perf.lowRamSafeMode ? 128 : 256;
    std::vector<uint8_t> pixels(static_cast<size_t>(size) * size * 4);

    auto makeTex = [&](int idx, auto&& genPixel) {
        for (int y = 0; y < size; ++y) {
            float v = static_cast<float>(y) / size;
            for (int x = 0; x < size; ++x) {
                float u = static_cast<float>(x) / size;
                uint8_t r = 0, g = 0, b = 0;
                genPixel(u, v, x, y, r, g, b);
                size_t p = (static_cast<size_t>(y) * size + x) * 4;
                pixels[p + 0] = r; pixels[p + 1] = g; pixels[p + 2] = b; pixels[p + 3] = 255;
            }
        }
        if (m_layerTextures[idx]) glDeleteTextures(1, &m_layerTextures[idx]);
        glGenTextures(1, &m_layerTextures[idx]);
        glBindTexture(GL_TEXTURE_2D, m_layerTextures[idx]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    };

    makeTex(0, [](float u, float v, int, int, uint8_t& r, uint8_t& g, uint8_t& b) {
        float n1 = TileableNoise(u, v, 8, 11);
        float n2 = TileableNoise(u, v, 32, 29);
        float blade = TileableNoise(u * 2.0f, v * 0.5f, 48, 41);
        float val = n1 * 0.5f + n2 * 0.3f + blade * 0.2f;
        r = static_cast<uint8_t>(std::clamp(48.0f + val * 44.0f, 0.0f, 255.0f));
        g = static_cast<uint8_t>(std::clamp(98.0f + val * 62.0f, 0.0f, 255.0f));
        b = static_cast<uint8_t>(std::clamp(34.0f + val * 28.0f, 0.0f, 255.0f));
    });
    makeTex(1, [](float u, float v, int, int, uint8_t& r, uint8_t& g, uint8_t& b) {
        float ripple = 0.5f + 0.5f * std::sin((u * 10.0f + TileableNoise(u, v, 8, 53) * 1.6f) * 6.283f);
        float grain = TileableNoise(u, v, 48, 67);
        float val = ripple * 0.45f + grain * 0.55f;
        r = static_cast<uint8_t>(std::clamp(196.0f + val * 38.0f, 0.0f, 255.0f));
        g = static_cast<uint8_t>(std::clamp(172.0f + val * 34.0f, 0.0f, 255.0f));
        b = static_cast<uint8_t>(std::clamp(112.0f + val * 26.0f, 0.0f, 255.0f));
    });
    makeTex(2, [](float u, float v, int, int, uint8_t& r, uint8_t& g, uint8_t& b) {
        float n1 = TileableNoise(u, v, 6, 83);
        float n2 = TileableNoise(u, v, 24, 97);
        float crack = std::abs(TileableNoise(u, v, 16, 101) - 0.5f) * 2.0f;
        float val = n1 * 0.45f + n2 * 0.35f + crack * 0.2f;
        r = static_cast<uint8_t>(std::clamp(82.0f + val * 62.0f, 0.0f, 255.0f));
        g = static_cast<uint8_t>(std::clamp(80.0f + val * 58.0f, 0.0f, 255.0f));
        b = static_cast<uint8_t>(std::clamp(78.0f + val * 54.0f, 0.0f, 255.0f));
    });
    makeTex(3, [](float u, float v, int, int, uint8_t& r, uint8_t& g, uint8_t& b) {
        float grit = TileableNoise(u, v, 64, 131);
        float patch = TileableNoise(u, v, 8, 149);
        float val = grit * 0.65f + patch * 0.35f;
        uint8_t base = static_cast<uint8_t>(std::clamp(44.0f + val * 30.0f, 0.0f, 255.0f));
        r = base; g = static_cast<uint8_t>(base + 2); b = static_cast<uint8_t>(base + 5);
    });

    glBindTexture(GL_TEXTURE_2D, 0);
}

void MapEditorRuntime::UploadSplatTextureLocked() {
    int32_t targetSize = m_perf.lowRamSafeMode ? 256 : 512;
    std::vector<uint8_t> rgba;
    m_terrain.SampleWorldSplatRGBA(targetSize, targetSize, rgba);

    if (!m_splatTex) glGenTextures(1, &m_splatTex);
    glBindTexture(GL_TEXTURE_2D, m_splatTex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    m_splatTexSize = targetSize;
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, targetSize, targetSize, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    glBindTexture(GL_TEXTURE_2D, 0);
}

void MapEditorRuntime::OnGlSurfaceCreated() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    ReleaseGlResourcesLocked();

    if (!InitGlShadersLocked()) {
        LOGE("Failed to initialize GLES 3.0 shaders");
        return;
    }

    CreateProceduralTerrainTexturesLocked();
    for (int i = 0; i < 4; ++i) {
        if (m_customLayers[i].enabled) m_customLayers[i].needsUpload = true;
    }
    UploadCustomLayerTexturesLocked();

    static const float kSkyQuad[12] = {
        -1.0f, -1.0f,  1.0f, -1.0f,  1.0f,  1.0f,
        -1.0f, -1.0f,  1.0f,  1.0f, -1.0f,  1.0f
    };
    glGenBuffers(1, &m_skyVbo);
    glBindBuffer(GL_ARRAY_BUFFER, m_skyVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kSkyQuad), kSkyQuad, GL_STATIC_DRAW);

    glGenBuffers(1, &m_dynamicSkinVbo);
    glGenBuffers(1, &m_wireBoxVbo);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    int32_t cpa = m_terrain.GetChunksPerAxis();
    for (int32_t cz = 0; cz < cpa; ++cz) {
        for (int32_t cx = 0; cx < cpa; ++cx) {
            m_gpuChunks[{cx, cz}].dirty = true;
        }
    }
    UploadSplatTextureLocked();

    for (auto& [_, reg] : m_models) {
        UploadModelTexturesAndMeshesLocked(reg);
    }

    m_glReady = true;
    LOGI("MapEditor GLES3 surface initialized");
}

void MapEditorRuntime::OnGlSurfaceChanged(int32_t width, int32_t height) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_viewportWidth = std::max(1, width);
    m_viewportHeight = std::max(1, height);
    glViewport(0, 0, m_viewportWidth, m_viewportHeight);
}

void MapEditorRuntime::OnGlSurfaceDestroyed() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    ReleaseGlResourcesLocked();
}

void MapEditorRuntime::UploadModelTexturesAndMeshesLocked(RegisteredModel& reg) {
    size_t meshCount = reg.model.meshes.size();
    reg.gpuMeshes.resize(meshCount);
    for (size_t i = 0; i < meshCount; ++i) {
        const auto& src = reg.model.meshes[i];
        auto& dst = reg.gpuMeshes[i];
        if (dst.hasGpuBuffers || src.vertices.empty() || src.indices.empty()) continue;

        std::vector<float> packed(src.vertices.size() * 12);
        for (size_t v = 0; v < src.vertices.size(); ++v) {
            size_t o = v * 12;
            packed[o + 0] = src.vertices[v].position[0];
            packed[o + 1] = src.vertices[v].position[1];
            packed[o + 2] = src.vertices[v].position[2];
            packed[o + 3] = src.vertices[v].normal[0];
            packed[o + 4] = src.vertices[v].normal[1];
            packed[o + 5] = src.vertices[v].normal[2];
            packed[o + 6] = src.vertices[v].uv[0];
            packed[o + 7] = src.vertices[v].uv[1];
            if (v < src.colors.size()) {
                packed[o + 8]  = src.colors[v][0];
                packed[o + 9]  = src.colors[v][1];
                packed[o + 10] = src.colors[v][2];
                packed[o + 11] = src.colors[v][3];
            } else {
                packed[o + 8] = packed[o + 9] = packed[o + 10] = packed[o + 11] = 1.0f;
            }
        }

        glGenBuffers(1, &dst.vbo);
        glBindBuffer(GL_ARRAY_BUFFER, dst.vbo);
        glBufferData(GL_ARRAY_BUFFER, packed.size() * sizeof(float), packed.data(), GL_STATIC_DRAW);

        glGenBuffers(1, &dst.ibo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, dst.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, src.indices.size() * sizeof(uint32_t), src.indices.data(), GL_STATIC_DRAW);

        std::vector<uint32_t> wireIdx;
        BuildWireIndices(src.indices, wireIdx);
        glGenBuffers(1, &dst.wireIbo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, dst.wireIbo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, wireIdx.size() * sizeof(uint32_t), wireIdx.data(), GL_STATIC_DRAW);
        dst.wireIndexCount = static_cast<uint32_t>(wireIdx.size());

        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);

        dst.vertexCount = static_cast<uint32_t>(src.vertices.size());
        dst.indexCount = static_cast<uint32_t>(src.indices.size());
        dst.hasGpuBuffers = true;
    }

    for (auto& dt : reg.decodedTextures) {
        if (dt.needsUpload && dt.width > 0 && dt.height > 0 && !dt.rgba.empty()) {
            if (!dt.glTexId) glGenTextures(1, &dt.glTexId);
            glBindTexture(GL_TEXTURE_2D, dt.glTexId);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, dt.width, dt.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, dt.rgba.data());
            glGenerateMipmap(GL_TEXTURE_2D);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glBindTexture(GL_TEXTURE_2D, 0);
            dt.needsUpload = false;
        }
    }
}

void MapEditorRuntime::RebuildDirtyChunksLocked(const float camEye[3], int32_t maxRebuilds) {
    std::vector<std::pair<int32_t, int32_t>> dirtyFromWorld;
    m_terrain.ConsumeDirtyChunks(dirtyFromWorld);
    if (!dirtyFromWorld.empty()) {
        m_waterMeshDirty = true;
        if (!m_roads.empty()) m_roadMeshDirty = true;
    }
    for (const auto& k : dirtyFromWorld) {
        m_gpuChunks[k].dirty = true;
    }

    float chunkSize = m_terrain.GetChunkSizeMeters();
    int32_t cpa = m_terrain.GetChunksPerAxis();
    int32_t built = 0;

    std::vector<terrain::TerrainChunk::MeshVertex> verts;
    std::vector<uint32_t> indices;
    std::vector<uint32_t> wireIndices;

    for (int32_t cz = 0; cz < cpa; ++cz) {
        for (int32_t cx = 0; cx < cpa; ++cx) {
            float centerX = (static_cast<float>(cx) + 0.5f) * chunkSize;
            float centerZ = (static_cast<float>(cz) + 0.5f) * chunkSize;
            float dx = centerX - camEye[0];
            float dz = centerZ - camEye[2];
            float dist = std::sqrt(dx * dx + dz * dz);

            int32_t desiredLod = 0;
            if (m_perf.lowPolyPreview || m_camDist > 1400.0f) {
                desiredLod = m_perf.lowRamSafeMode ? 3 : 2;
            } else {
                if (dist > 1100.0f) desiredLod = 2;
                else if (dist > 450.0f) desiredLod = 1;
                else desiredLod = 0;
            }

            auto& gpu = m_gpuChunks[{cx, cz}];
            bool needWire = m_visual.wireframe && gpu.wireIbo == 0;
            if (!gpu.dirty && gpu.builtLod == desiredLod && gpu.vbo != 0 && !needWire) {
                continue;
            }
            if (built >= maxRebuilds) continue;

            auto chunk = m_terrain.GetChunk(cx, cz);
            if (!chunk) continue;

            chunk->GenerateLodMesh(desiredLod, 4.0f, verts, indices);
            if (verts.empty() || indices.empty()) continue;

            if (!gpu.vbo) glGenBuffers(1, &gpu.vbo);
            if (!gpu.ibo) glGenBuffers(1, &gpu.ibo);

            glBindBuffer(GL_ARRAY_BUFFER, gpu.vbo);
            glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(terrain::TerrainChunk::MeshVertex), verts.data(), GL_DYNAMIC_DRAW);

            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpu.ibo);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(uint32_t), indices.data(), GL_DYNAMIC_DRAW);

            if (m_visual.wireframe) {
                BuildWireIndices(indices, wireIndices);
                if (!gpu.wireIbo) glGenBuffers(1, &gpu.wireIbo);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpu.wireIbo);
                glBufferData(GL_ELEMENT_ARRAY_BUFFER, wireIndices.size() * sizeof(uint32_t), wireIndices.data(), GL_DYNAMIC_DRAW);
                gpu.wireIndexCount = static_cast<uint32_t>(wireIndices.size());
            } else if (gpu.wireIbo) {
                glDeleteBuffers(1, &gpu.wireIbo);
                gpu.wireIbo = 0;
                gpu.wireIndexCount = 0;
            }

            gpu.indexCount = static_cast<uint32_t>(indices.size());
            gpu.builtLod = desiredLod;
            gpu.dirty = false;
            built++;
        }
    }

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}

void MapEditorRuntime::ComputeCameraVectorsLocked(float outEye[3],
                                                  std::array<float, 16>& outView,
                                                  std::array<float, 16>& outProj,
                                                  std::array<float, 16>& outViewProj) const {
    float yawRad = m_camYawDeg * kDegToRad;
    float pitchRad = m_camPitchDeg * kDegToRad;
    float cosP = std::cos(pitchRad);
    float up[3] = {0.0f, 1.0f, 0.0f};
    float aspect = static_cast<float>(m_viewportWidth) / static_cast<float>(std::max(1, m_viewportHeight));

    if (m_walkModeActive) {
        if (!m_walkThirdPerson) {
            float lookPitch = std::clamp(m_camPitchDeg, -65.0f, 65.0f) * kDegToRad;
            float cp = std::cos(lookPitch);
            outEye[0] = m_walkPos[0];
            outEye[1] = m_walkPos[1] + 1.85f;
            outEye[2] = m_walkPos[2];
            float target[3] = {
                outEye[0] - cp * std::sin(yawRad) * 12.0f,
                outEye[1] + std::sin(lookPitch) * 12.0f,
                outEye[2] - cp * std::cos(yawRad) * 12.0f
            };
            outView = LookAtMat4(outEye, target, up);
            outProj = PerspectiveMat4(62.0f, aspect, 0.15f, 6500.0f);
            outViewProj = MulMat4(outProj, outView);
            return;
        } else {
            float chaseTarget[3] = {m_walkPos[0], m_walkPos[1] + 1.9f, m_walkPos[2]};
            float chaseDist = std::clamp(m_camDist, 4.0f, 26.0f);
            float chasePitch = std::clamp(m_camPitchDeg, -5.0f, 65.0f) * kDegToRad;
            float ccP = std::cos(chasePitch);
            outEye[0] = chaseTarget[0] + chaseDist * ccP * std::sin(yawRad);
            outEye[1] = chaseTarget[1] + chaseDist * std::sin(chasePitch);
            outEye[2] = chaseTarget[2] + chaseDist * ccP * std::cos(yawRad);
            float minEyeY = m_terrain.GetHeightAt(outEye[0], outEye[2]) + 0.65f;
            if (outEye[1] < minEyeY) outEye[1] = minEyeY;
            outView = LookAtMat4(outEye, chaseTarget, up);
            outProj = PerspectiveMat4(58.0f, aspect, 0.2f, 6500.0f);
            outViewProj = MulMat4(outProj, outView);
            return;
        }
    }

    outEye[0] = m_camTarget[0] + m_camDist * cosP * std::sin(yawRad);
    outEye[1] = m_camTarget[1] + m_camDist * std::sin(pitchRad);
    outEye[2] = m_camTarget[2] + m_camDist * cosP * std::cos(yawRad);

    float minCamY = m_terrain.GetHeightAt(outEye[0], outEye[2]) + 0.6f;
    if (outEye[1] < minCamY) outEye[1] = minCamY;

    outView = LookAtMat4(outEye, m_camTarget, up);
    float zNear = std::clamp(m_camDist * 0.008f, 0.15f, 4.0f);
    float zFar = std::max(7000.0f, m_camDist * 4.5f);
    outProj = PerspectiveMat4(55.0f, aspect, zNear, zFar);
    outViewProj = MulMat4(outProj, outView);
}

bool MapEditorRuntime::ScreenToWorldRayLocked(float normX, float normY,
                                              float outOrigin[3], float outDir[3]) const {
    float eye[3];
    std::array<float, 16> view, proj, vp, invVP;
    ComputeCameraVectorsLocked(eye, view, proj, vp);
    if (!InvertMat4(vp, invVP)) return false;

    float ndcX = normX * 2.0f - 1.0f;
    float ndcY = 1.0f - normY * 2.0f;

    auto unproject = [&](float zNdc, float pt[3]) {
        float x = invVP[0] * ndcX + invVP[4] * ndcY + invVP[8]  * zNdc + invVP[12];
        float y = invVP[1] * ndcX + invVP[5] * ndcY + invVP[9]  * zNdc + invVP[13];
        float z = invVP[2] * ndcX + invVP[6] * ndcY + invVP[10] * zNdc + invVP[14];
        float w = invVP[3] * ndcX + invVP[7] * ndcY + invVP[11] * zNdc + invVP[15];
        if (std::abs(w) < 1e-6f) w = 1.0f;
        pt[0] = x / w; pt[1] = y / w; pt[2] = z / w;
    };

    float nearPt[3], farPt[3];
    unproject(-1.0f, nearPt);
    unproject( 1.0f, farPt);

    outOrigin[0] = eye[0]; outOrigin[1] = eye[1]; outOrigin[2] = eye[2];
    outDir[0] = farPt[0] - nearPt[0];
    outDir[1] = farPt[1] - nearPt[1];
    outDir[2] = farPt[2] - nearPt[2];
    float len = std::sqrt(outDir[0] * outDir[0] + outDir[1] * outDir[1] + outDir[2] * outDir[2]);
    if (len < 1e-6f) return false;
    outDir[0] /= len; outDir[1] /= len; outDir[2] /= len;
    return true;
}

void MapEditorRuntime::OnGlDrawFrame(float deltaTime) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (!m_glReady) return;

    float dt = std::clamp(deltaTime, 0.001f, 0.1f);
    if (m_walkModeActive) {
        m_walkAnimTime = std::fmod(m_walkAnimTime + dt, 2.0f);
        m_walkMoveActivity = std::max(0.0f, m_walkMoveActivity - dt * 5.0f);
    }

    for (auto& prop : m_props) {
        if (prop.animPlaying) {
            auto mIt = m_models.find(prop.assetId);
            if (mIt != m_models.end() && !mIt->second.model.animations.empty()) {
                int32_t animIdx = std::clamp(prop.activeAnimIndex, 0,
                    static_cast<int32_t>(mIt->second.model.animations.size()) - 1);
                float dur = mIt->second.model.animations[static_cast<size_t>(animIdx)].duration;
                prop.animTime += dt;
                if (dur > 1e-4f) {
                    if (prop.animLoop) prop.animTime = std::fmod(prop.animTime, dur);
                    else if (prop.animTime >= dur) { prop.animTime = dur; prop.animPlaying = false; }
                }
            }
        }
    }

    if (m_terrain.ConsumeSplatDirty()) UploadSplatTextureLocked();
    UploadCustomLayerTexturesLocked();
    for (auto& [_, reg] : m_models) UploadModelTexturesAndMeshesLocked(reg);

    float eye[3];
    std::array<float, 16> view, proj, viewProj;
    ComputeCameraVectorsLocked(eye, view, proj, viewProj);

    RebuildDirtyChunksLocked(eye, m_perf.lowRamSafeMode ? 12 : 24);

    // Sun direction from elevation & azimuth
    float elev = std::clamp(m_visual.sunElevationDeg, 5.0f, 89.0f) * kDegToRad;
    float azim = m_visual.sunAzimuthDeg * kDegToRad;
    float sunDir[3] = {
        -std::cos(elev) * std::sin(azim),
        -std::sin(elev),
        -std::cos(elev) * std::cos(azim)
    };
    float dayT = std::clamp((m_visual.sunElevationDeg - 8.0f) / 42.0f, 0.0f, 1.0f);
    float fogCol[3] = {
        0.52f + dayT * 0.16f,
        0.48f + dayT * 0.32f,
        0.45f + dayT * 0.45f
    };
    float zenithCol[3] = {
        0.12f + dayT * 0.08f,
        0.20f + dayT * 0.24f,
        0.38f + dayT * 0.36f
    };

    glClearColor(fogCol[0], fogCol[1], fogCol[2], 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);

    glUseProgram(m_skyProgram);
    glUniform3fv(glGetUniformLocation(m_skyProgram, "uSkyHorizon"), 1, fogCol);
    glUniform3fv(glGetUniformLocation(m_skyProgram, "uSkyZenith"), 1, zenithCol);
    glBindBuffer(GL_ARRAY_BUFFER, m_skyVbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDisableVertexAttribArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);

    uint32_t drawCalls = 0;
    uint32_t triCount = 0;

    // Terrain Pass
    float chunkSize = m_terrain.GetChunkSizeMeters();
    float terrainMaxDist = std::max(m_perf.drawDistanceMeters + 250.0f, m_camDist * 1.6f);
    int32_t cpa = m_terrain.GetChunksPerAxis();

    if (!m_visual.wireframe) {
        glUseProgram(m_terrainProgram);
        glUniformMatrix4fv(glGetUniformLocation(m_terrainProgram, "uViewProj"), 1, GL_FALSE, viewProj.data());
        glUniform1f(glGetUniformLocation(m_terrainProgram, "uWorldSize"), m_terrain.GetWorldSizeMeters());
        glUniform3fv(glGetUniformLocation(m_terrainProgram, "uSunDir"), 1, sunDir);
        glUniform3fv(glGetUniformLocation(m_terrainProgram, "uCamPos"), 1, eye);
        glUniform3fv(glGetUniformLocation(m_terrainProgram, "uBrushPos"), 1, m_brushPreviewPos);
        float activeRadius = (m_toolMode == EditorToolMode::STAMP) ? m_stampRadiusMeters : m_brush.radiusMeters;
        glUniform1f(glGetUniformLocation(m_terrainProgram, "uBrushRadius"), activeRadius);
        glUniform1i(glGetUniformLocation(m_terrainProgram, "uCollisionHeatmap"), m_visual.collisionHeatmap ? 1 : 0);
        glUniform1f(glGetUniformLocation(m_terrainProgram, "uMaxWalkCos"), std::cos(m_visual.maxWalkableSlopeDeg * kDegToRad));
        glUniform1f(glGetUniformLocation(m_terrainProgram, "uFogDensity"), m_visual.fogDensity);
        glUniform3fv(glGetUniformLocation(m_terrainProgram, "uFogColor"), 1, fogCol);

        bool showBrush = m_brushPreviewVisible &&
                         (m_toolMode == EditorToolMode::SCULPT || m_toolMode == EditorToolMode::PAINT ||
                          m_toolMode == EditorToolMode::STAMP || m_toolMode == EditorToolMode::SCATTER);
        glUniform1i(glGetUniformLocation(m_terrainProgram, "uBrushActive"), showBrush ? 1 : 0);

        float bColor[3] = {0.15f, 0.92f, 1.0f};
        if (m_toolMode == EditorToolMode::PAINT) {
            bColor[0] = 0.95f; bColor[1] = 0.35f; bColor[2] = 0.90f;
        } else if (m_toolMode == EditorToolMode::STAMP) {
            bColor[0] = 1.0f; bColor[1] = 0.80f; bColor[2] = 0.18f;
        } else if (m_toolMode == EditorToolMode::SCATTER) {
            bColor[0] = 0.22f; bColor[1] = 0.92f; bColor[2] = 0.45f;
        } else if (m_brush.tool == terrain::SculptTool::LOWER) {
            bColor[0] = 1.0f; bColor[1] = 0.45f; bColor[2] = 0.15f;
        } else if (m_brush.tool == terrain::SculptTool::FLATTEN) {
            bColor[0] = 1.0f; bColor[1] = 0.88f; bColor[2] = 0.2f;
        }
        glUniform3fv(glGetUniformLocation(m_terrainProgram, "uBrushColor"), 1, bColor);

        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, m_splatTex);
        glUniform1i(glGetUniformLocation(m_terrainProgram, "uSplatTex"), 0);
        for (int i = 0; i < 4; ++i) {
            glActiveTexture(GL_TEXTURE1 + i);
            glBindTexture(GL_TEXTURE_2D, m_layerTextures[i]);
        }
        glUniform1i(glGetUniformLocation(m_terrainProgram, "uGrassTex"), 1);
        glUniform1i(glGetUniformLocation(m_terrainProgram, "uSandTex"),  2);
        glUniform1i(glGetUniformLocation(m_terrainProgram, "uRockTex"),  3);
        glUniform1i(glGetUniformLocation(m_terrainProgram, "uRoadTex"),  4);

        GLint uChunkOffsetLoc = glGetUniformLocation(m_terrainProgram, "uChunkOffset");
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glEnableVertexAttribArray(2);

        for (int32_t cz = 0; cz < cpa; ++cz) {
            for (int32_t cx = 0; cx < cpa; ++cx) {
                auto it = m_gpuChunks.find({cx, cz});
                if (it == m_gpuChunks.end() || it->second.vbo == 0 || it->second.indexCount == 0) continue;

                float ccx = (static_cast<float>(cx) + 0.5f) * chunkSize;
                float ccz = (static_cast<float>(cz) + 0.5f) * chunkSize;
                float dx = ccx - eye[0];
                float dz = ccz - eye[2];
                if (std::sqrt(dx * dx + dz * dz) > terrainMaxDist) continue;

                glUniform2f(uChunkOffsetLoc, static_cast<float>(cx) * chunkSize, static_cast<float>(cz) * chunkSize);
                glBindBuffer(GL_ARRAY_BUFFER, it->second.vbo);
                constexpr GLsizei stride = sizeof(terrain::TerrainChunk::MeshVertex);
                glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(0));
                glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(12));
                glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(24));

                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, it->second.ibo);
                glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(it->second.indexCount), GL_UNSIGNED_INT, nullptr);
                drawCalls++;
                triCount += it->second.indexCount / 3;
            }
        }
        glDisableVertexAttribArray(0);
        glDisableVertexAttribArray(1);
        glDisableVertexAttribArray(2);
    } else {
        // Wireframe Terrain Pass (GLES 3.0 compatible GL_LINES)
        glUseProgram(m_wireProgram);
        GLint uMvpLoc = glGetUniformLocation(m_wireProgram, "uMVP");
        glUniform4f(glGetUniformLocation(m_wireProgram, "uColor"), 0.16f, 0.88f, 0.96f, 1.0f);
        glEnableVertexAttribArray(0);
        glLineWidth(1.5f);

        for (int32_t cz = 0; cz < cpa; ++cz) {
            for (int32_t cx = 0; cx < cpa; ++cx) {
                auto it = m_gpuChunks.find({cx, cz});
                if (it == m_gpuChunks.end() || it->second.vbo == 0 || it->second.wireIbo == 0) continue;

                std::array<float, 16> offsetMat = IdentityMat4();
                offsetMat[12] = static_cast<float>(cx) * chunkSize;
                offsetMat[14] = static_cast<float>(cz) * chunkSize;
                std::array<float, 16> mvp = MulMat4(viewProj, offsetMat);
                glUniformMatrix4fv(uMvpLoc, 1, GL_FALSE, mvp.data());

                glBindBuffer(GL_ARRAY_BUFFER, it->second.vbo);
                constexpr GLsizei stride = sizeof(terrain::TerrainChunk::MeshVertex);
                glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(0));
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, it->second.wireIbo);
                glDrawElements(GL_LINES, static_cast<GLsizei>(it->second.wireIndexCount), GL_UNSIGNED_INT, nullptr);
                drawCalls++;
                triCount += it->second.indexCount / 3;
            }
        }
        glDisableVertexAttribArray(0);
    }

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);

    // Props Pass (Respects visible flag, locked tint, and distance culling)
    glDisable(GL_CULL_FACE);
    float propDrawDist = m_perf.drawDistanceMeters;
    std::vector<std::array<float, 16>> nodeWorldMats;
    std::vector<std::array<float, 16>> skinMats;
    std::vector<float> skinnedVerts;

    if (!m_visual.wireframe) {
        glUseProgram(m_propProgram);
        glUniform3fv(glGetUniformLocation(m_propProgram, "uSunDir"), 1, sunDir);
        glUniform3fv(glGetUniformLocation(m_propProgram, "uCamPos"), 1, eye);
        glUniform1f(glGetUniformLocation(m_propProgram, "uFogDensity"), m_visual.fogDensity);
        glUniform3fv(glGetUniformLocation(m_propProgram, "uFogColor"), 1, fogCol);
        GLint uPropMvpLoc = glGetUniformLocation(m_propProgram, "uMVP");
        GLint uPropModelLoc = glGetUniformLocation(m_propProgram, "uModel");
        GLint uPropBaseColLoc = glGetUniformLocation(m_propProgram, "uBaseColor");
        GLint uPropHasTexLoc = glGetUniformLocation(m_propProgram, "uHasTexture");
        GLint uPropTexLoc = glGetUniformLocation(m_propProgram, "uAlbedoTex");
        GLint uPropSelLoc = glGetUniformLocation(m_propProgram, "uSelected");
        GLint uPropLockedLoc = glGetUniformLocation(m_propProgram, "uLocked");

        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glEnableVertexAttribArray(2);
        glEnableVertexAttribArray(3);

        PropInstance walkAvatar;
        std::vector<const PropInstance*> renderQueue;
        renderQueue.reserve(m_props.size() + 1);
        for (const auto& prop : m_props) {
            if (prop.visible) renderQueue.push_back(&prop);
        }
        if (m_walkModeActive && m_walkThirdPerson && m_models.find("character") != m_models.end()) {
            walkAvatar.id = 0;
            walkAvatar.assetId = "character";
            walkAvatar.visible = true;
            walkAvatar.pos[0] = m_walkPos[0];
            walkAvatar.pos[1] = m_walkPos[1];
            walkAvatar.pos[2] = m_walkPos[2];
            walkAvatar.rot[1] = m_camYawDeg + 180.0f;
            walkAvatar.scale[0] = walkAvatar.scale[1] = walkAvatar.scale[2] = 1.15f;
            walkAvatar.activeAnimIndex = (m_walkMoveActivity > 0.05f) ? 1 : 0;
            walkAvatar.animTime = m_walkAnimTime;
            renderQueue.push_back(&walkAvatar);
        }

        for (const PropInstance* propPtr : renderQueue) {
            const auto& prop = *propPtr;
            auto mIt = m_models.find(prop.assetId);
            if (mIt == m_models.end()) continue;
            const auto& reg = mIt->second;

            float dx = prop.pos[0] - eye[0];
            float dy = prop.pos[1] - eye[1];
            float dz = prop.pos[2] - eye[2];
            if (prop.id != 0 && std::sqrt(dx * dx + dy * dy + dz * dz) > propDrawDist) continue;

            auto propMat = ComposeEulerTRS(prop.pos, prop.rot, prop.scale);
            glUniform1i(uPropSelLoc, IsPropSelectedLocked(prop.id) ? 1 : 0);
            glUniform1i(uPropLockedLoc, prop.locked ? 1 : 0);

            bool hasAnims = !reg.model.animations.empty();
            if (!reg.model.nodes.empty()) {
                int32_t animIdx = hasAnims ? std::clamp(prop.activeAnimIndex, 0,
                    static_cast<int32_t>(reg.model.animations.size()) - 1) : -1;
                reg.model.EvaluateNodeTransforms(animIdx, prop.animTime, nodeWorldMats);
            } else {
                nodeWorldMats.clear();
            }

            for (size_t mi = 0; mi < reg.model.meshes.size() && mi < reg.gpuMeshes.size(); ++mi) {
                const auto& srcMesh = reg.model.meshes[mi];
                const auto& gpuMesh = reg.gpuMeshes[mi];
                if (!gpuMesh.hasGpuBuffers) continue;

                std::array<float, 16> finalModel = propMat;
                bool useCpuSkin = false;

                if (srcMesh.skinIndex >= 0 && !srcMesh.joints.empty() && !srcMesh.weights.empty() && !nodeWorldMats.empty()) {
                    reg.model.ComputeSkinMatrices(srcMesh.skinIndex, nodeWorldMats, skinMats);
                    if (!skinMats.empty() && srcMesh.vertices.size() <= 60000) useCpuSkin = true;
                } else if (srcMesh.nodeIndex >= 0 && static_cast<size_t>(srcMesh.nodeIndex) < nodeWorldMats.size()) {
                    finalModel = MulMat4(propMat, nodeWorldMats[static_cast<size_t>(srcMesh.nodeIndex)]);
                }

                std::array<float, 16> mvp = MulMat4(viewProj, finalModel);
                glUniformMatrix4fv(uPropMvpLoc, 1, GL_FALSE, mvp.data());
                glUniformMatrix4fv(uPropModelLoc, 1, GL_FALSE, finalModel.data());
                float baseCol[4] = {
                    srcMesh.material.baseColor[0] * prop.tintColor[0],
                    srcMesh.material.baseColor[1] * prop.tintColor[1],
                    srcMesh.material.baseColor[2] * prop.tintColor[2],
                    srcMesh.material.baseColor[3] * prop.tintColor[3]
                };
                glUniform4fv(uPropBaseColLoc, 1, baseCol);

                int32_t texIdx = srcMesh.material.baseColorTextureIndex;
                if (texIdx >= 0 && static_cast<size_t>(texIdx) < reg.decodedTextures.size() &&
                    reg.decodedTextures[static_cast<size_t>(texIdx)].glTexId != 0) {
                    glActiveTexture(GL_TEXTURE0);
                    glBindTexture(GL_TEXTURE_2D, reg.decodedTextures[static_cast<size_t>(texIdx)].glTexId);
                    glUniform1i(uPropTexLoc, 0);
                    glUniform1i(uPropHasTexLoc, 1);
                } else {
                    glUniform1i(uPropHasTexLoc, 0);
                }

                if (useCpuSkin) {
                    size_t vc = srcMesh.vertices.size();
                    skinnedVerts.resize(vc * 12);
                    static const std::array<float, 16> kIdMat = IdentityMat4();
                    for (size_t v = 0; v < vc; ++v) {
                        const auto& j = srcMesh.joints[v];
                        const auto& w = srcMesh.weights[v];
                        float px = srcMesh.vertices[v].position[0];
                        float py = srcMesh.vertices[v].position[1];
                        float pz = srcMesh.vertices[v].position[2];
                        float nx = srcMesh.vertices[v].normal[0];
                        float ny = srcMesh.vertices[v].normal[1];
                        float nz = srcMesh.vertices[v].normal[2];
                        float sp[3] = {0, 0, 0}, sn[3] = {0, 0, 0};
                        float wSum = w[0] + w[1] + w[2] + w[3];
                        if (wSum < 1e-4f) {
                            sp[0] = px; sp[1] = py; sp[2] = pz;
                            sn[0] = nx; sn[1] = ny; sn[2] = nz;
                        } else {
                            for (int k = 0; k < 4; ++k) {
                                float wk = w[k] / wSum;
                                if (wk <= 1e-4f) continue;
                                uint16_t ji = j[k];
                                const auto& jm = (ji < skinMats.size()) ? skinMats[ji] : kIdMat;
                                sp[0] += wk * (jm[0]*px + jm[4]*py + jm[8]*pz + jm[12]);
                                sp[1] += wk * (jm[1]*px + jm[5]*py + jm[9]*pz + jm[13]);
                                sp[2] += wk * (jm[2]*px + jm[6]*py + jm[10]*pz + jm[14]);
                                sn[0] += wk * (jm[0]*nx + jm[4]*ny + jm[8]*nz);
                                sn[1] += wk * (jm[1]*nx + jm[5]*ny + jm[9]*nz);
                                sn[2] += wk * (jm[2]*nx + jm[6]*ny + jm[10]*nz);
                            }
                        }
                        size_t o = v * 12;
                        skinnedVerts[o + 0] = sp[0]; skinnedVerts[o + 1] = sp[1]; skinnedVerts[o + 2] = sp[2];
                        skinnedVerts[o + 3] = sn[0]; skinnedVerts[o + 4] = sn[1]; skinnedVerts[o + 5] = sn[2];
                        skinnedVerts[o + 6] = srcMesh.vertices[v].uv[0];
                        skinnedVerts[o + 7] = srcMesh.vertices[v].uv[1];
                        if (v < srcMesh.colors.size()) {
                            skinnedVerts[o + 8]  = srcMesh.colors[v][0];
                            skinnedVerts[o + 9]  = srcMesh.colors[v][1];
                            skinnedVerts[o + 10] = srcMesh.colors[v][2];
                            skinnedVerts[o + 11] = srcMesh.colors[v][3];
                        } else {
                            skinnedVerts[o + 8] = skinnedVerts[o + 9] = skinnedVerts[o + 10] = skinnedVerts[o + 11] = 1.0f;
                        }
                    }
                    glBindBuffer(GL_ARRAY_BUFFER, m_dynamicSkinVbo);
                    glBufferData(GL_ARRAY_BUFFER, skinnedVerts.size() * sizeof(float), skinnedVerts.data(), GL_DYNAMIC_DRAW);
                } else {
                    glBindBuffer(GL_ARRAY_BUFFER, gpuMesh.vbo);
                }

                constexpr GLsizei stride = 12 * sizeof(float);
                glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(0));
                glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(12));
                glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(24));
                glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(32));

                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpuMesh.ibo);
                glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(gpuMesh.indexCount), GL_UNSIGNED_INT, nullptr);
                drawCalls++;
                triCount += gpuMesh.indexCount / 3;
            }
        }
        glDisableVertexAttribArray(0);
        glDisableVertexAttribArray(1);
        glDisableVertexAttribArray(2);
        glDisableVertexAttribArray(3);
    } else {
        glUseProgram(m_wireProgram);
        GLint uMvpLoc = glGetUniformLocation(m_wireProgram, "uMVP");
        glUniform4f(glGetUniformLocation(m_wireProgram, "uColor"), 0.98f, 0.85f, 0.30f, 1.0f);
        glEnableVertexAttribArray(0);
        for (const auto& prop : m_props) {
            if (!prop.visible) continue;
            auto mIt = m_models.find(prop.assetId);
            if (mIt == m_models.end()) continue;
            auto propMat = ComposeEulerTRS(prop.pos, prop.rot, prop.scale);
            for (size_t mi = 0; mi < mIt->second.gpuMeshes.size(); ++mi) {
                const auto& gpuMesh = mIt->second.gpuMeshes[mi];
                if (!gpuMesh.hasGpuBuffers || !gpuMesh.wireIbo) continue;
                auto mvp = MulMat4(viewProj, propMat);
                glUniformMatrix4fv(uMvpLoc, 1, GL_FALSE, mvp.data());
                glBindBuffer(GL_ARRAY_BUFFER, gpuMesh.vbo);
                glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 12 * sizeof(float), reinterpret_cast<void*>(0));
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpuMesh.wireIbo);
                glDrawElements(GL_LINES, static_cast<GLsizei>(gpuMesh.wireIndexCount), GL_UNSIGNED_INT, nullptr);
                drawCalls++;
                triCount += gpuMesh.indexCount / 3;
            }
        }
        glDisableVertexAttribArray(0);
    }

    // Selection Wireframe Bounding Boxes (All Selected Objects)
    if (!m_selectedIds.empty()) {
        glUseProgram(m_wireProgram);
        GLint uMvpLoc = glGetUniformLocation(m_wireProgram, "uMVP");
        GLint uColorLoc = glGetUniformLocation(m_wireProgram, "uColor");
        glBindBuffer(GL_ARRAY_BUFFER, m_wireBoxVbo);
        glEnableVertexAttribArray(0);
        for (const auto& prop : m_props) {
            if (!IsPropSelectedLocked(prop.id) || !prop.visible) continue;
            auto mIt = m_models.find(prop.assetId);
            if (mIt == m_models.end()) continue;

            const float* mn = mIt->second.model.minBounds;
            const float* mx = mIt->second.model.maxBounds;
            float boxVerts[24 * 3] = {
                mn[0],mn[1],mn[2], mx[0],mn[1],mn[2], mx[0],mn[1],mn[2], mx[0],mn[1],mx[2],
                mx[0],mn[1],mx[2], mn[0],mn[1],mx[2], mn[0],mn[1],mx[2], mn[0],mn[1],mn[2],
                mn[0],mx[1],mn[2], mx[0],mx[1],mn[2], mx[0],mx[1],mn[2], mx[0],mx[1],mx[2],
                mx[0],mx[1],mx[2], mn[0],mx[1],mx[2], mn[0],mx[1],mx[2], mn[0],mx[1],mn[2],
                mn[0],mn[1],mn[2], mn[0],mx[1],mn[2], mx[0],mn[1],mn[2], mx[0],mx[1],mn[2],
                mx[0],mn[1],mx[2], mx[0],mx[1],mx[2], mn[0],mn[1],mx[2], mn[0],mx[1],mx[2]
            };

            auto propMat = ComposeEulerTRS(prop.pos, prop.rot, prop.scale);
            auto mvp = MulMat4(viewProj, propMat);
            glUniformMatrix4fv(uMvpLoc, 1, GL_FALSE, mvp.data());
            if (prop.locked) {
                glUniform4f(uColorLoc, 1.0f, 0.58f, 0.12f, 1.0f);
            } else if (prop.id == m_selectedPropId) {
                glUniform4f(uColorLoc, 0.13f, 0.88f, 0.96f, 1.0f);
            } else {
                glUniform4f(uColorLoc, 0.35f, 0.72f, 0.98f, 0.92f);
            }

            glBufferData(GL_ARRAY_BUFFER, sizeof(boxVerts), boxVerts, GL_DYNAMIC_DRAW);
            glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
            glLineWidth(prop.id == m_selectedPropId ? 3.5f : 2.5f);
            glDrawArrays(GL_LINES, 0, 24);
            drawCalls++;
        }
        glDisableVertexAttribArray(0);
    }

    // Road Splines Ribbon & Ocean Water Plane Pass
    m_waterTimeSec += dt;
    DrawRoadsAndMarkersLocked(viewProj, sunDir, fogCol, eye, drawCalls, triCount);
    DrawWaterPlaneLocked(viewProj, sunDir, fogCol, eye, drawCalls, triCount);

    // 3D Interactive Transform Gizmo (Red X, Green Y, Blue Z) for Unlocked Selection
    DrawTransformGizmoLocked(eye, viewProj, drawCalls);

    // 3D Terrain-Conforming Brush Preview Ring (Sculpt, Paint, Stamp, Scatter)
    DrawBrushPreviewRingLocked(viewProj, drawCalls);

    // 3D Ruler Measurement Line & Endpoint Beacons
    DrawRuler3dLocked(viewProj, drawCalls);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);

    float curFps = 1.0f / dt;
    m_stats.fps = m_stats.fps * 0.85f + curFps * 0.15f;
    m_stats.frameMs = dt * 1000.0f;
    m_stats.drawCalls = drawCalls;
    m_stats.triangleCount = triCount;
    m_stats.loadedChunks = static_cast<uint32_t>(m_terrain.GetLoadedChunkCount());
    m_stats.propCount = static_cast<uint32_t>(m_props.size());
}

// ---------------------------------------------------------------------------
// Mode, Brush, Perf, Visual & Camera Controls
// ---------------------------------------------------------------------------
void MapEditorRuntime::SetToolMode(EditorToolMode mode) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_toolMode = mode;
    if (mode == EditorToolMode::SCULPT || mode == EditorToolMode::PAINT ||
        mode == EditorToolMode::STAMP || mode == EditorToolMode::SCATTER) {
        m_brushPreviewVisible = true;
        if (m_brushPreviewPos[0] <= 0.1f && m_brushPreviewPos[2] <= 0.1f) {
            m_brushPreviewPos[0] = m_camTarget[0];
            m_brushPreviewPos[2] = m_camTarget[2];
            m_brushPreviewPos[1] = m_terrain.GetHeightAt(m_camTarget[0], m_camTarget[2]);
        }
    } else {
        m_brushPreviewVisible = false;
    }
}

EditorToolMode MapEditorRuntime::GetToolMode() const {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    return m_toolMode;
}

void MapEditorRuntime::SetBrushSettings(int32_t sculptTool, float radiusMeters, float strength,
                                        int32_t falloff, int32_t paintLayer, int32_t brushShape) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_brush.tool = static_cast<terrain::SculptTool>(std::clamp(sculptTool, 0, 8));
    m_brush.radiusMeters = std::clamp(radiusMeters, 1.0f, 300.0f);
    m_brush.strength = std::clamp(strength, 0.05f, 1.0f);
    m_brush.falloff = static_cast<terrain::FalloffType>(std::clamp(falloff, 0, 2));
    m_brush.shape = static_cast<terrain::BrushShape>(std::clamp(brushShape, 0, 1));
    m_brush.targetLayer = std::clamp(paintLayer, 0, 3);
    m_brush.autoSampleTarget = true;
}

void MapEditorRuntime::SetStampSettings(int32_t stampShape, float radiusMeters,
                                        float heightMeters, float rotationDeg) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_stampShape = std::clamp(stampShape, 0, 3);
    m_stampRadiusMeters = std::clamp(radiusMeters, 8.0f, 350.0f);
    m_stampHeightMeters = std::clamp(heightMeters, 2.0f, 200.0f);
    m_stampRotationDeg = rotationDeg;
}

void MapEditorRuntime::SetPerfSettings(const MapPerfSettings& settings) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    bool ramChanged = (m_perf.lowRamSafeMode != settings.lowRamSafeMode);
    m_perf = settings;
    if (ramChanged && m_glReady) {
        CreateProceduralTerrainTexturesLocked();
        for (int i = 0; i < 4; ++i) {
            if (m_customLayers[i].enabled) m_customLayers[i].needsUpload = true;
        }
        UploadCustomLayerTexturesLocked();
        UploadSplatTextureLocked();
    }
}

MapPerfSettings MapEditorRuntime::GetPerfSettings() const {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    return m_perf;
}

void MapEditorRuntime::SetVisualSettings(const MapVisualSettings& settings) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    bool wireChanged = (m_visual.wireframe != settings.wireframe);
    m_visual = settings;
    if (wireChanged && m_visual.wireframe) {
        int32_t cpa = m_terrain.GetChunksPerAxis();
        for (int32_t cz = 0; cz < cpa; ++cz) {
            for (int32_t cx = 0; cx < cpa; ++cx) {
                m_gpuChunks[{cx, cz}].dirty = true;
            }
        }
    }
}

MapVisualSettings MapEditorRuntime::GetVisualSettings() const {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    return m_visual;
}

MapStatsSnapshot MapEditorRuntime::GetStats() const {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    return m_stats;
}

bool MapEditorRuntime::ImportHeightmapGrid(const float* normalized01, int32_t width, int32_t height,
                                           float worldSizeMeters, float minHeight, float maxHeight,
                                           bool applyGaussianSmooth) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    terrain::MapTerrainConfig cfg;
    cfg.worldSizeMeters = std::max(64.0f, worldSizeMeters);
    cfg.chunksPerAxis = 16;
    cfg.chunkResolution = 65;
    cfg.splatResolution = 64;
    cfg.minHeight = minHeight;
    cfg.maxHeight = std::max(maxHeight, minHeight + 1.0f);
    m_terrain.ConfigureMap(cfg);

    if (!m_terrain.ImportHeightmapGrid(normalized01, width, height, cfg.minHeight, cfg.maxHeight, true)) {
        return false;
    }

    if (applyGaussianSmooth) {
        m_terrain.SmoothEntireTerrainGaussian(1);
    }

    m_undoTimeline.clear();
    m_redoTimeline.clear();
    for (auto& p : m_props) {
        float minY = 0.0f;
        auto it = m_models.find(p.assetId);
        if (it != m_models.end() && it->second.model.minBounds[1] < 0.0f) {
            minY = it->second.model.minBounds[1] * p.scale[1];
        }
        p.pos[1] = m_terrain.GetHeightAt(p.pos[0], p.pos[2]) - minY;
    }
    FocusCameraOnCenter();
    return true;
}

bool MapEditorRuntime::SmoothTerrainGaussian(int32_t passes) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_terrain.BeginStroke();
    m_terrain.SmoothEntireTerrainGaussian(passes);
    if (m_terrain.EndStroke() != nullptr) {
        PushTerrainUndoRecordLocked();
        return true;
    }
    return false;
}

bool MapEditorRuntime::ApplyStampAt(float worldX, float worldZ, bool atCameraTarget) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    float sx = atCameraTarget ? m_camTarget[0] : worldX;
    float sz = atCameraTarget ? m_camTarget[2] : worldZ;
    m_brushPreviewPos[0] = sx;
    m_brushPreviewPos[2] = sz;
    m_brushPreviewPos[1] = m_terrain.GetHeightAt(sx, sz);

    m_terrain.BeginStroke();
    m_terrain.ApplyTerrainStamp(
        sx, sz,
        static_cast<terrain::StampShape>(m_stampShape),
        m_stampRadiusMeters,
        m_stampHeightMeters,
        m_stampRotationDeg
    );
    if (m_terrain.EndStroke() != nullptr) {
        PushTerrainUndoRecordLocked();
        return true;
    }
    return false;
}

bool MapEditorRuntime::SetLayerCustomTextureRgba(int32_t layerIdx, int32_t width, int32_t height,
                                                 const uint8_t* rgba, size_t byteLen) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (layerIdx < 0 || layerIdx >= 4 || width <= 0 || height <= 0 || !rgba) return false;
    size_t expected = static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
    if (byteLen < expected) return false;
    auto& cl = m_customLayers[layerIdx];
    cl.width = width;
    cl.height = height;
    cl.rgba.assign(rgba, rgba + expected);
    cl.enabled = true;
    cl.needsUpload = true;
    return true;
}

void MapEditorRuntime::ResetLayerCustomTexture(int32_t layerIdx) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (layerIdx < 0 || layerIdx >= 4) return;
    m_customLayers[layerIdx] = CustomLayerTexture{};
    if (m_glReady) {
        CreateProceduralTerrainTexturesLocked();
        for (int i = 0; i < 4; ++i) {
            if (m_customLayers[i].enabled) m_customLayers[i].needsUpload = true;
        }
        UploadCustomLayerTexturesLocked();
    }
}

bool MapEditorRuntime::HasCustomLayerTexture(int32_t layerIdx) const {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (layerIdx < 0 || layerIdx >= 4) return false;
    return m_customLayers[layerIdx].enabled;
}

void MapEditorRuntime::ResetSampleMap(float worldSizeMeters) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_terrain.GenerateSampleTerrain(worldSizeMeters);
    m_undoTimeline.clear();
    m_redoTimeline.clear();
    for (auto& p : m_props) {
        p.pos[1] = m_terrain.GetHeightAt(p.pos[0], p.pos[2]);
    }
    FocusCameraOnCenter();
}

float MapEditorRuntime::GetTerrainHeightAt(float worldX, float worldZ) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    return m_terrain.GetHeightAt(worldX, worldZ);
}

float MapEditorRuntime::GetWorldSizeMeters() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    return m_terrain.GetWorldSizeMeters();
}

void MapEditorRuntime::OrbitCamera(float deltaYawDeg, float deltaPitchDeg) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_camYawDeg += deltaYawDeg;
    if (m_walkModeActive && !m_walkThirdPerson) {
        m_camPitchDeg = std::clamp(m_camPitchDeg - deltaPitchDeg, -65.0f, 65.0f);
    } else if (m_walkModeActive) {
        m_camPitchDeg = std::clamp(m_camPitchDeg + deltaPitchDeg, -5.0f, 65.0f);
    } else {
        m_camPitchDeg = std::clamp(m_camPitchDeg + deltaPitchDeg, 3.0f, 88.0f);
    }
}

void MapEditorRuntime::PanCamera(float deltaNormX, float deltaNormY) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    float yawRad = m_camYawDeg * kDegToRad;
    float rightX = std::cos(yawRad);
    float rightZ = -std::sin(yawRad);
    float fwdX = -std::sin(yawRad);
    float fwdZ = -std::cos(yawRad);

    float panScale = std::max(8.0f, m_camDist * 1.15f);
    m_camTarget[0] -= (rightX * deltaNormX - fwdX * deltaNormY) * panScale;
    m_camTarget[2] -= (rightZ * deltaNormX - fwdZ * deltaNormY) * panScale;

    float ws = m_terrain.GetWorldSizeMeters();
    m_camTarget[0] = std::clamp(m_camTarget[0], -200.0f, ws + 200.0f);
    m_camTarget[2] = std::clamp(m_camTarget[2], -200.0f, ws + 200.0f);
    m_camTarget[1] = m_terrain.GetHeightAt(
        std::clamp(m_camTarget[0], 0.0f, ws),
        std::clamp(m_camTarget[2], 0.0f, ws));
}

void MapEditorRuntime::ZoomCamera(float scaleFactor) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (scaleFactor > 0.01f) {
        // Full-map exponential zoom: 0.8m right at ground/prop level up to 4800m full-island overview
        m_camDist = std::clamp(m_camDist / scaleFactor, 0.8f, 4800.0f);
    }
}

void MapEditorRuntime::FocusCameraOnCenter() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    float ws = m_terrain.GetWorldSizeMeters();
    m_camTarget[0] = ws * 0.5f;
    m_camTarget[2] = ws * 0.5f;
    m_camTarget[1] = m_terrain.GetHeightAt(m_camTarget[0], m_camTarget[2]);
    m_camYawDeg = 42.0f;
    m_camPitchDeg = 35.0f;
    m_camDist = 140.0f;
}

void MapEditorRuntime::FocusCameraOnIslandOverview() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    float ws = m_terrain.GetWorldSizeMeters();
    m_camTarget[0] = ws * 0.5f;
    m_camTarget[2] = ws * 0.5f;
    m_camTarget[1] = m_terrain.GetHeightAt(m_camTarget[0], m_camTarget[2]);
    m_camYawDeg = 42.0f;
    m_camPitchDeg = 48.0f;
    m_camDist = ws * 1.15f;
}

void MapEditorRuntime::FocusCameraOnSelected() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (m_selectedPropId != 0) {
        for (const auto& p : m_props) {
            if (p.id == m_selectedPropId) {
                m_camTarget[0] = p.pos[0];
                m_camTarget[1] = p.pos[1] + 2.0f;
                m_camTarget[2] = p.pos[2];
                float rad = 6.0f;
                auto it = m_models.find(p.assetId);
                if (it != m_models.end()) {
                    float maxS = std::max({p.scale[0], p.scale[1], p.scale[2]});
                    rad = std::max(2.0f, it->second.model.boundingRadius * maxS);
                }
                m_camDist = std::clamp(rad * 4.5f, 4.0f, 300.0f);
                return;
            }
        }
    }
    FocusCameraOnIslandOverview();
}

void MapEditorRuntime::DoubleTapFocus(float normX, float normY) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    float ro[3], rd[3];
    if (!ScreenToWorldRayLocked(normX, normY, ro, rd)) {
        FocusCameraOnIslandOverview();
        return;
    }

    // Check unlocked visible props first
    uint32_t hitId = 0;
    float bestT = 1e9f;
    for (const auto& prop : m_props) {
        if (!prop.visible || prop.locked) continue;
        float rad = 2.5f;
        float centerYOffset = 1.0f;
        auto it = m_models.find(prop.assetId);
        if (it != m_models.end()) {
            float maxS = std::max({prop.scale[0], prop.scale[1], prop.scale[2]});
            rad = std::max(1.5f, it->second.model.boundingRadius * maxS * 1.25f);
            centerYOffset = 0.5f * (it->second.model.minBounds[1] + it->second.model.maxBounds[1]) * prop.scale[1];
        }
        float center[3] = {prop.pos[0], prop.pos[1] + centerYOffset, prop.pos[2]};
        float t = 0.0f;
        if (RayIntersectsSphere(ro, rd, center, rad, t) && t < bestT) {
            bestT = t;
            hitId = prop.id;
        }
    }

    if (hitId != 0) {
        if (!m_multiSelectMode && m_selectedPropId != hitId) {
            SetSingleSelectedIdLocked(hitId);
        }
        for (const auto& prop : m_props) {
            if (prop.id == hitId) {
                m_camTarget[0] = prop.pos[0];
                m_camTarget[1] = prop.pos[1] + 1.5f;
                m_camTarget[2] = prop.pos[2];
                m_camDist = std::min(m_camDist, 45.0f);
                return;
            }
        }
    }

    // Else focus on hit terrain point or pull out to full island if sky double-tapped
    float hx, hy, hz;
    if (m_terrain.RaycastHeightfield(ro[0], ro[1], ro[2], rd[0], rd[1], rd[2], 6000.0f, hx, hy, hz)) {
        m_camTarget[0] = hx;
        m_camTarget[1] = hy;
        m_camTarget[2] = hz;
        m_camDist = std::clamp(m_camDist * 0.55f, 8.0f, 900.0f);
    } else {
        FocusCameraOnIslandOverview();
    }
}

void MapEditorRuntime::GetCameraState(float outParams[6]) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    outParams[0] = m_camTarget[0];
    outParams[1] = m_camTarget[1];
    outParams[2] = m_camTarget[2];
    outParams[3] = m_camYawDeg;
    outParams[4] = m_camPitchDeg;
    outParams[5] = m_camDist;
}

void MapEditorRuntime::SetCameraState(const float params[6]) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_camTarget[0] = params[0];
    m_camTarget[1] = params[1];
    m_camTarget[2] = params[2];
    m_camYawDeg = params[3];
    m_camPitchDeg = std::clamp(params[4], 3.0f, 88.0f);
    m_camDist = std::clamp(params[5], 0.8f, 4800.0f);
}

// ---------------------------------------------------------------------------
// Touch Dispatch (Respects Object Lock & Visible Flags)
// ---------------------------------------------------------------------------
void MapEditorRuntime::OnTouchDown(float normX, float normY) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_isSculptDragging = false;
    m_isScatterDragging = false;
    m_isPropTransformDragging = false;
    m_activeGizmoAxis = 0;

    if ((m_toolMode == EditorToolMode::SCULPT || m_toolMode == EditorToolMode::PAINT) && m_perf.cameraLockDuringPaint) {
        float ro[3], rd[3], hx, hy, hz;
        if (ScreenToWorldRayLocked(normX, normY, ro, rd) &&
            m_terrain.RaycastHeightfield(ro[0], ro[1], ro[2], rd[0], rd[1], rd[2], 6000.0f, hx, hy, hz)) {
            m_brushPreviewVisible = true;
            m_brushPreviewPos[0] = hx; m_brushPreviewPos[1] = hy; m_brushPreviewPos[2] = hz;
            m_terrain.BeginStroke();
            m_terrain.ApplyBrush(hx, hz, m_brush, 0.016f);
            m_isSculptDragging = true;
        }
    } else if (m_toolMode == EditorToolMode::SCATTER && m_perf.cameraLockDuringPaint) {
        float ro[3], rd[3], hx, hy, hz;
        if (ScreenToWorldRayLocked(normX, normY, ro, rd) &&
            m_terrain.RaycastHeightfield(ro[0], ro[1], ro[2], rd[0], rd[1], rd[2], 6000.0f, hx, hy, hz)) {
            m_brushPreviewVisible = true;
            m_brushPreviewPos[0] = hx; m_brushPreviewPos[1] = hy; m_brushPreviewPos[2] = hz;
            m_dragStartProps = m_props;
            m_dragStartSelectedId = m_selectedPropId;
            m_dragStartSelectedIds = m_selectedIds;
            m_isScatterDragging = true;
            m_lastScatterPos[0] = hx;
            m_lastScatterPos[1] = hz;
            ApplyScatterAt(hx, hz, false);
        }
    } else if (m_toolMode == EditorToolMode::PROPS_MOVE ||
               m_toolMode == EditorToolMode::PROPS_ROTATE ||
               m_toolMode == EditorToolMode::PROPS_SCALE) {
        if (ComputeSelectedGizmoPivotLocked(m_gizmoPivot, true)) {
            m_dragStartProps = m_props;
            m_dragStartSelectedId = m_selectedPropId;
            m_dragStartSelectedIds = m_selectedIds;
            m_gizmoDragDeltaX = 0.0f;
            m_gizmoDragDeltaY = 0.0f;
            m_isPropTransformDragging = true;

            float ro[3], rd[3];
            if (ScreenToWorldRayLocked(normX, normY, ro, rd)) {
                float eye[3];
                std::array<float, 16> v, p, vp;
                ComputeCameraVectorsLocked(eye, v, p, vp);
                m_activeGizmoAxis = PickGizmoAxis(m_toolMode, ro, rd, m_gizmoPivot, eye);
                if (m_activeGizmoAxis != 0 && m_toolMode == EditorToolMode::PROPS_MOVE) {
                    float dir[3] = {
                        m_activeGizmoAxis == 1 ? 1.0f : 0.0f,
                        m_activeGizmoAxis == 2 ? 1.0f : 0.0f,
                        m_activeGizmoAxis == 3 ? 1.0f : 0.0f
                    };
                    if (!RayClosestParamOnAxis(ro, rd, m_gizmoPivot, dir, m_gizmoStartAxisT)) {
                        m_gizmoStartAxisT = 0.0f;
                    }
                }
            }
        }
    }
}

void MapEditorRuntime::OnTouchMove(float normX, float normY, float deltaNormX, float deltaNormY, float deltaTime) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);

    if ((m_toolMode == EditorToolMode::SCULPT || m_toolMode == EditorToolMode::PAINT) && m_perf.cameraLockDuringPaint) {
        float ro[3], rd[3], hx, hy, hz;
        if (ScreenToWorldRayLocked(normX, normY, ro, rd) &&
            m_terrain.RaycastHeightfield(ro[0], ro[1], ro[2], rd[0], rd[1], rd[2], 6000.0f, hx, hy, hz)) {
            m_brushPreviewVisible = true;
            m_brushPreviewPos[0] = hx; m_brushPreviewPos[1] = hy; m_brushPreviewPos[2] = hz;
            if (!m_isSculptDragging) {
                m_terrain.BeginStroke();
                m_isSculptDragging = true;
            }
            m_terrain.ApplyBrush(hx, hz, m_brush, std::clamp(deltaTime, 0.008f, 0.05f));
        }
        return;
    }

    if (m_toolMode == EditorToolMode::SCATTER && m_perf.cameraLockDuringPaint) {
        float ro[3], rd[3], hx, hy, hz;
        if (ScreenToWorldRayLocked(normX, normY, ro, rd) &&
            m_terrain.RaycastHeightfield(ro[0], ro[1], ro[2], rd[0], rd[1], rd[2], 6000.0f, hx, hy, hz)) {
            m_brushPreviewVisible = true;
            m_brushPreviewPos[0] = hx; m_brushPreviewPos[1] = hy; m_brushPreviewPos[2] = hz;
            if (!m_isScatterDragging) {
                m_dragStartProps = m_props;
                m_dragStartSelectedId = m_selectedPropId;
                m_dragStartSelectedIds = m_selectedIds;
                m_isScatterDragging = true;
                m_lastScatterPos[0] = -1e6f;
                m_lastScatterPos[1] = -1e6f;
            }
            float stepDist = std::max(2.0f, m_brush.radiusMeters * 0.28f);
            float dx = hx - m_lastScatterPos[0];
            float dz = hz - m_lastScatterPos[1];
            if ((dx * dx + dz * dz) >= (stepDist * stepDist)) {
                m_lastScatterPos[0] = hx;
                m_lastScatterPos[1] = hz;
                ApplyScatterAt(hx, hz, false);
            }
        }
        return;
    }

    if (m_isPropTransformDragging && !m_selectedIds.empty()) {
        if (m_toolMode == EditorToolMode::PROPS_MOVE) {
            if (m_activeGizmoAxis != 0) {
                float ro[3], rd[3];
                if (ScreenToWorldRayLocked(normX, normY, ro, rd)) {
                    float dir[3] = {
                        m_activeGizmoAxis == 1 ? 1.0f : 0.0f,
                        m_activeGizmoAxis == 2 ? 1.0f : 0.0f,
                        m_activeGizmoAxis == 3 ? 1.0f : 0.0f
                    };
                    float curT = m_gizmoStartAxisT;
                    if (RayClosestParamOnAxis(ro, rd, m_gizmoPivot, dir, curT)) {
                        float delta = curT - m_gizmoStartAxisT;
                        if (m_visual.gridSnapEnabled && m_visual.gridSnapMeters > 0.05f) {
                            delta = std::round(delta / m_visual.gridSnapMeters) * m_visual.gridSnapMeters;
                        }
                        for (size_t i = 0; i < m_props.size() && i < m_dragStartProps.size(); ++i) {
                            auto& prop = m_props[i];
                            const auto& orig = m_dragStartProps[i];
                            if (!IsPropSelectedLocked(prop.id) || prop.locked || !prop.visible) continue;
                            prop.pos[0] = orig.pos[0] + dir[0] * delta;
                            prop.pos[1] = orig.pos[1] + dir[1] * delta;
                            prop.pos[2] = orig.pos[2] + dir[2] * delta;
                        }
                    }
                }
            } else {
                float ro[3], rd[3], hx, hy, hz;
                if (ScreenToWorldRayLocked(normX, normY, ro, rd) &&
                    m_terrain.RaycastHeightfield(ro[0], ro[1], ro[2], rd[0], rd[1], rd[2], 6000.0f, hx, hy, hz)) {
                    float dx = SnapValueIfEnabled(hx) - m_gizmoPivot[0];
                    float dz = SnapValueIfEnabled(hz) - m_gizmoPivot[2];
                    for (size_t i = 0; i < m_props.size() && i < m_dragStartProps.size(); ++i) {
                        auto& prop = m_props[i];
                        const auto& orig = m_dragStartProps[i];
                        if (!IsPropSelectedLocked(prop.id) || prop.locked || !prop.visible) continue;
                        prop.pos[0] = orig.pos[0] + dx;
                        prop.pos[2] = orig.pos[2] + dz;
                        float minY = 0.0f;
                        auto it = m_models.find(prop.assetId);
                        if (it != m_models.end() && it->second.model.minBounds[1] < 0.0f) {
                            minY = it->second.model.minBounds[1] * prop.scale[1];
                        }
                        prop.pos[1] = m_terrain.GetHeightAt(prop.pos[0], prop.pos[2]) - minY;
                        if (m_autoAlignToSlope) AlignPropToTerrainNormalLocked(prop);
                    }
                }
            }
        } else if (m_toolMode == EditorToolMode::PROPS_ROTATE) {
            m_gizmoDragDeltaX += deltaNormX;
            m_gizmoDragDeltaY += deltaNormY;
            float angleDeg = m_gizmoDragDeltaX * 360.0f - m_gizmoDragDeltaY * 180.0f;
            float angleRad = angleDeg * kDegToRad;
            float cA = std::cos(angleRad), sA = std::sin(angleRad);
            int axis = (m_activeGizmoAxis == 0) ? 2 : m_activeGizmoAxis;
            for (size_t i = 0; i < m_props.size() && i < m_dragStartProps.size(); ++i) {
                auto& prop = m_props[i];
                const auto& orig = m_dragStartProps[i];
                if (!IsPropSelectedLocked(prop.id) || prop.locked || !prop.visible) continue;
                if (axis == 1) {
                    prop.rot[0] = std::fmod(orig.rot[0] + angleDeg + 360.0f, 360.0f);
                } else if (axis == 3) {
                    prop.rot[2] = std::fmod(orig.rot[2] + angleDeg + 360.0f, 360.0f);
                } else {
                    float rx = orig.pos[0] - m_gizmoPivot[0];
                    float rz = orig.pos[2] - m_gizmoPivot[2];
                    prop.pos[0] = m_gizmoPivot[0] + (rx * cA - rz * sA);
                    prop.pos[2] = m_gizmoPivot[2] + (rx * sA + rz * cA);
                    prop.rot[1] = std::fmod(orig.rot[1] + angleDeg + 360.0f, 360.0f);
                }
            }
        } else if (m_toolMode == EditorToolMode::PROPS_SCALE) {
            m_gizmoDragDeltaX += deltaNormX;
            m_gizmoDragDeltaY += deltaNormY;
            float factor = std::clamp(1.0f - m_gizmoDragDeltaY * 2.5f + m_gizmoDragDeltaX * 1.5f, 0.1f, 20.0f);
            for (size_t i = 0; i < m_props.size() && i < m_dragStartProps.size(); ++i) {
                auto& prop = m_props[i];
                const auto& orig = m_dragStartProps[i];
                if (!IsPropSelectedLocked(prop.id) || prop.locked || !prop.visible) continue;
                if (m_activeGizmoAxis >= 1 && m_activeGizmoAxis <= 3) {
                    int a = m_activeGizmoAxis - 1;
                    prop.scale[a] = std::clamp(orig.scale[a] * factor, 0.1f, 25.0f);
                } else {
                    for (int k = 0; k < 3; ++k) {
                        prop.scale[k] = std::clamp(orig.scale[k] * factor, 0.1f, 25.0f);
                    }
                    if (m_selectedIds.size() > 1) {
                        prop.pos[0] = m_gizmoPivot[0] + (orig.pos[0] - m_gizmoPivot[0]) * factor;
                        prop.pos[2] = m_gizmoPivot[2] + (orig.pos[2] - m_gizmoPivot[2]) * factor;
                    }
                }
            }
        }
        return;
    }

    OrbitCamera(-deltaNormX * 220.0f, deltaNormY * 140.0f);
}

void MapEditorRuntime::OnTouchUp() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (m_isSculptDragging) {
        if (m_terrain.EndStroke() != nullptr) PushTerrainUndoRecordLocked();
        m_isSculptDragging = false;
    }
    if (m_isScatterDragging) {
        if (m_props.size() != m_dragStartProps.size()) {
            RecordPropUndoLocked(std::move(m_dragStartProps), m_dragStartSelectedId,
                                 std::move(m_dragStartSelectedIds));
        }
        m_dragStartProps.clear();
        m_dragStartSelectedIds.clear();
        m_isScatterDragging = false;
    }
    if (m_isPropTransformDragging) {
        m_activeGizmoAxis = 0;
        RecordPropUndoLocked(std::move(m_dragStartProps), m_dragStartSelectedId,
                             std::move(m_dragStartSelectedIds));
        m_isPropTransformDragging = false;
    }
}

void MapEditorRuntime::OnTouchTap(float normX, float normY) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    float ro[3], rd[3];
    if (!ScreenToWorldRayLocked(normX, normY, ro, rd)) return;

    if (m_toolMode == EditorToolMode::PROPS_PLACE) {
        float hx, hy, hz;
        if (m_terrain.RaycastHeightfield(ro[0], ro[1], ro[2], rd[0], rd[1], rd[2], 6000.0f, hx, hy, hz)) {
            PlacePropAt(m_activePlacementAsset, SnapValueIfEnabled(hx), SnapValueIfEnabled(hz));
        }
        return;
    }

    if (m_toolMode == EditorToolMode::SCATTER) {
        float hx, hy, hz;
        if (m_terrain.RaycastHeightfield(ro[0], ro[1], ro[2], rd[0], rd[1], rd[2], 6000.0f, hx, hy, hz)) {
            m_brushPreviewVisible = true;
            m_brushPreviewPos[0] = hx; m_brushPreviewPos[1] = hy; m_brushPreviewPos[2] = hz;
            ApplyScatterAt(hx, hz, true);
        }
        return;
    }

    if (m_toolMode == EditorToolMode::MARKER_PIN) {
        float hx, hy, hz;
        if (m_terrain.RaycastHeightfield(ro[0], ro[1], ro[2], rd[0], rd[1], rd[2], 6000.0f, hx, hy, hz)) {
            PlacePropAt(m_activeMarkerAsset, SnapValueIfEnabled(hx), SnapValueIfEnabled(hz));
        }
        return;
    }

    if (m_toolMode == EditorToolMode::STAMP) {
        float hx, hy, hz;
        if (m_terrain.RaycastHeightfield(ro[0], ro[1], ro[2], rd[0], rd[1], rd[2], 6000.0f, hx, hy, hz)) {
            m_brushPreviewVisible = true;
            ApplyStampAt(hx, hz, false);
        }
        return;
    }

    if (m_toolMode == EditorToolMode::ROAD_SPLINE) {
        float hx, hy, hz;
        if (m_terrain.RaycastHeightfield(ro[0], ro[1], ro[2], rd[0], rd[1], rd[2], 6000.0f, hx, hy, hz)) {
            AddRoadPointAt(hx, hz);
        }
        return;
    }

    if (m_toolMode == EditorToolMode::SCULPT || m_toolMode == EditorToolMode::PAINT) {
        float hx, hy, hz;
        if (m_terrain.RaycastHeightfield(ro[0], ro[1], ro[2], rd[0], rd[1], rd[2], 6000.0f, hx, hy, hz)) {
            m_brushPreviewVisible = true;
            m_brushPreviewPos[0] = hx; m_brushPreviewPos[1] = hy; m_brushPreviewPos[2] = hz;
            m_terrain.BeginStroke();
            m_terrain.ApplyBrush(hx, hz, m_brush, 0.025f);
            if (m_terrain.EndStroke() != nullptr) PushTerrainUndoRecordLocked();
        }
        return;
    }

    if (m_toolMode == EditorToolMode::RULER) {
        float hx, hy, hz;
        if (m_terrain.RaycastHeightfield(ro[0], ro[1], ro[2], rd[0], rd[1], rd[2], 6000.0f, hx, hy, hz)) {
            if (!m_rulerHasA || (m_rulerHasA && m_rulerHasB)) {
                m_rulerA[0] = hx; m_rulerA[1] = hy; m_rulerA[2] = hz;
                m_rulerHasA = true;
                m_rulerHasB = false;
            } else {
                m_rulerB[0] = hx; m_rulerB[1] = hy; m_rulerB[2] = hz;
                m_rulerHasB = true;
            }
        }
        return;
    }

    if (m_toolMode == EditorToolMode::PROPS_SELECT ||
        m_toolMode == EditorToolMode::PROPS_MOVE ||
        m_toolMode == EditorToolMode::PROPS_ROTATE ||
        m_toolMode == EditorToolMode::PROPS_SCALE ||
        m_toolMode == EditorToolMode::CAMERA) {
        uint32_t bestId = 0;
        float bestDist = 1e9f;
        for (const auto& prop : m_props) {
            if (!prop.visible || prop.locked) continue; // Locked or hidden objects ignore 3D raycast
            float rad = 2.0f;
            float centerYOffset = 1.0f;
            auto it = m_models.find(prop.assetId);
            if (it != m_models.end()) {
                float maxS = std::max({prop.scale[0], prop.scale[1], prop.scale[2]});
                rad = std::max(1.5f, it->second.model.boundingRadius * maxS * 1.15f);
                centerYOffset = 0.5f * (it->second.model.minBounds[1] + it->second.model.maxBounds[1]) * prop.scale[1];
            }
            float center[3] = {prop.pos[0], prop.pos[1] + centerYOffset, prop.pos[2]};
            float t = 0.0f;
            if (RayIntersectsSphere(ro, rd, center, rad, t) && t < bestDist) {
                bestDist = t;
                bestId = prop.id;
            }
        }
        if (bestId != 0) {
            if (m_multiSelectMode) {
                TogglePropSelection(bestId);
            } else {
                SetSingleSelectedIdLocked(bestId);
            }
        } else if (m_toolMode == EditorToolMode::PROPS_SELECT && !m_multiSelectMode) {
            ClearPropSelection();
        }
    }
}

void MapEditorRuntime::ClearRulerPoints() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_rulerHasA = false;
    m_rulerHasB = false;
}

void MapEditorRuntime::GetRulerState(float outData[11]) const {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    for (int i = 0; i < 11; ++i) outData[i] = 0.0f;
    outData[0] = m_rulerHasA ? 1.0f : 0.0f;
    outData[1] = m_rulerA[0]; outData[2] = m_rulerA[1]; outData[3] = m_rulerA[2];
    outData[4] = m_rulerHasB ? 1.0f : 0.0f;
    outData[5] = m_rulerB[0]; outData[6] = m_rulerB[1]; outData[7] = m_rulerB[2];
    if (m_rulerHasA && m_rulerHasB) {
        float mx = 0.5f * (m_rulerA[0] + m_rulerB[0]);
        float mz = 0.5f * (m_rulerA[2] + m_rulerB[2]);
        float my = std::max(0.5f * (m_rulerA[1] + m_rulerB[1]), m_terrain.GetHeightAt(mx, mz)) + 3.0f;
        float eye[3];
        std::array<float, 16> view, proj, vp;
        ComputeCameraVectorsLocked(eye, view, proj, vp);
        float clipX = vp[0] * mx + vp[4] * my + vp[8]  * mz + vp[12];
        float clipY = vp[1] * mx + vp[5] * my + vp[9]  * mz + vp[13];
        float clipW = vp[3] * mx + vp[7] * my + vp[11] * mz + vp[15];
        if (clipW > 0.05f) {
            outData[8] = (clipX / clipW) * 0.5f + 0.5f;
            outData[9] = 0.5f - (clipY / clipW) * 0.5f;
            outData[10] = 1.0f;
        }
    }
}

void MapEditorRuntime::PushTerrainUndoRecordLocked() {
    UnifiedUndoRecord rec;
    rec.kind = ActionKind::TERRAIN_STROKE;
    m_undoTimeline.push_back(std::move(rec));
    m_redoTimeline.clear();
    if (m_undoTimeline.size() > 30) m_undoTimeline.erase(m_undoTimeline.begin());
}

void MapEditorRuntime::RecordPropUndoLocked(std::vector<PropInstance> beforeProps,
                                            uint32_t beforeSel,
                                            std::vector<uint32_t> beforeSelIds) {
    UnifiedUndoRecord rec;
    rec.kind = ActionKind::PROP_SNAPSHOT;
    rec.propEntry.beforeProps = std::move(beforeProps);
    rec.propEntry.beforeSelectedId = beforeSel;
    rec.propEntry.beforeSelectedIds = std::move(beforeSelIds);
    rec.propEntry.afterProps = m_props;
    rec.propEntry.afterSelectedId = m_selectedPropId;
    rec.propEntry.afterSelectedIds = m_selectedIds;
    m_undoTimeline.push_back(std::move(rec));
    m_redoTimeline.clear();
    if (m_undoTimeline.size() > 30) m_undoTimeline.erase(m_undoTimeline.begin());
}

bool MapEditorRuntime::Undo() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (m_undoTimeline.empty()) return false;
    auto rec = std::move(m_undoTimeline.back());
    m_undoTimeline.pop_back();

    if (rec.kind == ActionKind::TERRAIN_STROKE) {
        if (!m_terrain.Undo()) return false;
    } else {
        m_props = rec.propEntry.beforeProps;
        m_selectedPropId = rec.propEntry.beforeSelectedId;
        m_selectedIds = rec.propEntry.beforeSelectedIds;
        SanitizeSelectionLocked();
    }
    m_redoTimeline.push_back(std::move(rec));
    return true;
}

bool MapEditorRuntime::Redo() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (m_redoTimeline.empty()) return false;
    auto rec = std::move(m_redoTimeline.back());
    m_redoTimeline.pop_back();

    if (rec.kind == ActionKind::TERRAIN_STROKE) {
        if (!m_terrain.Redo()) return false;
    } else {
        m_props = rec.propEntry.afterProps;
        m_selectedPropId = rec.propEntry.afterSelectedId;
        m_selectedIds = rec.propEntry.afterSelectedIds;
        SanitizeSelectionLocked();
    }
    m_undoTimeline.push_back(std::move(rec));
    return true;
}

bool MapEditorRuntime::CanUndo() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    return !m_undoTimeline.empty();
}

bool MapEditorRuntime::CanRedo() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    return !m_redoTimeline.empty();
}

// ---------------------------------------------------------------------------
// Asset & Scene Tree Prop Operations
// ---------------------------------------------------------------------------
bool MapEditorRuntime::RegisterPresetAssets() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    struct Preset { const char* id; const char* title; };
    const Preset presets[] = {
        {"house", "House"},
        {"tree", "Pine Tree"},
        {"grass", "Grass Tuft"},
        {"rock", "Boulder"},
        {"character", "Character (Anim)"},
        {"marker_player", "Player_Spawn"},
        {"marker_loot", "Loot_Spot"},
        {"marker_vehicle", "Vehicle_Spawn"},
        {"marker_zone", "Safe_Zone"}
    };
    for (const auto& p : presets) {
        if (m_models.find(p.id) != m_models.end()) continue;
        RegisteredModel reg;
        reg.assetId = p.id;
        reg.displayName = p.title;
        reg.model = render::GltfImporter::CreatePresetProp(p.id);
        m_models[p.id] = std::move(reg);
    }
    return true;
}

bool MapEditorRuntime::RegisterGltfModel(const std::string& assetId, const std::string& displayName,
                                           const uint8_t* data, size_t size, bool isGlb,
                                           std::string& outError) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (!data || size == 0 || assetId.empty()) {
        outError = "Empty model data";
        return false;
    }
    render::GltfModel parsed = isGlb
        ? render::GltfImporter::LoadFromGlbMemory(data, size)
        : render::GltfImporter::LoadFromGltfJson(std::string(reinterpret_cast<const char*>(data), size));

    if (!parsed.valid || parsed.meshes.empty()) {
        outError = parsed.errorMessage.empty() ? "Failed to parse glTF/GLB geometry" : parsed.errorMessage;
        return false;
    }

    auto existing = m_models.find(assetId);
    if (existing != m_models.end() && m_glReady) {
        for (auto& gm : existing->second.gpuMeshes) {
            if (gm.vbo) glDeleteBuffers(1, &gm.vbo);
            if (gm.ibo) glDeleteBuffers(1, &gm.ibo);
            if (gm.wireIbo) glDeleteBuffers(1, &gm.wireIbo);
        }
        for (auto& dt : existing->second.decodedTextures) {
            if (dt.glTexId) glDeleteTextures(1, &dt.glTexId);
        }
    }

    RegisteredModel reg;
    reg.assetId = assetId;
    reg.displayName = displayName;
    reg.decodedTextures.resize(parsed.textures.size());
    reg.model = std::move(parsed);
    m_models[assetId] = std::move(reg);
    m_activePlacementAsset = assetId;
    return true;
}

int32_t MapEditorRuntime::GetModelTextureCount(const std::string& assetId) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    auto it = m_models.find(assetId);
    return (it == m_models.end()) ? 0 : static_cast<int32_t>(it->second.model.textures.size());
}

bool MapEditorRuntime::GetModelTextureEncoded(const std::string& assetId, int32_t texIdx, std::vector<uint8_t>& outBytes) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    auto it = m_models.find(assetId);
    if (it == m_models.end() || texIdx < 0 || static_cast<size_t>(texIdx) >= it->second.model.textures.size()) return false;
    outBytes = it->second.model.textures[static_cast<size_t>(texIdx)].encodedBytes;
    return !outBytes.empty();
}

bool MapEditorRuntime::SetModelTextureRgba(const std::string& assetId, int32_t texIdx,
                                           int32_t width, int32_t height, const uint8_t* rgba, size_t byteLen) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    auto it = m_models.find(assetId);
    if (it == m_models.end() || texIdx < 0 || static_cast<size_t>(texIdx) >= it->second.decodedTextures.size()) return false;
    if (!rgba || width <= 0 || height <= 0 || byteLen != static_cast<size_t>(width) * height * 4) return false;
    auto& dt = it->second.decodedTextures[static_cast<size_t>(texIdx)];
    dt.width = width; dt.height = height;
    dt.rgba.assign(rgba, rgba + byteLen);
    dt.needsUpload = true;
    return true;
}

int32_t MapEditorRuntime::GetModelAnimationCount(const std::string& assetId) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    auto it = m_models.find(assetId);
    return (it == m_models.end()) ? 0 : static_cast<int32_t>(it->second.model.animations.size());
}

std::string MapEditorRuntime::GetModelAnimationName(const std::string& assetId, int32_t animIdx) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    auto it = m_models.find(assetId);
    if (it == m_models.end() || animIdx < 0 || static_cast<size_t>(animIdx) >= it->second.model.animations.size()) return "";
    return it->second.model.animations[static_cast<size_t>(animIdx)].name;
}

float MapEditorRuntime::GetModelAnimationDuration(const std::string& assetId, int32_t animIdx) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    auto it = m_models.find(assetId);
    if (it == m_models.end() || animIdx < 0 || static_cast<size_t>(animIdx) >= it->second.model.animations.size()) return 1.0f;
    return it->second.model.animations[static_cast<size_t>(animIdx)].duration;
}

void MapEditorRuntime::SetActivePlacementAsset(const std::string& assetId) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (assetId.rfind("prefab:", 0) == 0) {
        m_activePlacementAsset = assetId;
        return;
    }
    if (m_models.find(assetId) != m_models.end()) m_activePlacementAsset = assetId;
}

float MapEditorRuntime::NextRand01Locked() noexcept {
    uint32_t x = m_rngState;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    m_rngState = x ? x : 0x6D2B79F5u;
    return static_cast<float>(m_rngState & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
}

bool MapEditorRuntime::IsPropSelectedLocked(uint32_t id) const noexcept {
    if (id == 0) return false;
    return std::find(m_selectedIds.begin(), m_selectedIds.end(), id) != m_selectedIds.end();
}

void MapEditorRuntime::SetSingleSelectedIdLocked(uint32_t id) {
    m_selectedIds.clear();
    m_selectedPropId = id;
    if (id != 0) m_selectedIds.push_back(id);
}

void MapEditorRuntime::SanitizeSelectionLocked() {
    std::vector<uint32_t> cleaned;
    cleaned.reserve(m_selectedIds.size() + 1);
    for (uint32_t id : m_selectedIds) {
        for (const auto& p : m_props) {
            if (p.id == id && std::find(cleaned.begin(), cleaned.end(), id) == cleaned.end()) {
                cleaned.push_back(id);
                break;
            }
        }
    }
    m_selectedIds = std::move(cleaned);
    if (m_selectedPropId != 0 && !IsPropSelectedLocked(m_selectedPropId)) {
        m_selectedPropId = m_selectedIds.empty() ? 0 : m_selectedIds.back();
    } else if (m_selectedPropId == 0 && !m_selectedIds.empty()) {
        m_selectedPropId = m_selectedIds.back();
    }
}

void MapEditorRuntime::ComputeTerrainNormalLocked(float x, float z, float outN[3]) const {
    constexpr float eps = 1.0f;
    float hL = m_terrain.GetHeightAt(x - eps, z);
    float hR = m_terrain.GetHeightAt(x + eps, z);
    float hD = m_terrain.GetHeightAt(x, z - eps);
    float hU = m_terrain.GetHeightAt(x, z + eps);
    float nx = hL - hR;
    float ny = 2.0f * eps;
    float nz = hD - hU;
    float len = std::sqrt(nx * nx + ny * ny + nz * nz);
    if (len < 1e-5f) {
        outN[0] = 0.0f; outN[1] = 1.0f; outN[2] = 0.0f;
    } else {
        outN[0] = nx / len; outN[1] = ny / len; outN[2] = nz / len;
    }
}

void MapEditorRuntime::AlignPropToTerrainNormalLocked(PropInstance& p) const {
    float n[3];
    ComputeTerrainNormalLocked(p.pos[0], p.pos[2], n);
    float yawRad = p.rot[1] * kDegToRad;
    // Transform world normal into yaw-aligned local space to compute pitch (rotX) and roll (rotZ)
    float cosY = std::cos(yawRad), sinY = std::sin(yawRad);
    float localNx = n[0] * cosY - n[2] * sinY;
    float localNz = n[0] * sinY + n[2] * cosY;
    float pitchDeg = std::atan2(localNz, n[1]) / kDegToRad;
    float rollDeg = -std::atan2(localNx, n[1]) / kDegToRad;
    p.rot[0] = std::clamp(pitchDeg, -45.0f, 45.0f);
    p.rot[2] = std::clamp(rollDeg, -45.0f, 45.0f);
}

bool MapEditorRuntime::ComputeSelectedGizmoPivotLocked(float outPivot[3], bool unlockedOnly) const {
    float sx = 0.0f, sy = 0.0f, sz = 0.0f;
    int32_t count = 0;
    for (const auto& prop : m_props) {
        if (!IsPropSelectedLocked(prop.id) || !prop.visible) continue;
        if (unlockedOnly && prop.locked) continue;
        float centerY = 1.0f;
        auto it = m_models.find(prop.assetId);
        if (it != m_models.end()) {
            centerY = 0.5f * (it->second.model.minBounds[1] + it->second.model.maxBounds[1]) * prop.scale[1];
            centerY = std::max(centerY, 0.8f);
        }
        sx += prop.pos[0];
        sy += prop.pos[1] + centerY;
        sz += prop.pos[2];
        count++;
    }
    if (count == 0) return false;
    outPivot[0] = sx / static_cast<float>(count);
    outPivot[1] = sy / static_cast<float>(count);
    outPivot[2] = sz / static_cast<float>(count);
    return true;
}

void MapEditorRuntime::DrawTransformGizmoLocked(const float eye[3],
                                                const std::array<float, 16>& viewProj,
                                                uint32_t& drawCalls) {
    if (m_toolMode != EditorToolMode::PROPS_SELECT &&
        m_toolMode != EditorToolMode::PROPS_MOVE &&
        m_toolMode != EditorToolMode::PROPS_ROTATE &&
        m_toolMode != EditorToolMode::PROPS_SCALE) {
        return;
    }

    float pivot[3];
    if (!ComputeSelectedGizmoPivotLocked(pivot, true)) return;

    float dx = eye[0] - pivot[0], dy = eye[1] - pivot[1], dz = eye[2] - pivot[2];
    float camDist = std::sqrt(dx * dx + dy * dy + dz * dz);
    float armLen = std::clamp(camDist * 0.17f, 2.5f, 240.0f);

    glDisable(GL_DEPTH_TEST);
    glUseProgram(m_wireProgram);
    GLint uMvpLoc = glGetUniformLocation(m_wireProgram, "uMVP");
    GLint uColorLoc = glGetUniformLocation(m_wireProgram, "uColor");
    glUniformMatrix4fv(uMvpLoc, 1, GL_FALSE, viewProj.data());
    glBindBuffer(GL_ARRAY_BUFFER, m_wireBoxVbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
    glLineWidth(5.0f);

    for (int axis = 1; axis <= 3; ++axis) {
        if (m_activeGizmoAxis == axis) {
            glUniform4f(uColorLoc, 1.0f, 0.94f, 0.28f, 1.0f);
        } else if (axis == 1) {
            glUniform4f(uColorLoc, 0.96f, 0.24f, 0.24f, 1.0f); // Red X
        } else if (axis == 2) {
            glUniform4f(uColorLoc, 0.20f, 0.92f, 0.38f, 1.0f); // Green Y (up/down)
        } else {
            glUniform4f(uColorLoc, 0.25f, 0.58f, 1.0f, 1.0f);  // Blue Z
        }

        if (m_toolMode == EditorToolMode::PROPS_ROTATE) {
            constexpr int kRingSegs = 32;
            float ring[kRingSegs * 3];
            float r = armLen * 0.85f;
            for (int i = 0; i < kRingSegs; ++i) {
                float a = (2.0f * kPi * i) / kRingSegs;
                float ca = std::cos(a) * r, sa = std::sin(a) * r;
                if (axis == 1) {
                    ring[i * 3 + 0] = pivot[0];
                    ring[i * 3 + 1] = pivot[1] + ca;
                    ring[i * 3 + 2] = pivot[2] + sa;
                } else if (axis == 2) {
                    ring[i * 3 + 0] = pivot[0] + ca;
                    ring[i * 3 + 1] = pivot[1];
                    ring[i * 3 + 2] = pivot[2] + sa;
                } else {
                    ring[i * 3 + 0] = pivot[0] + ca;
                    ring[i * 3 + 1] = pivot[1] + sa;
                    ring[i * 3 + 2] = pivot[2];
                }
            }
            glBufferData(GL_ARRAY_BUFFER, sizeof(ring), ring, GL_DYNAMIC_DRAW);
            glDrawArrays(GL_LINE_LOOP, 0, kRingSegs);
            drawCalls++;
        } else if (m_toolMode == EditorToolMode::PROPS_SCALE) {
            float dir[3] = {axis == 1 ? 1.f : 0.f, axis == 2 ? 1.f : 0.f, axis == 3 ? 1.f : 0.f};
            float tip[3] = {pivot[0] + dir[0] * armLen, pivot[1] + dir[1] * armLen, pivot[2] + dir[2] * armLen};
            float s = armLen * 0.08f;
            float x0 = tip[0] - s, x1 = tip[0] + s;
            float y0 = tip[1] - s, y1 = tip[1] + s;
            float z0 = tip[2] - s, z1 = tip[2] + s;
            float verts[26 * 3] = {
                pivot[0], pivot[1], pivot[2], tip[0], tip[1], tip[2],
                x0,y0,z0, x1,y0,z0, x1,y0,z0, x1,y0,z1, x1,y0,z1, x0,y0,z1, x0,y0,z1, x0,y0,z0,
                x0,y1,z0, x1,y1,z0, x1,y1,z0, x1,y1,z1, x1,y1,z1, x0,y1,z1, x0,y1,z1, x0,y1,z0,
                x0,y0,z0, x0,y1,z0, x1,y0,z0, x1,y1,z0, x1,y0,z1, x1,y1,z1, x0,y0,z1, x0,y1,z1
            };
            glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_DYNAMIC_DRAW);
            glDrawArrays(GL_LINES, 0, 26);
            drawCalls++;
        } else {
            // Move / Select Arrow with barbs
            float dir[3] = {axis == 1 ? 1.f : 0.f, axis == 2 ? 1.f : 0.f, axis == 3 ? 1.f : 0.f};
            float p1[3] = {axis == 2 ? 1.f : 0.f, axis == 3 ? 1.f : 0.f, axis == 1 ? 1.f : 0.f};
            float p2[3] = {axis == 3 ? 1.f : 0.f, axis == 1 ? 1.f : 0.f, axis == 2 ? 1.f : 0.f};
            float tip[3] = {pivot[0] + dir[0] * armLen, pivot[1] + dir[1] * armLen, pivot[2] + dir[2] * armLen};
            float back = armLen * 0.80f, spread = armLen * 0.11f;
            float base[3] = {pivot[0] + dir[0] * back, pivot[1] + dir[1] * back, pivot[2] + dir[2] * back};
            float verts[10 * 3] = {
                pivot[0], pivot[1], pivot[2], tip[0], tip[1], tip[2],
                tip[0], tip[1], tip[2], base[0] + p1[0] * spread, base[1] + p1[1] * spread, base[2] + p1[2] * spread,
                tip[0], tip[1], tip[2], base[0] - p1[0] * spread, base[1] - p1[1] * spread, base[2] - p1[2] * spread,
                tip[0], tip[1], tip[2], base[0] + p2[0] * spread, base[1] + p2[1] * spread, base[2] + p2[2] * spread,
                tip[0], tip[1], tip[2], base[0] - p2[0] * spread, base[1] - p2[1] * spread, base[2] - p2[2] * spread
            };
            glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_DYNAMIC_DRAW);
            glDrawArrays(GL_LINES, 0, 10);
            drawCalls++;
        }
    }

    glDisableVertexAttribArray(0);
    glEnable(GL_DEPTH_TEST);
}

void MapEditorRuntime::DrawBrushPreviewRingLocked(const std::array<float, 16>& viewProj,
                                                  uint32_t& drawCalls) {
    if (!m_brushPreviewVisible) return;
    if (m_toolMode != EditorToolMode::SCULPT && m_toolMode != EditorToolMode::PAINT &&
        m_toolMode != EditorToolMode::STAMP && m_toolMode != EditorToolMode::SCATTER) {
        return;
    }

    float r = (m_toolMode == EditorToolMode::STAMP) ? m_stampRadiusMeters : m_brush.radiusMeters;
    if (r < 0.25f) return;

    constexpr int kSegs = 48;
    float ring[kSegs * 3];
    for (int i = 0; i < kSegs; ++i) {
        float a = (2.0f * kPi * i) / kSegs;
        float wx = m_brushPreviewPos[0] + std::cos(a) * r;
        float wz = m_brushPreviewPos[2] + std::sin(a) * r;
        float wy = m_terrain.GetHeightAt(wx, wz) + 0.45f;
        ring[i * 3 + 0] = wx;
        ring[i * 3 + 1] = wy;
        ring[i * 3 + 2] = wz;
    }

    glUseProgram(m_wireProgram);
    glUniformMatrix4fv(glGetUniformLocation(m_wireProgram, "uMVP"), 1, GL_FALSE, viewProj.data());
    GLint uColLoc = glGetUniformLocation(m_wireProgram, "uColor");
    if (m_toolMode == EditorToolMode::PAINT) {
        glUniform4f(uColLoc, 0.96f, 0.35f, 0.92f, 1.0f);
    } else if (m_toolMode == EditorToolMode::STAMP) {
        glUniform4f(uColLoc, 1.0f, 0.84f, 0.20f, 1.0f);
    } else if (m_toolMode == EditorToolMode::SCATTER) {
        glUniform4f(uColLoc, 0.20f, 0.94f, 0.46f, 1.0f);
    } else {
        glUniform4f(uColLoc, 0.14f, 0.92f, 1.0f, 1.0f);
    }

    glBindBuffer(GL_ARRAY_BUFFER, m_wireBoxVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(ring), ring, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
    glLineWidth(4.0f);
    glDrawArrays(GL_LINE_LOOP, 0, kSegs);
    drawCalls++;

    // In Stamp mode draw orientation crosshair inside ring to show Ridge rotation
    if (m_toolMode == EditorToolMode::STAMP) {
        float rr = m_stampRotationDeg * kDegToRad;
        float dx = std::cos(rr) * r * 0.85f;
        float dz = std::sin(rr) * r * 0.85f;
        float cy = m_terrain.GetHeightAt(m_brushPreviewPos[0], m_brushPreviewPos[2]) + 0.55f;
        float cross[4 * 3] = {
            m_brushPreviewPos[0] - dx, cy, m_brushPreviewPos[2] - dz,
            m_brushPreviewPos[0] + dx, cy, m_brushPreviewPos[2] + dz,
            m_brushPreviewPos[0] + dz * 0.35f, cy, m_brushPreviewPos[2] - dx * 0.35f,
            m_brushPreviewPos[0] - dz * 0.35f, cy, m_brushPreviewPos[2] + dx * 0.35f
        };
        glBufferData(GL_ARRAY_BUFFER, sizeof(cross), cross, GL_DYNAMIC_DRAW);
        glDrawArrays(GL_LINES, 0, 4);
        drawCalls++;
    }

    glDisableVertexAttribArray(0);
}

void MapEditorRuntime::DrawRuler3dLocked(const std::array<float, 16>& viewProj,
                                          uint32_t& drawCalls) {
    if (!m_rulerHasA) return;

    glUseProgram(m_wireProgram);
    glUniformMatrix4fv(glGetUniformLocation(m_wireProgram, "uMVP"), 1, GL_FALSE, viewProj.data());
    GLint uColLoc = glGetUniformLocation(m_wireProgram, "uColor");
    glBindBuffer(GL_ARRAY_BUFFER, m_wireBoxVbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
    glLineWidth(4.5f);

    auto drawBeacon = [&](const float pt[3], float rCol, float gCol, float bCol) {
        glUniform4f(uColLoc, rCol, gCol, bCol, 1.0f);
        float rad = std::clamp(m_camDist * 0.028f, 1.2f, 22.0f);
        float topY = pt[1] + rad * 2.2f;
        float verts[10 * 3] = {
            pt[0], pt[1], pt[2], pt[0], topY, pt[2],
            pt[0] - rad, pt[1] + 0.5f, pt[2], pt[0] + rad, pt[1] + 0.5f, pt[2],
            pt[0], pt[1] + 0.5f, pt[2] - rad, pt[0], pt[1] + 0.5f, pt[2] + rad,
            pt[0] - rad, pt[1] + 0.5f, pt[2], pt[0], pt[1] + 0.5f, pt[2] + rad,
            pt[0] + rad, pt[1] + 0.5f, pt[2], pt[0], pt[1] + 0.5f, pt[2] - rad
        };
        glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_DYNAMIC_DRAW);
        glDrawArrays(GL_LINES, 0, 10);
        drawCalls++;
    };

    drawBeacon(m_rulerA, 0.14f, 0.92f, 1.0f);
    if (m_rulerHasB) {
        drawBeacon(m_rulerB, 1.0f, 0.78f, 0.15f);

        // Straight 3D chord between Point A and Point B (warm amber)
        glDisable(GL_DEPTH_TEST);
        glUniform4f(uColLoc, 1.0f, 0.76f, 0.18f, 0.95f);
        float chord[2 * 3] = {
            m_rulerA[0], m_rulerA[1] + 0.8f, m_rulerA[2],
            m_rulerB[0], m_rulerB[1] + 0.8f, m_rulerB[2]
        };
        glBufferData(GL_ARRAY_BUFFER, sizeof(chord), chord, GL_DYNAMIC_DRAW);
        glDrawArrays(GL_LINES, 0, 2);
        drawCalls++;
        glEnable(GL_DEPTH_TEST);

        // Terrain-hugging strip along AB (bright cyan)
        constexpr int kSteps = 24;
        float strip[(kSteps + 1) * 3];
        for (int i = 0; i <= kSteps; ++i) {
            float t = static_cast<float>(i) / kSteps;
            float x = m_rulerA[0] + (m_rulerB[0] - m_rulerA[0]) * t;
            float z = m_rulerA[2] + (m_rulerB[2] - m_rulerA[2]) * t;
            strip[i * 3 + 0] = x;
            strip[i * 3 + 1] = m_terrain.GetHeightAt(x, z) + 0.85f;
            strip[i * 3 + 2] = z;
        }
        glUniform4f(uColLoc, 0.14f, 0.94f, 1.0f, 1.0f);
        glBufferData(GL_ARRAY_BUFFER, sizeof(strip), strip, GL_DYNAMIC_DRAW);
        glDrawArrays(GL_LINE_STRIP, 0, kSteps + 1);
        drawCalls++;
    }

    glDisableVertexAttribArray(0);
}

void MapEditorRuntime::UploadCustomLayerTexturesLocked() {
    if (!m_glReady) return;
    for (int i = 0; i < 4; ++i) {
        auto& cl = m_customLayers[i];
        if (!cl.enabled || !cl.needsUpload || cl.rgba.empty() || cl.width <= 0 || cl.height <= 0) continue;
        if (m_layerTextures[i]) glDeleteTextures(1, &m_layerTextures[i]);
        glGenTextures(1, &m_layerTextures[i]);
        glBindTexture(GL_TEXTURE_2D, m_layerTextures[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, cl.width, cl.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, cl.rgba.data());
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        cl.needsUpload = false;
    }
    glBindTexture(GL_TEXTURE_2D, 0);
}

// ---------------------------------------------------------------------------
// Phase 4: Road / Path Spline Tool & Ocean Water Plane
// ---------------------------------------------------------------------------
void MapEditorRuntime::SetRoadSettings(float widthMeters, bool autoFlatten) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_activeRoadWidth = std::clamp(widthMeters, 3.0f, 36.0f);
    m_roadAutoFlatten = autoFlatten;
    if (!m_roads.empty()) {
        m_roads.back().widthMeters = m_activeRoadWidth;
        m_roads.back().autoFlatten = m_roadAutoFlatten;
        m_roadMeshDirty = true;
    }
}

uint32_t MapEditorRuntime::AddRoadPointAt(float worldX, float worldZ) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (m_roads.empty()) {
        RoadSpline road;
        road.id = m_nextRoadId++;
        road.name = "Road_" + std::to_string(road.id);
        road.widthMeters = m_activeRoadWidth;
        road.autoFlatten = m_roadAutoFlatten;
        m_roads.push_back(std::move(road));
    }
    auto& active = m_roads.back();
    active.widthMeters = m_activeRoadWidth;
    active.autoFlatten = m_roadAutoFlatten;

    terrain::SplinePoint pt;
    pt.x = worldX;
    pt.z = worldZ;
    pt.y = m_terrain.GetHeightAt(worldX, worldZ);
    active.points.push_back(pt);

    if (active.autoFlatten && active.points.size() >= 2) {
        m_terrain.BeginStroke();
        m_terrain.ApplyRoadSplineFlattenAndPaint(active.points, active.widthMeters, true, true);
        if (m_terrain.EndStroke() != nullptr) {
            PushTerrainUndoRecordLocked();
        }
    } else if (active.points.size() >= 2) {
        m_terrain.BeginStroke();
        m_terrain.ApplyRoadSplineFlattenAndPaint(active.points, active.widthMeters, false, true);
        if (m_terrain.EndStroke() != nullptr) {
            PushTerrainUndoRecordLocked();
        }
    }

    m_roadMeshDirty = true;
    return static_cast<uint32_t>(active.points.size());
}

void MapEditorRuntime::StartNewRoadSpline() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (!m_roads.empty() && m_roads.back().points.empty()) return;
    RoadSpline road;
    road.id = m_nextRoadId++;
    road.name = "Road_" + std::to_string(road.id);
    road.widthMeters = m_activeRoadWidth;
    road.autoFlatten = m_roadAutoFlatten;
    m_roads.push_back(std::move(road));
}

bool MapEditorRuntime::UndoLastRoadPoint() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    while (!m_roads.empty() && m_roads.back().points.empty()) {
        m_roads.pop_back();
    }
    if (m_roads.empty()) return false;
    m_roads.back().points.pop_back();
    if (m_roads.back().points.empty() && m_roads.size() > 1) {
        m_roads.pop_back();
    }
    m_roadMeshDirty = true;
    return true;
}

bool MapEditorRuntime::FlattenTerrainAlongActiveRoad() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    bool applied = false;
    m_terrain.BeginStroke();
    for (const auto& r : m_roads) {
        if (r.points.size() >= 2) {
            m_terrain.ApplyRoadSplineFlattenAndPaint(r.points, r.widthMeters, true, true);
            applied = true;
        }
    }
    if (applied && m_terrain.EndStroke() != nullptr) {
        PushTerrainUndoRecordLocked();
        m_roadMeshDirty = true;
        return true;
    }
    m_terrain.EndStroke();
    return false;
}

void MapEditorRuntime::ClearAllRoads() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_roads.clear();
    m_roadIndexCount = 0;
    m_roadMeshDirty = true;
}

std::vector<RoadSpline> MapEditorRuntime::GetRoads() const {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    return m_roads;
}

void MapEditorRuntime::RestoreRoads(const std::vector<RoadSpline>& roads) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_roads = roads;
    uint32_t maxId = 0;
    for (const auto& r : m_roads) maxId = std::max(maxId, r.id);
    m_nextRoadId = maxId + 1;
    m_roadMeshDirty = true;
}

void MapEditorRuntime::SetWaterSettings(bool enabled, float waterLevelMeters) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    bool changed = (m_waterEnabled != enabled) || (std::abs(m_waterLevelMeters - waterLevelMeters) > 0.01f);
    m_waterEnabled = enabled;
    m_waterLevelMeters = std::clamp(waterLevelMeters, -60.0f, 180.0f);
    if (changed) m_waterMeshDirty = true;
}

void MapEditorRuntime::GetWaterSettings(bool& outEnabled, float& outWaterLevel) const {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    outEnabled = m_waterEnabled;
    outWaterLevel = m_waterLevelMeters;
}

void MapEditorRuntime::RebuildRoadMeshLocked() {
    m_roadMeshDirty = false;
    std::vector<float> verts;
    std::vector<uint32_t> indices;

    for (const auto& road : m_roads) {
        if (road.points.size() < 2) continue;
        auto dense = terrain::TerrainWorld::SampleCatmullRomSpline(road.points, 12);
        if (dense.size() < 2) continue;

        float halfW = road.widthMeters * 0.5f;
        uint32_t baseVertex = static_cast<uint32_t>(verts.size() / 5);
        float accumLen = 0.0f;

        for (size_t i = 0; i < dense.size(); ++i) {
            float tx = 0.0f, tz = 0.0f;
            if (i + 1 < dense.size()) {
                tx += dense[i + 1].x - dense[i].x;
                tz += dense[i + 1].z - dense[i].z;
            }
            if (i > 0) {
                tx += dense[i].x - dense[i - 1].x;
                tz += dense[i].z - dense[i - 1].z;
            }
            float len = std::sqrt(tx * tx + tz * tz);
            if (len < 1e-4f) { tx = 1.0f; tz = 0.0f; len = 1.0f; }
            float nx = -tz / len;
            float nz = tx / len;

            if (i > 0) {
                float dx = dense[i].x - dense[i - 1].x;
                float dz = dense[i].z - dense[i - 1].z;
                accumLen += std::sqrt(dx * dx + dz * dz);
            }

            float lx = dense[i].x - nx * halfW;
            float lz = dense[i].z - nz * halfW;
            float ly = m_terrain.GetHeightAt(lx, lz) + 0.22f;

            float rx = dense[i].x + nx * halfW;
            float rz = dense[i].z + nz * halfW;
            float ry = m_terrain.GetHeightAt(rx, rz) + 0.22f;

            verts.push_back(lx); verts.push_back(ly); verts.push_back(lz); verts.push_back(0.0f); verts.push_back(accumLen);
            verts.push_back(rx); verts.push_back(ry); verts.push_back(rz); verts.push_back(1.0f); verts.push_back(accumLen);
        }

        for (size_t i = 0; i + 1 < dense.size(); ++i) {
            uint32_t v0 = baseVertex + static_cast<uint32_t>(i * 2);
            uint32_t v1 = v0 + 1;
            uint32_t v2 = v0 + 2;
            uint32_t v3 = v0 + 3;
            indices.push_back(v0); indices.push_back(v2); indices.push_back(v1);
            indices.push_back(v1); indices.push_back(v2); indices.push_back(v3);
        }
    }

    m_roadIndexCount = static_cast<uint32_t>(indices.size());
    if (m_roadIndexCount == 0) return;

    if (!m_roadVbo) glGenBuffers(1, &m_roadVbo);
    if (!m_roadIbo) glGenBuffers(1, &m_roadIbo);
    glBindBuffer(GL_ARRAY_BUFFER, m_roadVbo);
    glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(float), verts.data(), GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_roadIbo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(uint32_t), indices.data(), GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}

void MapEditorRuntime::RebuildWaterMeshLocked() {
    m_waterMeshDirty = false;
    float ws = m_terrain.GetWorldSizeMeters();
    float pad = 550.0f;
    float minXZ = -pad;
    float maxXZ = ws + pad;
    constexpr int32_t kGrid = 56;

    std::vector<float> verts;
    std::vector<uint32_t> indices;
    verts.reserve(static_cast<size_t>((kGrid + 1) * (kGrid + 1)) * 4);
    indices.reserve(static_cast<size_t>(kGrid * kGrid) * 6);

    for (int32_t gz = 0; gz <= kGrid; ++gz) {
        float tz = static_cast<float>(gz) / static_cast<float>(kGrid);
        float wz = minXZ + tz * (maxXZ - minXZ);
        for (int32_t gx = 0; gx <= kGrid; ++gx) {
            float tx = static_cast<float>(gx) / static_cast<float>(kGrid);
            float wx = minXZ + tx * (maxXZ - minXZ);
            float groundY = m_terrain.GetHeightAt(std::clamp(wx, 0.0f, ws), std::clamp(wz, 0.0f, ws));
            float depth = m_waterLevelMeters - groundY;
            if (wx < 0.0f || wx > ws || wz < 0.0f || wz > ws) {
                depth = std::max(depth, 16.0f);
            }
            verts.push_back(wx);
            verts.push_back(m_waterLevelMeters);
            verts.push_back(wz);
            verts.push_back(depth);
        }
    }

    for (int32_t gz = 0; gz < kGrid; ++gz) {
        for (int32_t gx = 0; gx < kGrid; ++gx) {
            uint32_t i0 = static_cast<uint32_t>(gz * (kGrid + 1) + gx);
            uint32_t i1 = i0 + 1;
            uint32_t i2 = i0 + static_cast<uint32_t>(kGrid + 1);
            uint32_t i3 = i2 + 1;
            indices.push_back(i0); indices.push_back(i2); indices.push_back(i1);
            indices.push_back(i1); indices.push_back(i2); indices.push_back(i3);
        }
    }

    m_waterIndexCount = static_cast<uint32_t>(indices.size());
    if (!m_waterVbo) glGenBuffers(1, &m_waterVbo);
    if (!m_waterIbo) glGenBuffers(1, &m_waterIbo);
    glBindBuffer(GL_ARRAY_BUFFER, m_waterVbo);
    glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(float), verts.data(), GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_waterIbo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(uint32_t), indices.data(), GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}

void MapEditorRuntime::DrawRoadsAndMarkersLocked(const std::array<float, 16>& viewProj,
                                                 const float sunDir[3], const float fogCol[3],
                                                 const float eye[3], uint32_t& drawCalls, uint32_t& triCount) {
    if (m_roadMeshDirty) RebuildRoadMeshLocked();

    if (m_roadIndexCount > 0 && m_roadProgram && m_roadVbo && m_roadIbo) {
        glDisable(GL_CULL_FACE);
        glUseProgram(m_roadProgram);
        glUniformMatrix4fv(glGetUniformLocation(m_roadProgram, "uViewProj"), 1, GL_FALSE, viewProj.data());
        glUniform3fv(glGetUniformLocation(m_roadProgram, "uSunDir"), 1, sunDir);
        glUniform3fv(glGetUniformLocation(m_roadProgram, "uCamPos"), 1, eye);
        glUniform1f(glGetUniformLocation(m_roadProgram, "uFogDensity"), m_visual.fogDensity);
        glUniform3fv(glGetUniformLocation(m_roadProgram, "uFogColor"), 1, fogCol);

        glBindBuffer(GL_ARRAY_BUFFER, m_roadVbo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_roadIbo);
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), reinterpret_cast<void*>(0));
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), reinterpret_cast<void*>(12));
        glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(m_roadIndexCount), GL_UNSIGNED_INT, nullptr);
        glDisableVertexAttribArray(0);
        glDisableVertexAttribArray(1);
        glEnable(GL_CULL_FACE);
        drawCalls++;
        triCount += m_roadIndexCount / 3;
    }

    // Draw Spline Control Point Beacons when Road tool is active
    if (m_toolMode == EditorToolMode::ROAD_SPLINE && !m_roads.empty()) {
        std::vector<float> pinVerts;
        for (const auto& road : m_roads) {
            for (const auto& pt : road.points) {
                float y = m_terrain.GetHeightAt(pt.x, pt.z);
                pinVerts.push_back(pt.x); pinVerts.push_back(y); pinVerts.push_back(pt.z);
                pinVerts.push_back(pt.x); pinVerts.push_back(y + 9.0f); pinVerts.push_back(pt.z);
                pinVerts.push_back(pt.x - 1.8f); pinVerts.push_back(y + 0.4f); pinVerts.push_back(pt.z);
                pinVerts.push_back(pt.x + 1.8f); pinVerts.push_back(y + 0.4f); pinVerts.push_back(pt.z);
                pinVerts.push_back(pt.x); pinVerts.push_back(y + 0.4f); pinVerts.push_back(pt.z - 1.8f);
                pinVerts.push_back(pt.x); pinVerts.push_back(y + 0.4f); pinVerts.push_back(pt.z + 1.8f);
            }
        }
        if (!pinVerts.empty()) {
            glDisable(GL_DEPTH_TEST);
            glUseProgram(m_wireProgram);
            glUniformMatrix4fv(glGetUniformLocation(m_wireProgram, "uMVP"), 1, GL_FALSE, viewProj.data());
            glUniform4f(glGetUniformLocation(m_wireProgram, "uColor"), 0.16f, 0.94f, 1.0f, 1.0f);
            glBindBuffer(GL_ARRAY_BUFFER, m_wireBoxVbo);
            glBufferData(GL_ARRAY_BUFFER, pinVerts.size() * sizeof(float), pinVerts.data(), GL_DYNAMIC_DRAW);
            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
            glLineWidth(4.0f);
            glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(pinVerts.size() / 3));
            glDisableVertexAttribArray(0);
            glEnable(GL_DEPTH_TEST);
            drawCalls++;
        }
    }
}

void MapEditorRuntime::DrawWaterPlaneLocked(const std::array<float, 16>& viewProj,
                                            const float sunDir[3], const float fogCol[3],
                                            const float eye[3], uint32_t& drawCalls, uint32_t& triCount) {
    if (!m_waterEnabled || !m_waterProgram) return;
    if (m_waterMeshDirty) RebuildWaterMeshLocked();
    if (m_waterIndexCount == 0 || !m_waterVbo || !m_waterIbo) return;

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);

    glUseProgram(m_waterProgram);
    glUniformMatrix4fv(glGetUniformLocation(m_waterProgram, "uViewProj"), 1, GL_FALSE, viewProj.data());
    glUniform1f(glGetUniformLocation(m_waterProgram, "uTime"), m_waterTimeSec);
    glUniform3fv(glGetUniformLocation(m_waterProgram, "uSunDir"), 1, sunDir);
    glUniform3fv(glGetUniformLocation(m_waterProgram, "uCamPos"), 1, eye);
    glUniform1f(glGetUniformLocation(m_waterProgram, "uFogDensity"), m_visual.fogDensity);
    glUniform3fv(glGetUniformLocation(m_waterProgram, "uFogColor"), 1, fogCol);

    glBindBuffer(GL_ARRAY_BUFFER, m_waterVbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_waterIbo);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(0));
    glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(12));
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(m_waterIndexCount), GL_UNSIGNED_INT, nullptr);
    glDisableVertexAttribArray(0);
    glDisableVertexAttribArray(1);

    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    drawCalls++;
    triCount += m_waterIndexCount / 3;
}

uint32_t MapEditorRuntime::PlacePropAt(const std::string& assetId, float x, float z) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (assetId.rfind("prefab:", 0) == 0) {
        int32_t placed = PlacePrefabAt(assetId.substr(7), x, z);
        return (placed > 0) ? m_selectedPropId : 0;
    }

    const size_t maxProps = m_perf.lowRamSafeMode ? 1200 : 3500;
    if (m_props.size() >= maxProps) return 0;

    auto it = m_models.find(assetId);
    if (it == m_models.end()) return 0;

    auto beforeProps = m_props;
    uint32_t beforeSel = m_selectedPropId;
    auto beforeSelIds = m_selectedIds;

    const bool isMarker = (assetId.rfind("marker_", 0) == 0);
    PropInstance inst;
    inst.id = m_nextPropId++;
    inst.assetId = assetId;
    inst.name = it->second.displayName + "_" + std::to_string(inst.id);
    inst.category = InferCategoryForAsset(assetId);

    float defaultScale = 1.0f;
    if (isMarker) {
        defaultScale = 1.8f;
    } else if (assetId == "grass" || assetId == "tree" || assetId == "house" ||
               assetId == "rock" || assetId == "character") {
        defaultScale = 2.0f;
    }
    if (assetId.rfind("custom_", 0) == 0 && it->second.model.boundingRadius > 0.01f) {
        if (it->second.model.boundingRadius > 60.0f) defaultScale = 12.0f / it->second.model.boundingRadius;
        else if (it->second.model.boundingRadius < 0.3f) defaultScale = 3.0f / it->second.model.boundingRadius;
    }

    if (!isMarker && m_randomRotScaleOnPlace) {
        inst.rot[1] = NextRand01Locked() * 360.0f;
        defaultScale *= (0.78f + NextRand01Locked() * 0.54f);
    }

    float minY = it->second.model.minBounds[1];
    float groundY = m_terrain.GetHeightAt(x, z);
    inst.pos[0] = x;
    inst.pos[1] = groundY - (minY < 0.0f ? minY * defaultScale : 0.0f);
    inst.pos[2] = z;
    inst.scale[0] = inst.scale[1] = inst.scale[2] = defaultScale;
    inst.activeAnimIndex = 0;
    inst.animPlaying = !it->second.model.animations.empty();

    if (!isMarker && m_autoAlignToSlope) {
        AlignPropToTerrainNormalLocked(inst);
    }

    m_props.push_back(inst);
    SetSingleSelectedIdLocked(inst.id);
    RecordPropUndoLocked(std::move(beforeProps), beforeSel, std::move(beforeSelIds));
    return inst.id;
}

bool MapEditorRuntime::SelectProp(uint32_t propId) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (propId == 0) {
        ClearPropSelection();
        return true;
    }
    for (const auto& p : m_props) {
        if (p.id == propId) {
            SetSingleSelectedIdLocked(propId);
            return true;
        }
    }
    return false;
}

uint32_t MapEditorRuntime::GetSelectedPropId() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    return m_selectedPropId;
}

bool MapEditorRuntime::SetPropVisible(uint32_t propId, bool visible) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    for (auto& p : m_props) {
        if (p.id == propId) {
            auto before = m_props;
            auto beforeIds = m_selectedIds;
            p.visible = visible;
            RecordPropUndoLocked(std::move(before), m_selectedPropId, std::move(beforeIds));
            return true;
        }
    }
    return false;
}

bool MapEditorRuntime::SetPropLocked(uint32_t propId, bool locked) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    for (auto& p : m_props) {
        if (p.id == propId) {
            auto before = m_props;
            auto beforeIds = m_selectedIds;
            p.locked = locked;
            RecordPropUndoLocked(std::move(before), m_selectedPropId, std::move(beforeIds));
            return true;
        }
    }
    return false;
}

bool MapEditorRuntime::RenameProp(uint32_t propId, const std::string& newName) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (newName.empty()) return false;
    for (auto& p : m_props) {
        if (p.id == propId) {
            auto before = m_props;
            auto beforeIds = m_selectedIds;
            p.name = newName;
            RecordPropUndoLocked(std::move(before), m_selectedPropId, std::move(beforeIds));
            return true;
        }
    }
    return false;
}

uint32_t MapEditorRuntime::DuplicateProp(uint32_t propId) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    for (const auto& p : m_props) {
        if (p.id == propId) {
            auto before = m_props;
            uint32_t beforeSel = m_selectedPropId;
            auto beforeIds = m_selectedIds;
            PropInstance copy = p;
            copy.id = m_nextPropId++;
            copy.name = p.name + "_Copy";
            copy.locked = false;
            copy.pos[0] += 4.0f;
            copy.pos[2] += 4.0f;
            float minY = 0.0f;
            auto it = m_models.find(copy.assetId);
            if (it != m_models.end() && it->second.model.minBounds[1] < 0.0f) {
                minY = it->second.model.minBounds[1] * copy.scale[1];
            }
            copy.pos[1] = m_terrain.GetHeightAt(copy.pos[0], copy.pos[2]) - minY;
            m_props.push_back(copy);
            SetSingleSelectedIdLocked(copy.id);
            RecordPropUndoLocked(std::move(before), beforeSel, std::move(beforeIds));
            return copy.id;
        }
    }
    return 0;
}

bool MapEditorRuntime::DeletePropById(uint32_t propId) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    auto beforeProps = m_props;
    uint32_t beforeSel = m_selectedPropId;
    auto beforeIds = m_selectedIds;
    auto it = std::remove_if(m_props.begin(), m_props.end(), [&](const PropInstance& p) {
        return p.id == propId;
    });
    if (it == m_props.end()) return false;
    m_props.erase(it, m_props.end());
    SanitizeSelectionLocked();
    RecordPropUndoLocked(std::move(beforeProps), beforeSel, std::move(beforeIds));
    return true;
}

bool MapEditorRuntime::UpdateSelectedPropTransform(float px, float py, float pz,
                                                   float rx, float ry, float rz,
                                                   float sx, float sy, float sz) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    for (auto& p : m_props) {
        if (p.id == m_selectedPropId) {
            if (p.locked) return false;
            p.pos[0] = px; p.pos[1] = py; p.pos[2] = pz;
            p.rot[0] = rx; p.rot[1] = ry; p.rot[2] = rz;
            p.scale[0] = std::max(0.05f, sx);
            p.scale[1] = std::max(0.05f, sy);
            p.scale[2] = std::max(0.05f, sz);
            return true;
        }
    }
    return false;
}

bool MapEditorRuntime::CommitSelectedPropTransformSnapshot() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    return true;
}

bool MapEditorRuntime::SnapSelectedPropToTerrain() {
    return SnapSelectedPropsToTerrain(m_autoAlignToSlope);
}

bool MapEditorRuntime::DeleteSelectedProp() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (m_selectedIds.size() > 1) return DeleteSelectedGroup() > 0;
    if (m_selectedPropId == 0) return false;
    return DeletePropById(m_selectedPropId);
}

bool MapEditorRuntime::SetSelectedPropAnimation(int32_t animIndex, bool playing, bool loop, float timeSec) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    for (auto& p : m_props) {
        if (p.id == m_selectedPropId) {
            p.activeAnimIndex = std::max(0, animIndex);
            p.animPlaying = playing;
            p.animLoop = loop;
            if (timeSec >= 0.0f) p.animTime = timeSec;
            return true;
        }
    }
    return false;
}

void MapEditorRuntime::SetPlacementOptions(bool randomRotScale, bool autoAlignSlope, bool multiSelectMode) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_randomRotScaleOnPlace = randomRotScale;
    m_autoAlignToSlope = autoAlignSlope;
    m_multiSelectMode = multiSelectMode;
}

void MapEditorRuntime::GetPlacementOptions(bool& outRandomRotScale, bool& outAutoAlignSlope, bool& outMultiSelectMode) const {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    outRandomRotScale = m_randomRotScaleOnPlace;
    outAutoAlignSlope = m_autoAlignToSlope;
    outMultiSelectMode = m_multiSelectMode;
}

void MapEditorRuntime::SelectPropsByIds(const std::vector<uint32_t>& ids) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_selectedIds = ids;
    m_selectedPropId = 0;
    SanitizeSelectionLocked();
}

bool MapEditorRuntime::TogglePropSelection(uint32_t propId) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (propId == 0) return false;
    auto it = std::find(m_selectedIds.begin(), m_selectedIds.end(), propId);
    if (it != m_selectedIds.end()) {
        m_selectedIds.erase(it);
        if (m_selectedPropId == propId) {
            m_selectedPropId = m_selectedIds.empty() ? 0 : m_selectedIds.back();
        }
        return false;
    }
    for (const auto& p : m_props) {
        if (p.id == propId) {
            m_selectedIds.push_back(propId);
            m_selectedPropId = propId;
            return true;
        }
    }
    return false;
}

uint32_t MapEditorRuntime::SelectPropsInScreenRect(float minNormX, float minNormY,
                                                   float maxNormX, float maxNormY,
                                                   bool additive) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    float x0 = std::min(minNormX, maxNormX), x1 = std::max(minNormX, maxNormX);
    float y0 = std::min(minNormY, maxNormY), y1 = std::max(minNormY, maxNormY);

    float eye[3];
    std::array<float, 16> view, proj, vp;
    ComputeCameraVectorsLocked(eye, view, proj, vp);

    if (!additive) {
        m_selectedIds.clear();
        m_selectedPropId = 0;
    }

    uint32_t addedCount = 0;
    for (const auto& prop : m_props) {
        if (!prop.visible || prop.locked) continue;
        float cy = 1.0f;
        auto mIt = m_models.find(prop.assetId);
        if (mIt != m_models.end()) {
            cy = 0.5f * (mIt->second.model.minBounds[1] + mIt->second.model.maxBounds[1]) * prop.scale[1];
        }
        float wx = prop.pos[0], wy = prop.pos[1] + cy, wz = prop.pos[2];
        float clipX = vp[0] * wx + vp[4] * wy + vp[8]  * wz + vp[12];
        float clipY = vp[1] * wx + vp[5] * wy + vp[9]  * wz + vp[13];
        float clipW = vp[3] * wx + vp[7] * wy + vp[11] * wz + vp[15];
        if (clipW <= 0.05f) continue;

        float sx = (clipX / clipW) * 0.5f + 0.5f;
        float sy = 0.5f - (clipY / clipW) * 0.5f;
        if (sx >= x0 && sx <= x1 && sy >= y0 && sy <= y1) {
            if (!IsPropSelectedLocked(prop.id)) {
                m_selectedIds.push_back(prop.id);
                addedCount++;
            }
            m_selectedPropId = prop.id;
        }
    }
    return static_cast<uint32_t>(m_selectedIds.size());
}

void MapEditorRuntime::ClearPropSelection() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_selectedIds.clear();
    m_selectedPropId = 0;
}

std::vector<uint32_t> MapEditorRuntime::GetSelectedPropIds() const {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    return m_selectedIds;
}

int32_t MapEditorRuntime::DuplicateSelectedGroup(float offsetX, float offsetZ) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (m_selectedIds.empty()) return 0;

    auto beforeProps = m_props;
    uint32_t beforeSel = m_selectedPropId;
    auto beforeIds = m_selectedIds;

    std::vector<uint32_t> newIds;
    std::vector<PropInstance> clones;
    for (const auto& p : m_props) {
        if (!IsPropSelectedLocked(p.id)) continue;
        PropInstance copy = p;
        copy.id = m_nextPropId++;
        copy.parentId = 0;
        copy.name = p.name + "_Copy";
        copy.locked = false;
        copy.pos[0] += offsetX;
        copy.pos[2] += offsetZ;
        float minY = 0.0f;
        auto it = m_models.find(copy.assetId);
        if (it != m_models.end() && it->second.model.minBounds[1] < 0.0f) {
            minY = it->second.model.minBounds[1] * copy.scale[1];
        }
        copy.pos[1] = m_terrain.GetHeightAt(copy.pos[0], copy.pos[2]) - minY;
        newIds.push_back(copy.id);
        clones.push_back(std::move(copy));
    }

    if (clones.empty()) return 0;
    for (auto& c : clones) m_props.push_back(std::move(c));
    m_selectedIds = std::move(newIds);
    m_selectedPropId = m_selectedIds.back();
    RecordPropUndoLocked(std::move(beforeProps), beforeSel, std::move(beforeIds));
    return static_cast<int32_t>(m_selectedIds.size());
}

int32_t MapEditorRuntime::DeleteSelectedGroup() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (m_selectedIds.empty()) return 0;
    auto beforeProps = m_props;
    uint32_t beforeSel = m_selectedPropId;
    auto beforeIds = m_selectedIds;

    int32_t removed = 0;
    auto it = std::remove_if(m_props.begin(), m_props.end(), [&](const PropInstance& p) {
        if (IsPropSelectedLocked(p.id) && !p.locked) {
            removed++;
            return true;
        }
        return false;
    });
    if (removed == 0) return 0;
    m_props.erase(it, m_props.end());
    SanitizeSelectionLocked();
    RecordPropUndoLocked(std::move(beforeProps), beforeSel, std::move(beforeIds));
    return removed;
}

bool MapEditorRuntime::SnapSelectedPropsToTerrain(bool alignToSlope) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (m_selectedIds.empty()) return false;
    auto beforeProps = m_props;
    uint32_t beforeSel = m_selectedPropId;
    auto beforeIds = m_selectedIds;
    bool changed = false;

    for (auto& p : m_props) {
        if (!IsPropSelectedLocked(p.id) || p.locked) continue;
        float minY = 0.0f;
        auto it = m_models.find(p.assetId);
        if (it != m_models.end() && it->second.model.minBounds[1] < 0.0f) {
            minY = it->second.model.minBounds[1] * p.scale[1];
        }
        p.pos[1] = m_terrain.GetHeightAt(p.pos[0], p.pos[2]) - minY;
        if (alignToSlope) {
            AlignPropToTerrainNormalLocked(p);
        }
        changed = true;
    }
    if (changed) {
        RecordPropUndoLocked(std::move(beforeProps), beforeSel, std::move(beforeIds));
    }
    return changed;
}

bool MapEditorRuntime::RotateSelectedGroupY(float deltaDeg) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    float pivot[3];
    if (!ComputeSelectedGizmoPivotLocked(pivot, true)) return false;

    auto beforeProps = m_props;
    uint32_t beforeSel = m_selectedPropId;
    auto beforeIds = m_selectedIds;

    float rad = deltaDeg * kDegToRad;
    float c = std::cos(rad), s = std::sin(rad);
    for (auto& p : m_props) {
        if (!IsPropSelectedLocked(p.id) || p.locked) continue;
        float rx = p.pos[0] - pivot[0];
        float rz = p.pos[2] - pivot[2];
        p.pos[0] = pivot[0] + (rx * c - rz * s);
        p.pos[2] = pivot[2] + (rx * s + rz * c);
        p.rot[1] = std::fmod(p.rot[1] + deltaDeg + 360.0f, 360.0f);
    }
    RecordPropUndoLocked(std::move(beforeProps), beforeSel, std::move(beforeIds));
    return true;
}

bool MapEditorRuntime::ScaleSelectedGroup(float factor) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (factor < 0.05f || factor > 10.0f) return false;
    float pivot[3];
    if (!ComputeSelectedGizmoPivotLocked(pivot, true)) return false;

    auto beforeProps = m_props;
    uint32_t beforeSel = m_selectedPropId;
    auto beforeIds = m_selectedIds;

    for (auto& p : m_props) {
        if (!IsPropSelectedLocked(p.id) || p.locked) continue;
        for (int k = 0; k < 3; ++k) {
            p.scale[k] = std::clamp(p.scale[k] * factor, 0.1f, 25.0f);
        }
        if (m_selectedIds.size() > 1) {
            p.pos[0] = pivot[0] + (p.pos[0] - pivot[0]) * factor;
            p.pos[2] = pivot[2] + (p.pos[2] - pivot[2]) * factor;
        }
    }
    RecordPropUndoLocked(std::move(beforeProps), beforeSel, std::move(beforeIds));
    return true;
}

bool MapEditorRuntime::SaveSelectionAsPrefab(const std::string& prefabId, const std::string& prefabName) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (prefabId.empty() || m_selectedIds.empty()) return false;

    float cx = 0.0f, cz = 0.0f;
    int32_t cnt = 0;
    for (const auto& p : m_props) {
        if (IsPropSelectedLocked(p.id)) {
            cx += p.pos[0]; cz += p.pos[2]; cnt++;
        }
    }
    if (cnt == 0) return false;
    cx /= static_cast<float>(cnt);
    cz /= static_cast<float>(cnt);

    CompoundPrefab prefab;
    prefab.id = prefabId;
    prefab.name = prefabName.empty() ? prefabId : prefabName;
    for (const auto& p : m_props) {
        if (!IsPropSelectedLocked(p.id)) continue;
        CompoundPrefabItem item;
        item.assetId = p.assetId;
        item.name = p.name;
        item.category = p.category;
        float baseGround = m_terrain.GetHeightAt(p.pos[0], p.pos[2]);
        item.relPos[0] = p.pos[0] - cx;
        item.relPos[1] = p.pos[1] - baseGround;
        item.relPos[2] = p.pos[2] - cz;
        for (int k = 0; k < 3; ++k) {
            item.rot[k] = p.rot[k];
            item.scale[k] = p.scale[k];
        }
        prefab.items.push_back(std::move(item));
    }

    m_prefabs.erase(
        std::remove_if(m_prefabs.begin(), m_prefabs.end(),
                       [&](const CompoundPrefab& existing) { return existing.id == prefabId; }),
        m_prefabs.end());
    m_prefabs.push_back(std::move(prefab));
    return true;
}

int32_t MapEditorRuntime::PlacePrefabAt(const std::string& prefabId, float worldX, float worldZ) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    const CompoundPrefab* found = nullptr;
    for (const auto& pf : m_prefabs) {
        if (pf.id == prefabId) { found = &pf; break; }
    }
    if (!found || found->items.empty()) return 0;

    auto beforeProps = m_props;
    uint32_t beforeSel = m_selectedPropId;
    auto beforeIds = m_selectedIds;

    std::vector<uint32_t> spawnedIds;
    for (const auto& item : found->items) {
        if (m_models.find(item.assetId) == m_models.end()) continue;
        PropInstance inst;
        inst.id = m_nextPropId++;
        inst.assetId = item.assetId;
        inst.name = item.name + "_" + std::to_string(inst.id);
        inst.category = item.category;
        inst.pos[0] = worldX + item.relPos[0];
        inst.pos[2] = worldZ + item.relPos[2];
        inst.pos[1] = m_terrain.GetHeightAt(inst.pos[0], inst.pos[2]) + item.relPos[1];
        for (int k = 0; k < 3; ++k) {
            inst.rot[k] = item.rot[k];
            inst.scale[k] = item.scale[k];
        }
        m_props.push_back(inst);
        spawnedIds.push_back(inst.id);
    }
    if (spawnedIds.empty()) return 0;
    m_selectedIds = std::move(spawnedIds);
    m_selectedPropId = m_selectedIds.back();
    RecordPropUndoLocked(std::move(beforeProps), beforeSel, std::move(beforeIds));
    return static_cast<int32_t>(m_selectedIds.size());
}

std::vector<CompoundPrefab> MapEditorRuntime::GetPrefabs() const {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    return m_prefabs;
}

void MapEditorRuntime::RestorePrefabs(const std::vector<CompoundPrefab>& prefabs) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_prefabs = prefabs;
}

bool MapEditorRuntime::DeletePrefab(const std::string& prefabId) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    auto beforeSize = m_prefabs.size();
    m_prefabs.erase(
        std::remove_if(m_prefabs.begin(), m_prefabs.end(),
                       [&](const CompoundPrefab& p) { return p.id == prefabId; }),
        m_prefabs.end());
    return m_prefabs.size() != beforeSize;
}

std::vector<PropInstance> MapEditorRuntime::GetAllProps() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    return m_props;
}

bool MapEditorRuntime::GetPropById(uint32_t propId, PropInstance& outProp) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    for (const auto& p : m_props) {
        if (p.id == propId) { outProp = p; return true; }
    }
    return false;
}

void MapEditorRuntime::ClearAllProps() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_props.clear();
    m_selectedIds.clear();
    m_selectedPropId = 0;
}

void MapEditorRuntime::RestorePropsFromList(const std::vector<PropInstance>& props) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_props = props;
    uint32_t maxId = 0;
    for (const auto& p : m_props) maxId = std::max(maxId, p.id);
    m_nextPropId = maxId + 1;
    SetSingleSelectedIdLocked(m_props.empty() ? 0 : m_props.front().id);
}

bool MapEditorRuntime::ExportCompactTerrainState(int32_t gridRes, int32_t splatRes,
                                                 std::vector<uint16_t>& outHeights,
                                                 std::vector<uint8_t>& outSplats,
                                                 float& outWorldSize, float& outMinH, float& outMaxH) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    outWorldSize = m_terrain.GetWorldSizeMeters();
    outMinH = m_terrain.GetMapConfig().minHeight;
    outMaxH = m_terrain.GetMapConfig().maxHeight;
    return m_terrain.ExportCompactState(gridRes, splatRes, outHeights, outSplats);
}

bool MapEditorRuntime::ImportCompactTerrainState(int32_t gridRes, int32_t splatRes,
                                                 const uint16_t* heights, size_t heightCount,
                                                 const uint8_t* splats, size_t splatBytes,
                                                 float worldSize, float minH, float maxH) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    bool ok = m_terrain.ImportCompactState(gridRes, splatRes, heights, heightCount, splats, splatBytes, worldSize, minH, maxH);
    if (ok) { m_undoTimeline.clear(); m_redoTimeline.clear(); }
    return ok;
}

void MapEditorRuntime::BuildSceneExportPayloadLocked(
    std::vector<terrain::TerrainWorld::ExportSubMeshData>& outAssets,
    std::vector<terrain::TerrainWorld::ExportPropInstanceRef>& outInstances) const {
    outAssets.clear();
    outInstances.clear();

    std::unordered_map<std::string, int32_t> assetIdxMap;
    for (const auto& prop : m_props) {
        if (!prop.visible) continue;
        if (prop.assetId.rfind("marker_", 0) == 0) continue; // Editor-only pins stored in JSON
        auto mIt = m_models.find(prop.assetId);
        if (mIt == m_models.end() || !mIt->second.model.valid || mIt->second.model.meshes.empty()) continue;

        int32_t assetIdx = -1;
        auto found = assetIdxMap.find(prop.assetId);
        if (found != assetIdxMap.end()) {
            assetIdx = found->second;
        } else {
            const auto& mdl = mIt->second.model;
            terrain::TerrainWorld::ExportSubMeshData combined;
            combined.name = mIt->second.displayName.empty() ? prop.assetId : mIt->second.displayName;
            for (int c = 0; c < 4; ++c) {
                combined.baseColor[c] = mdl.meshes.front().material.baseColor[c];
            }
            std::vector<std::array<float, 16>> nodeWorldMats;
            if (!mdl.nodes.empty()) {
                mdl.EvaluateNodeTransforms(-1, 0.0f, nodeWorldMats);
            }

            for (const auto& mesh : mdl.meshes) {
                if (mesh.vertices.empty() || mesh.indices.empty()) continue;
                std::array<float, 16> nm = IdentityMat4();
                if (mesh.nodeIndex >= 0 && static_cast<size_t>(mesh.nodeIndex) < nodeWorldMats.size()) {
                    nm = nodeWorldMats[static_cast<size_t>(mesh.nodeIndex)];
                }
                uint32_t vBase = static_cast<uint32_t>(combined.positions.size() / 3);
                bool hasVCol = (mesh.colors.size() == mesh.vertices.size());
                for (size_t vi = 0; vi < mesh.vertices.size(); ++vi) {
                    const auto& vert = mesh.vertices[vi];
                    const float* p = vert.position;
                    const float* n = vert.normal;
                    combined.positions.push_back(nm[0] * p[0] + nm[4] * p[1] + nm[8]  * p[2] + nm[12]);
                    combined.positions.push_back(nm[1] * p[0] + nm[5] * p[1] + nm[9]  * p[2] + nm[13]);
                    combined.positions.push_back(nm[2] * p[0] + nm[6] * p[1] + nm[10] * p[2] + nm[14]);

                    float nx = nm[0] * n[0] + nm[4] * n[1] + nm[8]  * n[2];
                    float ny = nm[1] * n[0] + nm[5] * n[1] + nm[9]  * n[2];
                    float nz = nm[2] * n[0] + nm[6] * n[1] + nm[10] * n[2];
                    float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
                    if (nl > 1e-5f) { nx /= nl; ny /= nl; nz /= nl; }
                    else { nx = 0.0f; ny = 1.0f; nz = 0.0f; }
                    combined.normals.push_back(nx);
                    combined.normals.push_back(ny);
                    combined.normals.push_back(nz);

                    combined.uvs.push_back(vert.uv[0]);
                    combined.uvs.push_back(vert.uv[1]);

                    if (hasVCol) {
                        combined.colors.push_back(mesh.colors[vi][0] * mesh.material.baseColor[0]);
                        combined.colors.push_back(mesh.colors[vi][1] * mesh.material.baseColor[1]);
                        combined.colors.push_back(mesh.colors[vi][2] * mesh.material.baseColor[2]);
                        combined.colors.push_back(mesh.colors[vi][3] * mesh.material.baseColor[3]);
                    } else {
                        combined.colors.push_back(mesh.material.baseColor[0]);
                        combined.colors.push_back(mesh.material.baseColor[1]);
                        combined.colors.push_back(mesh.material.baseColor[2]);
                        combined.colors.push_back(mesh.material.baseColor[3]);
                    }
                }
                for (uint32_t idx : mesh.indices) {
                    if (idx < mesh.vertices.size()) {
                        combined.indices.push_back(vBase + idx);
                    }
                }
            }

            if (combined.positions.empty() || combined.indices.empty()) continue;
            assetIdx = static_cast<int32_t>(outAssets.size());
            assetIdxMap[prop.assetId] = assetIdx;
            outAssets.push_back(std::move(combined));
        }

        terrain::TerrainWorld::ExportPropInstanceRef inst;
        inst.name = prop.name;
        inst.assetIndex = assetIdx;
        for (int k = 0; k < 3; ++k) {
            inst.pos[k] = prop.pos[k];
            inst.rotDeg[k] = prop.rot[k];
            inst.scale[k] = prop.scale[k];
        }
        outInstances.push_back(std::move(inst));
    }

    // Include Road Spline ribbons in Scene Export when roads exist
    if (!m_roads.empty()) {
        terrain::TerrainWorld::ExportSubMeshData roadMesh;
        roadMesh.name = "RoadNetwork";
        roadMesh.baseColor[0] = 0.22f; roadMesh.baseColor[1] = 0.23f; roadMesh.baseColor[2] = 0.26f; roadMesh.baseColor[3] = 1.0f;
        for (const auto& road : m_roads) {
            if (road.points.size() < 2) continue;
            auto dense = terrain::TerrainWorld::SampleCatmullRomSpline(road.points, 12);
            if (dense.size() < 2) continue;
            float halfW = std::clamp(road.widthMeters, 2.0f, 40.0f) * 0.5f;
            uint32_t vBase = static_cast<uint32_t>(roadMesh.positions.size() / 3);
            for (size_t i = 0; i < dense.size(); ++i) {
                float tx = (i + 1 < dense.size()) ? (dense[i + 1].x - dense[i].x) : (dense[i].x - dense[i - 1].x);
                float tz = (i + 1 < dense.size()) ? (dense[i + 1].z - dense[i].z) : (dense[i].z - dense[i - 1].z);
                float tl = std::sqrt(tx * tx + tz * tz);
                if (tl < 1e-4f) { tx = 1.0f; tz = 0.0f; tl = 1.0f; }
                float rx = -tz / tl, rz = tx / tl;
                float lx = dense[i].x - rx * halfW, lz = dense[i].z - rz * halfW;
                float rpx = dense[i].x + rx * halfW, rpz = dense[i].z + rz * halfW;
                float ly = m_terrain.GetHeightAt(lx, lz) + 0.22f;
                float ry = m_terrain.GetHeightAt(rpx, rpz) + 0.22f;
                float uStep = static_cast<float>(i) * 0.25f;

                roadMesh.positions.push_back(lx); roadMesh.positions.push_back(ly); roadMesh.positions.push_back(lz);
                roadMesh.normals.push_back(0.0f); roadMesh.normals.push_back(1.0f); roadMesh.normals.push_back(0.0f);
                roadMesh.uvs.push_back(0.0f); roadMesh.uvs.push_back(uStep);
                roadMesh.colors.push_back(0.22f); roadMesh.colors.push_back(0.23f); roadMesh.colors.push_back(0.26f); roadMesh.colors.push_back(1.0f);

                roadMesh.positions.push_back(rpx); roadMesh.positions.push_back(ry); roadMesh.positions.push_back(rpz);
                roadMesh.normals.push_back(0.0f); roadMesh.normals.push_back(1.0f); roadMesh.normals.push_back(0.0f);
                roadMesh.uvs.push_back(1.0f); roadMesh.uvs.push_back(uStep);
                roadMesh.colors.push_back(0.22f); roadMesh.colors.push_back(0.23f); roadMesh.colors.push_back(0.26f); roadMesh.colors.push_back(1.0f);

                if (i + 1 < dense.size()) {
                    uint32_t row0 = vBase + static_cast<uint32_t>(i * 2);
                    uint32_t row1 = row0 + 2;
                    roadMesh.indices.push_back(row0); roadMesh.indices.push_back(row1); roadMesh.indices.push_back(row0 + 1);
                    roadMesh.indices.push_back(row0 + 1); roadMesh.indices.push_back(row1); roadMesh.indices.push_back(row1 + 1);
                }
            }
        }
        if (!roadMesh.positions.empty() && !roadMesh.indices.empty()) {
            int32_t rIdx = static_cast<int32_t>(outAssets.size());
            outAssets.push_back(std::move(roadMesh));
            terrain::TerrainWorld::ExportPropInstanceRef rInst;
            rInst.name = "RoadNetwork";
            rInst.assetIndex = rIdx;
            outInstances.push_back(std::move(rInst));
        }
    }
}

bool MapEditorRuntime::ExportTerrainObj(const std::string& path, int32_t lodStep, bool includeVertexColors) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    std::vector<terrain::TerrainWorld::ExportSubMeshData> assets;
    std::vector<terrain::TerrainWorld::ExportPropInstanceRef> instances;
    BuildSceneExportPayloadLocked(assets, instances);
    return m_terrain.ExportSceneObj(path, lodStep, includeVertexColors, assets, instances);
}

bool MapEditorRuntime::ExportTerrainGlb(const std::string& path, int32_t lodStep, bool includeVertexColors) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    std::vector<terrain::TerrainWorld::ExportSubMeshData> assets;
    std::vector<terrain::TerrainWorld::ExportPropInstanceRef> instances;
    BuildSceneExportPayloadLocked(assets, instances);
    return m_terrain.ExportSceneGlb(path, lodStep, includeVertexColors, assets, instances);
}

void MapEditorRuntime::SetScatterSettings(const std::vector<std::string>& assetIds, float density,
                                          bool randomScale, bool randomRot,
                                          float minScale, float maxScale) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    std::vector<std::string> valid;
    for (const auto& id : assetIds) {
        if (m_models.find(id) != m_models.end()) valid.push_back(id);
    }
    if (valid.empty()) valid.push_back("grass");
    m_scatterAssets = std::move(valid);
    m_scatterDensity = std::clamp(density, 0.05f, 1.0f);
    m_scatterRandomScale = randomScale;
    m_scatterRandomRot = randomRot;
    m_scatterMinScale = std::clamp(minScale, 0.25f, 5.0f);
    m_scatterMaxScale = std::clamp(std::max(m_scatterMinScale + 0.05f, maxScale), 0.35f, 6.0f);
}

int32_t MapEditorRuntime::ApplyScatterAt(float worldX, float worldZ, bool pushUndoSnapshot) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (m_scatterAssets.empty()) return 0;

    const size_t maxProps = m_perf.lowRamSafeMode ? 1200 : 3500;
    if (m_props.size() >= maxProps) return 0;

    float ws = m_terrain.GetWorldSizeMeters();
    float radius = std::clamp(m_brush.radiusMeters, 3.0f, 250.0f);
    int32_t targetCount = std::clamp(
        static_cast<int32_t>(std::round(m_scatterDensity * std::sqrt(radius) * 1.45f)),
        1, 14
    );
    float minSpacing = std::max(1.8f, radius * (0.42f - 0.30f * m_scatterDensity));
    float minSpSq = minSpacing * minSpacing;

    std::vector<PropInstance> beforeProps;
    uint32_t beforeSel = m_selectedPropId;
    std::vector<uint32_t> beforeSelIds;
    if (pushUndoSnapshot) {
        beforeProps = m_props;
        beforeSelIds = m_selectedIds;
    }

    int32_t placed = 0;
    const int32_t maxAttempts = targetCount * 3;
    for (int32_t attempt = 0; attempt < maxAttempts && placed < targetCount; ++attempt) {
        if (m_props.size() >= maxProps) break;

        float angle = NextRand01Locked() * 2.0f * kPi;
        float dist = std::sqrt(NextRand01Locked()) * radius;
        float px = std::clamp(worldX + std::cos(angle) * dist, 1.0f, ws - 1.0f);
        float pz = std::clamp(worldZ + std::sin(angle) * dist, 1.0f, ws - 1.0f);

        bool tooClose = false;
        for (const auto& existing : m_props) {
            float ex = existing.pos[0] - px;
            float ez = existing.pos[2] - pz;
            if ((ex * ex + ez * ez) < minSpSq) {
                tooClose = true;
                break;
            }
        }
        if (tooClose) continue;

        size_t pickIdx = static_cast<size_t>(NextRand01Locked() * m_scatterAssets.size()) % m_scatterAssets.size();
        const std::string& assetId = m_scatterAssets[pickIdx];
        auto it = m_models.find(assetId);
        if (it == m_models.end()) continue;

        float baseScale = (assetId == "grass" || assetId == "tree" || assetId == "rock") ? 2.0f : 1.0f;
        if (assetId.rfind("custom_", 0) == 0 && it->second.model.boundingRadius > 0.01f) {
            if (it->second.model.boundingRadius > 60.0f) baseScale = 10.0f / it->second.model.boundingRadius;
            else if (it->second.model.boundingRadius < 0.3f) baseScale = 2.5f / it->second.model.boundingRadius;
        }
        float sc = baseScale;
        if (m_scatterRandomScale) {
            sc *= (m_scatterMinScale + NextRand01Locked() * (m_scatterMaxScale - m_scatterMinScale));
        }

        PropInstance inst;
        inst.id = m_nextPropId++;
        inst.assetId = assetId;
        inst.name = it->second.displayName + "_" + std::to_string(inst.id);
        inst.category = InferCategoryForAsset(assetId);
        float groundY = m_terrain.GetHeightAt(px, pz);
        float minY = it->second.model.minBounds[1];
        inst.pos[0] = px;
        inst.pos[1] = groundY - (minY < 0.0f ? minY * sc : 0.0f);
        inst.pos[2] = pz;
        inst.rot[1] = m_scatterRandomRot ? (NextRand01Locked() * 360.0f) : 0.0f;
        inst.scale[0] = inst.scale[1] = inst.scale[2] = sc;
        if (m_autoAlignToSlope) {
            AlignPropToTerrainNormalLocked(inst);
        }

        m_props.push_back(inst);
        placed++;
    }

    if (pushUndoSnapshot && placed > 0) {
        RecordPropUndoLocked(std::move(beforeProps), beforeSel, std::move(beforeSelIds));
    }
    return placed;
}

void MapEditorRuntime::SetActiveMarkerAsset(const std::string& assetId) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (m_models.find(assetId) != m_models.end()) {
        m_activeMarkerAsset = assetId;
    }
}

bool MapEditorRuntime::GetModelPreviewTriangles(const std::string& assetId, int32_t maxTris,
                                                std::vector<float>& outTriData) const {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    outTriData.clear();
    auto it = m_models.find(assetId);
    if (it == m_models.end()) return false;

    const auto& model = it->second.model;
    if (!model.valid || model.meshes.empty()) return false;

    int32_t limit = std::clamp(maxTris, 16, 160);
    uint32_t totalTris = 0;
    for (const auto& mesh : model.meshes) {
        totalTris += static_cast<uint32_t>(mesh.indices.size() / 3);
    }
    if (totalTris == 0) return false;

    std::vector<std::array<float, 16>> nodeWorldMats;
    if (!model.nodes.empty()) {
        model.EvaluateNodeTransforms(-1, 0.0f, nodeWorldMats);
    }

    float cx = 0.5f * (model.minBounds[0] + model.maxBounds[0]);
    float cy = 0.5f * (model.minBounds[1] + model.maxBounds[1]);
    float cz = 0.5f * (model.minBounds[2] + model.maxBounds[2]);
    float ex = std::max(0.01f, model.maxBounds[0] - model.minBounds[0]);
    float ey = std::max(0.01f, model.maxBounds[1] - model.minBounds[1]);
    float ez = std::max(0.01f, model.maxBounds[2] - model.minBounds[2]);
    float invHalfExtent = 2.0f / std::max({ex, ey, ez});

    auto xformPt = [](const std::array<float, 16>& m, const float p[3], float out[3]) {
        out[0] = m[0] * p[0] + m[4] * p[1] + m[8]  * p[2] + m[12];
        out[1] = m[1] * p[0] + m[5] * p[1] + m[9]  * p[2] + m[13];
        out[2] = m[2] * p[0] + m[6] * p[1] + m[10] * p[2] + m[14];
    };

    const uint32_t stride = std::max<uint32_t>(1, totalTris / static_cast<uint32_t>(limit));
    outTriData.reserve(static_cast<size_t>(limit) * 12);

    uint32_t globalTriIdx = 0;
    for (const auto& mesh : model.meshes) {
        std::array<float, 16> nm = IdentityMat4();
        if (mesh.nodeIndex >= 0 && static_cast<size_t>(mesh.nodeIndex) < nodeWorldMats.size()) {
            nm = nodeWorldMats[static_cast<size_t>(mesh.nodeIndex)];
        }
        const bool hasVCol = (mesh.colors.size() == mesh.vertices.size());
        const size_t triCount = mesh.indices.size() / 3;
        for (size_t t = 0; t < triCount; ++t, ++globalTriIdx) {
            if ((globalTriIdx % stride) != 0) continue;
            if (static_cast<int32_t>(outTriData.size() / 12) >= limit) break;

            uint32_t i0 = mesh.indices[t * 3 + 0];
            uint32_t i1 = mesh.indices[t * 3 + 1];
            uint32_t i2 = mesh.indices[t * 3 + 2];
            if (i0 >= mesh.vertices.size() || i1 >= mesh.vertices.size() || i2 >= mesh.vertices.size()) {
                continue;
            }

            float p0[3], p1[3], p2[3];
            xformPt(nm, mesh.vertices[i0].position, p0);
            xformPt(nm, mesh.vertices[i1].position, p1);
            xformPt(nm, mesh.vertices[i2].position, p2);

            float ux = p1[0] - p0[0], uy = p1[1] - p0[1], uz = p1[2] - p0[2];
            float vx = p2[0] - p0[0], vy = p2[1] - p0[1], vz = p2[2] - p0[2];
            float nx = uy * vz - uz * vy;
            float ny = uz * vx - ux * vz;
            float nz = ux * vy - uy * vx;
            float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
            if (nl > 1e-6f) { nx /= nl; ny /= nl; nz /= nl; }
            else { nx = 0.0f; ny = 1.0f; nz = 0.0f; }

            float keyDot = std::max(0.0f, nx * 0.50f + ny * 0.78f + nz * 0.38f);
            float shade = 0.38f + 0.62f * keyDot;

            float baseR = mesh.material.baseColor[0];
            float baseG = mesh.material.baseColor[1];
            float baseB = mesh.material.baseColor[2];
            if (hasVCol) {
                baseR = (mesh.colors[i0][0] + mesh.colors[i1][0] + mesh.colors[i2][0]) / 3.0f;
                baseG = (mesh.colors[i0][1] + mesh.colors[i1][1] + mesh.colors[i2][1]) / 3.0f;
                baseB = (mesh.colors[i0][2] + mesh.colors[i1][2] + mesh.colors[i2][2]) / 3.0f;
            }

            auto emitPt = [&](const float p[3]) {
                outTriData.push_back((p[0] - cx) * invHalfExtent);
                outTriData.push_back((p[1] - cy) * invHalfExtent);
                outTriData.push_back((p[2] - cz) * invHalfExtent);
            };
            emitPt(p0);
            emitPt(p1);
            emitPt(p2);
            outTriData.push_back(std::clamp(baseR * shade, 0.0f, 1.0f));
            outTriData.push_back(std::clamp(baseG * shade, 0.0f, 1.0f));
            outTriData.push_back(std::clamp(baseB * shade, 0.0f, 1.0f));
        }
    }
    return !outTriData.empty();
}

void MapEditorRuntime::SetWalkMode(bool enabled, bool thirdPerson) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (enabled && !m_walkModeActive) {
        m_savedCamTarget[0] = m_camTarget[0];
        m_savedCamTarget[1] = m_camTarget[1];
        m_savedCamTarget[2] = m_camTarget[2];
        m_savedCamYawDeg = m_camYawDeg;
        m_savedCamPitchDeg = m_camPitchDeg;
        m_savedCamDist = m_camDist;

        float ws = m_terrain.GetWorldSizeMeters();
        float startX = std::clamp(m_camTarget[0], 4.0f, ws - 4.0f);
        float startZ = std::clamp(m_camTarget[2], 4.0f, ws - 4.0f);
        float groundY = m_terrain.GetHeightAt(startX, startZ);
        if (m_waterEnabled && groundY < m_waterLevelMeters - 0.5f) {
            groundY = m_waterLevelMeters - 0.5f;
        }
        m_walkPos[0] = startX;
        m_walkPos[1] = groundY;
        m_walkPos[2] = startZ;
        m_walkMoveActivity = 0.0f;
        m_walkModeActive = true;
        m_walkThirdPerson = thirdPerson;
        m_camPitchDeg = thirdPerson ? 18.0f : -2.0f;
        if (thirdPerson) m_camDist = 11.0f;
    } else if (enabled && m_walkModeActive) {
        if (m_walkThirdPerson != thirdPerson) {
            m_walkThirdPerson = thirdPerson;
            m_camPitchDeg = thirdPerson ? 18.0f : -2.0f;
            if (thirdPerson) m_camDist = 11.0f;
        }
    } else if (!enabled && m_walkModeActive) {
        m_walkModeActive = false;
        m_camTarget[0] = m_savedCamTarget[0];
        m_camTarget[1] = m_savedCamTarget[1];
        m_camTarget[2] = m_savedCamTarget[2];
        m_camYawDeg = m_savedCamYawDeg;
        m_camPitchDeg = std::clamp(m_savedCamPitchDeg, 3.0f, 88.0f);
        m_camDist = std::clamp(m_savedCamDist, 0.8f, 4800.0f);
    }
}

void MapEditorRuntime::WalkMoveInput(float strafeX, float forwardY, float speedMps, float deltaTime) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (!m_walkModeActive) return;
    float mag = std::sqrt(strafeX * strafeX + forwardY * forwardY);
    if (mag < 0.03f) return;

    float sx = strafeX, fy = forwardY;
    if (mag > 1.0f) { sx /= mag; fy /= mag; mag = 1.0f; }

    float yawRad = m_camYawDeg * kDegToRad;
    float fwdX = -std::sin(yawRad);
    float fwdZ = -std::cos(yawRad);
    float rightX = std::cos(yawRad);
    float rightZ = -std::sin(yawRad);

    float dt = std::clamp(deltaTime, 0.005f, 0.1f);
    float step = std::clamp(speedMps, 2.0f, 80.0f) * dt;
    float ws = m_terrain.GetWorldSizeMeters();

    float curX = m_walkPos[0];
    float curZ = m_walkPos[2];
    float curY = m_terrain.GetHeightAt(curX, curZ);

    float candX = std::clamp(curX + (rightX * sx + fwdX * fy) * step, 2.0f, ws - 2.0f);
    float candZ = std::clamp(curZ + (rightZ * sx + fwdZ * fy) * step, 2.0f, ws - 2.0f);
    float candY = m_terrain.GetHeightAt(candX, candZ);

    // Respect steep cliff slopes based on collision slope threshold when moving uphill
    float horizDist = std::max(0.01f, std::hypot(candX - curX, candZ - curZ));
    float slopeDeg = std::atan2(std::max(0.0f, candY - curY), horizDist) / kDegToRad;
    float climbLimit = std::clamp(m_visual.maxWalkableSlopeDeg + 12.0f, 35.0f, 75.0f);
    if (slopeDeg <= climbLimit) {
        m_walkPos[0] = candX;
        m_walkPos[2] = candZ;
        if (m_waterEnabled && candY < m_waterLevelMeters - 0.5f) {
            candY = m_waterLevelMeters - 0.5f;
        }
        m_walkPos[1] = candY;
    } else {
        // Wall slide X then Z cleanly
        float tryX = std::clamp(curX + (rightX * sx + fwdX * fy) * step * 0.65f, 2.0f, ws - 2.0f);
        float yX = m_terrain.GetHeightAt(tryX, curZ);
        if (std::atan2(std::max(0.0f, yX - curY), std::max(0.01f, std::abs(tryX - curX))) / kDegToRad <= climbLimit) {
            m_walkPos[0] = tryX;
            m_walkPos[1] = m_waterEnabled ? std::max(yX, m_waterLevelMeters - 0.5f) : yX;
        }
    }
    m_walkMoveActivity = mag;
}

void MapEditorRuntime::GetWalkPlayerPos(float outPos[4]) const {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    outPos[0] = m_walkPos[0];
    outPos[1] = m_walkPos[1];
    outPos[2] = m_walkPos[2];
    outPos[3] = m_camYawDeg;
}

} // namespace qivforge::mapeditor
