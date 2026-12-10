// ============================================================================
//  GpuParticles — C++ / OpenGL ES 3.0 zarracha dvigateli
//  JNI sinf : uz.dev.gpuparticles.NativeEngine   (Kotlin object)
//  Kutubxona: libnative-lib.so                   (CMake target: native-lib)
//
//  50 000 zarracha = 1 draw call. SoA + LUT trig + divergence-free 3D oqim.
//  Rejimler: 0 = Gravitatsiya, 1 = Portlash, 2 = 3D Galaktika.
// ============================================================================
#include <jni.h>
#include <android/log.h>
#include <GLES3/gl3.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#define LOG_TAG "GpuParticles"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace {

constexpr int   kMaxParticles  = 50000;
constexpr int   kMaxTouch      = 5;
constexpr float kMaxSpeed      = 60.0f;
constexpr float kFov           = 0.95f;   // ~54.4 daraja
constexpr int   kModeGravity   = 0;
constexpr int   kModeExplosion = 1;
constexpr int   kModeGalaxy    = 2;

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline int   clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

// ---------------------------------------------------------------- trig LUT
constexpr int kLut = 4096;
float gSin[kLut + 1];
bool  gLutReady = false;

void initLut() {
    if (gLutReady) return;
    const double twoPi = 6.283185307179586;
    for (int i = 0; i <= kLut; ++i) {
        gSin[i] = static_cast<float>(std::sin(static_cast<double>(i) * (twoPi / kLut)));
    }
    gLutReady = true;
}

inline float fsin(float x) {
    const float k = static_cast<float>(kLut) / 6.28318530718f;
    float t = x * k;
    int   i = static_cast<int>(t);
    float f = t - static_cast<float>(i);
    int   idx = i & (kLut - 1);
    return gSin[idx] + (gSin[idx + 1] - gSin[idx]) * f;
}

// ---------------------------------------------------------------- tez RNG
struct Rng {
    uint32_t s;
    inline float next() {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return static_cast<float>(s & 0xFFFFFFu) * (1.0f / 16777216.0f);
    }
    inline float sym() { return next() * 2.0f - 1.0f; }
};

// ---------------------------------------------------------------- 3D matematika
struct V3 { float x, y, z; };

inline V3 operator+(V3 a, V3 b) { return V3{a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return V3{a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, float s) { return V3{a.x * s, a.y * s, a.z * s}; }
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) {
    return V3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline V3 normalize(V3 a) {
    float l = std::sqrt(dot(a, a));
    return l > 1e-6f ? a * (1.0f / l) : V3{0.0f, 0.0f, 0.0f};
}

struct M4 { float m[16]; };

M4 matMul(const M4& a, const M4& b) {
    M4 r{};
    for (int c = 0; c < 4; ++c) {
        for (int i = 0; i < 4; ++i) {
            float s = 0.0f;
            for (int k = 0; k < 4; ++k) s += a.m[k * 4 + i] * b.m[c * 4 + k];
            r.m[c * 4 + i] = s;
        }
    }
    return r;
}

M4 perspective(float fovY, float aspect, float nearZ, float farZ) {
    float t = 1.0f / std::tan(fovY * 0.5f);
    M4 r{};
    r.m[0]  = t / aspect;
    r.m[5]  = t;
    r.m[10] = (farZ + nearZ) / (nearZ - farZ);
    r.m[11] = -1.0f;
    r.m[14] = (2.0f * farZ * nearZ) / (nearZ - farZ);
    return r;
}

M4 lookAt(const V3& eye, const V3& center, const V3& upHint) {
    V3 f = normalize(center - eye);
    V3 s = normalize(cross(f, upHint));
    V3 u = cross(s, f);
    M4 r{};
    r.m[0] = s.x;  r.m[4] = s.y;  r.m[8]  = s.z;  r.m[12] = -dot(s, eye);
    r.m[1] = u.x;  r.m[5] = u.y;  r.m[9]  = u.z;  r.m[13] = -dot(u, eye);
    r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z; r.m[14] = dot(f, eye);
    r.m[15] = 1.0f;
    return r;
}

// ---------------------------------------------------------------- shaderlar
// Toza GLSL ES 3.00: attribute/varying/gl_FragColor YO'Q, discard YO'Q,
// precision aniq, barcha in/out location bilan. Mali / Adreno / PowerVR mos.
const char* kParticleVS = R"GLSL(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 1) in float aSpeed;
uniform mat4 uViewProj;
uniform float uPointScale;
uniform float uPointMin;
uniform float uPointMax;
uniform float uSpeedScale;
out float vSpeed;
out float vFade;
void main() {
    vec4 clip = uViewProj * vec4(aPos, 1.0);
    gl_Position = clip;
    float w = max(clip.w, 0.05);
    gl_PointSize = clamp(uPointScale / w, uPointMin, uPointMax);
    vSpeed = clamp(aSpeed * uSpeedScale, 0.0, 1.0);
    vFade = clamp(1.7 - w * 0.024, 0.20, 1.0);
}
)GLSL";

const char* kParticleFS = R"GLSL(#version 300 es
precision highp float;
in float vSpeed;
in float vFade;
out vec4 fragColor;
void main() {
    vec2 d = gl_PointCoord * 2.0 - 1.0;
    float r2 = dot(d, d);
    float m = max(0.0, 1.0 - r2);
    float glow = m * m * (0.55 + 0.45 * m);
    vec3 c1 = vec3(0.10, 0.70, 1.00);
    vec3 c2 = vec3(0.60, 0.30, 1.00);
    vec3 c3 = vec3(1.00, 0.25, 0.70);
    vec3 c4 = vec3(1.00, 0.95, 0.85);
    vec3 col = mix(c1, c2, smoothstep(0.0, 0.35, vSpeed));
    col = mix(col, c3, smoothstep(0.35, 0.70, vSpeed));
    col = mix(col, c4, smoothstep(0.70, 1.00, vSpeed));
    float a = glow * vFade;
    fragColor = vec4(col * a, a);
}
)GLSL";

GLuint compileShader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        GLsizei n = 0;
        glGetShaderInfoLog(s, sizeof(log), &n, log);
        LOGE("Shader compile xato: %s", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

GLuint linkProgram(const char* vsSrc, const char* fsSrc) {
    GLuint vs = compileShader(GL_VERTEX_SHADER, vsSrc);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, fsSrc);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        GLsizei n = 0;
        glGetProgramInfoLog(p, sizeof(log), &n, log);
        LOGE("Program link xato: %s", log);
        glDeleteProgram(p);
        return 0;
    }
    return p;
}

// ---------------------------------------------------------------- dvigatel holati
struct Touch {
    bool  active = false;
    int   id = -1;
    float sign = 1.0f;
    V3    p{0.0f, 0.0f, 0.0f};
};

struct Engine {
    int   w = 1, h = 1;
    float aspect = 1.0f;
    float camDist = 32.0f;
    V3    bound{11.0f, 11.0f, 11.0f};

    GLuint prog = 0, vao = 0, vbo = 0;
    GLint  uViewProj = -1, uPointScale = -1, uPointMin = -1, uPointMax = -1, uSpeedScale = -1;
    float  pointMin = 1.0f, pointMax = 64.0f;

    std::vector<float> px, py, pz, vx, vy, vz, gpu;
    int active = kMaxParticles;

    Touch touch[kMaxTouch];
    bool  anyTouch = false;

    M4 viewProj{};
    V3 eye{0.0f, 0.0f, 32.0f}, fwd{0.0f, 0.0f, -1.0f}, right{1.0f, 0.0f, 0.0f}, up{0.0f, 1.0f, 0.0f};

    float time = 0.0f;
    float lastBlast = 0.0f;

    std::chrono::steady_clock::time_point last{};
    bool  haveLast = false;
    float emaFrame = 16.7f, emaCpu = 2.0f;
    long  frames = 0;

    std::atomic<int>  mode{kModeGravity};
    std::atomic<int>  pendingMode{-1};
    std::atomic<bool> paused{false};

    std::atomic<float> fps{0.0f};
    std::atomic<float> frameMs{0.0f};
    std::atomic<float> cpuMs{0.0f};
    std::atomic<float> activeOut{0.0f};
    std::atomic<float> modeOut{0.0f};

    bool ok = false;
};

Engine*     gEngine = nullptr;
std::mutex  gInfoMutex;
std::string gInfo = "GPU: kutilmoqda...";

// ---------------------------------------------------------------- boshlang'ich holat
inline void put(Engine& e, int i, float x, float y, float z, float ux, float uy, float uz) {
    e.px[i] = x; e.py[i] = y; e.pz[i] = z;
    e.vx[i] = ux; e.vy[i] = uy; e.vz[i] = uz;
    int o = i * 4;
    e.gpu[o] = x; e.gpu[o + 1] = y; e.gpu[o + 2] = z; e.gpu[o + 3] = 0.0f;
}

void seedGravity(Engine& e) {
    Rng rng{20260410u};
    for (int i = 0; i < kMaxParticles; ++i) {
        put(e, i,
            rng.sym() * e.bound.x * 0.95f,
            rng.sym() * e.bound.y * 0.95f,
            rng.sym() * e.bound.z * 0.95f,
            rng.sym() * 2.0f, rng.sym() * 2.0f, rng.sym() * 2.0f);
    }
}

void seedExplosion(Engine& e) {
    Rng rng{777001u};
    for (int i = 0; i < kMaxParticles; ++i) {
        float th = rng.next() * 6.2831853f;
        float ph = std::acos(clampf(rng.sym(), -1.0f, 1.0f));
        float r  = 0.6f + rng.next() * 2.4f;
        float sx = std::sin(ph) * std::cos(th);
        float sy = std::cos(ph);
        float sz = std::sin(ph) * std::sin(th);
        put(e, i, sx * r, sy * r, sz * r, sx * 3.0f, sy * 3.0f, sz * 3.0f);
    }
}

void seedGalaxy(Engine& e) {
    Rng rng{987654321u};
    for (int i = 0; i < kMaxParticles; ++i) {
        float r = 1.6f + std::sqrt(rng.next()) * 9.0f;
        float arm = (i & 1) ? 3.14159265f : 0.0f;
        float th = r * 0.55f + arm + rng.sym() * 0.35f;
        float x = std::cos(th) * r;
        float z = std::sin(th) * r;
        float y = rng.sym() * 0.55f * (1.0f + 3.0f / (1.0f + r));
        float rr = r * r + 6.0f;
        float acc = 260.0f * r / (rr * std::sqrt(rr));
        float v = std::sqrt(std::max(0.0f, acc * r));
        put(e, i, x, y, z,
            -std::sin(th) * v + rng.sym() * 0.3f,
            rng.sym() * 0.2f,
            std::cos(th) * v + rng.sym() * 0.3f);
    }
}

void applyMode(Engine& e, int m) {
    m = clampi(m, 0, 2);
    e.mode.store(m);
    e.modeOut.store(static_cast<float>(m));
    e.lastBlast = e.time;
    if (m == kModeGalaxy) seedGalaxy(e);
    else if (m == kModeExplosion) seedExplosion(e);
    else seedGravity(e);
}

void blast(Engine& e, const V3& c, float power) {
    for (int i = 0; i < e.active; ++i) {
        float dx = e.px[i] - c.x;
        float dy = e.py[i] - c.y;
        float dz = e.pz[i] - c.z;
        float d2 = dx * dx + dy * dy + dz * dz + 2.0f;
        float inv = 1.0f / std::sqrt(d2);
        float imp = power / d2;
        if (imp > 90.0f) imp = 90.0f;
        e.vx[i] += dx * inv * imp;
        e.vy[i] += dy * inv * imp;
        e.vz[i] += dz * inv * imp;
    }
}

// ---------------------------------------------------------------- GL resurslar
void destroyGL(Engine& e) {
    if (e.vbo) glDeleteBuffers(1, &e.vbo);
    if (e.vao) glDeleteVertexArrays(1, &e.vao);
    if (e.prog) glDeleteProgram(e.prog);
    e.vbo = e.vao = e.prog = 0;
}

bool createGL(Engine& e) {
    e.prog = linkProgram(kParticleVS, kParticleFS);
    if (!e.prog) return false;

    e.uViewProj   = glGetUniformLocation(e.prog, "uViewProj");
    e.uPointScale = glGetUniformLocation(e.prog, "uPointScale");
    e.uPointMin   = glGetUniformLocation(e.prog, "uPointMin");
    e.uPointMax   = glGetUniformLocation(e.prog, "uPointMax");
    e.uSpeedScale = glGetUniformLocation(e.prog, "uSpeedScale");

    glGenVertexArrays(1, &e.vao);
    glGenBuffers(1, &e.vbo);
    glBindVertexArray(e.vao);
    glBindBuffer(GL_ARRAY_BUFFER, e.vbo);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<size_t>(kMaxParticles) * 4 * sizeof(float),
                 nullptr, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                          static_cast<const void*>(nullptr));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                          reinterpret_cast<const void*>(3 * sizeof(float)));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    // Har xil GPU drayverlari nuqta o'lchamini turlicha cheklaydi.
    float range[2] = {1.0f, 64.0f};
    glGetFloatv(GL_ALIASED_POINT_SIZE_RANGE, range);
    e.pointMin = clampf(range[0], 1.0f, 8.0f);
    e.pointMax = clampf(range[1], e.pointMin, 64.0f);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DITHER);
    return true;
}

// ---------------------------------------------------------------- kamera
void updateCamera(Engine& e) {
    const float tanH = std::tan(kFov * 0.5f);
    e.camDist = 12.5f / (tanH * std::min(1.0f, e.aspect));
    const int mode = e.mode.load();
    const float elev = (mode == kModeGalaxy) ? 0.42f : 0.22f;
    float a = e.time * 0.09f;
    e.eye = V3{std::cos(a) * e.camDist,
               e.camDist * elev + 2.5f * fsin(e.time * 0.07f),
               std::sin(a) * e.camDist};
    const V3 target{0.0f, 0.0f, 0.0f};
    M4 view = lookAt(e.eye, target, V3{0.0f, 1.0f, 0.0f});
    M4 proj = perspective(kFov, e.aspect, 0.5f, 400.0f);
    e.viewProj = matMul(proj, view);
    e.fwd = normalize(target - e.eye);
    e.right = normalize(cross(e.fwd, V3{0.0f, 1.0f, 0.0f}));
    e.up = cross(e.right, e.fwd);
}

V3 screenToWorld(const Engine& e, float sx, float sy) {
    float ndcX = (2.0f * sx / static_cast<float>(e.w)) - 1.0f;
    float ndcY = 1.0f - (2.0f * sy / static_cast<float>(e.h));
    float tanH = std::tan(kFov * 0.5f);
    V3 dir = normalize(e.right * (ndcX * tanH * e.aspect) + e.up * (ndcY * tanH) + e.fwd);
    float t = e.camDist;
    if (std::fabs(dir.z) > 1e-3f) {
        float tt = -e.eye.z / dir.z;
        if (tt > 2.0f && tt < 300.0f) t = tt;
    }
    V3 p = e.eye + dir * t;
    p.x = clampf(p.x, -e.bound.x, e.bound.x);
    p.y = clampf(p.y, -e.bound.y, e.bound.y);
    p.z = clampf(p.z, -e.bound.z, e.bound.z);
    return p;
}

// ---------------------------------------------------------------- fizika
void simulate(Engine& e, float dt) {
    const int   mode = e.mode.load();
    const float t = e.time;

    // Avtomatik portlash (barmoq yo'q bo'lsa) — ekran doim tirik.
    if (mode == kModeExplosion && !e.anyTouch && (t - e.lastBlast) > 2.6f) {
        e.lastBlast = t;
        V3 c{fsin(t * 0.70f) * 5.0f, fsin(t * 0.43f + 1.7f) * 4.0f, fsin(t * 0.61f + 3.1f) * 5.0f};
        blast(e, c, 1500.0f);
    }

    // Faol barmoqlar
    V3    tp[kMaxTouch];
    float ts[kMaxTouch];
    int   tn = 0;
    for (int k = 0; k < kMaxTouch; ++k) {
        if (!e.touch[k].active) continue;
        tp[tn] = e.touch[k].p;
        ts[tn] = e.touch[k].sign;
        ++tn;
    }

    const float flow = (mode == kModeGalaxy) ? 0.8f : (mode == kModeExplosion ? 2.4f : 1.4f);
    const float damp = std::max(0.0f, 1.0f - (mode == kModeGalaxy ? 0.22f : 0.80f) * dt);
    const float bx = e.bound.x, by = e.bound.y, bz = e.bound.z;
    const float maxSp2 = kMaxSpeed * kMaxSpeed;
    float* gpu = e.gpu.data();

    for (int i = 0; i < e.active; ++i) {
        float x = e.px[i], y = e.py[i], z = e.pz[i];
        float ux = e.vx[i], uy = e.vy[i], uz = e.vz[i];

        // 3D fazoviy oqim (divergence-free: har komponent boshqa koordinataga bog'liq)
        float ax = fsin(y * 0.33f + t * 0.70f) * flow;
        float ay = fsin(z * 0.29f - t * 0.55f) * flow;
        float az = fsin(x * 0.31f + t * 0.62f) * flow;

        if (mode == kModeGravity) {
            ay -= 14.0f;
        } else if (mode == kModeGalaxy) {
            float r2 = x * x + y * y + z * z + 6.0f;
            float inv = 1.0f / std::sqrt(r2);
            float g = 260.0f * inv * inv * inv;
            ax -= x * g;
            ay -= y * g;
            az -= z * g;
            ay -= y * 2.5f;                 // diskni yassilash
        } else {
            ax -= x * 0.15f;
            ay -= y * 0.15f;
            az -= z * 0.15f;
        }

        // Barmoq: gravitatsiya qudug'i + girdob (2-barmoq itaradi)
        for (int k = 0; k < tn; ++k) {
            float dx = tp[k].x - x, dy = tp[k].y - y, dz = tp[k].z - z;
            float d2 = dx * dx + dy * dy + dz * dz + 2.5f;
            float inv = 1.0f / std::sqrt(d2);
            float sgn = ts[k];
            float fm = 520.0f * sgn / d2;
            ax += dx * inv * fm;
            ay += dy * inv * fm;
            az += dz * inv * fm;
            float sw = 240.0f * sgn / d2;
            ax += dz * inv * sw;
            az -= dx * inv * sw;
        }

        ux = (ux + ax * dt) * damp;
        uy = (uy + ay * dt) * damp;
        uz = (uz + az * dt) * damp;

        float sp2 = ux * ux + uy * uy + uz * uz;
        if (sp2 > maxSp2) {
            float s = kMaxSpeed / std::sqrt(sp2);
            ux *= s; uy *= s; uz *= s;
        }

        x += ux * dt;
        y += uy * dt;
        z += uz * dt;

        // Chegara: restitutsiya 0.55
        if (x < -bx) { x = -bx; ux = -ux * 0.55f; } else if (x > bx) { x = bx; ux = -ux * 0.55f; }
        if (y < -by) { y = -by; uy = -uy * 0.55f; } else if (y > by) { y = by; uy = -uy * 0.55f; }
        if (z < -bz) { z = -bz; uz = -uz * 0.55f; } else if (z > bz) { z = bz; uz = -uz * 0.55f; }

        e.px[i] = x; e.py[i] = y; e.pz[i] = z;
        e.vx[i] = ux; e.vy[i] = uy; e.vz[i] = uz;

        int o = i * 4;
        gpu[o]     = x;
        gpu[o + 1] = y;
        gpu[o + 2] = z;
        gpu[o + 3] = std::sqrt(ux * ux + uy * uy + uz * uz);
    }
}

// ---------------------------------------------------------------- render
void render(Engine& e) {
    glViewport(0, 0, e.w, e.h);
    glClearColor(0.012f, 0.016f, 0.030f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);

    glUseProgram(e.prog);
    glUniformMatrix4fv(e.uViewProj, 1, GL_FALSE, e.viewProj.m);
    float scale = static_cast<float>(e.h) * 0.030f * (e.camDist / 30.0f) *
                  std::sqrt(static_cast<float>(kMaxParticles) / static_cast<float>(std::max(1, e.active)));
    glUniform1f(e.uPointScale, scale);
    glUniform1f(e.uPointMin, e.pointMin);
    glUniform1f(e.uPointMax, e.pointMax);
    glUniform1f(e.uSpeedScale, 0.033f);

    glBindVertexArray(e.vao);
    glBindBuffer(GL_ARRAY_BUFFER, e.vbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0,
                    static_cast<size_t>(e.active) * 4 * sizeof(float), e.gpu.data());
    glDrawArrays(GL_POINTS, 0, e.active);

    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDisable(GL_BLEND);
}

void frame(Engine& e) {
    if (!e.ok) {
        glViewport(0, 0, e.w, e.h);
        glClearColor(0.02f, 0.02f, 0.04f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        return;
    }

    int pending = e.pendingMode.exchange(-1);
    if (pending >= 0) applyMode(e, pending);

    auto now = std::chrono::steady_clock::now();
    float raw = e.haveLast ? std::chrono::duration<float>(now - e.last).count() : (1.0f / 60.0f);
    e.last = now;
    e.haveLast = true;
    raw = clampf(raw, 0.0005f, 0.1f);
    e.emaFrame += (raw * 1000.0f - e.emaFrame) * 0.08f;

    float dt = clampf(raw, 0.0008f, 0.0333f);
    if (!e.paused.load()) {
        e.time += dt;
        updateCamera(e);
        simulate(e, dt);
    }

    render(e);

    auto end = std::chrono::steady_clock::now();
    float cpu = std::chrono::duration<float, std::milli>(end - now).count();
    e.emaCpu += (cpu - e.emaCpu) * 0.10f;

    e.fps.store(1000.0f / std::max(0.5f, e.emaFrame));
    e.frameMs.store(e.emaFrame);
    e.cpuMs.store(e.emaCpu);
    e.activeOut.store(static_cast<float>(e.active));

    // Adaptiv sifat: 60-120 FPS ni ushlab turish.
    ++e.frames;
    if (e.frames % 20 == 0) {
        if (e.emaFrame > 21.0f) {
            e.active = std::max(12000, e.active - 3000);
        } else if (e.emaFrame < 17.5f) {
            e.active = std::min(kMaxParticles, e.active + 2000);
        }
    }
}

void applySize(Engine& e, int w, int h) {
    e.w = std::max(1, w);
    e.h = std::max(1, h);
    e.aspect = static_cast<float>(e.w) / static_cast<float>(e.h);
    updateCamera(e);
}

}  // namespace

// ============================================================================
//  JNI — nomlar uz.dev.gpuparticles.NativeEngine bilan harf-harf mos
// ============================================================================
extern "C" {

JNIEXPORT void JNICALL
Java_uz_dev_gpuparticles_NativeEngine_nativeInit(JNIEnv* env, jobject thiz, jint width, jint height) {
    initLut();
    if (!gEngine) {
        gEngine = new Engine();
        Engine& e = *gEngine;
        e.px.resize(kMaxParticles);
        e.py.resize(kMaxParticles);
        e.pz.resize(kMaxParticles);
        e.vx.resize(kMaxParticles);
        e.vy.resize(kMaxParticles);
        e.vz.resize(kMaxParticles);
        e.gpu.resize(static_cast<size_t>(kMaxParticles) * 4);
        seedGravity(e);
    }
    Engine& e = *gEngine;
    destroyGL(e);
    applySize(e, static_cast<int>(width), static_cast<int>(height));
    e.ok = createGL(e);
    e.time = 0.0f;
    e.lastBlast = 0.0f;
    e.haveLast = false;
    e.active = kMaxParticles;
    applyMode(e, e.mode.load());
    updateCamera(e);

    const char* vendor   = reinterpret_cast<const char*>(glGetString(GL_VENDOR));
    const char* renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    const char* version  = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    std::string info = std::string("GPU: ") + (renderer ? renderer : "?") + " · " +
                       (vendor ? vendor : "?") + " · " + (version ? version : "?");
    if (!e.ok) info = "XATO: shader/buffer yaratilmadi. " + info;
    {
        std::lock_guard<std::mutex> lock(gInfoMutex);
        gInfo = info;
    }
    LOGI("%s", info.c_str());
}

JNIEXPORT void JNICALL
Java_uz_dev_gpuparticles_NativeEngine_nativeResize(JNIEnv* env, jobject thiz, jint width, jint height) {
    if (!gEngine) return;
    applySize(*gEngine, static_cast<int>(width), static_cast<int>(height));
}

JNIEXPORT void JNICALL
Java_uz_dev_gpuparticles_NativeEngine_nativeDrawFrame(JNIEnv* env, jobject thiz) {
    if (gEngine) frame(*gEngine);
}

JNIEXPORT void JNICALL
Java_uz_dev_gpuparticles_NativeEngine_nativeTouch(JNIEnv* env, jobject thiz,
                                                  jint action, jint pointerId,
                                                  jfloat x, jfloat y) {
    if (!gEngine) return;
    Engine& e = *gEngine;

    if (action == 3) {
        for (Touch& t : e.touch) { t.active = false; t.id = -1; }
        e.anyTouch = false;
        return;
    }

    int slot = -1;
    for (int i = 0; i < kMaxTouch; ++i) {
        if (e.touch[i].active && e.touch[i].id == pointerId) { slot = i; break; }
    }

    if (action == 2) {
        if (slot >= 0) { e.touch[slot].active = false; e.touch[slot].id = -1; }
    } else {
        if (slot < 0) {
            for (int i = 0; i < kMaxTouch; ++i) {
                if (!e.touch[i].active) { slot = i; break; }
            }
        }
        if (slot < 0) slot = 0;
        V3 world = screenToWorld(e, static_cast<float>(x), static_cast<float>(y));
        e.touch[slot].active = true;
        e.touch[slot].id = pointerId;
        e.touch[slot].p = world;
        if (action == 0 && e.mode.load() == kModeExplosion) {
            blast(e, world, 1800.0f);
            e.lastBlast = e.time;
        }
    }

    int first = -1;
    for (int i = 0; i < kMaxTouch; ++i) {
        if (e.touch[i].active) { first = i; break; }
    }
    for (int i = 0; i < kMaxTouch; ++i) {
        if (e.touch[i].active) e.touch[i].sign = (i == first) ? 1.0f : -1.0f;
    }
    e.anyTouch = (first >= 0);
}

JNIEXPORT void JNICALL
Java_uz_dev_gpuparticles_NativeEngine_nativeSetMode(JNIEnv* env, jobject thiz, jint mode) {
    if (!gEngine) return;
    gEngine->pendingMode.store(clampi(static_cast<int>(mode), 0, 2));
}

JNIEXPORT void JNICALL
Java_uz_dev_gpuparticles_NativeEngine_nativeSetPaused(JNIEnv* env, jobject thiz, jboolean paused) {
    if (gEngine) gEngine->paused.store(paused == JNI_TRUE);
}

JNIEXPORT void JNICALL
Java_uz_dev_gpuparticles_NativeEngine_nativeReset(JNIEnv* env, jobject thiz) {
    if (!gEngine) return;
    Engine& e = *gEngine;
    applyMode(e, e.mode.load());
    e.haveLast = false;
    for (Touch& t : e.touch) { t.active = false; t.id = -1; }
    e.anyTouch = false;
    updateCamera(e);
}

JNIEXPORT jfloatArray JNICALL
Java_uz_dev_gpuparticles_NativeEngine_nativeStats(JNIEnv* env, jobject thiz) {
    float values[5] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    if (gEngine) {
        values[0] = gEngine->fps.load();
        values[1] = gEngine->frameMs.load();
        values[2] = gEngine->cpuMs.load();
        values[3] = gEngine->activeOut.load();
        values[4] = gEngine->modeOut.load();
    }
    jfloatArray arr = env->NewFloatArray(5);
    if (arr) env->SetFloatArrayRegion(arr, 0, 5, values);
    return arr;
}

JNIEXPORT jstring JNICALL
Java_uz_dev_gpuparticles_NativeEngine_nativeGpuInfo(JNIEnv* env, jobject thiz) {
    std::string copy;
    {
        std::lock_guard<std::mutex> lock(gInfoMutex);
        copy = gInfo;
    }
    return env->NewStringUTF(copy.c_str());
}

JNIEXPORT void JNICALL
Java_uz_dev_gpuparticles_NativeEngine_nativeDestroy(JNIEnv* env, jobject thiz) {
    if (!gEngine) return;
    destroyGL(*gEngine);
    delete gEngine;
    gEngine = nullptr;
}

}  // extern "C"
