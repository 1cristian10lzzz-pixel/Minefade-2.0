#include "Engine.h"
#include "minefade_core.h"
#include "../mods/ModContentRegistry.h"

#include <android/log.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fcntl.h>
#include <unistd.h>
#include <fstream>
#include <sstream>
#include <string_view>
#include <thread>
#include <cctype>
#include <set>
#include <limits>
#include <string>
#include <unordered_set>
#include <utility>

namespace minefade {
namespace {
constexpr const char* kTag = "MinefadeNative";
constexpr float kPi = 3.14159265358979323846f;

float WorldFarPlane(int renderDistanceChunks) noexcept {
    const float radius = static_cast<float>(std::clamp(renderDistanceChunks, 2, 16)) * 16.0f;
    return std::clamp(radius * 1.41421356f + 48.0f, 120.0f, 420.0f);
}

std::array<float, 2> WorldFogRange(int renderDistanceChunks, int quality,
                                  float farPlane) noexcept {
    const float radius = static_cast<float>(std::clamp(renderDistanceChunks, 2, 16)) * 16.0f;
    const float start = std::min(radius * 0.70f, farPlane * 0.42f);
    const float desiredEnd = radius * 1.28f + 24.0f +
                             static_cast<float>(std::clamp(quality, 0, 2)) * 8.0f;
    const float end = std::min(farPlane - 8.0f, std::max(start + 24.0f, desiredEnd));
    return {std::max(4.0f, start), std::max(start + 16.0f, end)};
}

// Captures driver compiler/linker diagnostics for the startup error screen.
std::string gWorldShaderDiagnostic;
#define ENGINE_LOGI(...) __android_log_print(ANDROID_LOG_INFO, kTag, __VA_ARGS__)
#define ENGINE_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, kTag, __VA_ARGS__)
#define ENGINE_LOGW(...) __android_log_print(ANDROID_LOG_WARN, kTag, __VA_ARGS__)

constexpr char kWorldVertexShader[] = R"(#version 300 es
precision highp float;
layout(location=0) in vec3 aPosition;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec3 aColor;
layout(location=3) in vec2 aTexCoord;
layout(location=4) in float aAtlasTile;
uniform mat4 uMvp;
uniform vec3 uLightDirection;
uniform float uDaylight;
uniform float uTime;
uniform float uQuality;
uniform int uWaterWaves;
uniform int uLavaAnimations;
uniform int uLeafWind;
uniform float uLeafWindStrength;
uniform vec3 uCameraPosition;
vec3 SrgbToLinear(vec3 color) {
    vec3 c = max(color, vec3(0.0));
    vec3 low = c / 12.92;
    vec3 high = pow((c + vec3(0.055)) / 1.055, vec3(2.4));
    return mix(high, low, lessThanEqual(c, vec3(0.04045)));
}
out mediump vec3 vColor;
out mediump vec2 vTexCoord;
flat out highp int vAtlasTile;
out highp float vFogDistanceSquared;
out mediump float vWaterGlint;
out mediump float vLavaEmission;
void main() {
    vec3 position = aPosition;
    float fluidCode = aColor.r;
    bool waterSurface = fluidCode < -0.5 && fluidCode > -1.5 && aNormal.y > 0.8;
    bool lavaSurface = fluidCode < -1.5 && aNormal.y > 0.8;
    if (waterSurface && uWaterWaves == 1) {
        float wave = sin(position.x * 0.72 + uTime * 1.25)
                   * cos(position.z * 0.61 - uTime * 0.92);
        position.y += wave * (uQuality > 1.5 ? 0.018 : 0.009);
    }
    if (lavaSurface && uLavaAnimations == 1) {
        float heat = sin(position.x * 0.42 + uTime * 1.7)
                   * cos(position.z * 0.36 - uTime * 1.25);
        position.y += heat * 0.007;
    }
    int leafTile = int(aAtlasTile + 0.5);
    bool leafMaterial = (leafTile >= 72 && leafTile <= 74)
                     || (leafTile >= 606 && leafTile <= 608)
                     || (leafTile >= 927 && leafTile <= 929)
                     || (leafTile >= 951 && leafTile <= 953);
    if (leafMaterial && uLeafWind == 1 && uLeafWindStrength > 0.0) {
        float sway = sin(uTime * 1.35 + position.x * 0.21 + position.z * 0.18);
        float gust = cos(uTime * 0.82 + position.z * 0.13);
        position.x += sway * uLeafWindStrength;
        position.z += gust * uLeafWindStrength * 0.42;
    }
    gl_Position = uMvp * vec4(position, 1.0);
    // Keep squared distance for fog interpolation; avoids a per-vertex square root.
    vec3 fogDelta = position - uCameraPosition;
    vFogDistanceSquared = dot(fogDelta, fogDelta);
    vec3 normal = normalize(aNormal);
    vec3 lightDirection = normalize(-uLightDirection);
    vec3 viewDirection = normalize(uCameraPosition - position);
    float diffuse = max(dot(normal, lightDirection), 0.0);
    vec3 halfVector = normalize(lightDirection + viewDirection);
    float waterSpecular = pow(max(dot(normal, halfVector), 0.0), 48.0);
    vWaterGlint = waterSurface ? waterSpecular * (0.25 + 0.75 * uDaylight) : 0.0;
    vLavaEmission = (lavaSurface && uLavaAnimations == 1)
        ? 0.10 + 0.12 * (0.5 + 0.5 * sin(uTime * 1.35 + position.x * 0.2 + position.z * 0.17))
        : 0.0;
    float qualityFactor = clamp(uQuality * 0.5, 0.0, 1.0);
    float daylight = clamp(uDaylight, 0.0, 1.0);
    float skyExposure = clamp(normal.y * 0.5 + 0.5, 0.0, 1.0);

    // Hemisphere lighting gives upward faces a cool sky fill and downward
    // faces a warmer ground bounce. The palette follows the actual day/night
    // value, so caves, shaded walls and night scenes retain useful contrast.
    vec3 nightSky = vec3(0.22, 0.29, 0.46);
    vec3 daySky = vec3(0.70, 0.82, 1.00);
    vec3 nightGround = vec3(0.12, 0.13, 0.20);
    vec3 dayGround = vec3(0.60, 0.46, 0.32);
    vec3 skyAmbient = mix(SrgbToLinear(nightSky), SrgbToLinear(daySky), daylight);
    vec3 groundAmbient = mix(SrgbToLinear(nightGround), SrgbToLinear(dayGround), daylight);
    vec3 hemisphere = mix(groundAmbient, skyAmbient, skyExposure);
    float horizonFill = (1.0 - abs(normal.y)) * 0.08;
    hemisphere *= 1.0 + horizonFill;

    float ambientStrength = mix(0.32, 0.40, qualityFactor);
    float directLight = diffuse * (0.10 + 0.68 * daylight);
    vec3 moonToSunTint = mix(SrgbToLinear(vec3(0.48, 0.58, 0.82)),
                             SrgbToLinear(vec3(1.00, 0.93, 0.80)),
                             smoothstep(0.05, 0.80, daylight));
    vec3 illumination = hemisphere * ambientStrength + moonToSunTint * directLight;
    illumination = clamp(illumination, vec3(0.19), vec3(1.18));

    vec3 material = SrgbToLinear(max(aColor, vec3(0.0)));
    if (fluidCode < -1.5) material = SrgbToLinear(vec3(1.0, 0.43, 0.16));
    else if (fluidCode < -0.5) material = SrgbToLinear(vec3(0.36, 0.72, 0.91));
    vColor = material * illumination;
    vTexCoord = aTexCoord;
    vAtlasTile = int(aAtlasTile + 0.5);
}
)";

constexpr char kWorldFragmentShader[] = R"(#version 300 es
precision mediump float;
in mediump vec3 vColor;
in mediump vec2 vTexCoord;
flat in highp int vAtlasTile;
in highp float vFogDistanceSquared;
in mediump float vWaterGlint;
in mediump float vLavaEmission;
uniform sampler2D uBlockAtlas;
uniform int uUseAtlas;
uniform sampler2D uEntityTexture;
uniform int uUseEntityTexture;
uniform vec3 uFogColor;
uniform highp float uFogNear;
uniform highp float uFogFar;
uniform highp float uExposure;
uniform int uToneMapping;
out vec4 outColor;
vec3 SrgbToLinear(vec3 color) {
    vec3 c = max(color, vec3(0.0));
    vec3 low = c / 12.92;
    vec3 high = pow((c + vec3(0.055)) / 1.055, vec3(2.4));
    return mix(high, low, lessThanEqual(c, vec3(0.04045)));
}
vec3 LinearToSrgb(vec3 color) {
    vec3 c = max(color, vec3(0.0));
    vec3 low = c * 12.92;
    vec3 high = 1.055 * pow(c, vec3(1.0 / 2.4)) - vec3(0.055);
    return mix(high, low, lessThanEqual(c, vec3(0.0031308)));
}
vec3 ToneMap(vec3 color, int mode) {
    vec3 exposed = max(color, vec3(0.0));
    if (mode == 1) return exposed / (vec3(1.0) + exposed);
    if (mode == 2) {
        vec3 numerator = exposed * (2.51 * exposed + vec3(0.03));
        vec3 denominator = exposed * (2.43 * exposed + vec3(0.59)) + vec3(0.14);
        return clamp(numerator / max(denominator, vec3(0.0001)), 0.0, 1.0);
    }
    return clamp(exposed, 0.0, 1.0);
}
vec2 AtlasUv(vec2 localUv, int tile) {
    vec2 atlasSize = vec2(textureSize(uBlockAtlas, 0));
    float column = float(tile - (tile / 32) * 32);
    float row = float(tile / 32);
    vec2 pixel = vec2(column * 18.0 + 1.5 + fract(localUv.x) * 15.0,
                      row * 18.0 + 1.5 + (1.0 - fract(localUv.y)) * 15.0);
    // The RGBA atlas is uploaded row-major without a vertical flip. OpenGL
    // treats the first uploaded row as v=0, so do not invert the atlas row again.
    return vec2(pixel.x / atlasSize.x, pixel.y / atlasSize.y);
}
void main() {
    vec4 texel = (uUseEntityTexture == 1)
        ? texture(uEntityTexture, vTexCoord)
        : ((uUseAtlas == 1) ? texture(uBlockAtlas, AtlasUv(vTexCoord, vAtlasTile)) : vec4(1.0));
    // Texture bytes are stored as ordinary RGBA8/sRGB artwork rather than
    // sRGB GL formats. Decode exactly once before lighting and fog blending.
    vec3 texelLinear = SrgbToLinear(texel.rgb);
    vec3 litColor = texelLinear * vColor;
    litColor += SrgbToLinear(vec3(0.48, 0.73, 1.0)) * vWaterGlint * 0.32;
    litColor += SrgbToLinear(vec3(1.0, 0.24, 0.045)) * vLavaEmission;
    highp float fogNearSquared = uFogNear * uFogNear;
    highp float fogFarSquared = uFogFar * uFogFar;
    highp float fog = smoothstep(fogNearSquared, fogFarSquared, max(vFogDistanceSquared, 0.0));
    vec3 fogLinear = SrgbToLinear(uFogColor);
    vec3 sceneLinear = mix(litColor, fogLinear, fog);
    vec3 mapped = ToneMap(sceneLinear * clamp(uExposure, 0.65, 1.50), uToneMapping);
    outColor = vec4(LinearToSrgb(mapped), texel.a);
}
)";

Vec3 Add(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }

} // namespace

Engine& GetEngine() {
    static Engine engine;
    return engine;
}

std::string Engine::LastInitError() const { return lastInitError_; }

bool Engine::IsUiReady() const { return ui_.IsReady(); }

void Engine::FallbackAction(int action, bool pressed) {
    if (!ready_) return;
    // 0 jump, 1 crouch, 2 perspective cycle, 3 pause, 4 resume, 5 save/exit.
    // 6..9 are held D-pad directions: forward, backward, left, right.
    if (action == 1) {
        // Match the main RmlUi HUD: crouch is a toggle, not a hold-only control.
        if (!pressed) return;
        crouching_ = !crouching_;
        if (crouching_) { sprintEnabled_ = false; lastForwardTapAt_ = -1.0; }
        player_.SetCrouching(crouching_);
        ui_.SetCrouchEnabled(crouching_);
        return;
    }
    if (action >= 6 && action <= 9) {
        if (action == 6 && pressed && !crouching_) {
            const double tapAt = ElapsedSeconds();
            if (lastForwardTapAt_ >= 0.0 && tapAt - lastForwardTapAt_ <= 0.32)
                sprintEnabled_ = !sprintEnabled_;
            lastForwardTapAt_ = tapAt;
        }
        fallbackMovementButtons_[static_cast<std::size_t>(action - 6)] = pressed;
        UpdateTouchMovement();
        return;
    }
    if (!pressed) return;
    if (action >= 20 && action <= 28) {
        inventory_.selectedSlot = static_cast<std::uint16_t>(action - 20);
        RefreshInventoryUi();
        return;
    }
    switch (action) {
        case 0:
            if (!paused_ && player_.grounded) {
                player_.Jump();
                if (!player_.grounded) {
                    if (progressionJumps_ < 10000000u) ++progressionJumps_;
                    if (gameMode_ != 1) AddProgressionXp(1u);
                    soundEvents_.fetch_or(16u, std::memory_order_release);
                }
            }
            break;
        case 2: CyclePerspective(); break;
        case 3:
            if (!paused_) {
                fallbackMovementButtons_.fill(false);
                UpdateTouchMovement();
                crouching_ = false;
                player_.SetCrouching(false);
                Pause();
                pauseVisible_ = true;
            } else {
                pauseVisible_ = false;
                inventoryVisible_ = false;
                paused_ = false;
            }
            break;
        case 4:
            pauseVisible_ = false;
            pauseSettingsVisible_ = false;
            inventoryVisible_ = false;
            ui_.SetPanelVisible("pause-panel", false);
            ui_.SetPanelVisible("pause-settings-panel", false);
            Resume();
            break;
        case 5:
            SaveWorld();
            exitRequested_.store(true, std::memory_order_release);
            break;
        case 10: HandleUiAction("attack"); break;
        case 11: HandleUiAction("map-toggle"); break;
        default: break;
    }
}

void Engine::SetLastInitError(std::string message) { lastInitError_ = std::move(message); }

std::uint32_t Engine::ConsumeSoundEvents() {
    return soundEvents_.exchange(0u, std::memory_order_acq_rel);
}

Engine::Mat4 Engine::Perspective(float fovRadians, float aspect, float nearPlane, float farPlane) {
    const float safeAspect = std::max(aspect, 0.001f);
    const float f = 1.0f / std::tan(fovRadians * 0.5f);
    Mat4 result{};
    result.v[0] = f / safeAspect;
    result.v[5] = f;
    result.v[10] = (farPlane + nearPlane) / (nearPlane - farPlane);
    result.v[11] = -1.0f;
    result.v[14] = (2.0f * farPlane * nearPlane) / (nearPlane - farPlane);
    return result;
}

Engine::Mat4 Engine::LookAt(const Vec3& eye, const Vec3& target, const Vec3& up) {
    const auto normalize = [](const Vec3& value) {
        const float length = std::sqrt(std::max(value.x * value.x + value.y * value.y + value.z * value.z, 0.000001f));
        return Vec3{value.x / length, value.y / length, value.z / length};
    };
    const auto cross = [](const Vec3& a, const Vec3& b) {
        return Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    };
    const auto dot = [](const Vec3& a, const Vec3& b) { return a.x*b.x + a.y*b.y + a.z*b.z; };
    const Vec3 forward = normalize({target.x - eye.x, target.y - eye.y, target.z - eye.z});
    const Vec3 side = normalize(cross(forward, up));
    const Vec3 correctedUp = cross(side, forward);
    Mat4 result{};
    result.v[0] = side.x; result.v[1] = correctedUp.x; result.v[2] = -forward.x; result.v[3] = 0.0f;
    result.v[4] = side.y; result.v[5] = correctedUp.y; result.v[6] = -forward.y; result.v[7] = 0.0f;
    result.v[8] = side.z; result.v[9] = correctedUp.z; result.v[10] = -forward.z; result.v[11] = 0.0f;
    result.v[12] = -dot(side, eye); result.v[13] = -dot(correctedUp, eye); result.v[14] = dot(forward, eye); result.v[15] = 1.0f;
    return result;
}

Engine::Mat4 Engine::Multiply(const Mat4& a, const Mat4& b) {
    Mat4 result{};
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            float value = 0.0f;
            for (int k = 0; k < 4; ++k)
                value += a.v[static_cast<std::size_t>(k * 4 + row)] * b.v[static_cast<std::size_t>(column * 4 + k)];
            result.v[static_cast<std::size_t>(column * 4 + row)] = value;
        }
    }
    return result;
}

CameraFrustum Engine::ExtractFrustum(const Mat4& mvp) {
    const auto row=[&](int index) {
        return std::array<float,4>{
            mvp.v[static_cast<std::size_t>(index)],
            mvp.v[static_cast<std::size_t>(4+index)],
            mvp.v[static_cast<std::size_t>(8+index)],
            mvp.v[static_cast<std::size_t>(12+index)]
        };
    };
    const auto r0=row(0), r1=row(1), r2=row(2), r3=row(3);
    const auto makePlane=[](const std::array<float,4>& a,
                            const std::array<float,4>& b,float sign) {
        FrustumPlane plane{a[0]+sign*b[0],a[1]+sign*b[1],
                           a[2]+sign*b[2],a[3]+sign*b[3]};
        const float length=std::sqrt(std::max(
            plane.x*plane.x+plane.y*plane.y+plane.z*plane.z,0.000001f));
        plane.x/=length; plane.y/=length; plane.z/=length; plane.d/=length;
        return plane;
    };
    CameraFrustum frustum;
    frustum.planes={{
        makePlane(r3,r0, 1.0f),makePlane(r3,r0,-1.0f),
        makePlane(r3,r1, 1.0f),makePlane(r3,r1,-1.0f),
        makePlane(r3,r2, 1.0f),makePlane(r3,r2,-1.0f)
    }};
    frustum.valid=true;
    return frustum;
}

GLuint Engine::CompileShader(GLenum type, const char* source) {
    const char* stage = type == GL_VERTEX_SHADER ? "vertex" : "fragment";
    const GLuint shader = glCreateShader(type);
    if (shader == 0) {
        const GLenum error = glGetError();
        char code[24]{};
        std::snprintf(code, sizeof(code), "0x%04X", static_cast<unsigned int>(error));
        gWorldShaderDiagnostic = std::string("glCreateShader(") + stage +
                ") devolvió 0; GL error " + code;
        ENGINE_LOGE("%s", gWorldShaderDiagnostic.c_str());
        return 0;
    }
    ENGINE_LOGI("Shader compile begin stage=%s shader=%u", stage, shader);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled != GL_TRUE) {
        GLint length = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
        std::string log(static_cast<std::size_t>(std::max(length, 1)), '\0');
        GLsizei written = 0;
        glGetShaderInfoLog(shader, static_cast<GLsizei>(log.size()), &written, log.data());
        if (written > 0) log.resize(static_cast<std::size_t>(written));
        else log.clear();
        gWorldShaderDiagnostic = std::string("Falló la compilación del shader ") + stage +
                (log.empty() ? ": el controlador no entregó un registro GLSL." : ": " + log);
        ENGINE_LOGE("%s", gWorldShaderDiagnostic.c_str());
        glDeleteShader(shader);
        return 0;
    }
    ENGINE_LOGI("Shader compile success stage=%s shader=%u", stage, shader);
    return shader;
}

bool Engine::CreateWorldProgram() {
    gWorldShaderDiagnostic.clear();
    const auto destroyCurrentProgram = [this]() {
        if (worldProgram_ != 0) glDeleteProgram(worldProgram_);
        worldProgram_ = 0;
    };
    const auto buildProgram = [this, &destroyCurrentProgram](const char* vertexSource,
                                                              const char* fragmentSource,
                                                              std::string& diagnostic) {
        diagnostic.clear();
        const GLuint vertex = CompileShader(GL_VERTEX_SHADER, vertexSource);
        if (vertex == 0) {
            diagnostic = gWorldShaderDiagnostic;
            return false;
        }
        const GLuint fragment = CompileShader(GL_FRAGMENT_SHADER, fragmentSource);
        if (fragment == 0) {
            diagnostic = gWorldShaderDiagnostic;
            glDeleteShader(vertex);
            return false;
        }
        worldProgram_ = glCreateProgram();
        if (worldProgram_ == 0) {
            const GLenum error = glGetError();
            char code[24]{};
            std::snprintf(code, sizeof(code), "0x%04X", static_cast<unsigned int>(error));
            diagnostic = std::string("glCreateProgram devolvió 0; GL error ") + code;
            glDeleteShader(vertex);
            glDeleteShader(fragment);
            ENGINE_LOGE("%s", diagnostic.c_str());
            return false;
        }
        ENGINE_LOGI("World shader program link begin program=%u", worldProgram_);
        glAttachShader(worldProgram_, vertex);
        glAttachShader(worldProgram_, fragment);
        glLinkProgram(worldProgram_);
        glDeleteShader(vertex);
        glDeleteShader(fragment);
        GLint linked = GL_FALSE;
        glGetProgramiv(worldProgram_, GL_LINK_STATUS, &linked);
        if (linked != GL_TRUE) {
            GLint length = 0;
            glGetProgramiv(worldProgram_, GL_INFO_LOG_LENGTH, &length);
            std::string log(static_cast<std::size_t>(std::max(length, 1)), '\0');
            GLsizei written = 0;
            glGetProgramInfoLog(worldProgram_, static_cast<GLsizei>(log.size()), &written, log.data());
            if (written > 0) log.resize(static_cast<std::size_t>(written));
            else log.clear();
            diagnostic = log.empty() ? "El programa no enlazó y el controlador no entregó un registro."
                                     : "Falló el enlace GLSL: " + log;
            ENGINE_LOGE("%s", diagnostic.c_str());
            destroyCurrentProgram();
            return false;
        }
        ENGINE_LOGI("World shader program link success program=%u", worldProgram_);
        return true;
    };
    const auto fetchLocations = [this]() {
        mvpLocation_ = glGetUniformLocation(worldProgram_, "uMvp");
        lightLocation_ = glGetUniformLocation(worldProgram_, "uLightDirection");
        daylightLocation_ = glGetUniformLocation(worldProgram_, "uDaylight");
        atlasLocation_ = glGetUniformLocation(worldProgram_, "uBlockAtlas");
        useAtlasLocation_ = glGetUniformLocation(worldProgram_, "uUseAtlas");
        entityTextureLocation_ = glGetUniformLocation(worldProgram_, "uEntityTexture");
        useEntityTextureLocation_ = glGetUniformLocation(worldProgram_, "uUseEntityTexture");
        timeLocation_ = glGetUniformLocation(worldProgram_, "uTime");
        qualityLocation_ = glGetUniformLocation(worldProgram_, "uQuality");
        waterWavesLocation_ = glGetUniformLocation(worldProgram_, "uWaterWaves");
        lavaAnimationsLocation_ = glGetUniformLocation(worldProgram_, "uLavaAnimations");
        leafWindLocation_ = glGetUniformLocation(worldProgram_, "uLeafWind");
        leafWindStrengthLocation_ = glGetUniformLocation(worldProgram_, "uLeafWindStrength");
        cameraLocation_ = glGetUniformLocation(worldProgram_, "uCameraPosition");
        fogColorLocation_ = glGetUniformLocation(worldProgram_, "uFogColor");
        fogNearLocation_ = glGetUniformLocation(worldProgram_, "uFogNear");
        fogFarLocation_ = glGetUniformLocation(worldProgram_, "uFogFar");
        exposureLocation_ = glGetUniformLocation(worldProgram_, "uExposure");
        toneMappingLocation_ = glGetUniformLocation(worldProgram_, "uToneMapping");
    };

    std::string fullDiagnostic;
    ENGINE_LOGI("World shader variant=primary begin");
    if (buildProgram(kWorldVertexShader, kWorldFragmentShader, fullDiagnostic)) {
        fetchLocations();
        if (mvpLocation_ >= 0 && lightLocation_ >= 0 && daylightLocation_ >= 0 &&
            atlasLocation_ >= 0 && useAtlasLocation_ >= 0 &&
            entityTextureLocation_ >= 0 && useEntityTextureLocation_ >= 0 &&
            timeLocation_ >= 0 && qualityLocation_ >= 0 &&
            waterWavesLocation_ >= 0 && cameraLocation_ >= 0 &&
            fogColorLocation_ >= 0 && fogNearLocation_ >= 0 && fogFarLocation_ >= 0 &&
            exposureLocation_ >= 0 && toneMappingLocation_ >= 0) {
            glUseProgram(worldProgram_);
            glUniform1i(atlasLocation_, 0);
            glUniform1i(useAtlasLocation_, 1);
            glUniform1i(entityTextureLocation_, 1);
            glUniform1i(useEntityTextureLocation_, 0);
            glUseProgram(0);
            ENGINE_LOGI("Full world shader compiled and linked");
            return true;
        }
        fullDiagnostic = "El shader principal enlazó, pero falta al menos un uniform obligatorio.";
        ENGINE_LOGE("%s", fullDiagnostic.c_str());
        destroyCurrentProgram();
    } else {
        ENGINE_LOGW("Primary world shader rejected: %s", fullDiagnostic.c_str());
    }

    ENGINE_LOGW("World shader variant=primary rejected: %s", fullDiagnostic.c_str());
    // Some mobile driver versions are fragile with larger shader variants. Keep a
    // deliberately small ES 3.0 path so the world remains playable without fog,
    // animated water or per-fragment lighting if the full program is rejected.
    constexpr char fallbackVertex[] = R"(#version 300 es
precision highp float;
layout(location=0) in vec3 aPosition;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec3 aColor;
layout(location=3) in vec2 aTexCoord;
layout(location=4) in float aAtlasTile;
uniform mat4 uMvp;
uniform vec3 uLightDirection;
uniform float uDaylight;
vec3 SrgbToLinear(vec3 color) {
    vec3 c = max(color, vec3(0.0));
    vec3 low = c / 12.92;
    vec3 high = pow((c + vec3(0.055)) / 1.055, vec3(2.4));
    return mix(high, low, lessThanEqual(c, vec3(0.04045)));
}
out mediump vec3 vColor;
out mediump vec3 vLighting;
out mediump vec2 vTexCoord;
flat out highp int vAtlasTile;
void main() {
    gl_Position = uMvp * vec4(aPosition, 1.0);
    float skyExposure = clamp(normalize(aNormal).y * 0.5 + 0.5, 0.0, 1.0);
    float daylight = clamp(uDaylight, 0.0, 1.0);
    vec3 skyAmbient = mix(SrgbToLinear(vec3(0.22, 0.29, 0.46)),
                          SrgbToLinear(vec3(0.70, 0.82, 1.00)), daylight);
    vec3 groundAmbient = mix(SrgbToLinear(vec3(0.12, 0.13, 0.20)),
                             SrgbToLinear(vec3(0.60, 0.46, 0.32)), daylight);
    vec3 hemisphere = mix(groundAmbient, skyAmbient, skyExposure) * 0.34;
    float diffuse = max(dot(normalize(aNormal), normalize(-uLightDirection)), 0.0);
    vec3 sunTint = mix(SrgbToLinear(vec3(0.48, 0.58, 0.82)),
                       SrgbToLinear(vec3(1.00, 0.93, 0.80)), daylight);
    vLighting = clamp(hemisphere + sunTint * diffuse * (0.08 + 0.62 * daylight),
                      vec3(0.20), vec3(1.14));
    float fluidCode = aColor.r;
    vColor = (fluidCode < -0.5) ? aColor : SrgbToLinear(max(aColor, vec3(0.0)));
    vTexCoord = aTexCoord;
    vAtlasTile = int(aAtlasTile + 0.5);
}
)";
    constexpr char fallbackFragment[] = R"(#version 300 es
precision mediump float;
in mediump vec3 vColor;
in mediump vec3 vLighting;
in mediump vec2 vTexCoord;
flat in highp int vAtlasTile;
uniform sampler2D uBlockAtlas;
uniform int uUseAtlas;
uniform sampler2D uEntityTexture;
uniform int uUseEntityTexture;
uniform highp float uExposure;
uniform int uToneMapping;
out vec4 outColor;
vec3 SrgbToLinear(vec3 color) {
    vec3 c = max(color, vec3(0.0));
    vec3 low = c / 12.92;
    vec3 high = pow((c + vec3(0.055)) / 1.055, vec3(2.4));
    return mix(high, low, lessThanEqual(c, vec3(0.04045)));
}
vec3 LinearToSrgb(vec3 color) {
    vec3 c = max(color, vec3(0.0));
    vec3 low = c * 12.92;
    vec3 high = 1.055 * pow(c, vec3(1.0 / 2.4)) - vec3(0.055);
    return mix(high, low, lessThanEqual(c, vec3(0.0031308)));
}
vec3 ToneMap(vec3 color, int mode) {
    vec3 exposed = max(color, vec3(0.0));
    if (mode == 1) return exposed / (vec3(1.0) + exposed);
    if (mode == 2) {
        vec3 numerator = exposed * (2.51 * exposed + vec3(0.03));
        vec3 denominator = exposed * (2.43 * exposed + vec3(0.59)) + vec3(0.14);
        return clamp(numerator / max(denominator, vec3(0.0001)), 0.0, 1.0);
    }
    return clamp(exposed, 0.0, 1.0);
}
vec2 AtlasUv(vec2 localUv, int tile) {
    vec2 atlasSize = vec2(textureSize(uBlockAtlas, 0));
    float column = float(tile - (tile / 32) * 32);
    float row = float(tile / 32);
    vec2 pixel = vec2(column * 18.0 + 1.5 + fract(localUv.x) * 15.0,
                      row * 18.0 + 1.5 + (1.0 - fract(localUv.y)) * 15.0);
    // The RGBA atlas is uploaded row-major without a vertical flip. OpenGL
    // treats the first uploaded row as v=0, so do not invert the atlas row again.
    return vec2(pixel.x / atlasSize.x, pixel.y / atlasSize.y);
}
void main() {
    vec4 texel = (uUseEntityTexture == 1)
        ? texture(uEntityTexture, vTexCoord)
        : ((uUseAtlas == 1) ? texture(uBlockAtlas, AtlasUv(vTexCoord, vAtlasTile)) : vec4(1.0));
    vec3 material = vColor;
    // Fluid tags are encoded in the red component by the mesh builder. Decode
    // their actual palette values while keeping the conservative GLES path.
    if (vColor.r < -1.5) material = SrgbToLinear(vec3(1.0, 0.43, 0.16));
    else if (vColor.r < -0.5) material = SrgbToLinear(vec3(0.36, 0.72, 0.91));
    vec3 linearScene = SrgbToLinear(texel.rgb) * material * vLighting;
    vec3 mapped = ToneMap(linearScene * clamp(uExposure, 0.65, 1.50), uToneMapping);
    outColor = vec4(LinearToSrgb(mapped), texel.a);
}
)";
    std::string fallbackDiagnostic;
    ENGINE_LOGI("World shader variant=fallback begin");
    if (!buildProgram(fallbackVertex, fallbackFragment, fallbackDiagnostic)) {
        destroyCurrentProgram();
        gWorldShaderDiagnostic = "Shader principal: " + fullDiagnostic +
                "\nShader alternativo: " + fallbackDiagnostic;
        if (gWorldShaderDiagnostic.size() > 760u) gWorldShaderDiagnostic.resize(760u);
        return false;
    }
    fetchLocations();
    if (mvpLocation_ < 0 || atlasLocation_ < 0 || useAtlasLocation_ < 0 ||
        entityTextureLocation_ < 0 || useEntityTextureLocation_ < 0 ||
        exposureLocation_ < 0 || toneMappingLocation_ < 0) {
        fallbackDiagnostic = "El shader alternativo enlazó, pero faltan uniforms obligatorios.";
        gWorldShaderDiagnostic = "Shader principal: " + fullDiagnostic +
                "\nShader alternativo: " + fallbackDiagnostic;
        ENGINE_LOGE("%s", gWorldShaderDiagnostic.c_str());
        destroyCurrentProgram();
        return false;
    }
    glUseProgram(worldProgram_);
    glUniform1i(atlasLocation_, 0);
    glUniform1i(useAtlasLocation_, 1);
    glUniform1i(entityTextureLocation_, 1);
    glUniform1i(useEntityTextureLocation_, 0);
    glUseProgram(0);
    ENGINE_LOGW("Fallback GLES world shader compiled and linked; full shader was rejected");
    return true;
}

bool Engine::UploadBlockAtlas(const std::uint8_t* pixels, std::size_t bytes, int width, int height) {
    if (pixels == nullptr || width <= 0 || height <= 0) return false;
    GLint maximumTextureSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maximumTextureSize);
    if (maximumTextureSize <= 0 || width > maximumTextureSize || height > maximumTextureSize) {
        ENGINE_LOGE("Atlas dimensions %dx%d exceed GL_MAX_TEXTURE_SIZE=%d",
                    width, height, maximumTextureSize);
        return false;
    }
    const std::size_t safeWidth = static_cast<std::size_t>(width);
    const std::size_t safeHeight = static_cast<std::size_t>(height);
    if (safeWidth > std::numeric_limits<std::size_t>::max() / safeHeight / 4u) {
        ENGINE_LOGE("Atlas byte count would overflow size_t");
        return false;
    }
    const std::size_t expected = safeWidth * safeHeight * 4u;
    if (bytes != expected) {
        ENGINE_LOGE("Atlas byte count mismatch: got %zu expected %zu", bytes, expected);
        return false;
    }

    // This renderer shares one GLES context with entity/UI texture uploads.
    // A bound PBO changes the pixels argument from a CPU address into a byte
    // offset, and a texture upload must not replace another subsystem's unit
    // zero binding. Save and restore all upload state on every exit path.
    GLint previousActiveTexture = GL_TEXTURE0;
    GLint previousTextureBinding = 0;
    GLint previousUnpackAlignment = 4;
    GLint previousUnpackRowLength = 0;
    GLint previousUnpackSkipPixels = 0;
    GLint previousUnpackSkipRows = 0;
    GLint previousPixelUnpackBuffer = 0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &previousActiveTexture);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousTextureBinding);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &previousUnpackAlignment);
    glGetIntegerv(GL_UNPACK_ROW_LENGTH, &previousUnpackRowLength);
    glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &previousUnpackSkipPixels);
    glGetIntegerv(GL_UNPACK_SKIP_ROWS, &previousUnpackSkipRows);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &previousPixelUnpackBuffer);

    const auto restoreUploadState = [&]() {
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER,
                     static_cast<GLuint>(previousPixelUnpackBuffer));
        glPixelStorei(GL_UNPACK_ALIGNMENT, previousUnpackAlignment);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, previousUnpackRowLength);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, previousUnpackSkipPixels);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, previousUnpackSkipRows);
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previousTextureBinding));
        glActiveTexture(static_cast<GLenum>(previousActiveTexture));
    };

    // glTexImage2D interprets its pointer as a PBO offset while a pixel
    // unpack buffer is bound. Explicitly select client-memory upload mode.
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glGenTextures(1, &blockAtlasTexture_);
    if (blockAtlasTexture_ == 0) {
        restoreUploadState();
        return false;
    }
    glBindTexture(GL_TEXTURE_2D, blockAtlasTexture_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    const GLenum error = glGetError();
    restoreUploadState();

    if (error != GL_NO_ERROR) {
        glDeleteTextures(1, &blockAtlasTexture_);
        blockAtlasTexture_ = 0;
        ENGINE_LOGE("Block atlas upload failed: GL error 0x%04X",
                    static_cast<unsigned int>(error));
        return false;
    }
    return true;
}

bool Engine::UploadSheepTexture(const std::uint8_t* pixels, std::size_t bytes) {
    constexpr int width = 64;
    constexpr int height = 32;
    constexpr std::size_t expectedBytes = static_cast<std::size_t>(width * height * 4);
    if (pixels == nullptr || bytes != expectedBytes) {
        ENGINE_LOGW("MAES sheep texture has invalid size (%zu); using baked face-colour fallback", bytes);
        return false;
    }

    GLint previousActiveTexture = GL_TEXTURE0;
    GLint previousBinding = 0;
    GLint previousUnpackAlignment = 4;
    GLint previousUnpackBuffer = 0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &previousActiveTexture);
    glActiveTexture(GL_TEXTURE1);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousBinding);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &previousUnpackAlignment);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &previousUnpackBuffer);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);

    glGenTextures(1, &sheepTexture_);
    if (sheepTexture_ == 0) {
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, static_cast<GLuint>(previousUnpackBuffer));
        glPixelStorei(GL_UNPACK_ALIGNMENT, previousUnpackAlignment);
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previousBinding));
        glActiveTexture(static_cast<GLenum>(previousActiveTexture));
        return false;
    }

    glBindTexture(GL_TEXTURE_2D, sheepTexture_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    const GLenum error = glGetError();

    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, static_cast<GLuint>(previousUnpackBuffer));
    glPixelStorei(GL_UNPACK_ALIGNMENT, previousUnpackAlignment);
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previousBinding));
    glActiveTexture(static_cast<GLenum>(previousActiveTexture));

    if (error != GL_NO_ERROR) {
        ENGINE_LOGW("MAES sheep texture upload failed: GL error 0x%04X; using baked face-colour fallback",
                    static_cast<unsigned int>(error));
        glDeleteTextures(1, &sheepTexture_);
        sheepTexture_ = 0;
        return false;
    }
    return true;
}

bool Engine::Initialise(float displayDensity, const std::uint8_t* atlasPixels,
                        std::size_t atlasBytes, int atlasWidth, int atlasHeight,
                        const std::uint8_t* sheepModelBytes, std::size_t sheepModelSize,
                        const std::uint8_t* sheepTextureRgba, std::size_t sheepTextureBytes) {
    // Preserve the previous world first (Shutdown saves it when appropriate), then
    // reset every gameplay subsystem before loading or creating the next session.
    // Without this reset, a failed/missing save could silently reuse stale chunks,
    // entities, drops, inventory and player state from the previous GL session.
    lastInitError_.clear();
    dead_ = false;
    paused_ = false;
    const auto glString = [](GLenum name) {
        const GLubyte* value = glGetString(name);
        return value != nullptr ? reinterpret_cast<const char*>(value) : "no disponible";
    };
    GLint maxTextureSize = 0;
    GLint maxRenderbufferSize = 0;
    GLint extensionCount = 0;
    GLint framebufferBinding = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
    glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &maxRenderbufferSize);
    glGetIntegerv(GL_NUM_EXTENSIONS, &extensionCount);
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebufferBinding);
    GLint maxViewport[2]{0, 0};
    glGetIntegerv(GL_MAX_VIEWPORT_DIMS, maxViewport);
    char extensionSummary[2048]{};
    std::size_t extensionLength = 0u;
    for (GLint index = 0; index < extensionCount; ++index) {
        const GLubyte* extension = glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(index));
        if (extension == nullptr) continue;
        const int written = std::snprintf(extensionSummary + extensionLength,
            sizeof(extensionSummary) - extensionLength, "%s%s",
            extensionLength == 0u ? "" : " ", reinterpret_cast<const char*>(extension));
        if (written < 0) break;
        if (static_cast<std::size_t>(written) >= sizeof(extensionSummary) - extensionLength) {
            extensionLength = sizeof(extensionSummary) - 1u;
            break;
        }
        extensionLength += static_cast<std::size_t>(written);
    }
    const GLenum startupFramebufferStatus = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    ENGINE_LOGI("GLES startup vendor=%s renderer=%s version=%s GLSL=%s maxTexture=%d maxRenderbuffer=%d maxViewport=%dx%d extensions=%d framebuffer=%d status=0x%04X",
        glString(GL_VENDOR), glString(GL_RENDERER), glString(GL_VERSION),
        glString(GL_SHADING_LANGUAGE_VERSION), maxTextureSize, maxRenderbufferSize,
        maxViewport[0], maxViewport[1], extensionCount, framebufferBinding,
        static_cast<unsigned int>(startupFramebufferStatus));
    if (extensionLength > 0u) ENGINE_LOGI("GLES extensions: %s", extensionSummary);
    if (startupFramebufferStatus != GL_FRAMEBUFFER_COMPLETE) {
        ENGINE_LOGW("Default startup framebuffer is incomplete: 0x%04X",
                    static_cast<unsigned int>(startupFramebufferStatus));
    }
    frameTimeSamplesMs_.fill(0.0f);
    frameTimeSampleCursor_ = frameTimeSampleCount_ = 0u;
    lastChunkGenerationPumpMs_ = lastMeshBuildMs_ = lastGpuUploadMs_ = 0.0f;
    // MainActivity has already paused and saved the previous world on the GL
    // thread before changing storagePath_. Do not save the previous in-memory
    // world again here: storagePath_ now belongs to the NEW world.
    Shutdown(false);
    inventoryVisible_ = false;
    craftingVisible_ = false;
    pauseVisible_ = false;
    paused_ = false;
    playerIdentity_ = pendingPlayerIdentity_;
    if (!storagePath_.empty() && !protection_.Load(storagePath_ + ".claims"))
        ENGINE_LOGW("Claim file missing or damaged; protection remains fail-closed");
    world_ = VoxelWorld(0x4D464445u);
    player_ = Player();
    player_.SetAppearance(avatarAppearance_);
    inventory_ = Inventory();
    inventoryCursorSlot_ = -1;
    lastQuickbarSelection_ = 0xffffu;
    selectedItemToastUntil_ = 0.0;
    firstPersonItemId_ = 0xffffu;
    firstPersonSwitchStarted_ = 0.0;
    firstPersonActionStarted_ = 0.0;
    firstPersonActionKind_ = 0;
    progressionXp_ = 0u;
    progressionBlocksMined_ = 0u;
    progressionBlocksPlaced_ = 0u;
    progressionItemsCollected_ = 0u;
    progressionJumps_ = 0u;
    progressionWorldEntered_ = false;
    droppedItems_ = DroppedItemSystem();
    entities_ = EntitySystem();
    environment_ = EnvironmentSystem();
    remotePlayers_.clear();
    pendingBlockEdits_.clear();
    touches_.clear();
    inventoryVisible_ = false;
    pauseVisible_ = false;
    thirdPerson_ = false;
    crouching_ = false;
    player_.SetCrouching(false);
    miningPointerId_ = -1;
    miningElapsed_ = 0.0f;
    miningRequired_ = 0.0f;
    pickupToastText_.clear();
    entityMeshAccumulator_ = 0.0f;
    itemMeshAccumulator_ = 0.0f;
    minimapAccumulator_ = 0.0f;
    minimapSnapshot_.assign(32u * 32u, '.');
    minimapCenterX_ = minimapCenterZ_ = 0;
    playerHealth_ = 20.0f;
    playerHunger_ = 20.0f;
    hungerExhaustion_ = 0.0f;
    hungerDrainTimer_ = 0.0f;
    starvationTimer_ = 0.0f;
    regenerationTimer_ = 0.0f;
    hostileDamageCooldown_ = 0.0f;
    hostileSpawnTimer_ = 0.0f;
    hostileSpawnSequence_ = 0u;
    exitRequested_.store(false, std::memory_order_release);
    soundEvents_.store(0u, std::memory_order_release);

    multiplayerMode_ = pendingMultiplayerMode_;
    multiplayerSlot_ = pendingMultiplayerSlot_;
    gameMode_ = pendingGameMode_;
    allowCheats_ = pendingAllowCheats_;
    starterChestEnabled_ = pendingStarterChestEnabled_;
    requestedWorldSeed_ = pendingWorldSeed_;
    flatWorld_ = pendingFlatWorld_;
    difficulty_ = pendingDifficulty_;
    generateStructures_ = pendingGenerateStructures_;
    graphicsQuality_ = pendingGraphicsQuality_;
    renderDistanceChunks_ = pendingRenderDistanceChunks_;
    waterWaves_ = pendingWaterWaves_;
    fieldOfView_ = pendingFieldOfView_;
    contactShadows_ = pendingContactShadows_;
    player_.SetContactShadows(contactShadows_);
    entities_.SetContactShadows(contactShadows_);
    animationQuality_ = pendingAnimationQuality_;
    animationsEnabled_ = pendingAnimationsEnabled_;
    entityVisuals_.Clear();
    if (sheepModelBytes != nullptr && sheepModelSize > 0u) {
        std::string modelError;
        if (!entityVisuals_.LoadSheepModel(sheepModelBytes, sheepModelSize, modelError)) {
            ENGINE_LOGW("MAES sheep model rejected; retaining legacy kind 0 renderer: %s",
                        modelError.c_str());
        } else {
            ENGINE_LOGI("MAES sheep model loaded: %s", entityVisuals_.SheepDiagnostic().c_str());
        }
    } else {
        ENGINE_LOGW("MAES sheep model asset missing; retaining legacy kind 0 renderer");
    }
    player_.SetAnimationOptions(static_cast<std::uint8_t>(animationQuality_), animationsEnabled_);
    entities_.SetAnimationOptions(static_cast<std::uint8_t>(animationQuality_), animationsEnabled_);
    lookSensitivityX_ = pendingLookSensitivityX_;
    lookSensitivityY_ = pendingLookSensitivityY_;
    invertLookY_ = pendingInvertLookY_;
    leftHandedControls_ = pendingLeftHandedControls_;
    joystickDeadzone_ = pendingJoystickDeadzone_;
    autoJump_ = pendingAutoJump_;
    autoJumpCooldown_ = 0.0f;
    showHudStats_ = pendingShowHudStats_;
    ENGINE_LOGI("Starting Minefade Native Engine C++20 / OpenGL ES 3");
    const auto* glVersion = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    const auto* glRenderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    const auto* glVendor = reinterpret_cast<const char*>(glGetString(GL_VENDOR));
    const auto* glslVersion = reinterpret_cast<const char*>(glGetString(GL_SHADING_LANGUAGE_VERSION));
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
    ENGINE_LOGI("OpenGL version=%s GLSL=%s vendor=%s renderer=%s maxTexture=%d",
                glVersion != nullptr ? glVersion : "unknown",
                glslVersion != nullptr ? glslVersion : "unknown",
                glVendor != nullptr ? glVendor : "unknown",
                glRenderer != nullptr ? glRenderer : "unknown", maxTextureSize);

    const auto failInitialisation = [this](const std::string& reason) {
        GLenum glError = glGetError();
        lastInitError_ = reason;
        if (glError != GL_NO_ERROR) {
            char code[24]{};
            std::snprintf(code, sizeof(code), "0x%04X", static_cast<unsigned int>(glError));
            lastInitError_ += std::string(" | OpenGL error ") + code;
        }
        ENGINE_LOGE("World initialisation failed: %s; releasing partial GL and UI state",
                    lastInitError_.c_str());
        world_.CancelBackgroundWork();
        ModContentRegistry::Instance().Clear();
        Shutdown();
        return false;
    };

    if (minefade_core_abi_version() != MINEFADE_CORE_ABI_VERSION) {
        return failInitialisation("La versión ABI del núcleo Rust no coincide con la esperada por el motor C++.");
    }

    // Load data definitions before world/save loading, so the stable namespaced
    // block IDs are already registered when MFVOX data is decoded.
    LoadInventoryFavorites();
    std::vector<std::uint8_t> expandedModAtlas;
    int expandedModAtlasWidth = atlasWidth;
    int expandedModAtlasHeight = atlasHeight;
    std::string modContentError;
    if (!ModContentRegistry::Instance().Load(modsDirectory_, atlasPixels, atlasBytes,
            atlasWidth, atlasHeight, expandedModAtlas,
            expandedModAtlasWidth, expandedModAtlasHeight, modContentError)) {
        return failInitialisation("No se pudieron cargar los recursos de mods: " + modContentError);
    }
    atlasPixels = expandedModAtlas.data();
    atlasBytes = expandedModAtlas.size();
    atlasWidth = expandedModAtlasWidth;
    atlasHeight = expandedModAtlasHeight;

    // Apply validated MFMod v1 gameplay settings after the content registry is ready.
    LoadEnabledMods();

    // Load every registered external model before spawning its entity kind.
    for (const ModEntityDefinition& modEntity : ModContentRegistry::Instance().Entities()) {
        // A texture is optional: MFModel v1 stores per-face fallback colours,
        // so a model without an atlas texture must still be renderable.
        if (modEntity.runtimeKind < 64 || modEntity.modelPath.empty()) continue;
        const std::size_t separator = modEntity.id.find(':');
        if (separator == std::string::npos) continue;
        const std::filesystem::path packageRoot =
            std::filesystem::path(modsDirectory_) / modEntity.id.substr(0u, separator);
        std::error_code pathError;
        const std::filesystem::path canonicalRoot = std::filesystem::weakly_canonical(packageRoot, pathError);
        if (pathError) continue;
        const std::filesystem::path modelFile =
            std::filesystem::weakly_canonical(packageRoot / modEntity.modelPath, pathError);
        if (pathError) continue;
        const std::string rootPrefix = canonicalRoot.generic_string() + "/";
        const std::string modelName = modelFile.generic_string();
        if (modelName.rfind(rootPrefix, 0u) != 0u ||
            !std::filesystem::is_regular_file(modelFile, pathError) || pathError) continue;
        const std::uintmax_t modelBytes = std::filesystem::file_size(modelFile, pathError);
        if (pathError || modelBytes == 0u || modelBytes > 8u * 1024u * 1024u) continue;
        std::ifstream modelStream(modelFile, std::ios::binary);
        if (!modelStream) continue;
        const std::istreambuf_iterator<char> modelBegin(modelStream);
        const std::istreambuf_iterator<char> modelEnd;
        std::vector<std::uint8_t> modelData(modelBegin, modelEnd);
        if (modelData.size() != modelBytes) continue;

        EntityDefinition definition;
        definition.identifier = modEntity.id;
        definition.legacyKind = modEntity.runtimeKind;
        definition.modelPath = modEntity.modelPath;
        definition.texturePath = modEntity.texturePath;
        definition.textureAtlasTile = modEntity.textureTile;
        definition.animationPath = modEntity.animationPath;
        definition.controllerPath = modEntity.controllerPath;
        definition.width = modEntity.width;
        definition.height = modEntity.height;
        definition.eyeHeight = modEntity.eyeHeight;
        std::string modelError;
        if (!entityVisuals_.LoadModEntityModel(modEntity.runtimeKind, definition,
                modelData.data(), modelData.size(), modelError)) {
            ENGINE_LOGW("Mod entity model %s was rejected: %s",
                        modEntity.id.c_str(), modelError.c_str());
        }
    }

    // Clear any stale driver error before attributing a failure to a startup stage.
    while (glGetError() != GL_NO_ERROR) { }
    if (!CreateWorldProgram()) {
        std::string reason = "No se pudo compilar o enlazar el shader principal del mundo.";
        if (!gWorldShaderDiagnostic.empty()) {
            reason += "\nDetalle GLSL: " + gWorldShaderDiagnostic;
        }
        return failInitialisation(reason);
    }
    if (!UploadBlockAtlas(atlasPixels, atlasBytes, atlasWidth, atlasHeight)) {
        return failInitialisation("No se pudo cargar la textura atlas de bloques. Comprueba sus dimensiones, memoria gráfica y GL_MAX_TEXTURE_SIZE.");
    }
    if (sheepTextureRgba != nullptr && sheepTextureBytes > 0u)
        UploadSheepTexture(sheepTextureRgba, sheepTextureBytes);
    glGenVertexArrays(1, &entityVao_);
    glGenBuffers(1, &entityVbo_);
    glGenVertexArrays(1, &maesEntityVao_);
    glGenBuffers(1, &maesEntityVbo_);
    glGenVertexArrays(1, &modEntityVao_);
    glGenBuffers(1, &modEntityVbo_);
    glGenVertexArrays(1, &itemVao_);
    glGenBuffers(1, &itemVbo_);
    if (entityVao_ == 0 || entityVbo_ == 0 ||
        maesEntityVao_ == 0 || maesEntityVbo_ == 0 ||
        modEntityVao_ == 0 || modEntityVbo_ == 0 ||
        itemVao_ == 0 || itemVbo_ == 0)
        return failInitialisation("El controlador no pudo reservar los VAO/VBO de entidades u objetos. Posible falta de memoria gráfica.");
    if (const GLenum error = glGetError(); error != GL_NO_ERROR) {
        char code[24]{};
        std::snprintf(code, sizeof(code), "0x%04X", static_cast<unsigned int>(error));
        return failInitialisation(std::string("Error al reservar buffers OpenGL: ") + code);
    }

    starterChestOpen_ = false;
    activeContainerKey_ = {{0, 0, 0}};
    containers_.clear();
    starterChestContents_ = {{1064u, 5064u, 64016u, 6004u, 3064u, 0u, 0u, 0u, 0u}};
    bool loadedExistingWorld = false;
    ENGINE_LOGI("World startup: mode=%s storage=%s seed=%u",
        multiplayerMode_ ? "multiplayer" : "singleplayer",
        storagePath_.empty() ? "<empty>" : storagePath_.c_str(), requestedWorldSeed_);
    if (multiplayerMode_) {
        // The host opens the selected local save; joining peers generate the same
        // deterministic terrain from the host's advertised seed and settings.
        const bool hasWorldSavePath = storagePath_.size() >= 8u &&
            storagePath_.compare(storagePath_.size() - 8u, 8u, ".mfworld") == 0;
        if (multiplayerSlot_ == 0 && hasWorldSavePath) {
            loadedExistingWorld = world_.Load(storagePath_, player_.position, inventory_.counts);
            if (loadedExistingWorld) world_.SetGenerationOptions(flatWorld_, generateStructures_);
        }
        if (!loadedExistingWorld) {
            world_ = VoxelWorld(requestedWorldSeed_, flatWorld_, generateStructures_);
        }
        const bool isExistingHostWorld = loadedExistingWorld && multiplayerSlot_ == 0;
        const int spawnX = 8 + (multiplayerSlot_ % 4) * 2;
        const int spawnZ = 8 + ((multiplayerSlot_ / 4) % 4) * 2;
        if (!isExistingHostWorld) {
            player_.position = {static_cast<float>(spawnX),
                                static_cast<float>(world_.GetSurfaceHeight(spawnX, spawnZ)) + 1.05f,
                                static_cast<float>(spawnZ)};
        }
        // Loaded worlds may have their player thousands of blocks from origin.
        // Generate only the spawn chunk synchronously; the surrounding ring is
        // queued below so lower-memory Android devices do not allocate nine
        // full chunks while EGL is still initialising.
        const int generationX = isExistingHostWorld
            ? static_cast<int>(std::floor(player_.position.x)) : spawnX;
        const int generationZ = isExistingHostWorld
            ? static_cast<int>(std::floor(player_.position.z)) : spawnZ;
        world_.GenerateAround(generationX, generationZ, 0);
        world_.RequestGenerateAround(generationX, generationZ, renderDistanceChunks_,
                                     player_.Forward().x, player_.Forward().z);
    } else if (!storagePath_.empty()) {
        loadedExistingWorld = world_.Load(storagePath_, player_.position, inventory_.counts);
        if (loadedExistingWorld) world_.SetGenerationOptions(flatWorld_, generateStructures_);
        if (!loadedExistingWorld) {
            // Preserve an unreadable existing save before making a fresh world.
            std::error_code backupError;
            const bool saveExists = std::filesystem::exists(storagePath_, backupError) && !backupError;
            if (saveExists) {
                const std::string backupPath = storagePath_ + ".recovery-backup";
                std::filesystem::copy_file(storagePath_, backupPath,
                    std::filesystem::copy_options::none, backupError);
                if (!backupError) ENGINE_LOGE("Unreadable world preserved at %s", backupPath.c_str());
                else ENGINE_LOGE("Could not preserve unreadable world: %s", backupError.message().c_str());
            }
            world_ = VoxelWorld(requestedWorldSeed_, flatWorld_, generateStructures_);
            world_.GenerateAround(8, 8, 0);
            player_.position = {8.0f, static_cast<float>(world_.GetSurfaceHeight(8, 8)) + 1.05f, 8.0f};
        }
    } else {
        world_ = VoxelWorld(requestedWorldSeed_);
        world_.GenerateAround(8, 8, 0);
        player_.position = {8.0f, static_cast<float>(world_.GetSurfaceHeight(8, 8)) + 1.05f, 8.0f};
    }
    ENGINE_LOGI("World data ready: loaded=%d chunks=%zu blockBytes=%zu seed=%u",
        loadedExistingWorld ? 1 : 0, world_.ChunkCount(), world_.ChunkStorageBytes(), world_.Seed());
    if (loadedExistingWorld && !storagePath_.empty()) {
        // Progression uses a sidecar to keep old MFVOX world formats byte-compatible.
        std::ifstream progressionFile(storagePath_ + ".progression", std::ios::binary);
        if (progressionFile) {
            std::uint32_t magic = 0u, version = 0u, savedXp = 0u;
            std::uint32_t mined = 0u, placed = 0u, collected = 0u, jumps = 0u;
            std::uint32_t entered = 0u;
            progressionFile.read(reinterpret_cast<char*>(&magic), sizeof(magic));
            progressionFile.read(reinterpret_cast<char*>(&version), sizeof(version));
            progressionFile.read(reinterpret_cast<char*>(&savedXp), sizeof(savedXp));
            progressionFile.read(reinterpret_cast<char*>(&mined), sizeof(mined));
            progressionFile.read(reinterpret_cast<char*>(&placed), sizeof(placed));
            progressionFile.read(reinterpret_cast<char*>(&collected), sizeof(collected));
            progressionFile.read(reinterpret_cast<char*>(&jumps), sizeof(jumps));
            progressionFile.read(reinterpret_cast<char*>(&entered), sizeof(entered));
            if (progressionFile && progressionFile.peek() == std::char_traits<char>::eof() &&
                magic == 0x4D465052u && version == 1u && savedXp <= 100000000u &&
                mined <= 10000000u && placed <= 10000000u && collected <= 10000000u &&
                jumps <= 10000000u && entered <= 1u) {
                progressionXp_ = savedXp;
                progressionBlocksMined_ = mined;
                progressionBlocksPlaced_ = placed;
                progressionItemsCollected_ = collected;
                progressionJumps_ = jumps;
                progressionWorldEntered_ = entered != 0u;
            } else {
                ENGINE_LOGW("Ignored invalid progression sidecar; starting progression safely");
            }
        }
        // Survival stats are stored in a validated sidecar so MFVOX001/002/003
        // remain byte-for-byte compatible with existing worlds.
        std::ifstream survivalFile(storagePath_ + ".survival", std::ios::binary);
        if (survivalFile) {
            std::uint32_t magic = 0u;
            std::uint32_t version = 0u;
            float savedHealth = 20.0f;
            float savedHunger = 20.0f;
            survivalFile.read(reinterpret_cast<char*>(&magic), sizeof(magic));
            survivalFile.read(reinterpret_cast<char*>(&version), sizeof(version));
            survivalFile.read(reinterpret_cast<char*>(&savedHealth), sizeof(savedHealth));
            survivalFile.read(reinterpret_cast<char*>(&savedHunger), sizeof(savedHunger));
            if (survivalFile && survivalFile.peek() == std::char_traits<char>::eof() &&
                magic == 0x4D465356u && version == 1u &&
                std::isfinite(savedHealth) && std::isfinite(savedHunger) &&
                savedHealth >= 0.0f && savedHealth <= 20.0f &&
                savedHunger >= 0.0f && savedHunger <= 20.0f) {
                playerHealth_ = savedHealth;
                playerHunger_ = savedHunger;
            } else {
                ENGINE_LOGW("Ignored invalid survival sidecar; retaining safe default health/hunger");
            }
        }
        std::ifstream durabilityFile(storagePath_ + ".durability", std::ios::binary);
        if (durabilityFile) {
            std::uint32_t magic = 0u;
            std::uint32_t version = 0u;
            std::array<std::uint16_t, Inventory::kSlotCount> savedDurability{};
            durabilityFile.read(reinterpret_cast<char*>(&magic), sizeof(magic));
            durabilityFile.read(reinterpret_cast<char*>(&version), sizeof(version));
            durabilityFile.read(reinterpret_cast<char*>(savedDurability.data()),
                static_cast<std::streamsize>(sizeof(savedDurability)));
            bool valid = durabilityFile && durabilityFile.peek() == std::char_traits<char>::eof() &&
                magic == 0x4D464459u && version == 1u;
            if (valid) {
                for (std::size_t slot = 0; slot < savedDurability.size(); ++slot) {
                    if (savedDurability[slot] > 2000u) { valid = false; break; }
                    const std::uint16_t itemId = static_cast<std::uint16_t>(inventory_.counts[slot] / 1000u);
                    if (itemId == 0u) savedDurability[slot] = 0u;
                }
            }
            if (valid) inventory_.toolDurability = savedDurability;
            else ENGINE_LOGW("Ignored invalid tool durability sidecar; legacy tools start at full durability");
        }
        std::ifstream gearFile(storagePath_ + ".armor", std::ios::binary);
        if (gearFile) {
            std::array<std::uint16_t,4> savedGear{};
            gearFile.read(reinterpret_cast<char*>(savedGear.data()),
                          static_cast<std::streamsize>(sizeof(savedGear)));
            if (gearFile && gearFile.peek() == std::char_traits<char>::eof()) {
                for (std::size_t slot = 0; slot < savedGear.size(); ++slot) {
                    const BlockDefinition* item = GetBlockDefinition(static_cast<BlockId>(savedGear[slot]));
                    if (item == nullptr) continue;
                    const std::string_view key(item->key);
                    const bool valid = slot == 0 ? key.find("_helmet") != std::string_view::npos :
                        slot == 1 ? key.find("_chestplate") != std::string_view::npos :
                        slot == 2 ? key.find("_leggings") != std::string_view::npos :
                                    key.find("_boots") != std::string_view::npos;
                    if (valid) inventory_.equippedArmor[slot] = savedGear[slot];
                }
            }
        }
    }
    if (starterChestEnabled_ && !loadedExistingWorld && !multiplayerMode_) {
        const int chestX = 8;
        const int chestZ = 6;
        const int chestY = world_.GetSurfaceHeight(chestX, chestZ) + 1;
        world_.SetBlock(chestX, chestY, chestZ, BlockId::Chest);
    } else if (starterChestEnabled_ && loadedExistingWorld && !storagePath_.empty()) {
        std::ifstream chestFile(storagePath_ + ".chest", std::ios::binary);
        if (chestFile) {
            std::array<std::uint32_t,9> saved{};
            chestFile.read(reinterpret_cast<char*>(saved.data()),
                           static_cast<std::streamsize>(sizeof(saved)));
            if (chestFile && chestFile.peek() == std::char_traits<char>::eof())
                starterChestContents_ = saved;
        }
    }
    if (!LoadContainers()) {
        ENGINE_LOGW("Container sidecar was invalid; keeping the safe empty-container state");
    }
    if (!storagePath_.empty()) {
        std::ifstream input(storagePath_ + ".spawn", std::ios::binary);
        std::uint32_t magic = 0u, version = 0u;
        Vec3 point{};
        if (input && input.read(reinterpret_cast<char*>(&magic), sizeof(magic)) &&
            input.read(reinterpret_cast<char*>(&version), sizeof(version)) &&
            input.read(reinterpret_cast<char*>(&point), sizeof(point)) &&
            input.peek() == std::char_traits<char>::eof() &&
            magic == 0x4D465350u && version == 1u &&
            std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z) &&
            point.y >= 0.0f && point.y < static_cast<float>(VoxelWorld::kWorldHeight - 2)) {
            spawnPoint_ = point; spawnPointSet_ = true;
        }
    }
    if (spawnPointSet_) player_.position = spawnPoint_;
    if (!player_.ResolveSafeSpawn(world_)) {
        ENGINE_LOGE("Saved spawn is obstructed and no nearby safe position was found");
        world_.GenerateAround(8, 8, 0);
        player_.position = {8.0f, static_cast<float>(world_.GetSurfaceHeight(8, 8)) + 1.001f, 8.0f};
        if (!player_.ResolveSafeSpawn(world_)) {
            ENGINE_LOGE("Fresh spawn recovery failed; generated terrain has no safe player location");
            return failInitialisation("No se pudo encontrar una posición segura para aparecer incluso después de regenerar el terreno inicial.");
        }
    }
    if (!multiplayerMode_) {
        // Stream the nearby ring after the first frame. Synchronously generating
        // nine 16x16x96 chunks and building their meshes here can stall EGL startup
        // on lower-end Android GPUs and trigger the world's loading timeout.
        world_.RequestGenerateAround(static_cast<int>(std::floor(player_.position.x)),
                                     static_cast<int>(std::floor(player_.position.z)),
                                     renderDistanceChunks_,
                                     player_.Forward().x, player_.Forward().z);
    }
    footstepElapsed_ = 0.0f;
    surfaceParticles_.clear();
    particleSequence_ = 0u;
    wasInWater_ = false;
    wasInLava_ = false;
    lastChunkX_ = static_cast<int>(std::floor(player_.position.x / 16.0f));
    lastChunkZ_ = static_cast<int>(std::floor(player_.position.z / 16.0f));
    player_.SetSpeedMultiplier(modPlayerSpeed_);
    player_.SetJumpMultiplier(modPlayerJump_);
    player_.crouchSpeedMultiplier = modCrouchSpeed_;
    entities_.SetSpeedMultiplier(modEntitySpeed_);
    entities_.SetModOptions(modPassiveEntitySpeed_, modHostileEntitySpeed_,
                            modFleeRadius_, modAlertRadius_, modSpawnRadius_, modEntityCap_,
                            modSpawnInterval_, modSpawnDistance_, modPassiveEntityCap_);
    droppedItems_.SetModOptions(modPickupRadius_, modDropLifetime_);
    entities_.SpawnInitial(world_);
    const Vec3 modSpawn = player_.position;
    for (int i = 0; i < modSheepSpawns_; ++i) entities_.SpawnEntity(modSpawn, 0, world_);
    for (int i = 0; i < modCowSpawns_; ++i) entities_.SpawnEntity(modSpawn, 1, world_);
    for (int i = 0; i < modBirdSpawns_; ++i) entities_.SpawnEntity(modSpawn, 2, world_);
    for (int i = 0; i < modPigSpawns_; ++i) entities_.SpawnEntity(modSpawn, 3, world_);
    for (int i = 0; i < modRabbitSpawns_; ++i) entities_.SpawnEntity(modSpawn, 6, world_);
    for (int i = 0; i < modZombieSpawns_; ++i) entities_.SpawnEntity(modSpawn, 4, world_);
    for (int i = 0; i < modSkeletonSpawns_; ++i) entities_.SpawnEntity(modSpawn, 5, world_);
    for (const ModEntityDefinition& modEntity : ModContentRegistry::Instance().Entities()) {
        if (!entityVisuals_.IsModEntityReady(modEntity.runtimeKind)) continue;
        for (int count = 0; count < modEntity.spawnCount; ++count) {
            if (!entities_.SpawnModEntity(modSpawn, modEntity.runtimeKind,
                    modEntity.health, modEntity.damage, modEntity.hostile, world_)) break;
        }
    }
    // Build only the spawn chunk synchronously so the first world frame contains terrain.
    // All neighbouring chunks are streamed by the bounded generation/mesh queues.
    ENGINE_LOGI("Building initial spawn mesh");
    world_.BuildMesh(meshBuildScratch_, static_cast<int>(std::floor(player_.position.x)),
        static_cast<int>(std::floor(player_.position.z)), 0, nullptr, nullptr, 0u, false, lodEnabled_);
    UploadWorldMesh();
    UploadTransparentWorldMesh();
    RebuildEntityMesh();
    UploadEntityMesh();
    UploadItemMesh();
    ENGINE_LOGI("Initial mesh upload complete: opaque=%zu transparent=%zu entity=%zu item=%zu",
        worldRenderer_.OpaqueVertexCount(), worldRenderer_.TransparentVertexCount(),
        entityMesh_.size(), itemMesh_.size());
    if (const GLenum error = glGetError(); error != GL_NO_ERROR) {
        char code[24]{};
        std::snprintf(code, sizeof(code), "0x%04X", static_cast<unsigned int>(error));
        return failInitialisation(std::string("Falló la construcción o transferencia de las mallas del mundo: ") + code);
    }

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glDisable(GL_BLEND);
    glViewport(0, 0, width_, height_);

    // Keep the generated atlas available to RmlUi so quickbar/inventory icons
    // are cropped from the exact same block textures used by the 3D renderer.
    ui_.SetBlockAtlas(atlasPixels,atlasBytes,atlasWidth,atlasHeight);
    ui_.SetModResourceRoots(ModContentRegistry::Instance().PackageRoots());
    ui_.SetStatusVisible(showHudStats_);
    ui_.SetLeftHanded(leftHandedControls_);
    ui_.SetControlMode(controlMode_);
    if (!ui_.Initialise(width_, height_, displayDensity,
                        [this](const std::string& action) { HandleUiAction(action); })) {
        lastInitError_ = "El HUD RmlUi no está disponible; se activarán los controles Android de respaldo.";
        if (!ui_.LastError().empty()) lastInitError_ += "\nDiagnóstico RmlUi: " + ui_.LastError();
        ENGINE_LOGE("RmlUi unavailable; continuing with Android fallback controls: %s",
                    lastInitError_.c_str());
        // The world renderer and simulation are independent from RmlUi. A HUD
        // parser/driver error must not discard a valid world or make it unplayable.
    }
    std::vector<std::string> modUiLabels;
    for (const ModUiDocument& entry : ModContentRegistry::Instance().UiDocuments())
        modUiLabels.push_back(entry.modId + " · " + entry.relativePath);
    ui_.SetModUiDocuments(modUiLabels);
    ui_.SetHudControlLayout(hudControlLayout_);
    ui_.SetRenderDistanceChunks(renderDistanceChunks_);
    lastFrame_ = std::chrono::steady_clock::now();
    lastStats_ = lastFrame_;
    ready_ = true;
    paused_ = false;
    progressionWorldEntered_ = true;
    thirdPerson_ = false;
    thirdPersonFront_ = false;
    fallbackMovementButtons_.fill(false);
    ui_.SetPerspectiveEnabled(false);
    ui_.SetMinimapShape(minimapShape_);
    ui_.SetMinimapVisible(minimapVisible_);
    ui_.SetMinimapPosition(minimapPosition_);
    minimapCacheValid_ = false;
    worldMapCacheValid_ = false;
    ui_.SetChestButtonVisible(false);
    RefreshInventoryUi();
    ENGINE_LOGI("World ready: %zu chunks, %d GPU vertices, seed=%u",
                world_.ChunkCount(),
                worldRenderer_.OpaqueVertexCount() + worldRenderer_.TransparentVertexCount(),
                world_.Seed());
    // Commit the first generated world immediately. This makes the first launch
    // distinguishable from an empty menu and ensures the next launch can continue it.
    if (!SaveWorld()) {
        ENGINE_LOGW("World entered, but the initial save did not complete; the session remains playable");
    }
    return true;
}


bool Engine::RestoreGlContext(float displayDensity, const std::uint8_t* atlasPixels,
                              std::size_t atlasBytes, int atlasWidth, int atlasHeight,
                              const std::uint8_t* sheepTextureRgba,
                              std::size_t sheepTextureBytes) {
    if (!ready_) {
        lastInitError_ = "No hay una sesión de mundo activa que restaurar.";
        return false;
    }
    if (atlasPixels == nullptr || atlasWidth <= 0 || atlasHeight <= 0) {
        lastInitError_ = "No se pudo restaurar el atlas de bloques tras recrear OpenGL.";
        return false;
    }
    const bool wasPaused = paused_;
    if ((!multiplayerMode_ || multiplayerSlot_ == 0) && !storagePath_.empty())
        SaveWorld();

    // Drop only GPU objects. Keep world/chunks/player/inventory/entities in CPU memory.
    ready_ = false;
    ui_.Shutdown();
    worldRenderer_.Shutdown();
    firstPersonRenderer_.Shutdown();
    if (entityVbo_ != 0) glDeleteBuffers(1, &entityVbo_);
    if (entityVao_ != 0) glDeleteVertexArrays(1, &entityVao_);
    if (maesEntityVbo_ != 0) glDeleteBuffers(1, &maesEntityVbo_);
    if (maesEntityVao_ != 0) glDeleteVertexArrays(1, &maesEntityVao_);
    if (modEntityVbo_ != 0) glDeleteBuffers(1, &modEntityVbo_);
    if (modEntityVao_ != 0) glDeleteVertexArrays(1, &modEntityVao_);
    if (itemVbo_ != 0) glDeleteBuffers(1, &itemVbo_);
    if (itemVao_ != 0) glDeleteVertexArrays(1, &itemVao_);
    if (worldProgram_ != 0) glDeleteProgram(worldProgram_);
    if (blockAtlasTexture_ != 0) glDeleteTextures(1, &blockAtlasTexture_);
    if (sheepTexture_ != 0) glDeleteTextures(1, &sheepTexture_);
    entityVbo_ = entityVao_ = itemVbo_ = itemVao_ = 0;
    maesEntityVao_ = maesEntityVbo_ = 0;
    modEntityVao_ = modEntityVbo_ = 0;
    worldProgram_ = blockAtlasTexture_ = sheepTexture_ = 0;
    entityVertexCount_ = maesEntityVertexCount_ = modEntityVertexCount_ = itemVertexCount_ = 0;
    firstPersonItemId_ = 0xffffu;
    worldChunkViews_.clear();
    while (glGetError() != GL_NO_ERROR) { }

    const auto fail = [this](const std::string& reason) {
        lastInitError_ = reason;
        ready_ = false;
        ENGINE_LOGE("OpenGL context restoration failed: %s", reason.c_str());
        return false;
    };
    if (!CreateWorldProgram()) {
        std::string reason = "No se pudo recrear el shader del mundo.";
        if (!gWorldShaderDiagnostic.empty()) reason += " " + gWorldShaderDiagnostic;
        return fail(reason);
    }
    if (!UploadBlockAtlas(atlasPixels, atlasBytes, atlasWidth, atlasHeight))
        return fail("No se pudo volver a subir el atlas de bloques a la GPU.");
    if (sheepTextureRgba != nullptr && sheepTextureBytes > 0u)
        UploadSheepTexture(sheepTextureRgba, sheepTextureBytes);

    glGenVertexArrays(1, &entityVao_);
    glGenBuffers(1, &entityVbo_);
    glGenVertexArrays(1, &maesEntityVao_);
    glGenBuffers(1, &maesEntityVbo_);
    glGenVertexArrays(1, &modEntityVao_);
    glGenBuffers(1, &modEntityVbo_);
    glGenVertexArrays(1, &itemVao_);
    glGenBuffers(1, &itemVbo_);
    if (entityVao_ == 0 || entityVbo_ == 0 || maesEntityVao_ == 0 ||
        maesEntityVbo_ == 0 || modEntityVao_ == 0 || modEntityVbo_ == 0 ||
        itemVao_ == 0 || itemVbo_ == 0)
        return fail("El controlador no pudo recrear los buffers de entidades y objetos.");
    if (const GLenum error = glGetError(); error != GL_NO_ERROR) {
        char code[24]{};
        std::snprintf(code, sizeof(code), "0x%04X", static_cast<unsigned int>(error));
        return fail(std::string("Error al recrear buffers OpenGL: ") + code);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glViewport(0, 0, std::max(width_, 1), std::max(height_, 1));

    RebuildEntityMesh();
    UploadEntityMesh();
    UploadItemMesh();
    UploadWorldMesh();

    ui_.SetBlockAtlas(atlasPixels, atlasBytes, atlasWidth, atlasHeight);
    ui_.SetModResourceRoots(ModContentRegistry::Instance().PackageRoots());
    ui_.SetStatusVisible(showHudStats_);
    ui_.SetLeftHanded(leftHandedControls_);
    ui_.SetControlMode(controlMode_);
    if (!ui_.Initialise(width_, height_, displayDensity,
            [this](const std::string& action) { HandleUiAction(action); })) {
        ENGINE_LOGE("RmlUi restore failed; Android fallback controls remain available: %s",
                    ui_.LastError().c_str());
    }
    std::vector<std::string> restoredModUiLabels;
    for (const ModUiDocument& entry : ModContentRegistry::Instance().UiDocuments())
        restoredModUiLabels.push_back(entry.modId + " · " + entry.relativePath);
    ui_.SetModUiDocuments(restoredModUiLabels);
    ui_.SetHudControlLayout(hudControlLayout_);
    ui_.SetRenderDistanceChunks(renderDistanceChunks_);
    ui_.Resize(width_, height_);
    ui_.SetPerspectiveEnabled(thirdPerson_);
    ui_.SetMinimapShape(minimapShape_);
    ui_.SetCrouchEnabled(crouching_);
    ui_.SetChestButtonVisible(starterChestEnabled_ && !multiplayerMode_);
    ui_.SetPanelVisible("inventory-panel", inventoryVisible_);
    ui_.SetPanelVisible("crafting-panel", craftingVisible_);
    ui_.SetPanelVisible("pause-panel", pauseVisible_);
    ui_.SetPanelVisible("starter-chest-panel", starterChestOpen_);
    RefreshInventoryUi();
    firstPersonRenderer_.Upload();

    paused_ = wasPaused;
    ready_ = true;
    lastFrame_ = std::chrono::steady_clock::now();
    lastStats_ = lastFrame_;
    lastInitError_.clear();
    ENGINE_LOGI("OpenGL ES context restored without reloading the active Minefade world");
    return true;
}

void Engine::Shutdown(bool saveWorld) {
    // Workers capture the VoxelWorld instance. Join them before a later nativeInit
    // move-assigns a fresh world or clears registries used by terrain generation.
    world_.CancelBackgroundWork();
    if (saveWorld && ready_) SaveWorld();
    ui_.Shutdown();
    worldRenderer_.Shutdown();
    firstPersonRenderer_.Shutdown();
    firstPersonItemId_ = 0xffffu;
    firstPersonSwitchStarted_ = 0.0;
    firstPersonActionStarted_ = 0.0;
    firstPersonActionKind_ = 0;
    if (entityVbo_ != 0) glDeleteBuffers(1, &entityVbo_);
    if (entityVao_ != 0) glDeleteVertexArrays(1, &entityVao_);
    if (maesEntityVbo_ != 0) glDeleteBuffers(1, &maesEntityVbo_);
    if (maesEntityVao_ != 0) glDeleteVertexArrays(1, &maesEntityVao_);
    if (modEntityVbo_ != 0) glDeleteBuffers(1, &modEntityVbo_);
    if (modEntityVao_ != 0) glDeleteVertexArrays(1, &modEntityVao_);
    if (itemVbo_ != 0) glDeleteBuffers(1, &itemVbo_);
    if (itemVao_ != 0) glDeleteVertexArrays(1, &itemVao_);
    if (worldProgram_ != 0) glDeleteProgram(worldProgram_);
    if (blockAtlasTexture_ != 0) glDeleteTextures(1, &blockAtlasTexture_);
    if (sheepTexture_ != 0) glDeleteTextures(1, &sheepTexture_);
    entityVbo_ = entityVao_ = itemVbo_ = itemVao_ = 0;
    maesEntityVao_ = maesEntityVbo_ = 0;
    modEntityVao_ = modEntityVbo_ = 0;
    worldProgram_ = blockAtlasTexture_ = sheepTexture_ = 0;
    mvpLocation_ = lightLocation_ = daylightLocation_ = atlasLocation_ = useAtlasLocation_ = -1;
    entityTextureLocation_ = useEntityTextureLocation_ = -1;
    timeLocation_ = qualityLocation_ = waterWavesLocation_ = -1;
    lavaAnimationsLocation_ = leafWindLocation_ = leafWindStrengthLocation_ = -1;
    cameraLocation_ = fogColorLocation_ = fogNearLocation_ = fogFarLocation_ = -1;
    entityVertexCount_ = maesEntityVertexCount_ = modEntityVertexCount_ = itemVertexCount_ = 0;
    worldChunkViews_.clear();
    meshBuildScratch_.clear();
    ready_ = false;
    touches_.clear();
}

void Engine::Resize(int width, int height) {
    // Surface callbacks may briefly report zero while Android is recreating a
    // window. Keep the last valid extent instead of forcing a 1x1 viewport.
    if (width <= 0 || height <= 0) {
        ENGINE_LOGW("Ignoring invalid EGL surface extent %dx%d; keeping %dx%d",
                    width, height, width_, height_);
        return;
    }
    width_ = width;
    height_ = height;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, width_, height_);
    const GLenum framebufferStatus = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (framebufferStatus != GL_FRAMEBUFFER_COMPLETE) {
        ENGINE_LOGE("Window framebuffer incomplete after resize %dx%d: 0x%04X",
                    width_, height_, static_cast<unsigned int>(framebufferStatus));
    }
    ui_.Resize(width_, height_);
}

void Engine::RebuildWorldMesh() {
    // Always use VoxelWorld's immutable one-chunk background path during
    // gameplay. The old balanced/high path launched several parallel jobs
    // and immediately waited for all of them in this GL/render thread, which
    // caused visible frame stalls while exploring or editing dense chunks.
    // GPU upload throughput still follows the selected graphics profile;
    // CPU meshing is deliberately incremental until a persistent worker pool
    // can provide parallelism without blocking the render thread.
    constexpr std::size_t meshBudget = 1u;
    const auto buildStart = std::chrono::steady_clock::now();
    world_.BuildMesh(meshBuildScratch_, static_cast<int>(std::floor(player_.position.x)),
                     static_cast<int>(std::floor(player_.position.z)),
                     renderDistanceChunks_, nullptr, nullptr, meshBudget, false, lodEnabled_);
    lastMeshBuildMs_ = std::chrono::duration<float, std::milli>(
        std::chrono::steady_clock::now() - buildStart).count();
}

void Engine::UploadWorldMesh() {
    const auto uploadStart = std::chrono::steady_clock::now();
    const int centerX = static_cast<int>(std::floor(player_.position.x));
    const int centerZ = static_cast<int>(std::floor(player_.position.z));
    world_.GetChunkMeshViews(centerX, centerZ, renderDistanceChunks_, worldChunkViews_);
    const std::size_t uploadBudget = graphicsQuality_ <= 0 ? 1u
        : (graphicsQuality_ >= 2 ? 3u : 2u);
    const std::size_t byteBudget = graphicsQuality_ <= 0 ? 256u * 1024u
        : (graphicsQuality_ >= 2 ? 2u * 1024u * 1024u : 768u * 1024u);
    const double timeBudgetMs = graphicsQuality_ <= 0 ? 1.5
        : (graphicsQuality_ >= 2 ? 4.0 : 2.5);
    const std::size_t residentGpuBudget = graphicsQuality_ <= 0 ? 24u * 1024u * 1024u
        : (graphicsQuality_ >= 2 ? 80u * 1024u * 1024u : 48u * 1024u * 1024u);
    if (!worldRenderer_.Sync(worldChunkViews_, player_.CameraPosition(),
                             uploadBudget, byteBudget, timeBudgetMs, residentGpuBudget)) {
        ENGINE_LOGE("One or more chunk GPU buffers could not be synchronized; affected chunks will retry on the next upload pass");
    }
    lastGpuUploadMs_ = std::chrono::duration<float, std::milli>(
        std::chrono::steady_clock::now() - uploadStart).count();
}

void Engine::UploadTransparentWorldMesh() {
    // Opaque and transparent per-chunk buffers are synchronized together.
}

void Engine::SpawnFootstepParticles(BlockId surface, int intensity) {
    if (!surfaceParticlesEnabled_ || intensity <= 0) return;
    const BlockDefinition* definition = GetBlockDefinition(surface);
    const std::string_view key = definition != nullptr
        ? std::string_view(definition->key) : std::string_view{};
    std::array<float, 3> color{{0.48f, 0.39f, 0.27f}};
    float size = 0.030f;
    float lifetime = 0.34f;
    float lift = 0.38f;
    if (key.find("sand") != std::string_view::npos || key.find("gravel") != std::string_view::npos) {
        color = {{0.73f, 0.62f, 0.40f}};
        size = 0.024f;
        lifetime = 0.30f;
        lift = 0.30f;
    } else if (key.find("grass") != std::string_view::npos ||
               key.find("dirt") != std::string_view::npos ||
               key.find("podzol") != std::string_view::npos ||
               key.find("mycelium") != std::string_view::npos ||
               key.find("mud") != std::string_view::npos ||
               key.find("clay") != std::string_view::npos) {
        color = key.find("grass") != std::string_view::npos
            ? std::array<float,3>{{0.35f, 0.43f, 0.25f}}
            : std::array<float,3>{{0.43f, 0.31f, 0.21f}};
        size = 0.030f;
        lifetime = 0.38f;
    } else if (key.find("deepslate") != std::string_view::npos ||
               key.find("slate") != std::string_view::npos ||
               key.find("basalt") != std::string_view::npos ||
               key.find("blackstone") != std::string_view::npos) {
        color = {{0.30f, 0.32f, 0.35f}};
        size = 0.027f;
        lifetime = 0.42f;
        lift = 0.48f;
    } else if (key.find("stone") != std::string_view::npos ||
               key.find("cobble") != std::string_view::npos ||
               key.find("granite") != std::string_view::npos ||
               key.find("diorite") != std::string_view::npos ||
               key.find("andesite") != std::string_view::npos ||
               key.find("tuff") != std::string_view::npos) {
        color = {{0.53f, 0.55f, 0.57f}};
        size = 0.026f;
        lifetime = 0.36f;
        lift = 0.50f;
    } else if (key.find("snow") != std::string_view::npos ||
               key.find("ice") != std::string_view::npos) {
        color = {{0.78f, 0.88f, 0.96f}};
        size = 0.022f;
        lifetime = 0.48f;
        lift = 0.52f;
    } else if (key.find("wood") != std::string_view::npos ||
               key.find("plank") != std::string_view::npos ||
               key.find("log") != std::string_view::npos) {
        color = {{0.48f, 0.34f, 0.22f}};
        size = 0.025f;
        lifetime = 0.34f;
    }
    const int boundedCount = std::clamp(intensity, 1, 10);
    for (int i = 0; i < boundedCount; ++i) {
        if (surfaceParticles_.size() >= 192u) surfaceParticles_.erase(surfaceParticles_.begin(),
            surfaceParticles_.begin() + static_cast<std::ptrdiff_t>(surfaceParticles_.size() - 191u));
        const std::uint32_t sequence = ++particleSequence_;
        const float seed = static_cast<float>(sequence);
        const float side = std::sin(seed * 12.9898f) * 0.30f;
        const float forward = std::cos(seed * 7.233f) * 0.25f;
        SurfaceParticle particle;
        particle.position = {player_.position.x + side,
            player_.position.y + 0.10f + std::fmod(seed * 0.17f, 0.07f),
            player_.position.z + forward};
        particle.velocity = {side * 1.9f + player_.movementX * 0.22f,
            lift + std::fmod(seed * 0.31f, 0.24f),
            forward * 1.9f + player_.movementY * 0.22f};
        particle.color = color;
        particle.age = 0.0f;
        particle.lifetime = lifetime + std::fmod(seed * 0.13f, 0.12f);
        particle.size = size * (0.72f + std::fmod(seed * 0.11f, 0.62f));
        surfaceParticles_.push_back(particle);
    }
}

void Engine::SpawnFluidEntryParticles(bool water, float impactSpeed) {
    if (!surfaceParticlesEnabled_ || graphicsQuality_ <= 0) return;
    const int qualityCount = particleQuality_ <= 0 ? 5 : (particleQuality_ >= 2 ? 15 : 9);
    const int count = std::clamp(qualityCount + static_cast<int>(impactSpeed * 1.5f), 5, 18);
    const std::array<float,3> color = water
        ? std::array<float,3>{{0.48f, 0.76f, 0.93f}}
        : std::array<float,3>{{1.0f, 0.39f, 0.10f}};
    for (int i = 0; i < count; ++i) {
        if (surfaceParticles_.size() >= 192u) surfaceParticles_.erase(surfaceParticles_.begin(),
            surfaceParticles_.begin() + static_cast<std::ptrdiff_t>(surfaceParticles_.size() - 191u));
        const std::uint32_t sequence = ++particleSequence_;
        const float seed = static_cast<float>(sequence);
        const float angle = seed * 2.39996323f;
        const float speed = water ? (0.35f + std::fmod(seed * 0.17f, 0.48f))
                                  : (0.22f + std::fmod(seed * 0.09f, 0.32f));
        SurfaceParticle particle;
        particle.position = {player_.position.x + std::cos(angle) * 0.22f,
                             player_.position.y + 0.18f,
                             player_.position.z + std::sin(angle) * 0.22f};
        particle.velocity = {std::cos(angle) * speed,
                             (water ? 0.85f : 0.48f) + std::fmod(seed * 0.23f, 0.55f),
                             std::sin(angle) * speed};
        particle.color = color;
        particle.lifetime = water ? 0.52f : 0.38f;
        particle.size = water ? 0.035f : 0.028f;
        surfaceParticles_.push_back(particle);
    }
}

void Engine::RebuildEntityMesh() {
    entityMesh_.clear();
    maesEntityMesh_.clear();
    modEntityMesh_.clear();
    itemMesh_.clear();
    const Vec3 eye=ViewPosition();
    const Vec3 target=ViewTarget();
    const Mat4 projection=Perspective(fieldOfView_*(kPi/180.0f),
        static_cast<float>(width_)/static_cast<float>(height_),0.08f,120.0f);
    const Mat4 view=LookAt(eye,target,{0.0f,1.0f,0.0f});
    const CameraFrustum frustum=ExtractFrustum(Multiply(projection,view));
    // MAES only replaces the sheep when its external model has passed every
    // format, hierarchy, material and animation validation. All other entity
    // kinds remain on the historical renderer until individually migrated.
    entities_.AppendLegacyMesh(entityMesh_, &frustum,
                               entityVisuals_.IsSheepReady() ? 0 : -1);
    entityVisuals_.AppendMesh(entities_.Entities(), maesEntityMesh_, modEntityMesh_, &frustum,
                              sheepTexture_ != 0);
    if (thirdPerson_) {
        firstPersonRenderer_.Clear();
        firstPersonItemId_ = 0xffffu;
        player_.AppendMesh(entityMesh_, &inventory_);
    } else {
        const std::uint16_t selected = inventory_.SelectedItemId();
        const BlockDefinition* definition = GetBlockDefinition(static_cast<BlockId>(selected));
        if (selected != firstPersonItemId_) {
            firstPersonItemId_ = selected;
            firstPersonSwitchStarted_ = ElapsedSeconds();
        }
        // The viewmodel owns its own camera-space arm/item meshes. It never
        // enters the entity/drop meshes, their frustum, or gameplay raycasts.
        firstPersonRenderer_.Build(player_, selected, definition, leftHandedControls_);
    }
    // Surface particles are low-poly, material-tinted cubes in the existing
    // entity pass; they use a bounded pool and require no extra GPU draw call.
    if (surfaceParticlesEnabled_ && graphicsQuality_ > 0) {
        for (const SurfaceParticle& particle : surfaceParticles_) {
            const float life = std::clamp(1.0f - particle.age / std::max(0.01f, particle.lifetime), 0.0f, 1.0f);
            const float growth = 0.72f + (1.0f - life) * 0.45f;
            const std::array<float,3> tint{particle.color[0] * life,
                particle.color[1] * life, particle.color[2] * life};
            const float extent = particle.size * growth;
            AppendCube(entityMesh_, particle.position, {extent, extent, extent}, tint);
        }
    }
    // Remote players use the same articulated voxel model as the local avatar.
    for (std::size_t i = 0; i + 5u < remotePlayers_.size(); i += 6u) {
        Player remote;
        remote.position = {remotePlayers_[i], remotePlayers_[i + 1u], remotePlayers_[i + 2u]};
        remote.yaw = remotePlayers_[i + 3u];
        remote.movementX = std::clamp(remotePlayers_[i + 4u], -1.0f, 1.0f);
        remote.movementY = std::clamp(remotePlayers_[i + 5u], -1.0f, 1.0f);
        if (!frustum.IntersectsAabb(
                remote.position.x-0.62f,remote.position.y-0.08f,remote.position.z-0.62f,
                remote.position.x+0.62f,remote.position.y+1.95f,remote.position.z+0.62f)) continue;
        // Network v2 also carries local movement intent, so remote avatars
        // animate their stride instead of remaining in a permanent idle pose.
        remote.walkPhase = static_cast<float>(ElapsedSeconds()) * 8.5f *
            std::clamp(std::abs(remote.movementX) + std::abs(remote.movementY), 0.0f, 1.0f);
        remote.animationTime = static_cast<float>(ElapsedSeconds());
        remote.SetAnimationOptions(static_cast<std::uint8_t>(animationQuality_), animationsEnabled_);
        remote.AppendMesh(entityMesh_);
    }
    if ((rainEnabled_ || environment_.IsRaining()) && graphicsQuality_ > 0) {
        const Vec3 facing = ViewDirection();
        Vec3 side{-facing.z, 0.0f, facing.x};
        const float sideLength = std::sqrt(side.x * side.x + side.z * side.z);
        if (sideLength > 0.001f) { side.x /= sideLength; side.z /= sideLength; }
        else side = {1.0f, 0.0f, 0.0f};
        const int count = graphicsQuality_ >= 2
            ? (environment_.IsStorming() ? 112 : 88)
            : (environment_.IsStorming() ? 54 : 36);
        const float wind = environment_.IsStorming() ? 0.34f : 0.18f;
        const auto addRainVertex = [this](const Vec3& p, float brightness) {
            entityMesh_.push_back({p.x,p.y,p.z,0.0f,1.0f,0.0f,
                                   0.48f * brightness,0.66f * brightness,0.83f * brightness,
                                   0.5f,0.5f,0.0f});
        };
        for (int i = 0; i < count; ++i) {
            const float seed = static_cast<float>(i);
            const float phase = std::fmod(seed * 1.618f + rainClock_ * (8.0f + (i % 7)), 18.0f);
            const float x = player_.position.x + std::fmod(seed * 3.17f, 20.0f) - 10.0f;
            const float z = player_.position.z + std::fmod(seed * 5.31f, 20.0f) - 10.0f;
            const float y = player_.position.y + 1.0f + phase;
            const float driftX = facing.x * wind + side.x * 0.06f;
            const float driftZ = facing.z * wind + side.z * 0.06f;
            const float length = environment_.IsStorming() ? 0.68f : 0.48f;
            const Vec3 a{x-side.x*0.010f,y,z-side.z*0.010f};
            const Vec3 b{x+side.x*0.010f,y,z+side.z*0.010f};
            const Vec3 c{a.x+driftX*length,y-length,a.z+driftZ*length};
            const Vec3 d{b.x+driftX*length,y-length,b.z+driftZ*length};
            const float brightness = 0.72f + std::fmod(seed * 0.13f, 0.28f);
            addRainVertex(a, brightness); addRainVertex(c, brightness); addRainVertex(d, brightness);
            addRainVertex(a, brightness); addRainVertex(d, brightness); addRainVertex(b, brightness);
        }
    }
    // World-space sky objects follow the player so the low-cost sky pass
    // remains visible at every render distance without a skybox texture.
    const Vec3 skyForward = ViewDirection();
    Vec3 skyRight{-skyForward.z, 0.0f, skyForward.x};
    const float rightLength = std::sqrt(skyRight.x * skyRight.x + skyRight.z * skyRight.z);
    if (rightLength > 0.001f) { skyRight.x /= rightLength; skyRight.z /= rightLength; }
    else skyRight = {1.0f, 0.0f, 0.0f};
    Vec3 skyUp{0.0f, 1.0f, 0.0f};
    const auto appendDisc = [this, &skyRight, &skyUp](const Vec3& center, float radius,
            const std::array<float,3>& color, int segments) {
        const Vec3 normal = ViewDirection();
        for (int i = 0; i < segments; ++i) {
            const float a0 = static_cast<float>(i) * (2.0f * kPi / static_cast<float>(segments));
            const float a1 = static_cast<float>(i + 1) * (2.0f * kPi / static_cast<float>(segments));
            const Vec3 p0{center.x + skyRight.x * std::cos(a0) * radius + skyUp.x * std::sin(a0) * radius,
                          center.y + skyRight.y * std::cos(a0) * radius + skyUp.y * std::sin(a0) * radius,
                          center.z + skyRight.z * std::cos(a0) * radius + skyUp.z * std::sin(a0) * radius};
            const Vec3 p1{center.x + skyRight.x * std::cos(a1) * radius + skyUp.x * std::sin(a1) * radius,
                          center.y + skyRight.y * std::cos(a1) * radius + skyUp.y * std::sin(a1) * radius,
                          center.z + skyRight.z * std::cos(a1) * radius + skyUp.z * std::sin(a1) * radius};
            const auto vertex = [&color, &normal](const Vec3& p) {
                return WorldVertex{p.x,p.y,p.z,normal.x,normal.y,normal.z,
                    color[0],color[1],color[2],0.0f,0.0f,0.0f};
            };
            entityMesh_.push_back(vertex(center));
            entityMesh_.push_back(vertex(p0));
            entityMesh_.push_back(vertex(p1));
            entityMesh_.push_back(vertex(center));
            entityMesh_.push_back(vertex(p1));
            entityMesh_.push_back(vertex(p0));
        }
    };
    const float cloudCoverage = environment_.CloudCoverage();
    const auto sunDirection = environment_.SunDirection();
    const Vec3 sunCenter{player_.position.x + sunDirection[0] * 62.0f,
                         player_.position.y + sunDirection[1] * 62.0f,
                         player_.position.z + sunDirection[2] * 62.0f};
    if (sunDirection[1] > -0.08f) {
        const float horizonWarmth = std::clamp(1.0f - std::abs(sunDirection[1]) * 2.0f, 0.0f, 1.0f);
        const float cloudDim = 1.0f - cloudCoverage * 0.20f;
        appendDisc(sunCenter, 4.35f,
                   {0.98f * cloudDim, (0.60f + 0.16f * horizonWarmth) * cloudDim,
                    (0.30f + 0.10f * horizonWarmth) * cloudDim}, 32);
        appendDisc(sunCenter, 3.40f,
                   {1.0f, 0.78f - horizonWarmth * 0.14f, 0.48f - horizonWarmth * 0.18f}, 32);
        appendDisc(sunCenter, 2.65f,
                   {1.0f, 0.92f - horizonWarmth * 0.10f, 0.75f - horizonWarmth * 0.17f}, 32);
    }
    const Vec3 moonCenter{player_.position.x - sunDirection[0] * 62.0f,
                          player_.position.y - sunDirection[1] * 62.0f,
                          player_.position.z - sunDirection[2] * 62.0f};
    if (sunDirection[1] < 0.12f) {
        appendDisc(moonCenter, 2.85f, {0.31f, 0.40f, 0.57f}, 32);
        appendDisc({moonCenter.x, moonCenter.y, moonCenter.z}, 2.25f,
                   {0.76f, 0.84f, 0.96f}, 32);
    }

    // Animated layered cloud banks drift slowly; storm coverage increases
    // density while preserving a bounded vertex budget on mobile GPUs.
    const float cloudDrift = std::fmod(environment_.WeatherClock() * 0.20f, 46.0f);
    const float stormDarkness = environment_.IsStorming() ? 0.22f : (environment_.IsRaining() ? 0.12f : 0.0f);
    const int cloudCount = graphicsQuality_ >= 2 ? 9 : 5;
    const float cloudHeight = player_.position.y + (environment_.IsStorming() ? 19.0f : 23.0f);
    for (int i = 0; i < cloudCount; ++i) {
        const float seed = static_cast<float>(i);
        const float x = player_.position.x + std::fmod(seed * 13.7f + cloudDrift, 62.0f) - 31.0f;
        const float z = player_.position.z + std::fmod(seed * 19.3f - cloudDrift * 0.34f + 62.0f, 62.0f) - 31.0f;
        const float y = cloudHeight + std::fmod(seed * 1.7f, 3.5f);
        const float base = std::clamp(0.91f - cloudCoverage * 0.38f - stormDarkness, 0.28f, 0.93f);
        const std::array<float,3> cloudTop{base, base * 1.015f, std::min(1.0f, base * 1.05f)};
        const std::array<float,3> cloudShade{base * 0.78f, base * 0.82f, base * 0.88f};
        AppendCube(entityMesh_, {x,y,z}, {2.1f,0.34f,1.25f}, cloudShade);
        AppendCube(entityMesh_, {x-1.55f,y+0.22f,z+0.12f}, {1.45f,0.48f,1.10f}, cloudTop);
        AppendCube(entityMesh_, {x-0.35f,y+0.45f,z-0.08f}, {1.65f,0.58f,1.18f}, cloudTop);
        AppendCube(entityMesh_, {x+1.05f,y+0.26f,z+0.10f}, {1.45f,0.47f,1.08f}, cloudTop);
        if (graphicsQuality_ >= 2) {
            AppendCube(entityMesh_, {x-0.95f,y-0.10f,z-0.42f}, {1.55f,0.26f,0.86f}, cloudShade);
            AppendCube(entityMesh_, {x+0.75f,y-0.08f,z+0.42f}, {1.35f,0.24f,0.82f}, cloudShade);
        }
    }
    if (environment_.LightningVisible()) {
        const float strikeX = player_.position.x + std::fmod(environment_.WeatherClock() * 2.7f, 24.0f) - 12.0f;
        const float strikeZ = player_.position.z + std::fmod(environment_.WeatherClock() * 4.1f, 24.0f) - 12.0f;
        const std::array<float,3> boltColor{0.82f,0.90f,1.0f};
        for (int segment = 0; segment < 7; ++segment) {
            const float y = player_.position.y + 22.0f - static_cast<float>(segment) * 2.8f;
            const float offset = (segment % 2 == 0 ? 0.0f : 0.72f);
            AppendCube(entityMesh_, {strikeX + offset,y,strikeZ}, {0.075f,1.55f,0.075f}, boltColor);
        }
    }
    // Block items use their own atlas-backed draw pass; entity models remain
    // vertex-coloured and therefore do not sample an arbitrary texture pixel.
    droppedItems_.AppendMesh(itemMesh_, &frustum);
}

void Engine::UploadItemMesh() {
    if(itemVao_==0||itemVbo_==0)return;
    glBindVertexArray(itemVao_);
    glBindBuffer(GL_ARRAY_BUFFER,itemVbo_);
    glBufferData(GL_ARRAY_BUFFER,
        static_cast<GLsizeiptr>(itemMesh_.size()*sizeof(WorldVertex)),
        itemMesh_.empty()?nullptr:itemMesh_.data(),GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex,x)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex,nx)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2,3,GL_FLOAT,GL_FALSE,sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex,r)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3,2,GL_FLOAT,GL_FALSE,sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex,u)));
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4,1,GL_FLOAT,GL_FALSE,sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex,atlasTile)));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER,0);
    itemVertexCount_=static_cast<GLsizei>(itemMesh_.size());
}

void Engine::UploadEntityMesh() {
    if (entityVao_ == 0 || entityVbo_ == 0) return;
    glBindVertexArray(entityVao_);
    glBindBuffer(GL_ARRAY_BUFFER, entityVbo_);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(entityMesh_.size() * sizeof(WorldVertex)),
                 entityMesh_.empty() ? nullptr : entityMesh_.data(), GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex, x)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex, nx)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex, r)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex, u)));
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex, atlasTile)));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    entityVertexCount_ = static_cast<GLsizei>(entityMesh_.size());
    UploadMaesEntityMesh();
    UploadModEntityMesh();
}

void Engine::UploadModEntityMesh() {
    if (modEntityVao_ == 0 || modEntityVbo_ == 0) return;
    glBindVertexArray(modEntityVao_);
    glBindBuffer(GL_ARRAY_BUFFER, modEntityVbo_);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(modEntityMesh_.size() * sizeof(WorldVertex)),
                 modEntityMesh_.empty() ? nullptr : modEntityMesh_.data(), GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex, x)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex, nx)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex, r)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex, u)));
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex, atlasTile)));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    modEntityVertexCount_ = static_cast<GLsizei>(modEntityMesh_.size());
}

void Engine::UploadMaesEntityMesh() {
    if (maesEntityVao_ == 0 || maesEntityVbo_ == 0) return;
    glBindVertexArray(maesEntityVao_);
    glBindBuffer(GL_ARRAY_BUFFER, maesEntityVbo_);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(maesEntityMesh_.size() * sizeof(WorldVertex)),
                 maesEntityMesh_.empty() ? nullptr : maesEntityMesh_.data(), GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex, x)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex, nx)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex, r)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex, u)));
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex, atlasTile)));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    maesEntityVertexCount_ = static_cast<GLsizei>(maesEntityMesh_.size());
}

double Engine::ElapsedSeconds() const {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

Vec3 Engine::ViewPosition() const {
    if (!thirdPerson_) return player_.CameraPosition();
    const Vec3 flatForward{std::cos(player_.yaw), 0.0f, std::sin(player_.yaw)};
    const float cameraSide = thirdPersonFront_ ? 1.0f : -1.0f;
    return {
        player_.position.x + flatForward.x * cameraSide * 3.8f,
        player_.position.y + 2.25f,
        player_.position.z + flatForward.z * cameraSide * 3.8f
    };
}

Vec3 Engine::ViewTarget() const {
    const Vec3 eye = player_.CameraPosition();
    if (!thirdPerson_) {
        // First-person target must be derived from the player's basis directly.
        // Calling ViewDirection() here recurses back into ViewTarget() and
        // overflows the GL thread stack when the first world mesh is built.
        return Add(eye, player_.Forward());
    }
    const Vec3 flatForward{std::cos(player_.yaw), 0.0f, std::sin(player_.yaw)};
    return {
        player_.position.x + flatForward.x * 0.35f,
        player_.position.y + 1.18f + std::sin(player_.pitch) * 0.80f,
        player_.position.z + flatForward.z * 0.35f
    };
}

Vec3 Engine::ViewDirection() const {
    const Vec3 eye = ViewPosition();
    const Vec3 target = ViewTarget();
    const Vec3 delta{target.x - eye.x, target.y - eye.y, target.z - eye.z};
    const float length = std::sqrt(std::max(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z, 0.000001f));
    return {delta.x / length, delta.y / length, delta.z / length};
}

void Engine::Render() {
    if (!ready_) return;
    if (targetFps_ > 0 && frameTimeSampleCount_ > 0u) {
        const auto interval = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
            std::chrono::duration<double>(1.0 / static_cast<double>(targetFps_)));
        const auto nextFrame = lastFrame_ + interval;
        if (std::chrono::steady_clock::now() < nextFrame)
            std::this_thread::sleep_until(nextFrame);
    }
    const auto now = std::chrono::steady_clock::now();
    const float delta = std::chrono::duration<float>(now - lastFrame_).count();
    lastFrame_ = now;
    frameTimeSamplesMs_[frameTimeSampleCursor_] = std::clamp(delta, 0.0f, 1.0f) * 1000.0f;
    frameTimeSampleCursor_ = (frameTimeSampleCursor_ + 1u) % frameTimeSamplesMs_.size();
    frameTimeSampleCount_ = std::min(frameTimeSampleCount_ + 1u, frameTimeSamplesMs_.size());
    const float uiDelta = std::clamp(delta, 0.0f, 0.10f);
    if (eatHeld_ && inventoryVisible_ && !dead_) {
        eatHoldElapsed_ += uiDelta;
        if (eatHoldElapsed_ >= 0.85f) {
            if (TryEatSelectedFood()) { eatHoldConsumed_ = true; eatHoldElapsed_ = 0.0f; }
            else eatHeld_ = false;
        }
    }
    if (dead_ && player_.deathProgress < 1.0f) {
        deathAnimationElapsed_ = std::min(0.6f, deathAnimationElapsed_ + uiDelta);
        player_.deathProgress = std::clamp(deathAnimationElapsed_ / 0.6f, 0.0f, 1.0f);
        if (thirdPerson_) { RebuildEntityMesh(); UploadEntityMesh(); }
    }
    if (!paused_) {
        const float safeDelta = std::clamp(delta, 0.0f, 0.05f);
        if (rainEnabled_) rainClock_ = std::fmod(rainClock_ + safeDelta * 2.8f, 32.0f);
        environment_.Update(safeDelta * modDaySpeed_);
        if (environment_.ConsumeThunderEvent())
            soundEvents_.fetch_or(1u << 20u, std::memory_order_release);
        const bool wasGrounded = player_.grounded;
        const float incomingVerticalVelocity = player_.verticalVelocity;
        player_.Update(world_, safeDelta);
        UpdatePendingMeleeAttack(safeDelta);
        for (SurfaceParticle& particle : surfaceParticles_) {
            particle.age += safeDelta;
            particle.position.x += particle.velocity.x * safeDelta;
            particle.position.y += particle.velocity.y * safeDelta;
            particle.position.z += particle.velocity.z * safeDelta;
            particle.velocity.y -= 1.85f * safeDelta;
            particle.velocity.x *= std::max(0.0f, 1.0f - safeDelta * 1.8f);
            particle.velocity.z *= std::max(0.0f, 1.0f - safeDelta * 1.8f);
        }
        surfaceParticles_.erase(std::remove_if(surfaceParticles_.begin(), surfaceParticles_.end(),
            [](const SurfaceParticle& particle) { return particle.age >= particle.lifetime; }),
            surfaceParticles_.end());
        const int bodyX = static_cast<int>(std::floor(player_.position.x));
        const int bodyY = static_cast<int>(std::floor(player_.position.y + 0.60f));
        const int bodyZ = static_cast<int>(std::floor(player_.position.z));
        const BlockDefinition* bodyFluid = GetBlockDefinition(world_.GetBlock(bodyX, bodyY, bodyZ));
        const std::string_view fluidKey = bodyFluid != nullptr
            ? std::string_view(bodyFluid->key) : std::string_view{};
        const bool inWater = fluidKey.find("water") != std::string_view::npos;
        const bool inLava = fluidKey.find("lava") != std::string_view::npos;
        if (inWater && !wasInWater_ && incomingVerticalVelocity < -0.45f)
            SpawnFluidEntryParticles(true, -incomingVerticalVelocity);
        if (inLava && !wasInLava_)
            SpawnFluidEntryParticles(false, std::max(0.45f, -incomingVerticalVelocity));
        wasInWater_ = inWater;
        wasInLava_ = inLava;

        // Fluid simulation is intentionally slower than rendering and bounded
        // per tick to avoid a full-world scan or frame-time spikes on mobile.
        fluidSimulationAccumulator_ += safeDelta;
        if (fluidSimulationAccumulator_ >= 0.24f) {
            fluidSimulationAccumulator_ = std::fmod(fluidSimulationAccumulator_, 0.24f);
            if (world_.StepFluids(bodyX, bodyY, bodyZ, 6, 24u) > 0u) {
                RebuildWorldMesh();
                UploadWorldMesh();
                UploadTransparentWorldMesh();
            }
        }
        autoJumpCooldown_ = std::max(0.0f, autoJumpCooldown_ - safeDelta);

        if (gameMode_ != 1) {
            const auto applyPlayerDamage = [this](float rawDamage, const char* source) {
                if (rawDamage <= 0.0f || !std::isfinite(rawDamage) || playerHealth_ <= 0.0f) return;
                std::size_t armorPieces = 0u;
                unsigned int modArmorProtection = 0u;
                for (const std::uint16_t item : inventory_.equippedArmor) {
                    if (item == 0u) continue;
                    ++armorPieces;
                    const BlockDefinition* armor =
                        GetBlockDefinition(static_cast<BlockId>(item));
                    if (armor != nullptr) modArmorProtection += armor->armorProtection;
                }
                const float resolvedDamage = minefade_combat_mitigate_damage(
                    rawDamage, modArmorProtection, static_cast<std::uint32_t>(armorPieces));
                playerHealth_ = std::clamp(playerHealth_ - resolvedDamage, 0.0f, 20.0f);
                ui_.SetChatMessage(std::string(source) + " · Vida " +
                    std::to_string(static_cast<int>(std::ceil(playerHealth_))) + "/20");
                if (playerHealth_ <= 0.0f && !dead_) {
                    // Freeze the simulation and require an explicit respawn action.
                    // The previous implementation teleported immediately, so the
                    // player never saw a death state or had a chance to choose.
                    dead_ = true;
                    deathAnimationElapsed_ = 0.0f;
                    player_.deathProgress = 0.0f;
                    deathXpLoss_ = progressionXp_ == 0u ? 0u : std::max(1u, progressionXp_ / 5u);
                    progressionXp_ -= deathXpLoss_;
                    const std::uint16_t held = inventory_.SelectedItemId();
                    if (held != 0u && inventory_.ConsumeSelected(1u)) {
                        droppedItems_.Spawn(player_.position, held, 1u);
                        RefreshInventoryUi();
                    }
                    paused_ = true;
                    player_.SetMovement(0.0f, 0.0f);
                    touches_.clear();
                    miningPointerId_ = -1;
                    miningElapsed_ = 0.0f;
                    miningRequired_ = 0.0f;
                    SetTargetBlock({}, 0.0f);
                    ui_.SetPanelVisible("death-panel", true);
                }
            };

            // Contact with cactus thorns causes periodic damage rather than
            // damaging once per rendered frame. Use the inset plant collision box.
            cactusDamageCooldown_ = std::max(0.0f, cactusDamageCooldown_ - safeDelta);
            if (cactusDamageCooldown_ <= 0.0f) {
                const float pMinX = player_.position.x - 0.30f, pMaxX = player_.position.x + 0.30f;
                const float pMinY = player_.position.y + 0.08f, pMaxY = player_.position.y + 1.78f;
                const float pMinZ = player_.position.z - 0.30f, pMaxZ = player_.position.z + 0.30f;
                bool touchingCactus = false;
                for (int bx = static_cast<int>(std::floor(pMinX)) - 1;
                     !touchingCactus && bx <= static_cast<int>(std::floor(pMaxX)) + 1; ++bx) {
                    for (int bz = static_cast<int>(std::floor(pMinZ)) - 1;
                         !touchingCactus && bz <= static_cast<int>(std::floor(pMaxZ)) + 1; ++bz) {
                        const float cMinX = static_cast<float>(bx) - 0.2375f;
                        const float cMaxX = static_cast<float>(bx) + 1.2375f;
                        const float cMinZ = static_cast<float>(bz) - 0.2375f;
                        const float cMaxZ = static_cast<float>(bz) + 1.2375f;
                        if (pMaxX <= cMinX || pMinX >= cMaxX ||
                            pMaxZ <= cMinZ || pMinZ >= cMaxZ) continue;
                        for (int by = static_cast<int>(std::floor(pMinY));
                             by <= static_cast<int>(std::floor(pMaxY)); ++by) {
                            if (world_.GetBlock(bx, by, bz) == BlockId::Cactus &&
                                pMaxY > static_cast<float>(by) && pMinY < static_cast<float>(by + 1)) {
                                touchingCactus = true;
                                break;
                            }
                        }
                    }
                }
                if (touchingCactus) {
                    applyPlayerDamage(1.0f, "Espinas de cactus");
                    cactusDamageCooldown_ = 0.75f;
                }
            }

            // A fall only causes damage when the movement solver reports a new landing.
            if (!wasGrounded && player_.grounded && incomingVerticalVelocity < -10.0f) {
                const float fallDamage = std::ceil((-incomingVerticalVelocity - 10.0f) * 0.45f);
                applyPlayerDamage(fallDamage, "Daño por caída");
            }

            if (difficulty_ != 0) {
                const bool moving = std::abs(player_.movementX) + std::abs(player_.movementY) > 0.12f;
                hungerExhaustion_ += safeDelta * (moving ? 0.020f : 0.0012f);
                while (hungerExhaustion_ >= 1.0f && playerHunger_ > 0.0f) {
                    hungerExhaustion_ -= 1.0f;
                    playerHunger_ = std::max(0.0f, playerHunger_ - 1.0f);
                }
            }

            if (playerHunger_ >= 18.0f && playerHealth_ < 20.0f) {
                regenerationTimer_ += safeDelta;
                if (regenerationTimer_ >= 4.0f) {
                    regenerationTimer_ = std::fmod(regenerationTimer_, 4.0f);
                    playerHealth_ = std::min(20.0f, playerHealth_ + 1.0f);
                    playerHunger_ = std::max(0.0f, playerHunger_ - 1.0f);
                }
            } else {
                regenerationTimer_ = 0.0f;
            }

            if (difficulty_ != 0 && playerHunger_ <= 0.0f) {
                starvationTimer_ += safeDelta;
                if (starvationTimer_ >= 8.0f) {
                    starvationTimer_ = std::fmod(starvationTimer_, 8.0f);
                    applyPlayerDamage(1.0f, "Hambre extrema");
                }
            } else {
                starvationTimer_ = 0.0f;
            }

            hostileDamageCooldown_ = std::max(0.0f, hostileDamageCooldown_ - safeDelta);
            if (difficulty_ != 0 && hostileDamageCooldown_ <= 0.0f) {
                const bool hostileNearby = std::any_of(entities_.Entities().begin(),
                    entities_.Entities().end(), [this](const Entity& entity) {
                        if (!entity.hostile) return false;
                        const float dx = entity.position.x - player_.position.x;
                        const float dy = entity.position.y - player_.position.y;
                        const float dz = entity.position.z - player_.position.z;
                        return dx * dx + dy * dy + dz * dz < 1.65f;
                    });
                if (hostileNearby) {
                    const float hostileDamage = difficulty_ == 1 ? 1.0f : (difficulty_ == 3 ? 3.0f : 2.0f);
                    applyPlayerDamage(hostileDamage, "Ataque enemigo");
                    hostileDamageCooldown_ = 1.25f;
                }
            }
        }
        if (autoJump_ && !crouching_ && autoJumpCooldown_ <= 0.0f && player_.grounded &&
            player_.movementY > 0.28f) {
            // Bedrock-style auto-jump: jump only when forward movement meets a
            // one-block obstacle and the destination column has enough headroom.
            const Vec3 forward = player_.Forward();
            const Vec3 right{-forward.z, 0.0f, forward.x};
            const float moveX = std::clamp(player_.movementX, -1.0f, 1.0f);
            const float moveY = std::clamp(player_.movementY, 0.0f, 1.0f);
            const float dirX = forward.x * moveY + right.x * moveX;
            const float dirZ = forward.z * moveY + right.z * moveX;
            const float length = std::sqrt(dirX * dirX + dirZ * dirZ);
            if (length > 0.20f) {
                const int obstacleX = static_cast<int>(std::floor(player_.position.x + dirX / length * 0.58f));
                const int obstacleZ = static_cast<int>(std::floor(player_.position.z + dirZ / length * 0.58f));
                const int feetY = static_cast<int>(std::floor(player_.position.y + 0.12f));
                const bool obstacle = world_.IsSolid(obstacleX, feetY, obstacleZ);
                const bool clearAbove = !world_.IsSolid(obstacleX, feetY + 1, obstacleZ) &&
                                        !world_.IsSolid(obstacleX, feetY + 2, obstacleZ);
                if (obstacle && clearAbove) {
                    player_.Jump();
                    if (progressionJumps_ < 10000000u) ++progressionJumps_;
                    autoJumpCooldown_ = 0.42f;
                    soundEvents_.fetch_or(16u, std::memory_order_release);
                }
            }
        }
        // Survival worlds spawn a limited number of hostiles after dusk.
        // Spawn anchors are placed away from the player so enemies approach
        // through their normal pursuit steering instead of appearing at contact range.
        if (gameMode_ != 1 && difficulty_ != 0 && environment_.Daylight() < 0.22f) {
            hostileSpawnTimer_ += safeDelta;
            const float hostileSpawnInterval = difficulty_ == 1 ? 78.0f : (difficulty_ == 3 ? 30.0f : 48.0f);
            if (hostileSpawnTimer_ >= hostileSpawnInterval) {
                const auto& currentEntities = entities_.Entities();
                const std::size_t hostileCount = static_cast<std::size_t>(std::count_if(
                    currentEntities.begin(), currentEntities.end(), [](const Entity& entity) {
                        return entity.hostile;
                    }));
                const std::size_t hostileLimit = difficulty_ == 1 ? 2u : (difficulty_ == 3 ? 6u : 4u);
                if (hostileCount < hostileLimit && currentEntities.size() < 128u) {
                    const float angle = static_cast<float>(hostileSpawnSequence_++) * 2.39996323f;
                    const Vec3 anchor{
                        player_.position.x + std::cos(angle) * 12.0f,
                        player_.position.y,
                        player_.position.z + std::sin(angle) * 12.0f
                    };
                    const int kind = (hostileSpawnSequence_ % 3u == 0u) ? 5 : 4;
                    if (entities_.SpawnEntity(anchor, kind, world_)) {
                        ENGINE_LOGI("Night hostile spawned: kind=%d count=%zu", kind, hostileCount + 1u);
                    }
                }
                hostileSpawnTimer_ = 0.0f;
            }
        } else {
            hostileSpawnTimer_ = 0.0f;
        }
        entities_.Update(world_, player_, safeDelta);
        entityVisuals_.CollectAnimationEvents(entities_.MutableEntities(), animationEventScratch_);
        for (const EntityAnimationEventDispatch& event : animationEventScratch_) {
            const std::string_view name(event.name);
            std::uint32_t soundMask = 0u;
            if (name == "sound.block_break") soundMask = 1u;
            else if (name == "sound.block_place") soundMask = 2u;
            else if (name == "sound.ui_click") soundMask = 4u;
            else if (name == "sound.item_pickup") soundMask = 8u;
            else if (name == "sound.jump") soundMask = 16u;
            else if (name == "sound.footstep") soundMask = 32u;
            else if (name == "sound.block_stone") soundMask = 64u;
            else if (name == "sound.block_wood") soundMask = 128u;
            else if (name == "sound.block_dirt") soundMask = 256u;
            else if (name == "sound.block_leaves") soundMask = 512u;
            else if (name == "sound.sheep_call") soundMask = 1024u;
            else if (name == "sound.cow_call") soundMask = 2048u;
            else if (name == "sound.bird_call") soundMask = 4096u;
            else if (name == "sound.pig_call") soundMask = 8192u;
            else if (name == "sound.zombie_call") soundMask = 16384u;
            else if (name == "sound.skeleton_call") soundMask = 32768u;
            else if (name == "sound.rabbit_call") soundMask = 65536u;
            else if (name == "sound.chest_open") soundMask = 131072u;
            else if (name == "sound.command_success") soundMask = 262144u;
            else if (name == "sound.water_splash") soundMask = 524288u;
            else if (name == "sound.thunder") soundMask = 1u << 20u;
            if (soundMask != 0u)
                soundEvents_.fetch_or(soundMask, std::memory_order_release);
            if (surfaceParticlesEnabled_ && graphicsQuality_ > 0 &&
                (name == "particle.footstep" || name == "particle.dust" ||
                 name == "particle.impact")) {
                const int count = name == "particle.impact" ? 3 :
                    (particleQuality_ >= 2 ? 3 : (particleQuality_ == 1 ? 2 : 1));
                for (int i = 0; i < count; ++i) {
                    if (surfaceParticles_.size() >= 192u) {
                        surfaceParticles_.erase(surfaceParticles_.begin(),
                            surfaceParticles_.begin() + static_cast<std::ptrdiff_t>(
                                surfaceParticles_.size() - 191u));
                    }
                    const float angle = static_cast<float>(++particleSequence_) * 2.39996323f;
                    SurfaceParticle particle;
                    particle.position = event.position;
                    particle.velocity = {std::cos(angle) * 0.26f,
                        name == "particle.impact" ? 0.48f : 0.24f,
                        std::sin(angle) * 0.26f};
                    particle.color = name == "particle.footstep"
                        ? std::array<float,3>{{0.43f,0.36f,0.27f}}
                        : std::array<float,3>{{0.58f,0.53f,0.45f}};
                    particle.lifetime = name == "particle.impact" ? 0.28f : 0.36f;
                    particle.size = 0.025f;
                    surfaceParticles_.push_back(particle);
                }
            }
        }
        minimapAccumulator_ += safeDelta;
        if (minimapAccumulator_ >= 0.5f) {
            minimapAccumulator_ = std::fmod(minimapAccumulator_, 0.5f);
            const int playerX = static_cast<int>(std::floor(player_.position.x));
            const int playerZ = static_cast<int>(std::floor(player_.position.z));
            const int centerX = playerX;
            const int centerZ = playerZ;
            const Vec3 forward = player_.Forward();
            const float facingRadians = std::atan2(forward.x, -forward.z);
            int facingSector = static_cast<int>(std::lround(facingRadians / (kPi / 4.0f)));
            facingSector = (facingSector % 8 + 8) % 8;
            // ASCII compass labels avoid missing Unicode arrow glyphs in RmlUi fonts.
            static constexpr const char* kFacingGlyphs[8] = {
                "N", "NE", "E", "SE", "S", "SW", "W", "NW"
            };
            const std::string coordinates = "X " + std::to_string(playerX) +
                " · Z " + std::to_string(playerZ);
            const bool expanded = ui_.IsMapExpanded();
            const bool compactVisible = minimapVisible_ && !ui_.IsOverlayPanelVisible();
            const std::uint64_t revision = (expanded || compactVisible)
                ? world_.MinimapRegionRevision(centerX, centerZ, 16) : 0u;
            ui_.SetMapFacing(kFacingGlyphs[facingSector]);
            if (expanded) {
                const bool needsBuild = !worldMapCacheValid_ || worldMapCenterX_ != centerX ||
                    worldMapCenterZ_ != centerZ || worldMapWorldRevision_ != revision;
                if (needsBuild) {
                    constexpr int radius = 6;
                    constexpr int step = 4;
                    constexpr int size = radius * 2 + 1;
                    // The expanded map is a 13x13 sampled overview.
                    // Keep its radius local to this branch; the compact map
                    // uses a separate half-open 32x32 window below.
                    const int centerHeight = world_.GetSurfaceHeight(centerX, centerZ);
                    std::string markup, data;
                    markup.reserve(static_cast<std::size_t>(size * size) * 44u);
                    data.reserve(static_cast<std::size_t>(size * size));
                    for (int dz = -radius; dz <= radius; ++dz) {
                        for (int dx = -radius; dx <= radius; ++dx) {
                            if (dx == 0 && dz == 0) {
                                data.push_back('@');
                                markup += "<div class=\"map-tile map-player\"></div>";
                                continue;
                            }
                            MinimapSurfaceSample sample{};
                            if (!world_.GetMinimapSurfaceSample(centerX + dx * step,
                                    centerZ + dz * step, sample)) {
                                data.push_back('?');
                                markup += "<div class=\"map-tile map-unknown\"></div>";
                                continue;
                            }
                            const int delta = sample.height - centerHeight;
                            const BlockId surface = sample.surfaceBlock;
                            const bool sand = surface == BlockId::Sand || surface == BlockId::RedSandstone;
                            const bool snow = surface == BlockId::Snow || surface == BlockId::SnowLayer ||
                                surface == BlockId::Ice || surface == BlockId::PackedIce ||
                                surface == BlockId::BlueIce || surface == BlockId::FrostedIce;
                            const bool rock = surface == BlockId::Stone || surface == BlockId::Cobblestone ||
                                surface == BlockId::Deepslate || surface == BlockId::Stonebrick ||
                                surface == BlockId::Basalt || surface == BlockId::Tuff;
                            const bool wet = surface == BlockId::Mud || surface == BlockId::Clay ||
                                surface == BlockId::Gravel;
                            data.push_back(sample.water ? '~' : sand ? 's' : snow ? '*' :
                                rock ? '#' : wet ? ':' : delta >= 4 ? '^' : delta <= -4 ? ',' : '.');
                            const char* terrain = sample.water ? "map-water" : sand ? "map-sand" :
                                snow ? "map-snow" : rock ? "map-rock" : wet ? "map-wet" :
                                delta >= 4 ? "map-high" : delta <= -4 ? "map-low" : "map-mid";
                            markup += "<div class=\"map-tile ";
                            markup += terrain;
                            markup += "\"></div>";
                        }
                    }
                    worldMapSnapshot_ = std::move(data);
                    worldMapCenterX_ = centerX;
                    worldMapCenterZ_ = centerZ;
                    worldMapWorldRevision_ = revision;
                    worldMapCacheValid_ = true;
                    ui_.SetWorldMap(markup, coordinates);
                } else {
                    ui_.SetWorldMapCoordinates(coordinates);
                }
            } else if (minimapVisible_ && !ui_.IsOverlayPanelVisible()) {
                const bool needsBuild = !minimapCacheValid_ || minimapCenterX_ != centerX ||
                    minimapCenterZ_ != centerZ || minimapWorldRevision_ != revision;
                if (needsBuild) {
                    // 32 contiguous world blocks per side, centred on the player.
                    // This caps the live HUD at 1,024 sampled tiles instead of 4,096.
                    constexpr int size = 32;
                    constexpr int half = size / 2;
                    constexpr int step = 1;
                    const int centerHeight = world_.GetSurfaceHeight(centerX, centerZ);
                    std::string data;
                    data.reserve(static_cast<std::size_t>(size * size));
                    for (int dz = -half; dz < half; ++dz) {
                        for (int dx = -half; dx < half; ++dx) {
                            if (dx == 0 && dz == 0) {
                                data.push_back('@');
                                continue;
                            }
                            MinimapSurfaceSample sample{};
                            if (!world_.GetMinimapSurfaceSample(centerX + dx * step,
                                    centerZ + dz * step, sample)) {
                                data.push_back('?');
                                continue;
                            }
                            const int delta = sample.height - centerHeight;
                            const BlockId surface = sample.surfaceBlock;
                            const bool sand = surface == BlockId::Sand || surface == BlockId::RedSandstone;
                            const bool snow = surface == BlockId::Snow || surface == BlockId::SnowLayer ||
                                surface == BlockId::Ice || surface == BlockId::PackedIce ||
                                surface == BlockId::BlueIce || surface == BlockId::FrostedIce;
                            const bool rock = surface == BlockId::Stone || surface == BlockId::Cobblestone ||
                                surface == BlockId::Deepslate || surface == BlockId::Stonebrick ||
                                surface == BlockId::Basalt || surface == BlockId::Tuff;
                            const bool wet = surface == BlockId::Mud || surface == BlockId::Clay ||
                                surface == BlockId::Gravel;
                            data.push_back(sample.water ? '~' : sand ? 's' : snow ? '*' :
                                rock ? '#' : wet ? ':' : delta >= 4 ? '^' : delta <= -4 ? ',' : '.');
                        }
                    }

                    ui_.SetMinimap(data, coordinates);
                    minimapSnapshot_ = std::move(data);
                    minimapCenterX_ = centerX;
                    minimapCenterZ_ = centerZ;
                    minimapWorldRevision_ = revision;
                    minimapCacheValid_ = true;
                } else {
                    ui_.SetMinimapCoordinates(coordinates);
                }
            }
        }

        const bool walking = player_.grounded &&
            (std::abs(player_.movementX) + std::abs(player_.movementY) > 0.12f);
        if (walking) {
            footstepElapsed_ += safeDelta;
            const BlockId underPlayer = world_.GetBlock(
                static_cast<int>(std::floor(player_.position.x)),
                static_cast<int>(std::floor(player_.position.y + 0.08f)),
                static_cast<int>(std::floor(player_.position.z)));
            const bool sprinting = std::abs(player_.movementX) + std::abs(player_.movementY) > 0.75f;
            const float interval = HasBlockFlag(underPlayer, BlockFluid)
                ? 0.62f : (sprinting ? 0.30f : 0.43f);
            if (footstepElapsed_ >= interval) {
                soundEvents_.fetch_or(32u, std::memory_order_release);
                if (surfaceParticlesEnabled_ && graphicsQuality_ > 0 &&
                    !HasBlockFlag(underPlayer, BlockFluid)) {
                    const int intensity = particleQuality_ <= 0 ? 2
                        : (particleQuality_ >= 2 ? (sprinting ? 9 : 7) : (sprinting ? 6 : 4));
                    SpawnFootstepParticles(underPlayer, intensity);
                }
                footstepElapsed_ = 0.0f;
            }
        } else {
            footstepElapsed_ = 0.0f;
        }
        std::uint16_t pickedItemId = 0u;
        const std::size_t pickedCount =
            droppedItems_.Update(world_, player_, inventory_, safeDelta, &pickedItemId);
        if (pickedCount > 0u) {
            progressionItemsCollected_ = std::min(10000000u,
                progressionItemsCollected_ + static_cast<std::uint32_t>(std::min<std::size_t>(pickedCount, 10000000u)));
            if (gameMode_ != 1) AddProgressionXp(static_cast<std::uint32_t>(std::min<std::size_t>(pickedCount, 2500000u) * 2u));
            RefreshInventoryUi();
            const BlockDefinition* pickedDefinition =
                GetBlockDefinition(static_cast<BlockId>(pickedItemId));
            const char* pickedName = pickedDefinition != nullptr ? pickedDefinition->nameEs : "Objeto";
            pickupToastText_ = std::string(pickedName) + " ×" + std::to_string(pickedCount);
            pickupToastUntil_ = now + std::chrono::milliseconds(1400);
            ui_.SetPickupToast(pickupToastText_);
            soundEvents_.fetch_or(8u, std::memory_order_release);
        }
        if (!pickupToastText_.empty() && now >= pickupToastUntil_) {
            pickupToastText_.clear();
            ui_.SetPickupToast({});
        }

        UpdateMining(safeDelta);
        const auto generationStart = std::chrono::steady_clock::now();
        const bool generatedChunkReady = world_.PumpChunkGeneration();
        lastChunkGenerationPumpMs_ = std::chrono::duration<float, std::milli>(
            std::chrono::steady_clock::now() - generationStart).count();
        if (generatedChunkReady) {
            // Start meshing as soon as a generated chunk becomes available, but
            // never rebuild every dirty chunk in one render frame.
            chunkMeshAccumulator_ = 1.0f / 30.0f;
        }
        // Simulation remains frame-stepped, while animated vertex buffers are
        // uploaded at bounded rates to avoid rebuilding all creature/item geometry
        // on every 60–120 Hz screen refresh.
        entityMeshAccumulator_ += safeDelta;
        if (entityMeshAccumulator_ >= (1.0f / 30.0f)) {
            entityMeshAccumulator_ = std::fmod(entityMeshAccumulator_, 1.0f / 30.0f);
            RebuildEntityMesh();
            UploadEntityMesh();
        }
        itemMeshAccumulator_ += safeDelta;
        if (itemMeshAccumulator_ >= 0.05f) {
            itemMeshAccumulator_ = std::fmod(itemMeshAccumulator_, 0.05f);
            UploadItemMesh();
        }
        const int playerChunkX = static_cast<int>(std::floor(player_.position.x / 16.0f));
        const int playerChunkZ = static_cast<int>(std::floor(player_.position.z / 16.0f));
        if (playerChunkX != lastChunkX_ || playerChunkZ != lastChunkZ_) {
            world_.RequestGenerateAround(static_cast<int>(std::floor(player_.position.x)),
                                         static_cast<int>(std::floor(player_.position.z)),
                                         renderDistanceChunks_,
                                         player_.Forward().x, player_.Forward().z);
            lastChunkX_ = playerChunkX;
            lastChunkZ_ = playerChunkZ;
            chunkMeshAccumulator_ = 1.0f / 30.0f;
        }

        // Spread expensive greedy-mesh work over a 30 Hz budget. The world
        // worker still generates chunks independently; nearby pending meshes
        // are prioritized by VoxelWorld before farther LOD rings.
        constexpr float kChunkMeshInterval = 1.0f / 30.0f;
        chunkMeshAccumulator_ = std::min(chunkMeshAccumulator_ + safeDelta, kChunkMeshInterval);
        const int meshCenterX = static_cast<int>(std::floor(player_.position.x));
        const int meshCenterZ = static_cast<int>(std::floor(player_.position.z));
        if (chunkMeshAccumulator_ >= kChunkMeshInterval) {
            if (world_.HasPendingMeshBuild(meshCenterX, meshCenterZ, renderDistanceChunks_, lodEnabled_)) {
                RebuildWorldMesh();
            }
            // Drain deferred GPU work even when the CPU mesh queue is already clean.
            UploadWorldMesh();
            UploadTransparentWorldMesh();
            chunkMeshAccumulator_ = 0.0f;
        }
    }
    // Always draw into the Android window framebuffer, never into an FBO that
    // may have been left bound by another UI or native rendering path.
    // OpenGL ES state is global. Restore the complete surface before clearing.
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, width_, height_);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_DEPTH_TEST);
    glClearDepthf(1.0f);

    const auto sky = environment_.SkyColor();
    glClearColor(sky[0], sky[1], sky[2], 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (selectedItemToastUntil_ > 0.0 && ElapsedSeconds() >= selectedItemToastUntil_) {
        ui_.SetSelectedItem({});
        selectedItemToastUntil_ = 0.0;
    }
    // CPU geometry is cached; GPU creation/publication remains on the GLSurfaceView
    // thread where the current EGL context is guaranteed to exist.
    firstPersonRenderer_.Upload();
    const bool hasFirstPerson = !thirdPerson_ && firstPersonRenderer_.HasContent();
    const bool hasAnyWorldPass = worldRenderer_.OpaqueVertexCount() > 0 ||
        worldRenderer_.TransparentVertexCount() > 0 ||
        entityVertexCount_ > 0 || maesEntityVertexCount_ > 0 || modEntityVertexCount_ > 0 ||
        itemVertexCount_ > 0 || hasFirstPerson;
    if (worldProgram_ != 0 && hasAnyWorldPass) {
        const Vec3 eye = ViewPosition();
        const Vec3 target = ViewTarget();
        const float worldFarPlane = WorldFarPlane(renderDistanceChunks_);
        const Mat4 projection = Perspective(fieldOfView_ * (kPi / 180.0f),
                                            static_cast<float>(width_) / static_cast<float>(height_),
                                            0.08f, worldFarPlane);
        const Mat4 view = LookAt(eye, target, {0.0f, 1.0f, 0.0f});
        const Mat4 mvp = Multiply(projection, view);
        const CameraFrustum frustum = ExtractFrustum(mvp);
        const auto sun = environment_.SunDirection();

        glEnable(GL_DEPTH_TEST);
        glEnable(GL_CULL_FACE);
        glDisable(GL_BLEND);
        glUseProgram(worldProgram_);
        glUniformMatrix4fv(mvpLocation_, 1, GL_FALSE, mvp.v.data());
        glUniform3f(lightLocation_, sun[0], sun[1], sun[2]);
        if (exposureLocation_ >= 0)
            glUniform1f(exposureLocation_, std::clamp(lightingExposure_, 0.65f, 1.50f));
        if (toneMappingLocation_ >= 0)
            glUniform1i(toneMappingLocation_, std::clamp(lightingToneMapping_, 0, 2));
        glUniform1f(daylightLocation_, environment_.Daylight());
        glUniform1f(timeLocation_, static_cast<float>(ElapsedSeconds()));
        glUniform1f(qualityLocation_, static_cast<float>(graphicsQuality_));
        glUniform1i(waterWavesLocation_, waterWaves_ ? 1 : 0);
        if (lavaAnimationsLocation_ >= 0) glUniform1i(lavaAnimationsLocation_, lavaAnimations_ ? 1 : 0);
        if (leafWindLocation_ >= 0) glUniform1i(leafWindLocation_, leafWind_ ? 1 : 0);
        if (leafWindStrengthLocation_ >= 0) glUniform1f(leafWindStrengthLocation_, leafWindStrength_);
        glUniform3f(cameraLocation_, eye.x, eye.y, eye.z);
        glUniform3f(fogColorLocation_, sky[0], sky[1], sky[2]);
        const auto fogRange = WorldFogRange(renderDistanceChunks_, graphicsQuality_, worldFarPlane);
        glUniform1f(fogNearLocation_, fogRange[0]);
        glUniform1f(fogFarLocation_, fogRange[1]);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, blockAtlasTexture_);
        // Uploads are incremental per-chunk; frustum culling and transparent
        // ordering live in the dedicated terrain renderer component.
        if (worldRenderer_.OpaqueVertexCount() > 0)
            worldRenderer_.DrawOpaque(frustum);

        if (entityVertexCount_ > 0) {
            glUniform1i(useAtlasLocation_, 0);
            glUniform1i(useEntityTextureLocation_, 0);
            glBindVertexArray(entityVao_);
            glDrawArrays(GL_TRIANGLES, 0, entityVertexCount_);
            glBindVertexArray(0);
        }
        if (maesEntityVertexCount_ > 0) {
            glUniform1i(useAtlasLocation_, 0);
            glUniform1i(useEntityTextureLocation_, sheepTexture_ != 0 ? 1 : 0);
            if (sheepTexture_ != 0) {
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, sheepTexture_);
            }
            glBindVertexArray(maesEntityVao_);
            glDrawArrays(GL_TRIANGLES, 0, maesEntityVertexCount_);
            glBindVertexArray(0);
            glUniform1i(useEntityTextureLocation_, 0);
            glActiveTexture(GL_TEXTURE0);
        }
        if (modEntityVertexCount_ > 0) {
            glUniform1i(useEntityTextureLocation_, 0);
            glUniform1i(useAtlasLocation_, 1);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, blockAtlasTexture_);
            glBindVertexArray(modEntityVao_);
            glDrawArrays(GL_TRIANGLES, 0, modEntityVertexCount_);
            glBindVertexArray(0);
        }
        if(itemVertexCount_>0) {
            glUniform1i(useAtlasLocation_,1);
            glBindTexture(GL_TEXTURE_2D,blockAtlasTexture_);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
            glBindVertexArray(itemVao_);
            glDrawArrays(GL_TRIANGLES,0,itemVertexCount_);
            glBindVertexArray(0);
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
        }
        glUniform1i(useAtlasLocation_,1);
        if (worldRenderer_.TransparentVertexCount() > 0) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
            glDisable(GL_CULL_FACE);
            worldRenderer_.DrawTransparent(frustum, eye, worldChunkViews_);
            glEnable(GL_CULL_FACE);
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
        }

        // First-person arm and held item are drawn after world transparencies
        // with a camera-space projection. Their depth still participates in
        // nearby-wall occlusion; no depth clear or world-state mutation occurs.
        if (hasFirstPerson) {
            const float movementAmount = std::clamp(
                std::abs(player_.movementX) + std::abs(player_.movementY), 0.0f, 1.0f);
            const float walkBob = std::sin(player_.walkPhase * 2.0f) * 0.014f * movementAmount;
            const float idleBob = std::sin(player_.animationTime * 1.4f) * 0.003f;
            const float switchElapsed = static_cast<float>(
                std::max(0.0, ElapsedSeconds() - firstPersonSwitchStarted_));
            const float switchProgress = std::clamp(switchElapsed / 0.22f, 0.0f, 1.0f);
            const float switchDip = (1.0f - switchProgress) *
                std::sin((1.0f - switchProgress) * (kPi * 0.5f)) * 0.15f;
            float actionAngle = 0.0f;
            float actionLift = 0.0f;
            if (firstPersonActionKind_ != 0) {
                const float actionElapsed = static_cast<float>(
                    std::max(0.0, ElapsedSeconds() - firstPersonActionStarted_));
                if (actionElapsed < 0.24f) {
                    const float phase = std::clamp(actionElapsed / 0.24f, 0.0f, 1.0f);
                    const float envelope = std::sin(phase * kPi);
                    if (firstPersonActionKind_ == 1) actionAngle = -0.48f * envelope;
                    else if (firstPersonActionKind_ == 2) actionAngle = 0.34f * envelope;
                    else if (firstPersonActionKind_ == 3) {
                        actionAngle = -0.16f * envelope;
                        actionLift = 0.07f * envelope;
                    }
                } else {
                    firstPersonActionKind_ = 0;
                }
            }
            // Subtle yaw sway gives the viewmodel weight without touching the
            // world camera. Mirror the horizontal offset for left-handed players.
            const float handSide = leftHandedControls_ ? -1.0f : 1.0f;
            const float walkSway = std::sin(player_.walkPhase * 0.5f) *
                0.026f * movementAmount;
            const float idleSway = std::sin(player_.animationTime * 0.8f) * 0.004f;
            const float yawSway = walkSway + idleSway;
            const float yawCos = std::cos(yawSway);
            const float yawSin = std::sin(yawSway);
            const float pitchCos = std::cos(actionAngle);
            const float pitchSin = std::sin(actionAngle);
            Mat4 viewModel{};
            // Ry(yawSway) * Rx(actionAngle), column-major OpenGL matrix.
            viewModel.v[0] = yawCos;
            viewModel.v[2] = -yawSin;
            viewModel.v[4] = yawSin * pitchSin;
            viewModel.v[5] = pitchCos;
            viewModel.v[6] = yawCos * pitchSin;
            viewModel.v[8] = yawSin * pitchCos;
            viewModel.v[9] = -pitchSin;
            viewModel.v[10] = yawCos * pitchCos;
            viewModel.v[12] = handSide * 0.035f +
                std::sin(player_.walkPhase) * 0.010f * movementAmount;
            viewModel.v[13] = walkBob + idleBob - switchDip + actionLift;
            viewModel.v[14] = -0.045f;
            viewModel.v[15] = 1.0f;
            const Mat4 viewModelProjection = Multiply(projection, viewModel);
            glEnable(GL_DEPTH_TEST);
            glEnable(GL_CULL_FACE);
            glDisable(GL_BLEND);
            glDepthMask(GL_TRUE);
            glUseProgram(worldProgram_);
            glUniformMatrix4fv(mvpLocation_, 1, GL_FALSE, viewModelProjection.v.data());
            glUniform3f(cameraLocation_, 0.0f, 0.0f, 0.0f);
            glUniform1f(fogNearLocation_, 100.0f);
            glUniform1f(fogFarLocation_, 120.0f);
            glUniform1f(daylightLocation_, std::max(0.55f, environment_.Daylight()));
            glUniform1i(useEntityTextureLocation_, 0);
            glUniform1i(useAtlasLocation_, 1);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, blockAtlasTexture_);
            firstPersonRenderer_.DrawHeldAtlas();
            glUniform1i(useAtlasLocation_, 0);
            firstPersonRenderer_.DrawHeldColor();
            firstPersonRenderer_.DrawArm();
            glUniform1i(useAtlasLocation_, 1);
            glUniform3f(cameraLocation_, eye.x, eye.y, eye.z);
            glUniform1f(fogNearLocation_, fogRange[0]);
            glUniform1f(fogFarLocation_, fogRange[1]);
        }
        glDepthMask(GL_TRUE);
        glEnable(GL_CULL_FACE);
        glDisable(GL_BLEND);
        glUseProgram(0);
    }

    ++framesSinceStats_;
    if (now - lastStats_ >= std::chrono::seconds(1)) {
        fps_ = static_cast<float>(framesSinceStats_);
        framesSinceStats_ = 0;
        lastStats_ = now;
        std::array<float, 120> sortedFrameTimes = frameTimeSamplesMs_;
        std::sort(sortedFrameTimes.begin(),
                  sortedFrameTimes.begin() + static_cast<std::ptrdiff_t>(frameTimeSampleCount_));
        const auto percentile = [&](double fraction) {
            if (frameTimeSampleCount_ == 0u) return 0.0f;
            const double rank = std::ceil(fraction * static_cast<double>(frameTimeSampleCount_));
            const std::size_t index = std::min(frameTimeSampleCount_ - 1u,
                static_cast<std::size_t>(std::max(1.0, rank) - 1.0));
            return sortedFrameTimes[index];
        };
        const float frameP50 = percentile(0.50);
        const float frameP95 = percentile(0.95);
        const float frameP99 = percentile(0.99);
        std::uint32_t level = 1u, spent = 0u, needed = 100u;
        while (level < 10000u && progressionXp_ >= spent + needed) {
            spent += needed;
            ++level;
            needed = 100u + (level - 1u) * 50u;
        }
        const std::uint32_t intoLevel = progressionXp_ - spent;
        const int armorPieces = static_cast<int>(std::count_if(
            inventory_.equippedArmor.begin(), inventory_.equippedArmor.end(),
            [](std::uint16_t item) { return item != 0u; }));
        char status[220]{};
        // The top HUD chip is intentionally reserved for FPS only. Gameplay
        // vitals, level and XP have their own dedicated, colour-coded controls.
        std::snprintf(status, sizeof(status), "FPS %.0f", fps_);
        ui_.SetStatus(status);
        ui_.SetVitals(playerHealth_, playerHunger_, armorPieces, level,
                      static_cast<float>(intoLevel) / static_cast<float>(std::max(needed, 1u)));

        if (lastPerfLog_.time_since_epoch().count() == 0 ||
            now - lastPerfLog_ >= std::chrono::seconds(5)) {
            ENGINE_LOGI("perf frame_ms p50=%.2f p95=%.2f p99=%.2f generation_pump_ms=%.2f chunk_build_ms=%.2f mesh_ms=%.2f upload_ms=%.2f chunks=%zu pending_generation=%zu cpu_blocks_MiB=%.2f cpu_mesh_MiB=%.2f gpu_MiB=%.2f uploads=%zu upload_bytes=%zu pending_uploads=%zu pending_bytes=%zu",
                frameP50, frameP95, frameP99, lastChunkGenerationPumpMs_,
                world_.LastChunkBuildMs(), lastMeshBuildMs_, lastGpuUploadMs_,
                world_.ChunkCount(), world_.PendingChunkCount(),
                static_cast<double>(world_.ChunkStorageBytes()) / (1024.0 * 1024.0),
                static_cast<double>(world_.MeshCacheMemoryBytes()) / (1024.0 * 1024.0),
                static_cast<double>(worldRenderer_.ResidentGpuBytes()) / (1024.0 * 1024.0),
                worldRenderer_.LastUploadCount(), worldRenderer_.LastUploadBytes(),
                worldRenderer_.PendingUploadCount(), worldRenderer_.PendingUploadBytes());
            lastPerfLog_ = now;
        }
    }

    ui_.UpdateAndRender();
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
}

void Engine::UpdateTouchMovement() {
    float moveX = (fallbackMovementButtons_[3] ? 1.0f : 0.0f) -
                  (fallbackMovementButtons_[2] ? 1.0f : 0.0f);
    float moveY = (fallbackMovementButtons_[0] ? 1.0f : 0.0f) -
                  (fallbackMovementButtons_[1] ? 1.0f : 0.0f);
    for (const auto& entry : touches_) {
        const TouchState& touch = entry.second;
        if (!touch.movementPad) continue;
        moveX += touch.movementX;
        moveY += touch.movementY;
    }
    const float magnitude = std::sqrt(moveX * moveX + moveY * moveY);
    if (magnitude > 1.0f) {
        moveX /= magnitude;
        moveY /= magnitude;
    }
    const float boundedX = std::clamp(moveX, -1.0f, 1.0f);
    const float boundedY = std::clamp(moveY, -1.0f, 1.0f);
    player_.SetMovement(boundedX, boundedY);
    player_.SetSpeedMultiplier(modPlayerSpeed_ * (!crouching_ && sprintEnabled_ && boundedY > 0.12f ? 1.55f : 1.0f));
}

void Engine::Touch(int action, int pointerId, float x, float y) {
    constexpr int kDown = 0;
    constexpr int kUp = 1;
    constexpr int kMove = 2;
    constexpr int kCancel = 3;

    // While dead, only the death-screen controls may receive touch input.
    if (dead_) {
        ui_.Touch(action, pointerId, x, y);
        return;
    }

    if (action == kDown) {
        if (ui_.CrouchButtonAt(x, y)) {
            // The centre crouch button has its own pointer route. It must still
            // respond while another finger owns the camera or a movement key.
            HandleUiAction("crouch");
            TouchState state;
            state.startX = state.lastX = x;
            state.startY = state.lastY = y;
            state.startedAt = ElapsedSeconds();
            state.uiHandled = true;
            touches_[pointerId] = state;
            return;
        }
        float moveX = 0.0f;
        float moveY = 0.0f;
        if (ui_.MovementVectorAt(x, y, moveX, moveY)) {
            if (!crouching_ && moveY > 0.66f) {
                const double tapAt = ElapsedSeconds();
                if (lastForwardTapAt_ >= 0.0 && tapAt - lastForwardTapAt_ <= 0.32)
                    sprintEnabled_ = !sprintEnabled_;
                lastForwardTapAt_ = tapAt;
            }
            TouchState state;
            state.startX = state.lastX = x;
            state.startY = state.lastY = y;
            state.startedAt = ElapsedSeconds();
            state.movementPad = true;
            state.movementX = moveX;
            state.movementY = moveY;
            state.moved = true;
            touches_[pointerId] = state;
            UpdateTouchMovement();
            return;
        }
    }

    auto found = touches_.find(pointerId);
    if (action != kDown && found == touches_.end()) return;
    if (action != kDown && found != touches_.end() && found->second.movementPad) {
        if (action == kMove) {
            float moveX = 0.0f;
            float moveY = 0.0f;
            const bool inside = ui_.MovementVectorAt(x, y, moveX, moveY);
            found->second.movementX = inside ? moveX : 0.0f;
            found->second.movementY = inside ? moveY : 0.0f;
            found->second.lastX = x;
            found->second.lastY = y;
            UpdateTouchMovement();
        } else if (action == kUp || action == kCancel) {
            touches_.erase(found);
            UpdateTouchMovement();
        }
        return;
    }

    const bool uiUnhandled = ui_.Touch(action, pointerId, x, y);
    if (action == kDown) {
        TouchState state;
        state.startX = state.lastX = x;
        state.startY = state.lastY = y;
        state.startedAt = ElapsedSeconds();
        state.uiHandled = !uiUnhandled;
        state.mining = uiUnhandled && gameMode_ != 2;
        touches_[pointerId] = state;
        return;
    }

    TouchState& state = found->second;
    if (state.uiHandled) {
        if (action == kUp || action == kCancel) touches_.erase(found);
        return;
    }

    if (action == kMove) {
        const float deltaX = x - state.lastX;
        const float deltaY = y - state.lastY;
        if (std::abs(x - state.startX) + std::abs(y - state.startY) > 7.0f) {
            state.moved = true;
            state.mining = false;
        }
        if (state.moved && uiUnhandled) {
            const float verticalDirection = invertLookY_ ? -1.0f : 1.0f;
            player_.Rotate(deltaX * lookSensitivityX_,
                           deltaY * lookSensitivityY_ * verticalDirection);
        }
        state.lastX = x;
        state.lastY = y;
    } else if (action == kUp || action == kCancel) {
        if (action == kUp && !state.moved &&
            ElapsedSeconds() - state.startedAt < 0.22) {
            bool tappedEntity = false;
            if (crouching_ && entities_.ToggleCarry(player_, world_)) {
                tappedEntity = true;
                const bool carrying = std::any_of(
                    entities_.Entities().begin(), entities_.Entities().end(),
                    [](const Entity& entity) { return entity.carried; });
                ui_.SetChatMessage(carrying
                    ? "Has cargado al animal. Agáchate y tócalo otra vez para dejarlo."
                    : "Has dejado al animal.");
                RebuildEntityMesh();
                UploadEntityMesh();
            }
            if (!tappedEntity)
                tappedEntity = gameMode_ != 1 && TryAttackTarget(false);
            if (!tappedEntity) {
            Vec3 lookedBlock{};
            BlockId lookedType = BlockId::Air;
            const bool lookedAtBlock = world_.GetRayTargetBlock(ViewPosition(),ViewDirection(),6.0f,
                                                                  &lookedBlock,&lookedType);
            const BlockDefinition* lookedDefinition = lookedAtBlock ? GetBlockDefinition(lookedType) : nullptr;
            if (lookedDefinition != nullptr && std::string_view(lookedDefinition->key) == "crafting_table") {
                HandleUiAction("crafting-open");
            } else {
            const std::uint16_t selected = inventory_.SelectedItemId();
            Vec3 placementTarget{};
            Vec3 placed{};
            const bool hasPlacementTarget = gameMode_ != 2 && selected > 0 &&
                world_.GetPlacementTargetBlock(ViewPosition(), ViewDirection(), 6.0f, &placementTarget);
            if (hasPlacementTarget && !protection_.CanBuild(playerIdentity_,
                    static_cast<int>(placementTarget.x), static_cast<int>(placementTarget.z))) {
                ui_.SetChatMessage("Zona protegida. El dueño debe autorizarte para construir aquí.");
            } else if (hasPlacementTarget &&
                world_.PlaceRay(ViewPosition(), ViewDirection(), 6.0f,
                                static_cast<BlockId>(selected), &placed)) {
                pendingBlockEdits_.insert(pendingBlockEdits_.end(), {
                    static_cast<int>(placed.x), static_cast<int>(placed.y),
                    static_cast<int>(placed.z), static_cast<int>(selected)
                });
                firstPersonActionStarted_ = ElapsedSeconds();
                firstPersonActionKind_ = 2; // PLACE: only after a successful world edit.
                player_.actionKind = 2u;
                player_.actionAmount = 1.0f;
                if (gameMode_ != 1) inventory_.ConsumeSelected();
                if (progressionBlocksPlaced_ < 10000000u) ++progressionBlocksPlaced_;
                if (gameMode_ != 1) AddProgressionXp(1u);
                RefreshInventoryUi();
                soundEvents_.fetch_or(2u, std::memory_order_release);
                if (HasBlockFlag(static_cast<BlockId>(selected), BlockFluid))
                    soundEvents_.fetch_or(524288u, std::memory_order_release);
                if (const BlockDefinition* placedDefinition =
                        GetBlockDefinition(static_cast<BlockId>(selected))) {
                    if (placedDefinition->preferredTool == BlockTool::Axe)
                        soundEvents_.fetch_or(128u, std::memory_order_release);
                    else if (placedDefinition->preferredTool == BlockTool::Shovel)
                        soundEvents_.fetch_or(256u, std::memory_order_release);
                    else if (placedDefinition->preferredTool == BlockTool::Shears)
                        soundEvents_.fetch_or(512u, std::memory_order_release);
                    else if (placedDefinition->preferredTool == BlockTool::Pickaxe)
                        soundEvents_.fetch_or(64u, std::memory_order_release);
                }
                RebuildWorldMesh();
                UploadWorldMesh();
                UploadTransparentWorldMesh();
            }
            }
            }
        }
        if (miningPointerId_ == pointerId) {
            miningPointerId_ = -1;
            miningElapsed_ = 0.0f;
            miningRequired_ = 0.0f;
        }
        SetTargetBlock({}, 0.0f);
        touches_.erase(found);
    }
}

void Engine::CyclePerspective() {
    if (!thirdPerson_) {
        thirdPerson_ = true;
        thirdPersonFront_ = false;
    } else if (!thirdPersonFront_) {
        thirdPersonFront_ = true;
    } else {
        thirdPerson_ = false;
        thirdPersonFront_ = false;
    }
    ui_.SetPerspectiveEnabled(thirdPerson_);
    RebuildEntityMesh();
    UploadEntityMesh();
}

bool Engine::TryAttackTarget(bool showMiss) {
    if (gameMode_ == 1 || dead_) return false;
    if (pendingMeleeAttack_) return true;
    float damage = 2.0f;
    const std::uint16_t selectedItem = inventory_.SelectedItemId();
    const BlockDefinition* held = GetBlockDefinition(static_cast<BlockId>(selectedItem));
    if (held != nullptr) {
        const std::string_view key(held->key);
        if (key.find("_sword") != std::string_view::npos) damage = 6.0f;
        else if (key.find("_axe") != std::string_view::npos) damage = 4.0f;
        else if (key.find("_pickaxe") != std::string_view::npos) damage = 3.0f;
        if (held->attackDamage > 0.0f)
            damage = std::clamp(held->attackDamage, 0.0f, 100.0f);
    }
    // Preserve the previous touch contract: an empty swing must not steal a
    // tap that should continue to block placement or world interaction.
    if (!entities_.HasDamageableNearest(player_.CameraPosition(), player_.Forward(), 3.25f)) {
        if (showMiss) ui_.SetChatMessage("No hay ninguna entidad hostil frente a ti.");
        return false;
    }
    // Damage is deferred until the Rust-evaluated hit window, so the visible
    // swing and the authoritative impact share one timing source.
    pendingMeleeAttack_ = true;
    pendingMeleeAttackResolved_ = false;
    pendingMeleeShowMiss_ = showMiss;
    pendingMeleeElapsed_ = 0.0f;
    pendingMeleeDamage_ = damage;
    pendingMeleeItemId_ = selectedItem;
    firstPersonActionStarted_ = ElapsedSeconds();
    firstPersonActionKind_ = 1;
    player_.actionKind = 1u;
    player_.actionAmount = 1.0f;
    if (thirdPerson_) { RebuildEntityMesh(); UploadEntityMesh(); }
    return true;
}

void Engine::UpdatePendingMeleeAttack(float deltaSeconds) {
    if (!pendingMeleeAttack_) return;
    if (dead_ || gameMode_ == 1 || player_.actionKind != 1u) {
        pendingMeleeAttack_ = false;
        return;
    }
    pendingMeleeElapsed_ = std::min(0.75f, pendingMeleeElapsed_ +
        std::clamp(deltaSeconds, 0.0f, 0.05f));
    if (!pendingMeleeAttackResolved_ && player_.AttackHitWindow() >= 0.55f) {
        pendingMeleeAttackResolved_ = true;
        bool defeated = false;
        int defeatedKind = -1;
        Vec3 defeatedPosition{};
        const bool hit = entities_.DamageNearest(player_.CameraPosition(), player_.Forward(),
            3.25f, pendingMeleeDamage_, &defeated, &defeatedKind, &defeatedPosition);
        if (!hit) {
            if (pendingMeleeShowMiss_)
                ui_.SetChatMessage("No hay ninguna entidad hostil frente a ti.");
        } else {
            if (pendingMeleeItemId_ != 0xffffu &&
                inventory_.SelectedItemId() == pendingMeleeItemId_ &&
                inventory_.DamageSelectedItem(1u)) RefreshInventoryUi();
            if (defeated) {
                AddProgressionXp(20u);
                const char* loot = defeatedKind == 5 ? "minefade_iron_ingot" : "minefade_stick";
                if (const BlockDefinition* drop = FindBlockDefinition(loot))
                    droppedItems_.Spawn(defeatedPosition, static_cast<std::uint16_t>(drop->id), 1u);
                ui_.SetChatMessage(defeatedKind == 5
                    ? "Has derrotado a un esqueleto."
                    : "Has derrotado a un zombi.");
            } else {
                ui_.SetChatMessage("Impacto · daño " +
                    std::to_string(static_cast<int>(pendingMeleeDamage_)));
            }
            RebuildEntityMesh();
            UploadEntityMesh();
        }
    }
    if (pendingMeleeElapsed_ >= 0.75f ||
        (player_.actionAmount <= 0.001f && pendingMeleeAttackResolved_)) {
        pendingMeleeAttack_ = false;
        pendingMeleeAttackResolved_ = false;
        pendingMeleeShowMiss_ = false;
        pendingMeleeElapsed_ = 0.0f;
        pendingMeleeItemId_ = 0xffffu;
    }
}

bool Engine::TryEatSelectedFood() {
    if (gameMode_ == 1) { ui_.SetChatMessage("En creativo no necesitas comer."); return false; }
    if (playerHunger_ >= 20.0f) { ui_.SetChatMessage("No tienes hambre."); return false; }
    const std::uint16_t selected = inventory_.SelectedItemId();
    const BlockDefinition* food = GetBlockDefinition(static_cast<BlockId>(selected));
    float restored = 0.0f;
    if (food != nullptr) {
        const std::string_view key(food->key);
        if (key == "carrots") restored = 4.0f;
        else if (key == "potatoes") restored = 3.0f;
    }
    if (restored <= 0.0f) { ui_.SetChatMessage("Selecciona zanahorias o patatas para comer."); return false; }
    if (!inventory_.ConsumeSelected(1u)) { ui_.SetChatMessage("No quedan unidades de ese alimento."); return false; }
    firstPersonActionStarted_ = ElapsedSeconds();
    firstPersonActionKind_ = 3;
    player_.actionKind = 3u;
    player_.actionAmount = 1.0f;
    playerHunger_ = std::min(20.0f, playerHunger_ + restored);
    hungerExhaustion_ = 0.0f;
    RefreshInventoryUi();
    ui_.SetChatMessage(std::string("Has comido ") + food->nameEs + ".");
    return true;
}

void Engine::HandleUiAction(const std::string& action) {
    ENGINE_LOGI("HUD action received: %s", action.c_str());
    soundEvents_.fetch_or(4u, std::memory_order_release);
    if (action == "mod-ui-open") {
        ui_.SetPanelVisible("pause-panel", false);
        ui_.SetPanelVisible("mod-ui-panel", true);
    } else if (action == "mod-ui-back") {
        ui_.SetPanelVisible("mod-ui-panel", false);
        ui_.SetPanelVisible("pause-panel", pauseVisible_);
    } else if (action == "mod-ui-close") {
        ui_.CloseModDocument();
    } else if (action.rfind("mod-ui-open:", 0u) == 0u) {
        try {
            const std::size_t index = static_cast<std::size_t>(std::stoul(action.substr(12u)));
            const auto& documents = ModContentRegistry::Instance().UiDocuments();
            if (index >= documents.size() || !ui_.OpenModDocument(documents[index].absolutePath))
                ui_.SetChatMessage(ui_.LastError().empty()
                    ? "No se pudo abrir la interfaz del mod." : ui_.LastError());
        } catch (...) {
            ui_.SetChatMessage("La selección de interfaz del mod no es válida.");
        }
    } else if (action == "eat-hold-start") {
        eatHeld_ = true; eatHoldConsumed_ = false; eatHoldElapsed_ = 0.0f;
    } else if (action == "eat-hold-end") {
        // Ignore the trailing click only when the hold timer already consumed food.
        ignoreEatClick_ = eatHoldConsumed_;
        eatHeld_ = false; eatHoldElapsed_ = 0.0f;
    } else if (action == "respawn") {
        if (!dead_) return;
        if (spawnPointSet_) player_.position = spawnPoint_;
        if (!player_.ResolveSafeSpawn(world_)) {
            const int spawnX = 8;
            const int spawnZ = 8;
            player_.position = {8.0f,
                static_cast<float>(world_.GetSurfaceHeight(spawnX, spawnZ)) + 1.05f, 8.0f};
        }
        playerHealth_ = 20.0f;
        playerHunger_ = std::max(playerHunger_, 8.0f);
        hungerExhaustion_ = 0.0f;
        starvationTimer_ = 0.0f;
        regenerationTimer_ = 0.0f;
        hostileDamageCooldown_ = 1.0f;
        dead_ = false;
        deathAnimationElapsed_ = 0.0f;
        player_.deathProgress = 0.0f;
        ui_.SetPanelVisible("death-panel", false);
        paused_ = pauseVisible_ || inventoryVisible_ || craftingVisible_;
        ui_.SetChatMessage("Has reaparecido. Conservas tu inventario.");
        SaveWorld();
    } else if (action == "map-toggle") {
        ui_.ToggleMap();
        worldMapCacheValid_ = false;
        minimapAccumulator_ = 0.5f;
    } else if (action == "map-close") {
        ui_.SetMapExpanded(false);
        worldMapCacheValid_ = false;
        minimapAccumulator_ = 0.5f;
    } else if (action == "chat") {
        chatRequested_.store(true, std::memory_order_release);
    } else if (action == "perspective") {
        CyclePerspective();
    } else if (action == "inventory") {
        inventoryVisible_ = !inventoryVisible_;
        inventoryCursorSlot_ = -1;
        if (inventoryVisible_) {
            RefreshInventoryUi();
            RefreshCraftingUi();
        }
        craftingVisible_ = false;
        ui_.SetPanelVisible("crafting-panel", false);
        ui_.SetPanelVisible("inventory-panel", inventoryVisible_);
        if (inventoryVisible_) {
            ui_.SetPanelVisible("pause-panel", false);
            pauseVisible_ = false;
            paused_ = true;
            player_.SetMovement(0.0f, 0.0f);
        } else {
            paused_ = pauseVisible_;
        }
    } else if (action == "inventory-close") {
        if (!ReturnCraftingInputs()) return;
        inventoryVisible_ = false;
        inventoryCursorSlot_ = -1;
        craftingVisible_ = false;
        ui_.SetPanelVisible("inventory-panel", false);
        ui_.SetPanelVisible("crafting-panel", false);
        paused_ = pauseVisible_;
    } else if (action == "crafting-open") {
        inventoryVisible_ = false;
        inventoryCursorSlot_ = -1;
        craftingVisible_ = true;
        ui_.SetPanelVisible("inventory-panel", false);
        ui_.SetPanelVisible("pause-panel", false);
        pauseVisible_ = false;
        paused_ = true;
        RefreshCraftingUi();
        ui_.SetPanelVisible("crafting-panel", true);
    } else if (action == "crafting-close") {
        if (!ReturnCraftingInputs()) return;
        craftingVisible_ = false;
        inventoryCursorSlot_ = -1;
        ui_.SetPanelVisible("crafting-panel", false);
        inventoryVisible_ = false;
        paused_ = pauseVisible_;
    } else if (action == "eat") {
        if (ignoreEatClick_) ignoreEatClick_ = false;
        else TryEatSelectedFood();
    } else if (action == "attack") {
        if (gameMode_ == 1) ui_.SetChatMessage("El combate no está disponible en este modo.");
        else TryAttackTarget(true);
    } else if (action == "craft-planks") {
        CraftRecipe("planks");
    } else if (action == "craft-sticks") {
        CraftRecipe("sticks");
    } else if (action == "craft-table") {
        CraftRecipe("table");
    } else if (action == "craft-wooden-pickaxe") {
        CraftRecipe("wooden_pickaxe");
    } else if (action == "craft-wooden-axe") {
        CraftRecipe("wooden_axe");
    } else if (action == "craft-wooden-shovel") {
        CraftRecipe("wooden_shovel");
    } else if (action == "craft-wooden-sword") {
        CraftRecipe("wooden_sword");
    } else if (action.rfind("craft-", 0) == 0) {
        CraftRecipe(action.substr(6));
    } else if (action.rfind("favorite-recipe:", 0) == 0) {
        const std::string recipeId = action.substr(16);
        if (!recipeId.empty() && recipeId.size() <= 128u) {
            const auto found = inventoryFavorites_.find(recipeId);
            if (found == inventoryFavorites_.end()) inventoryFavorites_.insert(recipeId);
            else inventoryFavorites_.erase(found);
            SaveInventoryFavorites();
            RefreshCraftingUi();
        }
    } else if (action == "craft-favorites-only") {
        craftingFavoritesOnly_ = !craftingFavoritesOnly_;
        ui_.SetCraftingFavoritesOnly(craftingFavoritesOnly_);
        RefreshCraftingUi();
    } else if (action.rfind("transfer-recipe:", 0) == 0) {
        if (!ReturnCraftingInputs()) return;
        craftingInputRecipe_ = action.substr(16);
        craftingTransferPending_ = true;
        RefreshCraftingUi();
    } else if (action == "craft-search") {
        craftingSearch_ = ui_.GetCraftingSearchValue();
        RefreshCraftingUi();
    } else if (action == "craft-only-available") {
        craftingOnlyAvailable_ = !craftingOnlyAvailable_;
        ui_.SetCraftingAvailableOnly(craftingOnlyAvailable_);
        RefreshCraftingUi();
    } else if (action.rfind("craft-filter-", 0) == 0) {
        const std::string filter = action.substr(13);
        craftingFilter_ = filter == "basic" ? 1 : filter == "building" ? 2 :
            filter == "mechanisms" ? 3 : filter == "minerals" ? 4 :
            filter == "tools" ? 5 : filter == "mods" ? 6 : 0;
        RefreshCraftingUi();
    } else if (action == "pause-settings") {
        pauseSettingsVisible_ = true;
        ui_.SetPanelVisible("pause-panel", false);
        ui_.SetPanelVisible("pause-settings-panel", true);
    } else if (action == "pause-settings-close") {
        pauseSettingsVisible_ = false;
        ui_.SetPanelVisible("pause-settings-panel", false);
        ui_.SetPanelVisible("pause-panel", pauseVisible_);
    } else if (action == "map-toggle") {
        ui_.ToggleMap();
        worldMapCacheValid_ = false;
        minimapAccumulator_ = 0.5f;
    } else if (action == "map-close") {
        ui_.SetMapExpanded(false);
        worldMapCacheValid_ = false;
        minimapAccumulator_ = 0.5f;
    } else if (action == "toggle-minimap") {
        minimapVisible_ = !minimapVisible_;
        ui_.SetMinimapVisible(minimapVisible_);
        SaveMinimapPreferences();
        ui_.SetChatMessage(minimapVisible_ ? "Minimapa visible." : "Minimapa oculto.");
    } else if (action == "map-shape") {
        minimapShape_ = minimapShape_ == 0 ? 1 : 0;
        ui_.SetMinimapShape(minimapShape_);
        SaveMinimapPreferences();
        ui_.SetChatMessage(minimapShape_ == 1 ? "Minimapa circular." : "Minimapa cuadrado.");
    } else if (action == "map-position") {
        minimapPosition_ = (minimapPosition_ + 1) % 4;
        ui_.SetMinimapPosition(minimapPosition_);
        SaveMinimapPreferences();
        ui_.SetChatMessage("Posición del minimapa actualizada.");
    } else if (action == "toggle-stats") {
        showHudStats_ = !showHudStats_;
        pendingShowHudStats_ = showHudStats_;
        ui_.SetStatusVisible(showHudStats_);
        ui_.SetChatMessage(showHudStats_ ? "Estadísticas FPS activadas." : "Estadísticas FPS ocultas.");
    } else if (action == "render-distance-down" || action == "render-distance-up") {
        const int direction = action == "render-distance-up" ? 1 : -1;
        const int nextDistance = std::clamp(renderDistanceChunks_ + direction, 2, 16);
        if (nextDistance != renderDistanceChunks_) {
            SetGraphicsOptions(graphicsQuality_, nextDistance, waterWaves_,
                               fieldOfView_, contactShadows_, lodEnabled_);
            ui_.SetRenderDistanceChunks(renderDistanceChunks_);
            ui_.SetChatMessage("Distancia de renderizado: " +
                std::to_string(renderDistanceChunks_) + " chunks.");
        }
    } else if (action == "toggle-water") {
        waterWaves_ = !waterWaves_;
        ui_.SetChatMessage(waterWaves_ ? "Ondas de agua activadas." : "Ondas de agua desactivadas.");
    } else if (action == "toggle-lod") {
        lodEnabled_ = !lodEnabled_;
        pendingLodEnabled_ = lodEnabled_;
        ui_.SetChatMessage(lodEnabled_
            ? "LOD activado: se reducen detalles decorativos a distancia."
            : "LOD desactivado: todos los chunks usan detalle completo.");
        RebuildWorldMesh();
        UploadWorldMesh();
        UploadTransparentWorldMesh();
    } else if (action == "toggle-shadows") {
        contactShadows_ = !contactShadows_;
        player_.SetContactShadows(contactShadows_);
        entities_.SetContactShadows(contactShadows_);
        ui_.SetChatMessage(contactShadows_ ? "Sombras de contacto activadas." : "Sombras de contacto desactivadas.");
        RebuildEntityMesh(); UploadEntityMesh();
    } else if (action == "toggle-rain") {
        rainEnabled_ = !rainEnabled_;
        rainClock_ = 0.0f;
        ui_.SetChatMessage(rainEnabled_ ? "Lluvia visual activada." : "Lluvia visual desactivada.");
        RebuildEntityMesh(); UploadEntityMesh();
    } else if (action == "toggle-animations") {
        animationsEnabled_ = !animationsEnabled_;
        player_.SetAnimationOptions(static_cast<std::uint8_t>(animationQuality_), animationsEnabled_);
        entities_.SetAnimationOptions(static_cast<std::uint8_t>(animationQuality_), animationsEnabled_);
        entityVisuals_.SetAnimationOptions(static_cast<std::uint8_t>(animationQuality_), animationsEnabled_);
        ui_.SetChatMessage(animationsEnabled_ ? "Animaciones activadas." : "Animaciones desactivadas.");
        RebuildEntityMesh(); UploadEntityMesh();
    } else if (action == "hud-layout-open") {
        pauseVisible_ = true;
        paused_ = true;
        player_.SetMovement(0.0f, 0.0f);
        hudLayoutEditRequested_.store(true, std::memory_order_release);
    } else if (action == "pause") {
        pauseSettingsVisible_ = false;
        ui_.SetPanelVisible("pause-settings-panel", false);
        pauseVisible_ = !pauseVisible_;
        paused_ = pauseVisible_;
        if (pauseVisible_) {
            inventoryVisible_ = false;
            inventoryCursorSlot_ = -1;
            ui_.SetPanelVisible("inventory-panel", false);
            player_.SetMovement(0.0f, 0.0f);
        }
        ui_.SetPanelVisible("pause-panel", pauseVisible_);
        paused_ = pauseVisible_ || inventoryVisible_;
        ENGINE_LOGI("HUD pause state: visible=%d paused=%d",
                    pauseVisible_ ? 1 : 0, paused_ ? 1 : 0);
    } else if (action == "resume") {
        pauseVisible_ = false;
        pauseSettingsVisible_ = false;
        paused_ = inventoryVisible_;
        ui_.SetPanelVisible("pause-panel", false);
        ui_.SetPanelVisible("pause-settings-panel", false);
        ENGINE_LOGI("HUD pause state: visible=%d paused=%d",
                    pauseVisible_ ? 1 : 0, paused_ ? 1 : 0);
    } else if (action == "save") {
        if (ReturnCraftingInputs() && SaveWorld()) ui_.SetStatus("Mundo guardado");
        else ui_.SetChatMessage("No se pudo guardar: revisa los ingredientes del taller.");
    } else if (action == "save-exit") {
        if (!ReturnCraftingInputs() || !SaveWorld()) {
            ui_.SetChatMessage("No se pudo guardar la partida; no se cerró el mundo.");
            return;
        }
        exitRequested_.store(true, std::memory_order_release);
    } else if (action == "jump") {
        const bool wasGrounded = player_.grounded;
        player_.Jump();
        if (wasGrounded && !player_.grounded) {
            if (progressionJumps_ < 10000000u) ++progressionJumps_;
            if (gameMode_ != 1) AddProgressionXp(1u);
            soundEvents_.fetch_or(16u, std::memory_order_release);
        }
    } else if (action == "crouch") {
        crouching_ = !crouching_;
        if (crouching_) { sprintEnabled_ = false; lastForwardTapAt_ = -1.0; }
        player_.SetCrouching(crouching_);
        ui_.SetCrouchEnabled(crouching_);
    } else if (action == "starter-chest-open") {
        OpenStarterChest();
    } else if (action == "starter-chest-close") {
        starterChestOpen_ = false;
        ui_.SetPanelVisible("starter-chest-panel", false);
    } else if (action == "starter-chest-take") {
        TakeContainerContents();
    } else if (action == "container-put") {
        DepositSelectedIntoContainer();
    } else if (action.rfind("container-slot-", 0) == 0) {
        try {
            const std::size_t slot = static_cast<std::size_t>(std::stoul(action.substr(15)));
            TakeContainerSlot(slot);
        } catch (...) {
            ui_.SetChatMessage("No se pudo recoger ese espacio del cofre.");
        }
    } else if (action.rfind("creative-select-", 0) == 0) {
        if (gameMode_ != 1) return;
        try {
            const int itemId = std::stoi(action.substr(16));
            if (itemId > 0 && itemId < static_cast<int>(GetBlockDefinitionCount()) &&
                HasBlockFlag(static_cast<BlockId>(itemId), BlockPlaceable)) {
                inventory_.counts[inventory_.selectedSlot] =
                    static_cast<std::uint32_t>(itemId) * 1000u + 64u;
                RefreshInventoryUi();
                ui_.SetChatMessage(std::string("Seleccionado: ") +
                    GetBlockDefinition(static_cast<BlockId>(itemId))->nameEs);
            }
        } catch (...) {
            ui_.SetChatMessage("No se pudo seleccionar ese bloque.");
        }
    } else if (action.rfind("gear-slot-", 0) == 0) {
        try {
            const std::size_t slot = static_cast<std::size_t>(std::stoul(action.substr(10)));
            if (inventory_.UnequipArmor(slot)) RefreshInventoryUi();
            else ui_.SetChatMessage("No hay espacio para guardar la pieza de armadura.");
        } catch (...) { ui_.SetChatMessage("No se pudo quitar la armadura."); }
    } else if (action == "inventory-split") {
        if (inventoryCursorSlot_ < 0 ||
            inventoryCursorSlot_ >= static_cast<int>(Inventory::kSlotCount)) {
            ui_.SetChatMessage("Selecciona primero una pila del inventario.");
        } else {
            const std::size_t source = static_cast<std::size_t>(inventoryCursorSlot_);
            std::size_t destination = Inventory::kSlotCount;
            for (std::size_t i = Inventory::kHotbarSlotCount; i < Inventory::kSlotCount; ++i) {
                if (i != source && inventory_.counts[i] == 0u) { destination = i; break; }
            }
            if (destination == Inventory::kSlotCount) {
                for (std::size_t i = 0; i < Inventory::kHotbarSlotCount; ++i) {
                    if (i != source && inventory_.counts[i] == 0u) { destination = i; break; }
                }
            }
            if (destination == Inventory::kSlotCount ||
                !inventory_.SplitStack(source, destination)) {
                ui_.SetChatMessage("No se puede dividir: selecciona una pila de objetos y deja un espacio vacío.");
            } else {
                inventoryCursorSlot_ = static_cast<int>(destination);
                ui_.SetChatMessage("Pila dividida en dos espacios.");
                RefreshInventoryUi();
            }
        }
    } else if (action == "inventory-drop") {
        if (inventoryCursorSlot_ < 0 ||
            inventoryCursorSlot_ >= static_cast<int>(Inventory::kSlotCount)) {
            ui_.SetChatMessage("Selecciona primero un objeto del inventario.");
        } else {
            const std::size_t slot = static_cast<std::size_t>(inventoryCursorSlot_);
            const std::uint16_t maximum = inventory_.SlotItemMaxDurability(slot);
            const std::uint16_t remaining = inventory_.SlotItemDurability(slot);
            if (maximum > 0u && remaining != maximum) {
                ui_.SetChatMessage("No se puede soltar una herramienta dañada sin perder su durabilidad.");
            } else {
                std::uint16_t itemId = 0u;
                if (inventory_.RemoveFromSlot(slot, 1u, &itemId)) {
                    const Vec3 forward = player_.Forward();
                    droppedItems_.Spawn({
                        player_.position.x + forward.x * 0.85f,
                        player_.position.y + 1.0f,
                        player_.position.z + forward.z * 0.85f
                    }, itemId, 1u);
                    soundEvents_.fetch_or(8u, std::memory_order_release);
                    ui_.SetChatMessage("Has soltado 1 objeto.");
                    RefreshInventoryUi();
                } else {
                    ui_.SetChatMessage("No hay ningún objeto en ese espacio para soltar.");
                }
            }
        }
    } else if (action.rfind("inventory-slot-", 0) == 0) {
        try {
            const std::size_t slot = static_cast<std::size_t>(std::stoul(action.substr(15)));
            if (slot >= inventory_.counts.size()) return;
            if (inventoryCursorSlot_ < 0) {
                if (inventory_.EquipArmorFromSlot(slot)) {
                    RefreshInventoryUi();
                    return;
                }
                inventoryCursorSlot_ = static_cast<int>(slot);
                if (slot < Inventory::kHotbarSlotCount)
                    inventory_.selectedSlot = static_cast<std::uint16_t>(slot);
                RefreshInventoryUi();
                return;
            }

            const std::size_t source = static_cast<std::size_t>(inventoryCursorSlot_);
            if (source == slot) {
                inventoryCursorSlot_ = -1;
                RefreshInventoryUi();
                return;
            }
            if (!inventory_.MoveOrMergeSlot(source, slot)) {
                ui_.SetChatMessage("No se pudo combinar esa pila. Puede estar llena o tener durabilidad.");
                RefreshInventoryUi();
                return;
            }
            if (source < Inventory::kHotbarSlotCount &&
                inventory_.selectedSlot == source && inventory_.counts[source] == 0u &&
                slot >= Inventory::kHotbarSlotCount) {
                std::size_t replacement = 0u;
                for (std::size_t hotbar = 0; hotbar < Inventory::kHotbarSlotCount; ++hotbar) {
                    if (inventory_.counts[hotbar] != 0u) { replacement = hotbar; break; }
                }
                inventory_.selectedSlot = static_cast<std::uint16_t>(replacement);
            } else if (slot < Inventory::kHotbarSlotCount) {
                inventory_.selectedSlot = static_cast<std::uint16_t>(slot);
            }
            inventoryCursorSlot_ = -1;
            ui_.SetChatMessage("Inventario actualizado.");
            RefreshInventoryUi();
        } catch (...) {
            ui_.SetChatMessage("No se pudo mover ese objeto.");
        }
    } else if (action.rfind("slot-", 0) == 0 && action.size() == 6) {
        const char digit = action[5];
        if (digit >= '0' && digit <= '8') {
            inventory_.selectedSlot = static_cast<std::uint16_t>(digit - '0');
            RefreshInventoryUi();
        }
    }
}


bool Engine::HasNearbyBlock(const std::string& blockKey) const {
    const BlockDefinition* definition = FindBlockDefinition(blockKey);
    if (definition == nullptr) return false;
    const BlockId stationId = static_cast<BlockId>(definition->id);
    const int centerX = static_cast<int>(std::floor(player_.position.x));
    const int centerY = static_cast<int>(std::floor(player_.position.y));
    const int centerZ = static_cast<int>(std::floor(player_.position.z));
    for (int y = std::max(0, centerY - 1); y <= std::min(VoxelWorld::kWorldHeight - 1, centerY + 2); ++y) {
        for (int z = centerZ - 2; z <= centerZ + 2; ++z) {
            for (int x = centerX - 2; x <= centerX + 2; ++x) {
                if (world_.GetBlock(x, y, z) == stationId) return true;
            }
        }
    }
    return false;
}

bool Engine::HasNearbyCraftingTable() const { return HasNearbyBlock("crafting_table"); }
bool Engine::HasNearbyFurnace() const { return HasNearbyBlock("furnace"); }
bool Engine::HasNearbyStonecutter() const { return HasNearbyBlock("stonecutter"); }
bool Engine::HasNearbyAnvil() const { return HasNearbyBlock("anvil"); }

bool Engine::CraftRecipe(const std::string& recipe) {
    struct Ingredient { std::uint16_t id; std::uint16_t amount; };
    std::array<Ingredient, 9> ingredients{};
    std::size_t ingredientCount = 0u;
    std::uint16_t outputId = 0u;
    std::uint16_t outputAmount = 1u;
    bool needsTable = false;
    bool needsFurnace = false;
    bool needsStonecutter = false;
    bool needsAnvil = false;
    const auto addIngredient = [&ingredients, &ingredientCount](std::uint16_t id, std::uint16_t amount) {
        if (id == 0u || amount == 0u || ingredientCount >= ingredients.size()) return false;
        ingredients[ingredientCount++] = {id, amount};
        return true;
    };
    const auto findId = [](const std::string& key) -> std::uint16_t {
        const BlockDefinition* d = FindBlockDefinition(key);
        return d == nullptr ? 0u : static_cast<std::uint16_t>(d->id);
    };

    if (recipe == "planks") {
        const std::uint16_t log = findId("log");
        const std::uint16_t log2 = findId("log2");
        if (inventory_.CountItem(log) > 0u) addIngredient(log, 1u);
        else if (inventory_.CountItem(log2) > 0u) addIngredient(log2, 1u);
        else { ui_.SetChatMessage("Necesitas un tronco para fabricar tablones."); return false; }
        outputId = findId("planks"); outputAmount = 4u;
    } else if (recipe.rfind("redwood_", 0u) == 0u ||
               recipe.rfind("autumn_", 0u) == 0u ||
               recipe.rfind("alpine_", 0u) == 0u) {
        const std::size_t split = recipe.find('_');
        const std::string family = recipe.substr(0u, split);
        const std::string part = recipe.substr(split + 1u);
        const std::uint16_t planks = findId(family + "_planks");
        if (part == "planks") {
            const std::uint16_t log = findId(family + "_log");
            const std::uint16_t stripped = findId(family + "_stripped_log");
            if (inventory_.CountItem(log) > 0u) addIngredient(log, 1u);
            else if (inventory_.CountItem(stripped) > 0u) addIngredient(stripped, 1u);
            else return false;
            outputAmount = 4u;
        } else if (part == "stairs") { if (!addIngredient(planks, 6u)) return false; outputAmount=4u; needsTable=true; }
        else if (part == "slab") { if (!addIngredient(planks, 3u)) return false; outputAmount=6u; needsTable=true; }
        else if (part == "fence") { if (!addIngredient(planks,4u)||!addIngredient(findId("minefade_stick"),2u)) return false; outputAmount=3u; needsTable=true; }
        else if (part == "fence_gate") { if (!addIngredient(planks,2u)||!addIngredient(findId("minefade_stick"),4u)) return false; needsTable=true; }
        else if (part == "door") { if (!addIngredient(planks,6u)) return false; outputAmount=3u; needsTable=true; }
        else if (part == "trapdoor") { if (!addIngredient(planks,6u)) return false; outputAmount=2u; needsTable=true; }
        else if (part == "button") { if (!addIngredient(planks,1u)) return false; }
        else if (part == "pressure_plate") { if (!addIngredient(planks,2u)) return false; }
        else if (part == "standing_sign" || part == "wall_sign") { if (!addIngredient(planks,6u)||!addIngredient(findId("minefade_stick"),1u)) return false; outputAmount=3u; needsTable=true; }
        else return false;
        outputId = findId(recipe);
    } else if (recipe == "sticks") {
        addIngredient(findId("planks"), 2u);
        outputId = findId("minefade_stick"); outputAmount = 4u;
    } else if (recipe == "table") {
        addIngredient(findId("planks"), 4u);
        outputId = findId("crafting_table");
    } else if (recipe == "torch") {
        if (!addIngredient(findId("coal_ore"), 1u) || !addIngredient(findId("minefade_stick"), 1u)) return false;
        outputId = findId("torch"); outputAmount = 4u;
    } else if (recipe == "chest") {
        if (!addIngredient(findId("planks"), 8u)) return false;
        outputId = findId("chest"); needsTable = true;
    } else if (recipe == "furnace") {
        if (!addIngredient(findId("cobblestone"), 8u)) return false;
        outputId = findId("furnace"); needsTable = true;
    } else if (recipe == "wooden_door") {
        if (!addIngredient(findId("planks"), 6u)) return false;
        outputId = findId("wooden_door"); outputAmount = 3u; needsTable = true;
    } else if (recipe == "ladder") {
        if (!addIngredient(findId("minefade_stick"), 7u)) return false;
        outputId = findId("ladder"); outputAmount = 3u; needsTable = true;
    } else if (recipe == "fence") {
        if (!addIngredient(findId("planks"), 4u) || !addIngredient(findId("minefade_stick"), 2u)) return false;
        outputId = findId("fence"); outputAmount = 3u; needsTable = true;
    } else if (recipe == "wooden_slab") {
        if (!addIngredient(findId("planks"), 3u)) return false;
        outputId = findId("wooden_slab"); outputAmount = 6u; needsTable = true;
    } else if (recipe == "oak_stairs") {
        if (!addIngredient(findId("planks"), 6u)) return false;
        outputId = findId("oak_stairs"); outputAmount = 4u; needsTable = true;
    } else if (recipe == "stone_stairs") {
        if (!addIngredient(findId("cobblestone"), 6u)) return false;
        outputId = findId("stone_stairs"); outputAmount = 4u; needsTable = true;
    } else if (recipe == "lever") {
        if (!addIngredient(findId("cobblestone"), 1u) || !addIngredient(findId("minefade_stick"), 1u)) return false;
        outputId = findId("lever");
    } else if (recipe == "wooden_pressure_plate") {
        if (!addIngredient(findId("planks"), 2u)) return false;
        outputId = findId("wooden_pressure_plate");
    } else if (recipe == "stone_pressure_plate") {
        if (!addIngredient(findId("cobblestone"), 2u)) return false;
        outputId = findId("stone_pressure_plate");
    } else if (recipe == "wooden_button") {
        if (!addIngredient(findId("planks"), 1u)) return false;
        outputId = findId("wooden_button");
    } else if (recipe == "stone_button") {
        if (!addIngredient(findId("cobblestone"), 1u)) return false;
        outputId = findId("stone_button");
    } else if (recipe == "trapdoor") {
        if (!addIngredient(findId("planks"), 6u)) return false;
        outputId = findId("trapdoor"); outputAmount = 2u; needsTable = true;
    } else if (recipe == "standing_sign") {
        if (!addIngredient(findId("planks"), 6u) || !addIngredient(findId("minefade_stick"), 1u)) return false;
        outputId = findId("standing_sign"); outputAmount = 3u; needsTable = true;
    } else if (recipe == "rail") {
        if (!addIngredient(findId("minefade_iron_ingot"), 6u) || !addIngredient(findId("minefade_stick"), 1u)) return false;
        outputId = findId("rail"); outputAmount = 16u; needsTable = true;
    } else if (recipe == "copper_ingot" || recipe == "iron_ingot" || recipe == "gold_ingot") {
        const std::string metal = recipe.substr(0, recipe.find('_'));
        if (!addIngredient(findId("minefade_raw_" + metal), 1u) ||
            !addIngredient(findId("coal_ore"), 1u)) return false;
        outputId = findId("minefade_" + recipe);
        needsFurnace = true;
    } else if (recipe == "diamond_gem" || recipe == "emerald_gem") {
        const std::string gem = recipe.substr(0, recipe.find('_'));
        addIngredient(findId(gem + "_ore"), 1u);
        outputId = findId("minefade_" + gem);
    } else if (recipe == "glass" || recipe == "stone") {
        if (!addIngredient(findId(recipe == "glass" ? "sand" : "cobblestone"), 1u) ||
            !addIngredient(findId("coal_ore"), 1u)) return false;
        outputId = findId(recipe);
        needsFurnace = true;
    } else if (recipe == "iron_block" || recipe == "gold_block" ||
               recipe == "copper_block" || recipe == "diamond_block" ||
               recipe == "emerald_block" || recipe == "coal_block" ||
               recipe == "redstone_block") {
        std::string material = recipe.substr(0, recipe.find('_'));
        if (material == "iron" || material == "gold" || material == "copper")
            material = "minefade_" + material + "_ingot";
        else if (material == "diamond" || material == "emerald")
            material = "minefade_" + material;
        else if (material == "redstone") material = "redstone_wire";
        else if (material == "coal") material = "coal_ore";
        if (!addIngredient(findId(material), 9u)) return false;
        outputId = findId(recipe); needsTable = true;
    } else if (recipe == "iron_bars") {
        if (!addIngredient(findId("minefade_iron_ingot"), 6u)) return false;
        outputId = findId("iron_bars"); outputAmount = 16u; needsTable = true;
    } else if (recipe == "glass_pane") {
        if (!addIngredient(findId("glass"), 6u)) return false;
        outputId = findId("glass_pane"); outputAmount = 16u; needsTable = true;
    } else if (recipe == "cobblestone_wall") {
        if (!addIngredient(findId("cobblestone"), 6u)) return false;
        outputId = findId("cobblestone_wall"); outputAmount = 6u; needsTable = true;
    } else if (recipe == "nether_brick_fence") {
        if (!addIngredient(findId("nether_brick"), 6u)) return false;
        outputId = findId("nether_brick_fence"); outputAmount = 6u; needsTable = true;
    } else if (recipe == "stonebrick") {
        if (!addIngredient(findId("stone"), 4u)) return false;
        outputId = findId("stonebrick"); outputAmount = 4u; needsTable = true;
    } else if (recipe == "stonecutter") {
        if (!addIngredient(findId("stone"), 3u) ||
            !addIngredient(findId("minefade_iron_ingot"), 1u)) return false;
        outputId = findId("stonecutter"); needsTable = true;
    } else if (recipe == "hopper") {
        if (!addIngredient(findId("minefade_iron_ingot"), 5u) ||
            !addIngredient(findId("chest"), 1u)) return false;
        outputId = findId("hopper"); needsTable = true;
    } else if (recipe == "anvil") {
        if (!addIngredient(findId("iron_block"), 3u) ||
            !addIngredient(findId("minefade_iron_ingot"), 4u)) return false;
        outputId = findId("anvil"); needsTable = true;
    } else if (recipe == "dropper") {
        if (!addIngredient(findId("cobblestone"), 7u) ||
            !addIngredient(findId("redstone_wire"), 1u)) return false;
        outputId = findId("dropper"); needsTable = true;
    } else if (recipe == "piston") {
        if (!addIngredient(findId("planks"), 3u) ||
            !addIngredient(findId("cobblestone"), 4u) ||
            !addIngredient(findId("minefade_iron_ingot"), 1u) ||
            !addIngredient(findId("redstone_wire"), 1u)) return false;
        outputId = findId("piston"); needsTable = true;
    } else if (recipe == "redstone_torch") {
        if (!addIngredient(findId("redstone_wire"), 1u) ||
            !addIngredient(findId("minefade_stick"), 1u)) return false;
        outputId = findId("redstone_torch");
    } else if (recipe == "redstone_lamp") {
        if (!addIngredient(findId("glowstone"), 1u) ||
            !addIngredient(findId("redstone_wire"), 4u)) return false;
        outputId = findId("redstone_lamp"); needsTable = true;
    } else if (recipe == "fence_gate") {
        if (!addIngredient(findId("planks"), 2u) ||
            !addIngredient(findId("minefade_stick"), 4u)) return false;
        outputId = findId("fence_gate"); needsTable = true;
    } else if (recipe == "sandstone") {
        if (!addIngredient(findId("sand"), 4u)) return false;
        outputId = findId("sandstone");
    } else if (recipe == "stone_slab") {
        if (!addIngredient(findId("stone"), 3u)) return false;
        outputId = findId("stone_slab"); outputAmount = 6u; needsStonecutter = true;
    } else if (recipe == "stone_brick_stairs" || recipe == "brick_stairs" ||
               recipe == "nether_brick_stairs" || recipe == "sandstone_stairs" ||
               recipe == "spruce_stairs" || recipe == "birch_stairs" ||
               recipe == "jungle_stairs" || recipe == "acacia_stairs" ||
               recipe == "dark_oak_stairs" || recipe == "cherry_stairs") {
        std::string material = "planks";
        if (recipe == "stone_brick_stairs") material = "stonebrick";
        else if (recipe == "brick_stairs") material = "brick_block";
        else if (recipe == "nether_brick_stairs") material = "nether_brick";
        else if (recipe == "sandstone_stairs") material = "sandstone";
        if (!addIngredient(findId(material), 6u)) return false;
        outputId = findId(recipe); outputAmount = 4u;
        needsStonecutter = material != "planks";
        needsTable = material == "planks";
    } else if (recipe == "spruce_door" || recipe == "birch_door" ||
               recipe == "jungle_door" || recipe == "acacia_door" ||
               recipe == "dark_oak_door") {
        if (!addIngredient(findId("planks"), 6u)) return false;
        outputId = findId(recipe); outputAmount = 3u; needsTable = true;
    } else if (recipe == "spruce_fence_gate" || recipe == "birch_fence_gate" ||
               recipe == "jungle_fence_gate" || recipe == "acacia_fence_gate" ||
               recipe == "dark_oak_fence_gate") {
        if (!addIngredient(findId("planks"), 2u) ||
            !addIngredient(findId("minefade_stick"), 4u)) return false;
        outputId = findId(recipe); needsTable = true;
    } else if (recipe == "golden_rail") {
        if (!addIngredient(findId("minefade_gold_ingot"), 6u) ||
            !addIngredient(findId("minefade_stick"), 1u) ||
            !addIngredient(findId("redstone_wire"), 1u)) return false;
        outputId = findId("golden_rail"); outputAmount = 6u; needsTable = true;
    } else if (recipe == "detector_rail") {
        if (!addIngredient(findId("minefade_iron_ingot"), 6u) ||
            !addIngredient(findId("stone_pressure_plate"), 1u) ||
            !addIngredient(findId("redstone_wire"), 1u)) return false;
        outputId = findId("detector_rail"); outputAmount = 6u; needsTable = true;
    } else if (recipe == "activator_rail") {
        if (!addIngredient(findId("minefade_iron_ingot"), 6u) ||
            !addIngredient(findId("minefade_stick"), 2u) ||
            !addIngredient(findId("redstone_wire"), 1u)) return false;
        outputId = findId("activator_rail"); outputAmount = 6u; needsTable = true;
    } else if (const ModRecipeDefinition* modRecipe =
                   ModContentRegistry::Instance().FindRecipe(recipe);
               modRecipe != nullptr) {
        for (const ModRecipeIngredient& ingredient : modRecipe->ingredients) {
            const BlockId item = ResolveModBlockId(ingredient.itemId);
            if (item == BlockId::Air ||
                !addIngredient(static_cast<std::uint16_t>(item), ingredient.count)) return false;
        }
        const BlockId output = ResolveModBlockId(modRecipe->outputId);
        if (output == BlockId::Air) return false;
        outputId = static_cast<std::uint16_t>(output);
        outputAmount = modRecipe->outputCount;
        if (modRecipe->station == "crafting_table")
            needsTable = true;
        else if (modRecipe->station == "anvil") needsAnvil = true;
        else if (modRecipe->station == "furnace") needsFurnace = true;
        else if (modRecipe->station == "stonecutter") needsStonecutter = true;
    } else {
        const std::size_t split = recipe.find('_');
        if (split == std::string::npos) return false;
        const std::string tier = recipe.substr(0, split);
        const std::string kind = recipe.substr(split + 1u);
        const bool isTool = kind == "pickaxe" || kind == "axe" || kind == "shovel" ||
                            kind == "sword" || kind == "hoe";
        const bool isArmor = kind == "helmet" || kind == "chestplate" ||
                             kind == "leggings" || kind == "boots";
        if (!isTool && !isArmor) return false;
        std::string materialKey;
        std::uint16_t materialAmount = 1u;
        if (tier == "wooden") materialKey = "planks";
        else if (tier == "stone") materialKey = "cobblestone";
        else if (tier == "copper" || tier == "iron" || tier == "gold")
            materialKey = "minefade_" + tier + "_ingot";
        else if (tier == "diamond" || tier == "emerald")
            materialKey = "minefade_" + tier;
        else return false;
        if (isTool) {
            const std::uint16_t headCount = kind == "shovel" ? 1u :
                (kind == "sword" ? 2u : (kind == "hoe" ? 2u : 3u));
            const std::uint16_t stickCount = kind == "sword" ? 1u : 2u;
            if (!addIngredient(findId(materialKey), headCount) ||
                !addIngredient(findId("minefade_stick"), stickCount)) return false;
        } else {
            materialAmount = kind == "helmet" ? 5u : kind == "chestplate" ? 8u :
                             kind == "leggings" ? 7u : 4u;
            if (!addIngredient(findId(materialKey), materialAmount)) return false;
        }
        outputId = findId("minefade_" + tier + "_" + kind);
        needsTable = true;
    }

    if (outputId == 0u) {
        ui_.SetChatMessage("La receta no está disponible en este catálogo.");
        return false;
    }
    if (needsTable && !HasNearbyCraftingTable()) {
        ui_.SetChatMessage("Necesitas una mesa de trabajo cerca para fabricar este objeto.");
        return false;
    }
    if (needsFurnace && !HasNearbyFurnace()) {
        ui_.SetChatMessage("Necesitas un horno cerca para fundir este material.");
        return false;
    }
    if (needsStonecutter && !HasNearbyStonecutter()) {
        ui_.SetChatMessage("Necesitas un cortapiedras cerca para fabricar esta pieza.");
        return false;
    }
    if (needsAnvil && !HasNearbyAnvil()) {
        ui_.SetChatMessage("Necesitas un yunque cerca para fabricar esta pieza.");
        return false;
    }
    // A matching 3x3 input grid is already removed from the backpack.
    // Validate its exact multiset before allowing the atomic output transaction.
    bool useCraftingGrid = false;
    const bool hasCraftingInputs = std::any_of(craftingInputSlots_.begin(),
        craftingInputSlots_.end(), [](std::uint32_t value) { return value != 0u; });
    if (hasCraftingInputs) {
        if (craftingInputRecipe_ != recipe) {
            ui_.SetChatMessage("Vacía o utiliza primero los ingredientes del taller.");
            return false;
        }
        std::map<std::uint16_t, std::uint32_t> required, supplied;
        for (std::size_t i = 0; i < ingredientCount; ++i)
            required[ingredients[i].id] += ingredients[i].amount;
        for (const std::uint32_t encoded : craftingInputSlots_) {
            const std::uint16_t id = static_cast<std::uint16_t>(encoded / 1000u);
            const std::uint32_t count = encoded % 1000u;
            if (id != 0u && count != 0u) supplied[id] += count;
        }
        if (required != supplied) {
            ui_.SetChatMessage("Los ingredientes del taller no coinciden con esta receta.");
            return false;
        }
        useCraftingGrid = true;
    }
    // Craft against a private inventory copy. Either the ingredients and output
    // are committed together, or the live inventory stays unchanged.
    Inventory stagedInventory = inventory_;
    if (!useCraftingGrid) {
        for (std::size_t i = 0; i < ingredientCount; ++i) {
            if (!stagedInventory.ConsumeItem(ingredients[i].id, ingredients[i].amount)) {
                ui_.SetChatMessage("Faltan materiales para esta receta.");
                return false;
            }
        }
    }
    if (!stagedInventory.Add(outputId, outputAmount)) {
        ui_.SetChatMessage("No hay espacio suficiente para guardar el resultado.");
        return false;
    }
    inventory_ = stagedInventory;
    if (useCraftingGrid) {
        craftingInputSlots_.fill(0u);
        craftingInputRecipe_.clear();
    }
    if (gameMode_ != 1) AddProgressionXp(5u);
    const BlockDefinition* output = GetBlockDefinition(static_cast<BlockId>(outputId));
    ui_.SetChatMessage(output != nullptr ? std::string("Fabricado: ") + output->nameEs :
                       "Objeto fabricado.");
    RefreshInventoryUi();
    return true;
}

std::string Engine::QuickbarSnapshot() const {
    std::ostringstream output;
    output << inventory_.selectedSlot;
    for (std::size_t slot = 0; slot < Inventory::kHotbarSlotCount; ++slot) {
        const std::uint32_t encoded = inventory_.counts[slot];
        const std::uint16_t itemId = static_cast<std::uint16_t>(encoded / 1000u);
        const std::uint16_t amount = static_cast<std::uint16_t>(encoded % 1000u);
        const BlockDefinition* definition = itemId == 0u
            ? nullptr : GetBlockDefinition(static_cast<BlockId>(itemId));
        output << ';' << itemId << '|' << amount << '|'
               << (definition == nullptr ? 0u : definition->tileSide) << '|'
               << (definition == nullptr ? "" : definition->nameEs);
    }
    return output.str();
}

void Engine::AddProgressionXp(std::uint32_t amount) {
    if (amount == 0u) return;
    progressionXp_ = std::min(100000000u, progressionXp_ + std::min(amount, 100000000u));
}

std::string Engine::InventorySnapshot() const {
    std::ostringstream output;
    output << "v1|" << inventory_.selectedSlot;
    for (std::size_t slot = 0; slot < Inventory::kSlotCount; ++slot) {
        const std::uint32_t encoded = inventory_.counts[slot];
        const std::uint16_t itemId = static_cast<std::uint16_t>(encoded / 1000u);
        const std::uint16_t amount = static_cast<std::uint16_t>(encoded % 1000u);
        const BlockDefinition* definition = itemId == 0u
            ? nullptr : GetBlockDefinition(static_cast<BlockId>(itemId));
        const std::uint16_t durability = inventory_.SlotItemDurability(slot);
        const std::uint16_t maxDurability = inventory_.SlotItemMaxDurability(slot);
        output << ';' << slot << '|' << itemId << '|' << amount << '|'
               << durability << '|' << maxDurability << '|'
               << (definition == nullptr ? 0u : definition->tileSide) << '|'
               << (definition == nullptr ? "Vacío" : definition->nameEs);
    }
    return output.str();
}

std::string Engine::HudSnapshot() const {
    const std::uint32_t boundedXp = progressionXp_;
    std::uint32_t level = 1u;
    std::uint32_t spent = 0u;
    std::uint32_t required = 100u;
    while (boundedXp - spent >= required && level < 100000u) {
        spent += required;
        ++level;
        required = std::min(1000000u, required + 50u);
    }
    const std::uint32_t intoLevel = boundedXp - spent;
    const int healthPercent = std::clamp(
        static_cast<int>(std::lround(std::clamp(playerHealth_, 0.0f, 20.0f) * 5.0f)), 0, 100);
    const int hungerPercent = std::clamp(
        static_cast<int>(std::lround(std::clamp(playerHunger_, 0.0f, 20.0f) * 5.0f)), 0, 100);
    const int xpPercent = std::clamp(static_cast<int>(
        static_cast<std::uint64_t>(intoLevel) * 100u / std::max(required, 1u)), 0, 100);
    const int targetPercent = std::clamp(
        static_cast<int>(std::lround(targetBlockProgress_ * 100.0f)), 0, 100);
    const int armorPieces = static_cast<int>(std::count_if(
        inventory_.equippedArmor.begin(), inventory_.equippedArmor.end(),
        [](std::uint16_t item) { return item != 0u; }));
    std::ostringstream output;
    const int currentFps = std::clamp(static_cast<int>(std::lround(fps_)), 0, 1000);
    const std::string mapData = minimapSnapshot_.size() == 49u
        ? minimapSnapshot_ : std::string(49u, '.');
    output << "v2|" << healthPercent << '|' << hungerPercent << '|'
           << armorPieces << '|' << level << '|' << xpPercent << '|'
           << targetPercent << '|' << targetBlockName_ << '|'
           << currentFps << '|' << minimapCenterX_ << '|' << minimapCenterZ_ << '|'
           << mapData;
    return output.str();
}

void Engine::SelectInventorySlot(int slot) {
    if (!ready_ || slot < 0 || slot >= static_cast<int>(Inventory::kSlotCount)) return;
    HandleUiAction("inventory-slot-" + std::to_string(slot));
}

std::string Engine::ProgressionSnapshot() const {
    std::ostringstream output;
    output << "v1|" << progressionBlocksMined_ << '|' << progressionBlocksPlaced_ << '|'
           << progressionItemsCollected_ << '|' << progressionJumps_ << '|'
           << (progressionWorldEntered_ ? 1 : 0) << '|' << progressionXp_;
    return output.str();
}

std::string Engine::ExecuteCommand(const std::string& rawCommand) {
    if (!ready_) return "El mundo todavía no está preparado.";
    std::string command = rawCommand;
    const std::size_t first = command.find_first_not_of(" \\t\\r\n");
    if (first == std::string::npos) return "Escribe /ayuda para ver los comandos.";
    command = command.substr(first);
    if (!command.empty() && command.front() == '/') command.erase(command.begin());
    std::istringstream input(command);
    std::string verb;
    input >> verb;
    std::transform(verb.begin(), verb.end(), verb.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    if (verb == "ayuda" || verb == "help") {
        return "/claim help · /oveja [cantidad] · /vaca [cantidad] · /pollo [cantidad] · /cerdo [cantidad] · "
               "/zombi [cantidad] · /esqueleto [cantidad] · /conejo [cantidad] · "
               "/modo supervivencia|creativo|aventura · /tiempo dia|noche · "
               "/dar <id> [cantidad] · /tp <x> <y> <z> · /setspawn · /semilla · /inventario · /buscarreceta <texto> · /fabricar <receta>";
    }
    if (verb == "claim" || verb == "parcela") {
        std::string action;
        input >> action;
        if (action.empty() || action == "help") {
            return "/claim id · /claim create [radio] · /claim list · /claim info · "
                   "/claim trust <id> · /claim untrust <id> · /claim abandon · "
                   "/claim flag <pvp|explosions|fire|containers|mob_grief> <on|off>";
        }
        if (action == "id") return "Tu ID de protección: " + playerIdentity_;
        if (action == "list") return protection_.ListFor(playerIdentity_);
        if (action == "info") return protection_.DescribeAt(playerIdentity_,
            static_cast<int>(std::floor(player_.position.x)),
            static_cast<int>(std::floor(player_.position.z)));
        std::string feedback;
        if (action == "create") {
            int radius = 16;
            if (!(input >> radius)) radius = 16;
            protection_.CreateClaim(playerIdentity_,
                static_cast<int>(std::floor(player_.position.x)),
                static_cast<int>(std::floor(player_.position.z)), radius, &feedback);
            return feedback;
        }
        if (action == "abandon") {
            protection_.Abandon(playerIdentity_, &feedback);
            return feedback;
        }
        if (action == "trust" || action == "untrust") {
            std::string identity;
            input >> identity;
            if (identity.empty()) return "Indica el ID de jugador. Puedes consultarlo con /claim id.";
            if (action == "trust") protection_.Trust(playerIdentity_, identity,
                ProtectionManager::kAllPermissions, &feedback);
            else protection_.Untrust(playerIdentity_, identity, &feedback);
            return feedback;
        }
        if (action == "flag") {
            std::string flag, value;
            input >> flag >> value;
            if (value != "on" && value != "off") return "Uso: /claim flag <bandera> on|off.";
            protection_.SetFlag(playerIdentity_, flag, value == "on", &feedback);
            return feedback;
        }
        return "Comando de parcela desconocido. Escribe /claim help.";
    }
    if (verb == "inventario" || verb == "inventory") {
        std::ostringstream summary;
        summary << "INVENTARIO · 36 ESPACIOS\n";
        bool any = false;
        for (std::size_t slot = 0; slot < Inventory::kSlotCount; ++slot) {
            const std::uint32_t encoded = inventory_.counts[slot];
            const std::uint16_t id = static_cast<std::uint16_t>(encoded / 1000u);
            const std::uint16_t amount = static_cast<std::uint16_t>(encoded % 1000u);
            if (id == 0u || amount == 0u) continue;
            const BlockDefinition* item = GetBlockDefinition(static_cast<BlockId>(id));
            if (item == nullptr) continue;
            any = true;
            summary << (slot + 1u) << ". " << item->nameEs << " × " << amount;
            if (slot < Inventory::kHotbarSlotCount) summary << " · Barra rápida";
            summary << "\n";
        }
        if (!any) summary << "Vacío.\n";
        summary << "Espacio seleccionado: " << (inventory_.selectedSlot + 1u) << "/9.";
        return summary.str();
    }
    if (verb == "buscarreceta" || verb == "buscarfabricacion") {
        std::string query;
        std::getline(input >> std::ws, query);
        craftingSearch_ = query;
        RefreshCraftingUi();
        return query.empty() ? "Búsqueda de recetas limpiada." : "Recetas filtradas por: " + query;
    }
    if (verb == "limpiarbusqueda" || verb == "clearsearch") {
        craftingSearch_.clear();
        RefreshCraftingUi();
        return "Búsqueda de recetas limpiada.";
    }
    if (verb == "setspawn" || verb == "spawnpoint" || verb == "puntoaparicion") {
        spawnPoint_ = player_.position; spawnPointSet_ = true;
        if (!SaveWorld()) return "No se pudo guardar el punto de reaparición.";
        return "Punto de reaparición guardado.";
    }
    if (verb == "fabricar" || verb == "craft") {
        std::string recipe;
        input >> recipe;
        if (recipe.empty() || recipe == "help" || recipe == "list")
            return "Recetas: planks, sticks, table, torch, chest, furnace, glass, stone, "
                   "wooden_door, trapdoor, ladder, fence, fence_gate, iron_bars, glass_pane, "
                   "stonebrick, cobblestone_wall, nether_brick_fence, iron_block, gold_block, "
                   "copper_block, diamond_block, emerald_block, coal_block, redstone_block, "
                   "hopper, anvil, stonecutter, dropper, piston, redstone_torch, redstone_lamp, "
                   "wooden/stone/copper/iron/gold/diamond/emerald tools and armor.";
        std::transform(recipe.begin(), recipe.end(), recipe.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return CraftRecipe(recipe) ? "Fabricación completada: " + recipe + "." :
            "No se pudo fabricar " + recipe + ". Comprueba materiales y mesa de trabajo.";
    }
    if (!allowCheats_) return "Los trucos están desactivados en este mundo. Actívalos en sus opciones.";

    if (verb == "oveja" || verb == "vaca" || verb == "pollo" || verb == "cerdo" ||
        verb == "zombi" || verb == "esqueleto" || verb == "conejo") {
        int count = 1;
        if (!(input >> count)) count = 1;
        count = std::clamp(count, 1, 16);
        const int kind = verb == "oveja" ? 0 : (verb == "vaca" ? 1 :
            (verb == "pollo" ? 2 : (verb == "cerdo" ? 3 :
            (verb == "zombi" ? 4 : (verb == "esqueleto" ? 5 : 6)))));
        int created = 0;
        for (int i = 0; i < count; ++i)
            if (entities_.SpawnEntity(player_.position, kind, world_)) ++created;
        if (created > 0) {
            static constexpr std::array<std::uint32_t,7> creatureSounds{{
                1024u, 2048u, 4096u, 8192u, 16384u, 32768u, 65536u
            }};
            soundEvents_.fetch_or(creatureSounds[static_cast<std::size_t>(kind)],
                                  std::memory_order_release);
            soundEvents_.fetch_or(262144u, std::memory_order_release);
        }
        RebuildEntityMesh();
        UploadEntityMesh();
        if (created == 1) {
            const std::string article = (verb == "oveja" || verb == "vaca") ? "una " : "un ";
            return "Ha aparecido " + article + verb + ".";
        }
        return "Han aparecido " + std::to_string(created) + " entidades: " + verb + ".";
    }
    if (verb == "modo") {
        std::string mode;
        input >> mode;
        std::transform(mode.begin(), mode.end(), mode.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (mode == "creativo" || mode == "creative") gameMode_ = 1;
        else if (mode == "aventura" || mode == "adventure") gameMode_ = 2;
        else if (mode == "supervivencia" || mode == "survival") gameMode_ = 0;
        else return "Uso: /modo supervivencia, /modo creativo o /modo aventura.";
        RefreshInventoryUi();
        soundEvents_.fetch_or(262144u, std::memory_order_release);
        return "Modo de juego: " + mode + ". Se guardará con el mundo.";
    }
    if (verb == "tiempo" || verb == "time") {
        std::string value;
        input >> value;
        std::transform(value.begin(), value.end(), value.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (value == "dia" || value == "día" || value == "day") environment_.SetTimeOfDay(0.25f);
        else if (value == "noche" || value == "night") environment_.SetTimeOfDay(0.75f);
        else return "Uso: /tiempo dia o /tiempo noche.";
        soundEvents_.fetch_or(262144u, std::memory_order_release);
        return "El tiempo del mundo ha cambiado.";
    }
    if (verb == "dar" || verb == "give") {
        int itemId = 0, amount = 1;
        if (!(input >> itemId)) return "Uso: /dar <id_del_bloque> [cantidad].";
        if (!(input >> amount)) amount = 1;
        itemId = std::clamp(itemId, 1, 65535);
        amount = std::clamp(amount, 1, 999);
        if (GetBlockDefinition(static_cast<BlockId>(itemId)) == nullptr)
            return "El id no existe. Usa un bloque u objeto registrado.";
        if (!inventory_.Add(static_cast<std::uint16_t>(itemId), static_cast<std::uint16_t>(amount)))
            return "No hay espacio en el inventario o el bloque no admite esa cantidad.";
        RefreshInventoryUi();
        return "Objeto añadido al inventario.";
    }
    if (verb == "tp" || verb == "teletransportar") {
        float x = 0.0f, y = 0.0f, z = 0.0f;
        if (!(input >> x >> y >> z)) return "Uso: /tp <x> <y> <z>.";
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) ||
            y < 1.0f || y >= static_cast<float>(VoxelWorld::kWorldHeight - 2))
            return "La posición indicada no es válida.";
        player_.position = {x, y, z};
        player_.verticalVelocity = 0.0f;
        if (!player_.ResolveSafeSpawn(world_)) return "No se encontró una posición segura cerca de esas coordenadas.";
        RebuildWorldMesh();
        UploadWorldMesh();
        UploadTransparentWorldMesh();
        return "Teletransporte completado.";
    }
    if (verb == "semilla" || verb == "seed") {
        return "Semilla del mundo: " + std::to_string(world_.Seed()) + ".";
    }
    return "Comando desconocido. Escribe /ayuda.";
}

void Engine::OpenStarterChest() {
    Vec3 target{};
    BlockId type = BlockId::Air;
    if (!world_.GetRayTargetBlock(ViewPosition(), ViewDirection(), 6.0f, &target, &type) ||
        type != BlockId::Chest) {
        ui_.SetChatMessage("Mira directamente a un cofre para abrirlo.");
        return;
    }
    const int x = static_cast<int>(target.x);
    const int y = static_cast<int>(target.y);
    const int z = static_cast<int>(target.z);
    if (!protection_.CanUseContainer(playerIdentity_, x, z)) {
        ui_.SetChatMessage("Este cofre está protegido. Pide permiso a su dueño.");
        return;
    }

    activeContainerKey_ = {{x, y, z}};
    starterChestPosition_ = target;
    auto found = containers_.find(activeContainerKey_);
    if (found == containers_.end()) {
        ContainerData fresh{};
        // Migrate the old nine-slot bonus chest into the new per-position
        // container format exactly once. Existing MFVOX and .chest saves stay valid.
        const int starterX = 8;
        const int starterZ = 6;
        const int starterY = world_.GetSurfaceHeight(starterX, starterZ) + 1;
        if (starterChestEnabled_ && x == starterX && y == starterY && z == starterZ) {
            std::copy(starterChestContents_.begin(), starterChestContents_.end(),
                      fresh.counts.begin());
            starterChestContents_.fill(0u);
        }
        found = containers_.emplace(activeContainerKey_, std::move(fresh)).first;
        if (!SaveContainers())
            ENGINE_LOGW("New chest container could not be persisted immediately");
    }
    starterChestOpen_ = true;
    RefreshContainerUi();
    ui_.SetPanelVisible("starter-chest-panel", true);
    soundEvents_.fetch_or(131072u, std::memory_order_release);
}

void Engine::RefreshContainerUi() {
    if (!starterChestOpen_) return;
    const auto found = containers_.find(activeContainerKey_);
    std::string markup;
    markup.reserve(7000u);
    for (std::size_t slot = 0; slot < 27u; ++slot) {
        const std::uint32_t encoded = found == containers_.end()
            ? 0u : found->second.counts[slot];
        const std::uint16_t itemId = static_cast<std::uint16_t>(encoded / 1000u);
        const std::uint16_t amount = static_cast<std::uint16_t>(encoded % 1000u);
        markup += "<button class='container-slot inventory-row' id='container-slot-" +
            std::to_string(slot) + "'>";
        if (itemId != 0u && amount != 0u) {
            const BlockDefinition* definition = GetBlockDefinition(static_cast<BlockId>(itemId));
            if (definition != nullptr) {
                markup += "<img class='inventory-icon' src='minefade://block/" +
                    std::to_string(itemId) + "'/><span>" + definition->nameEs + " × " +
                    std::to_string(amount) + "</span>";
                const std::uint16_t durability = found->second.durability[slot];
                if (durability > 0u)
                    markup += "<span class='inventory-durability'>Durabilidad " +
                        std::to_string(durability) + "</span>";
            } else {
                markup += "<span>Objeto desconocido</span>";
            }
        } else {
            markup += "<span class='container-empty'>Vacío</span>";
        }
        markup += "</button>";
    }
    ui_.SetChestContents(markup);
}

void Engine::TakeContainerSlot(std::size_t slot) {
    if (!starterChestOpen_ || slot >= 27u) return;
    auto found = containers_.find(activeContainerKey_);
    if (found == containers_.end()) return;

    const ContainerData previousContainer = found->second;
    const Inventory previousInventory = inventory_;
    ContainerData& container = found->second;
    const std::uint32_t encoded = container.counts[slot];
    const std::uint16_t itemId = static_cast<std::uint16_t>(encoded / 1000u);
    const std::uint16_t amount = static_cast<std::uint16_t>(encoded % 1000u);
    const BlockDefinition* definition = GetBlockDefinition(static_cast<BlockId>(itemId));
    if (itemId == 0u || amount == 0u || definition == nullptr) {
        ui_.SetChatMessage("Ese espacio del cofre está vacío o contiene un objeto desconocido.");
        return;
    }

    const std::uint16_t storedDurability = container.durability[slot];
    if (storedDurability > 0u && amount != 1u) {
        ui_.SetChatMessage("El desgaste del objeto del cofre no es válido.");
        return;
    }
    const auto before = inventory_.counts;
    if (!inventory_.Add(itemId, amount)) {
        ui_.SetChatMessage("No hay espacio suficiente en el inventario.");
        return;
    }
    if (storedDurability > 0u) {
        bool restored = false;
        for (std::size_t playerSlot = 0; playerSlot < Inventory::kSlotCount; ++playerSlot) {
            if (before[playerSlot] == 0u &&
                inventory_.counts[playerSlot] == static_cast<std::uint32_t>(itemId) * 1000u + 1u) {
                inventory_.toolDurability[playerSlot] = storedDurability;
                restored = true;
                break;
            }
        }
        if (!restored) {
            inventory_ = previousInventory;
            ui_.SetChatMessage("No se pudo restaurar la durabilidad; el objeto sigue en el cofre.");
            return;
        }
    }

    container.counts[slot] = 0u;
    container.durability[slot] = 0u;
    if (!SaveWorld()) {
        inventory_ = previousInventory;
        containers_[activeContainerKey_] = previousContainer;
        SaveWorld(); // Restore the previous inventory snapshot on disk as well.
        RefreshInventoryUi();
        RefreshContainerUi();
        ui_.SetChatMessage("No se pudo guardar el traslado; el objeto se ha devuelto al cofre.");
        return;
    }
    RefreshInventoryUi();
    RefreshContainerUi();
    ui_.SetChatMessage("Objeto recogido del cofre.");
}

void Engine::TakeContainerContents() {
    if (!starterChestOpen_) return;
    auto found = containers_.find(activeContainerKey_);
    if (found == containers_.end()) return;

    const ContainerData previousContainer = found->second;
    const Inventory previousInventory = inventory_;
    ContainerData& container = found->second;
    std::uint32_t taken = 0u;
    for (std::size_t slot = 0; slot < container.counts.size(); ++slot) {
        const std::uint32_t encoded = container.counts[slot];
        const std::uint16_t itemId = static_cast<std::uint16_t>(encoded / 1000u);
        const std::uint16_t amount = static_cast<std::uint16_t>(encoded % 1000u);
        if (itemId == 0u || amount == 0u ||
            GetBlockDefinition(static_cast<BlockId>(itemId)) == nullptr) continue;

        const std::uint16_t storedDurability = container.durability[slot];
        if (storedDurability > 0u && amount != 1u) continue;
        const auto before = inventory_.counts;
        if (!inventory_.Add(itemId, amount)) continue;
        if (storedDurability > 0u) {
            bool restored = false;
            for (std::size_t playerSlot = 0; playerSlot < Inventory::kSlotCount; ++playerSlot) {
                if (before[playerSlot] == 0u &&
                    inventory_.counts[playerSlot] == static_cast<std::uint32_t>(itemId) * 1000u + 1u) {
                    inventory_.toolDurability[playerSlot] = storedDurability;
                    restored = true;
                    break;
                }
            }
            if (!restored) {
                // Keep this item in the chest and undo the attempted insertion.
                inventory_ = previousInventory;
                ui_.SetChatMessage("No se pudo restaurar una herramienta; se canceló Recoger todo.");
                return;
            }
        }
        container.counts[slot] = 0u;
        container.durability[slot] = 0u;
        taken += amount;
    }
    if (taken == 0u) {
        ui_.SetChatMessage("No hay espacio suficiente para recoger objetos del cofre.");
        return;
    }
    if (!SaveWorld()) {
        inventory_ = previousInventory;
        containers_[activeContainerKey_] = previousContainer;
        RefreshInventoryUi();
        RefreshContainerUi();
        ui_.SetChatMessage("No se pudo guardar el traslado; se han devuelto los objetos al cofre.");
        return;
    }
    RefreshInventoryUi();
    RefreshContainerUi();
    ui_.SetChatMessage("Has recogido " + std::to_string(taken) + " objetos del cofre.");
}

void Engine::DepositSelectedIntoContainer() {
    if (!starterChestOpen_) return;
    auto found = containers_.find(activeContainerKey_);
    if (found == containers_.end()) return;
    const std::size_t playerSlot = inventory_.selectedSlot;
    if (playerSlot >= Inventory::kSlotCount || inventory_.counts[playerSlot] == 0u) {
        ui_.SetChatMessage("Selecciona primero un objeto de la barra rápida.");
        return;
    }

    const ContainerData previousContainer = found->second;
    const Inventory previousInventory = inventory_;
    ContainerData& container = found->second;
    const std::uint32_t encoded = inventory_.counts[playerSlot];
    const std::uint16_t itemId = static_cast<std::uint16_t>(encoded / 1000u);
    const std::uint16_t amount = static_cast<std::uint16_t>(encoded % 1000u);
    const BlockDefinition* definition = GetBlockDefinition(static_cast<BlockId>(itemId));
    if (definition == nullptr || amount == 0u) {
        ui_.SetChatMessage("Ese objeto no se puede guardar.");
        return;
    }

    const std::uint16_t maxDurability = inventory_.SlotItemMaxDurability(playerSlot);
    const std::uint16_t durability = inventory_.SlotItemDurability(playerSlot);
    std::size_t destination = container.counts.size();
    std::uint16_t transferAmount = 0u;
    if (maxDurability > 0u) {
        if (amount != 1u) {
            ui_.SetChatMessage("No se puede guardar una pila inválida de herramientas.");
            return;
        }
        for (std::size_t i = 0; i < container.counts.size(); ++i) {
            if (container.counts[i] == 0u) { destination = i; break; }
        }
        transferAmount = 1u;
    } else {
        const std::uint16_t limit = definition->stackLimit > 0u ? definition->stackLimit : 64u;
        for (std::size_t i = 0; i < container.counts.size(); ++i) {
            const std::uint16_t targetId = static_cast<std::uint16_t>(container.counts[i] / 1000u);
            const std::uint16_t targetAmount = static_cast<std::uint16_t>(container.counts[i] % 1000u);
            if (targetId == itemId && targetAmount < limit) {
                destination = i;
                transferAmount = std::min<std::uint16_t>(
                    amount, static_cast<std::uint16_t>(limit - targetAmount));
                break;
            }
        }
        if (destination == container.counts.size()) {
            for (std::size_t i = 0; i < container.counts.size(); ++i) {
                if (container.counts[i] == 0u) {
                    destination = i;
                    transferAmount = std::min<std::uint16_t>(amount, limit);
                    break;
                }
            }
        }
    }
    if (destination == container.counts.size() || transferAmount == 0u) {
        ui_.SetChatMessage("El cofre está lleno.");
        return;
    }

    const std::uint16_t currentAmount =
        static_cast<std::uint16_t>(container.counts[destination] % 1000u);
    container.counts[destination] = static_cast<std::uint32_t>(itemId) * 1000u +
        static_cast<std::uint32_t>(currentAmount + transferAmount);
    container.durability[destination] = maxDurability > 0u ? durability : 0u;
    if (!inventory_.RemoveFromSlot(playerSlot, transferAmount, nullptr)) {
        inventory_ = previousInventory;
        container = previousContainer;
        ui_.SetChatMessage("No se pudo mover el objeto al cofre.");
        return;
    }

    if (!SaveWorld()) {
        inventory_ = previousInventory;
        containers_[activeContainerKey_] = previousContainer;
        RefreshInventoryUi();
        RefreshContainerUi();
        ui_.SetChatMessage("No se pudo guardar el traslado; el objeto sigue en tu inventario.");
        return;
    }
    RefreshInventoryUi();
    RefreshContainerUi();
    ui_.SetChatMessage("Has guardado " + std::to_string(transferAmount) + " objetos en el cofre.");
}

bool Engine::LoadContainers() {
    containers_.clear();
    if (storagePath_.empty() || (multiplayerMode_ && multiplayerSlot_ != 0)) return true;
    std::ifstream file(storagePath_ + ".containers", std::ios::binary);
    if (!file) return true;

    char magic[8]{};
    std::uint32_t version = 0u;
    std::uint32_t count = 0u;
    file.read(magic, sizeof(magic));
    file.read(reinterpret_cast<char*>(&version), sizeof(version));
    file.read(reinterpret_cast<char*>(&count), sizeof(count));
    if (!file || std::memcmp(magic, "MFCNTR01", 8) != 0 ||
        version != 1u || count > 4096u) {
        ENGINE_LOGW("Ignored invalid container sidecar header");
        return false;
    }

    std::map<std::array<std::int32_t, 3>, ContainerData> loaded;
    for (std::uint32_t n = 0; n < count; ++n) {
        std::array<std::int32_t, 3> key{};
        ContainerData data{};
        file.read(reinterpret_cast<char*>(key.data()),
                  static_cast<std::streamsize>(sizeof(key)));
        file.read(reinterpret_cast<char*>(data.counts.data()),
                  static_cast<std::streamsize>(sizeof(data.counts)));
        file.read(reinterpret_cast<char*>(data.durability.data()),
                  static_cast<std::streamsize>(sizeof(data.durability)));
        if (!file || key[1] < 0 || key[1] >= VoxelWorld::kWorldHeight ||
            std::abs(static_cast<std::int64_t>(key[0])) > 10000000LL ||
            std::abs(static_cast<std::int64_t>(key[2])) > 10000000LL) {
            ENGINE_LOGW("Ignored truncated or out-of-range container record");
            return false;
        }
        for (std::size_t slot = 0; slot < data.counts.size(); ++slot) {
            const std::uint32_t encoded = data.counts[slot];
            if (encoded == 0u) { data.durability[slot] = 0u; continue; }
            const std::uint16_t itemId = static_cast<std::uint16_t>(encoded / 1000u);
            const std::uint16_t amount = static_cast<std::uint16_t>(encoded % 1000u);
            const BlockDefinition* definition = GetBlockDefinition(static_cast<BlockId>(itemId));
            if (definition == nullptr || amount == 0u ||
                (definition->stackLimit > 0u && amount > definition->stackLimit)) {
                data.counts[slot] = 0u;
                data.durability[slot] = 0u;
                continue;
            }
            Inventory probe;
            probe.counts[0] = encoded;
            const std::uint16_t maxDurability = probe.SlotItemMaxDurability(0u);
            if (maxDurability == 0u) data.durability[slot] = 0u;
            else if (amount != 1u || data.durability[slot] > maxDurability) {
                data.counts[slot] = 0u;
                data.durability[slot] = 0u;
            }
        }
        if (!loaded.emplace(key, std::move(data)).second) {
            ENGINE_LOGW("Ignored duplicate container coordinate in sidecar");
            return false;
        }
    }
    if (file.peek() != std::char_traits<char>::eof()) {
        ENGINE_LOGW("Ignored container sidecar with trailing data");
        return false;
    }
    containers_ = std::move(loaded);
    return true;
}

bool Engine::SaveContainers() const {
    if (storagePath_.empty() || (multiplayerMode_ && multiplayerSlot_ != 0)) return true;
    if (containers_.size() > 4096u) return false;
    try {
        const std::string path = storagePath_ + ".containers";
        const std::string temp = path + ".tmp";
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        if (!file) return false;
        constexpr char magic[8] = {'M','F','C','N','T','R','0','1'};
        const std::uint32_t version = 1u;
        const std::uint32_t count = static_cast<std::uint32_t>(containers_.size());
        file.write(magic, sizeof(magic));
        file.write(reinterpret_cast<const char*>(&version), sizeof(version));
        file.write(reinterpret_cast<const char*>(&count), sizeof(count));
        for (const auto& pair : containers_) {
            file.write(reinterpret_cast<const char*>(pair.first.data()),
                       static_cast<std::streamsize>(sizeof(pair.first)));
            file.write(reinterpret_cast<const char*>(pair.second.counts.data()),
                       static_cast<std::streamsize>(sizeof(pair.second.counts)));
            file.write(reinterpret_cast<const char*>(pair.second.durability.data()),
                       static_cast<std::streamsize>(sizeof(pair.second.durability)));
        }
        file.flush();
        if (!file) { file.close(); std::filesystem::remove(temp); return false; }
        file.close();
        std::error_code error;
        // On Android/POSIX, rename over an existing file is atomic. Never delete
        // the previous container file as a fallback: a failed replacement must
        // preserve the last complete copy.
        std::filesystem::rename(temp, path, error);
        if (error) {
            ENGINE_LOGE("Container sidecar replacement failed: %s", error.message().c_str());
            std::filesystem::remove(temp);
            return false;
        }
        return true;
    } catch (...) {
        return false;
    }
}

void Engine::SetTargetBlock(const std::string& name, float progress) {
    targetBlockName_ = name;
    targetBlockProgress_ = name.empty() ? 0.0f : std::clamp(progress, 0.0f, 1.0f);
    ui_.SetTargetBlock(targetBlockName_, targetBlockProgress_);
}

void Engine::UpdateMining(float deltaSeconds) {
    auto active = std::find_if(touches_.begin(), touches_.end(), [](const auto& entry) {
        const TouchState& state = entry.second;
        return state.mining && !state.moved && !state.uiHandled && !state.joystick;
    });

    if (active == touches_.end()) {
        miningPointerId_ = -1;
        miningElapsed_ = 0.0f;
        miningRequired_ = 0.0f;
        Vec3 target{};
        BlockId targetType = BlockId::Air;
        if (world_.GetRayTargetBlock(ViewPosition(), ViewDirection(), 6.0f,
                                     &target, &targetType)) {
            const BlockDefinition* definition = GetBlockDefinition(targetType);
            const bool usableChest = targetType == BlockId::Chest &&
                protection_.CanUseContainer(playerIdentity_, static_cast<int>(target.x),
                                             static_cast<int>(target.z));
            ui_.SetChestButtonVisible(usableChest);
            SetTargetBlock(definition != nullptr ? definition->nameEs : "", 0.0f);
        } else {
            ui_.SetChestButtonVisible(false);
            SetTargetBlock({}, 0.0f);
        }
        return;
    }

    const int pointerId = active->first;
    Vec3 target{};
    BlockId targetType = BlockId::Air;
    if (!world_.GetRayTargetBlock(player_.CameraPosition(), player_.Forward(), 6.0f,
                                  &target, &targetType)) {
        ui_.SetChestButtonVisible(false);
        miningPointerId_ = pointerId;
        miningElapsed_ = 0.0f;
        miningRequired_ = 0.0f;
        miningBlockType_ = BlockId::Air;
        SetTargetBlock({}, 0.0f);
        return;
    }

    const BlockDefinition* definition = GetBlockDefinition(targetType);
    if (definition == nullptr) {
        ui_.SetChestButtonVisible(false);
        SetTargetBlock({}, 0.0f);
        return;
    }
    ui_.SetChestButtonVisible(targetType == BlockId::Chest &&
        protection_.CanUseContainer(playerIdentity_, static_cast<int>(target.x),
                                     static_cast<int>(target.z)));

    const bool changedTarget = miningPointerId_ != pointerId ||
        miningBlockType_ != targetType ||
        static_cast<int>(miningBlock_.x) != static_cast<int>(target.x) ||
        static_cast<int>(miningBlock_.y) != static_cast<int>(target.y) ||
        static_cast<int>(miningBlock_.z) != static_cast<int>(target.z);
    if (changedTarget) {
        miningPointerId_ = pointerId;
        miningBlock_ = target;
        miningBlockType_ = targetType;
        miningElapsed_ = 0.0f;
        miningRequired_ = 0.0f;
    }

    if (definition->hardness < 0.0f) {
        SetTargetBlock(definition->nameEs, 0.0f);
        return;
    }

    if (gameMode_ == 2) {
        SetTargetBlock(definition->nameEs, 0.0f);
        return;
    }
    // Repeat the short first-person mining swing while the block is being
    // damaged, instead of playing it only after the block has disappeared.
    if (ElapsedSeconds() - firstPersonActionStarted_ >= 0.22) {
        firstPersonActionStarted_ = ElapsedSeconds();
        firstPersonActionKind_ = 1;
    }
    // Wooden tools accelerate the material they are designed to harvest.
    float toolMultiplier = 1.0f;
    const BlockDefinition* heldDefinition =
        GetBlockDefinition(static_cast<BlockId>(inventory_.SelectedItemId()));
    if (heldDefinition != nullptr) {
        const std::string_view heldKey(heldDefinition->key);
        const bool matchingPickaxe = definition->preferredTool == BlockTool::Pickaxe &&
            heldKey.find("_pickaxe") != std::string_view::npos;
        const bool matchingAxe = definition->preferredTool == BlockTool::Axe &&
            heldKey.find("_axe") != std::string_view::npos;
        const bool matchingShovel = definition->preferredTool == BlockTool::Shovel &&
            heldKey.find("_shovel") != std::string_view::npos;
        if (matchingPickaxe || matchingAxe || matchingShovel) {
            if (heldKey.find("_diamond_") != std::string_view::npos) toolMultiplier = 0.30f;
            else if (heldKey.find("_emerald_") != std::string_view::npos) toolMultiplier = 0.34f;
            else if (heldKey.find("_gold_") != std::string_view::npos) toolMultiplier = 0.38f;
            else if (heldKey.find("_iron_") != std::string_view::npos) toolMultiplier = 0.45f;
            else if (heldKey.find("_copper_") != std::string_view::npos) toolMultiplier = 0.52f;
            else if (heldKey.find("_stone_") != std::string_view::npos) toolMultiplier = 0.62f;
            else toolMultiplier = 0.78f;
        } else if (definition->preferredTool != BlockTool::None &&
                   (heldKey.find("_sword") != std::string_view::npos ||
                    heldKey.find("_hoe") != std::string_view::npos ||
                    heldKey == "minefade_stick")) toolMultiplier = 1.15f;
    }
    // Creative mode breaks ordinary blocks almost instantly; survival keeps the hardness curve.
    miningRequired_ = gameMode_ == 1 ? 0.07f
        : std::clamp(definition->hardness * 1.5f * toolMultiplier /
                         std::clamp(modMiningSpeed_, 0.5f, 3.0f), 0.12f, 10.0f);
    miningElapsed_ += std::clamp(deltaSeconds, 0.0f, 0.05f);
    const float progress = std::clamp(miningElapsed_ / miningRequired_, 0.0f, 1.0f);
    SetTargetBlock(definition->nameEs, progress);
    if (progress < 1.0f) return;

    if (!protection_.CanBuild(playerIdentity_, static_cast<int>(target.x), static_cast<int>(target.z))) {
        ui_.SetChatMessage("Zona protegida. El dueño debe autorizarte para romper bloques.");
        active->second.mining = false;
        miningPointerId_ = -1;
        miningElapsed_ = 0.0f;
        miningRequired_ = 0.0f;
        SetTargetBlock(definition->nameEs, 0.0f);
        return;
    }
    if (targetType == BlockId::Chest) {
        const std::array<std::int32_t, 3> key{{
            static_cast<std::int32_t>(target.x),
            static_cast<std::int32_t>(target.y),
            static_cast<std::int32_t>(target.z)
        }};
        const auto chest = containers_.find(key);
        if (chest != containers_.end() &&
            std::any_of(chest->second.counts.begin(), chest->second.counts.end(),
                        [](std::uint32_t value) { return value != 0u; })) {
            ui_.SetChatMessage("Vacía el cofre antes de romperlo.");
            active->second.mining = false;
            miningPointerId_ = -1;
            miningElapsed_ = miningRequired_ = 0.0f;
            SetTargetBlock(definition->nameEs, 0.0f);
            return;
        }
    }

    Vec3 broken{};
    BlockId brokenType = BlockId::Air;
    if (world_.BreakRay(ViewPosition(), ViewDirection(), 6.0f, &broken, &brokenType)) {
        if (brokenType == BlockId::Chest) {
            const std::array<std::int32_t, 3> key{{
                static_cast<std::int32_t>(broken.x),
                static_cast<std::int32_t>(broken.y),
                static_cast<std::int32_t>(broken.z)
            }};
            containers_.erase(key);
            if (!SaveContainers())
                ENGINE_LOGW("Could not persist removal of an empty chest container");
        }
        firstPersonActionStarted_ = ElapsedSeconds();
        firstPersonActionKind_ = 1; // MINE: a block was actually broken.
        player_.actionKind = 2u;
        player_.actionAmount = 0.8f;
        pendingBlockEdits_.insert(pendingBlockEdits_.end(), {
            static_cast<int>(broken.x), static_cast<int>(broken.y), static_cast<int>(broken.z),
            static_cast<int>(BlockId::Air)
        });
        if (progressionBlocksMined_ < 10000000u) ++progressionBlocksMined_;
        if (gameMode_ != 1) AddProgressionXp(2u);
        const BlockDefinition* brokenDefinition = GetBlockDefinition(brokenType);
        const auto* customDrops = ModContentRegistry::Instance().DropsForBlock(brokenType);
        if (customDrops != nullptr && !customDrops->empty()) {
            const auto mixDropSeed = [](std::uint32_t value) {
                value ^= value >> 16u;
                value *= 0x7feb352du;
                value ^= value >> 15u;
                value *= 0x846ca68bu;
                value ^= value >> 16u;
                return value;
            };
            const std::uint32_t positionSeed =
                static_cast<std::uint32_t>(static_cast<std::int32_t>(broken.x)) * 0x45d9f3bu ^
                static_cast<std::uint32_t>(static_cast<std::int32_t>(broken.y)) * 0x119de1f3u ^
                static_cast<std::uint32_t>(static_cast<std::int32_t>(broken.z)) * 0x27d4eb2du ^
                progressionBlocksMined_;
            for (std::size_t index = 0; index < customDrops->size(); ++index) {
                const ModBlockDropRule& rule = (*customDrops)[index];
                const std::uint32_t roll = mixDropSeed(
                    positionSeed ^ static_cast<std::uint32_t>(index + 1u) * 0x9e3779b9u);
                const float probability = (static_cast<float>(roll) + 0.5f) / 4294967296.0f;
                if (probability >= rule.chance) continue;
                const std::uint32_t range =
                    static_cast<std::uint32_t>(rule.maximumCount - rule.minimumCount) + 1u;
                const auto quantity = static_cast<std::uint16_t>(
                    rule.minimumCount + (range == 0u ? 0u : roll % range));
                droppedItems_.Spawn({broken.x + 0.5f, broken.y + 0.55f, broken.z + 0.5f},
                                    rule.itemId, quantity);
            }
        } else if (brokenDefinition != nullptr && brokenDefinition->dropId > 0u) {
            const auto dropQuantity = static_cast<std::uint16_t>(std::clamp(modDropQuantity_, 1, 4));
            droppedItems_.Spawn({broken.x + 0.5f, broken.y + 0.55f, broken.z + 0.5f},
                                brokenDefinition->dropId, dropQuantity);
        }
        // Versioned MFMod event API: execute bounded data-only block.break
        // actions only after the authoritative world edit has succeeded.
        if (const auto* events = ModContentRegistry::Instance().BlockBreakEvents(brokenType)) {
            for (std::size_t index = 0; index < events->size(); ++index) {
                const ModBlockBreakEvent& event = (*events)[index];
                std::uint32_t roll = static_cast<std::uint32_t>(static_cast<std::int32_t>(broken.x)) * 0x45d9f3bu ^
                    static_cast<std::uint32_t>(static_cast<std::int32_t>(broken.y)) * 0x119de1f3u ^
                    static_cast<std::uint32_t>(static_cast<std::int32_t>(broken.z)) * 0x27d4eb2du ^
                    progressionBlocksMined_ ^ static_cast<std::uint32_t>(index + 1u) * 0x9e3779b9u;
                roll ^= roll >> 16u; roll *= 0x7feb352du;
                roll ^= roll >> 15u; roll *= 0x846ca68bu;
                roll ^= roll >> 16u;
                const float chance = (static_cast<float>(roll) + 0.5f) / 4294967296.0f;
                if (chance < event.chance && event.itemId != 0u && event.count > 0u) {
                    droppedItems_.Spawn({broken.x + 0.5f, broken.y + 0.55f, broken.z + 0.5f},
                                        event.itemId, event.count);
                }
            }
        }
        if (inventory_.DamageSelectedItem(1u)) RefreshInventoryUi();
        soundEvents_.fetch_or(1u, std::memory_order_release);
        if (HasBlockFlag(brokenType, BlockFluid))
            soundEvents_.fetch_or(524288u, std::memory_order_release);
        if (brokenDefinition != nullptr) {
            if (brokenDefinition->preferredTool == BlockTool::Axe)
                soundEvents_.fetch_or(128u, std::memory_order_release);
            else if (brokenDefinition->preferredTool == BlockTool::Shovel)
                soundEvents_.fetch_or(256u, std::memory_order_release);
            else if (brokenDefinition->preferredTool == BlockTool::Shears)
                soundEvents_.fetch_or(512u, std::memory_order_release);
            else if (brokenDefinition->preferredTool == BlockTool::Pickaxe)
                soundEvents_.fetch_or(64u, std::memory_order_release);
        }
        RebuildWorldMesh();
        UploadWorldMesh();
        UploadTransparentWorldMesh();
    }

    active->second.mining = false;
    active->second.moved = true;
    miningPointerId_ = -1;
    miningElapsed_ = 0.0f;
    miningRequired_ = 0.0f;
    SetTargetBlock({}, 0.0f);
}

void Engine::RefreshInventoryUi() {
    std::string markup;
    markup.reserve(gameMode_ == 1 ? 42000u : 9000u);
    const auto escapeMarkup = [](std::string_view value) {
        std::string escaped;
        escaped.reserve(value.size());
        for (const char ch : value) {
            switch (ch) {
                case '&': escaped += "&amp;"; break;
                case '<': escaped += "&lt;"; break;
                case '>': escaped += "&gt;"; break;
                case '"': escaped += "&quot;"; break;
                case 39: escaped += "&#39;"; break;
                default: escaped.push_back(ch); break;
            }
        }
        return escaped;
    };

    // Fixed 36-slot model: the 9 hotbar slots and 27 backpack slots share
    // the same 9-column visual grid, so no responsive rule can hide a row.
    for (std::size_t slot = 0; slot < 36u; ++slot) {
        const std::uint32_t encoded = slot < inventory_.counts.size()
            ? inventory_.counts[slot] : 0u;
        const std::uint16_t itemId = static_cast<std::uint16_t>(encoded / 1000u);
        const std::uint32_t quantity = encoded % 1000u;
        const BlockDefinition* definition =
            GetBlockDefinition(static_cast<BlockId>(itemId));
        const std::string itemName = definition != nullptr ? definition->nameEs : "Vacío";

        markup += "<button class='inventory-row";
        if (static_cast<int>(slot) == inventoryCursorSlot_) markup += " inventory-cursor";
        if (quantity == 0u || itemId == 0u) markup += " inventory-empty";
        markup += "' id='inventory-slot-" + std::to_string(slot) +
            "' title='" + escapeMarkup(itemName) + "'>";

        if (quantity > 0u && itemId > 0u) {
            markup += "<img class='inventory-icon' src='minefade://block/" +
                std::to_string(itemId) + "'/>";
            markup += "<span class='inventory-count'>" + std::to_string(quantity) + "</span>";
        } else {
            markup += "<span class='empty-icon'>·</span>";
        }

        const std::uint16_t maxDurability = inventory_.SlotItemMaxDurability(slot);
        const std::uint16_t durability = inventory_.SlotItemDurability(slot);
        if (maxDurability > 0u) {
            const int percent = std::clamp(
                static_cast<int>((static_cast<unsigned int>(durability) * 100u) /
                                 static_cast<unsigned int>(maxDurability)), 0, 100);
            markup += "<span class='inventory-durability'><span style='width:" +
                std::to_string(percent) + "%'></span></span>";
        }
        markup += "</button>";

        if (slot < Inventory::kHotbarSlotCount) {
            std::string quickbarMarkup = "·";
            if (quantity > 0u && itemId > 0u) {
                quickbarMarkup = "<img src='minefade://block/" +
                    std::to_string(itemId) + "'/>";
                quickbarMarkup += "<span class='slot-count'>" +
                    std::to_string(quantity) + "</span>";
                if (maxDurability > 0u) {
                    const int percent = std::clamp(
                        static_cast<int>((static_cast<unsigned int>(durability) * 100u) /
                                         static_cast<unsigned int>(maxDurability)), 0, 100);
                    quickbarMarkup += "<span class='slot-durability'><span style='width:" +
                        std::to_string(percent) + "%'></span></span>";
                }
            }
            ui_.SetQuickbarSlot(static_cast<int>(slot), quickbarMarkup,
                                slot == inventory_.selectedSlot);
        }
    }

    // Creative catalog cards are appended after the real 36 inventory slots.
    if (gameMode_ == 1) {
        markup += "<div class='creative-heading'>CATÁLOGO CREATIVO</div>";
        for (std::size_t index = 1; index < GetBlockDefinitionCount(); ++index) {
            const BlockDefinition* definition = GetBlockDefinitionByIndex(index);
            if (definition == nullptr || !HasBlockFlag(definition->id, BlockPlaceable)) continue;
            const auto id = static_cast<std::uint16_t>(definition->id);
            markup += "<button class='inventory-row creative-row' id='creative-select-" +
                std::to_string(id) + "' title='" + escapeMarkup(definition->nameEs) +
                "'><img class='inventory-icon' src='minefade://block/" +
                std::to_string(id) + "'/><span class='inventory-item-name'>" +
                escapeMarkup(definition->nameEs) + "</span></button>";
        }
    }

    ui_.SetInventoryContents(markup);
    // The JEI-style recipe catalog is refreshed independently and remains
    // visible beside the real 36-slot backpack grid.

    std::string equipmentMarkup;
    const std::array<const char*,4> equipmentNames{{"Casco","Pechera","Grebas","Botas"}};
    for (std::size_t slot = 0; slot < inventory_.equippedArmor.size(); ++slot) {
        const std::uint16_t id = inventory_.equippedArmor[slot];
        equipmentMarkup += "<button class='equipment-slot' id='gear-slot-" +
            std::to_string(slot) + "' title='" + equipmentNames[slot] + "'>";
        if (id > 0u) {
            equipmentMarkup += "<img class='inventory-icon' src='minefade://block/" +
                std::to_string(id) + "'/>";
        } else {
            equipmentMarkup += equipmentNames[slot];
        }
        equipmentMarkup += "</button>";
    }
    ui_.SetEquipmentContents(equipmentMarkup);

    const bool quickbarSelectionChanged =
        inventory_.selectedSlot != lastQuickbarSelection_;
    if (quickbarSelectionChanged) {
        lastQuickbarSelection_ = inventory_.selectedSlot;
        selectedItemToastUntil_ = ElapsedSeconds() + 1.25;
    }
    const std::size_t detailSlot = inventoryCursorSlot_ >= 0
        ? static_cast<std::size_t>(inventoryCursorSlot_)
        : static_cast<std::size_t>(inventory_.selectedSlot);
    const std::uint32_t detailEncoded = detailSlot < inventory_.counts.size()
        ? inventory_.counts[detailSlot] : 0u;
    const std::uint16_t detailId = static_cast<std::uint16_t>(detailEncoded / 1000u);
    const std::uint32_t detailCount = detailEncoded % 1000u;
    const BlockDefinition* detailDefinition =
        GetBlockDefinition(static_cast<BlockId>(detailId));
    if (detailDefinition != nullptr && detailId > 0u && detailCount > 0u &&
        (inventoryCursorSlot_ >= 0 || ElapsedSeconds() < selectedItemToastUntil_)) {
        std::string selectedMarkup = "<img src='minefade://block/" +
            std::to_string(detailId) + "'/><span>" +
            escapeMarkup(detailDefinition->nameEs) + " × " +
            std::to_string(detailCount) + "</span>";
        const std::uint16_t maximum = inventory_.SlotItemMaxDurability(detailSlot);
        if (maximum > 0u) {
            const std::uint16_t remaining = inventory_.SlotItemDurability(detailSlot);
            selectedMarkup += "<span class='selected-durability'>Durabilidad " +
                std::to_string(remaining) + "/" + std::to_string(maximum) + "</span>";
        }
        ui_.SetSelectedItem(selectedMarkup);
    } else {
        ui_.SetSelectedItem({});
    }
}

void Engine::RefreshCraftingUi() {
    using Ingredient = std::pair<std::uint16_t, std::uint16_t>;
    std::string markup;
    markup.reserve(18000u);
    int index = 0;
    int recipeCategory = 1;

    const auto escapeMarkup = [](std::string_view value) {
        std::string escaped;
        escaped.reserve(value.size());
        for (const char ch : value) {
            switch (ch) {
                case '&': escaped += "&amp;"; break;
                case '<': escaped += "&lt;"; break;
                case '>': escaped += "&gt;"; break;
                case '"': escaped += "&quot;"; break;
                case 39: escaped += "&#39;"; break;
                default: escaped.push_back(ch); break;
            }
        }
        return escaped;
    };
    const auto lower = [](std::string value) {
        std::transform(value.begin(), value.end(), value.begin(),
            [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        return value;
    };
    const auto findId = [](const std::string& key) -> std::uint16_t {
        const BlockDefinition* definition = FindBlockDefinition(key);
        return definition == nullptr ? 0u : static_cast<std::uint16_t>(definition->id);
    };
    const auto recipeOutputId = [&findId](const std::string& recipe) -> std::uint16_t {
        if (recipe == "planks") return findId("planks");
        if (recipe == "sticks") return findId("minefade_stick");
        if (recipe == "table") return findId("crafting_table");
        if (recipe == "diamond_gem") return findId("minefade_diamond");
        if (recipe == "emerald_gem") return findId("minefade_emerald");
        if (const ModRecipeDefinition* mod =
                ModContentRegistry::Instance().FindRecipe(recipe)) {
            const BlockId id = ResolveModBlockId(mod->outputId);
            return id == BlockId::Air ? 0u : static_cast<std::uint16_t>(id);
        }
        std::uint16_t id = findId(recipe);
        if (id == 0u) id = findId("minefade_" + recipe);
        return id;
    };
    const auto recipeIngredients = [&](const std::string& recipe) {
        std::vector<Ingredient> ingredients;
        ingredients.reserve(4u);
        const auto add = [&ingredients, &findId](const std::string& key, std::uint16_t count) {
            const std::uint16_t id = findId(key);
            if (id > 0u && count > 0u) ingredients.emplace_back(id, count);
        };
        if (recipe == "planks") {
            const std::uint16_t log = findId("log");
            const std::uint16_t log2 = findId("log2");
            if (log > 0u && inventory_.CountItem(log) > 0u) ingredients.emplace_back(log, 1u);
            else if (log2 > 0u && inventory_.CountItem(log2) > 0u) ingredients.emplace_back(log2, 1u);
            else if (log > 0u) ingredients.emplace_back(log, 1u);
            else if (log2 > 0u) ingredients.emplace_back(log2, 1u);
        } else if (recipe.rfind("redwood_",0u)==0u || recipe.rfind("autumn_",0u)==0u || recipe.rfind("alpine_",0u)==0u) {
            const std::size_t split=recipe.find('_'); const std::string family=recipe.substr(0u,split);
            const std::string part=recipe.substr(split+1u);
            if (part=="planks") { const std::string log=family+"_log", stripped=family+"_stripped_log";
                if (inventory_.CountItem(findId(log))>0u) add(log,1u); else add(stripped,1u);
            } else if (part=="stairs") add(family+"_planks",6u);
            else if (part=="slab") add(family+"_planks",3u);
            else if (part=="fence") { add(family+"_planks",4u); add("minefade_stick",2u); }
            else if (part=="fence_gate") { add(family+"_planks",2u); add("minefade_stick",4u); }
            else if (part=="door"||part=="trapdoor") add(family+"_planks",6u);
            else if (part=="button") add(family+"_planks",1u);
            else if (part=="pressure_plate") add(family+"_planks",2u);
            else if (part=="standing_sign"||part=="wall_sign") { add(family+"_planks",6u); add("minefade_stick",1u); }
        } else if (recipe == "sticks") add("planks", 2u);
        else if (recipe == "table") add("planks", 4u);
        else if (recipe == "torch") { add("coal_ore", 1u); add("minefade_stick", 1u); }
        else if (recipe == "chest") add("planks", 8u);
        else if (recipe == "furnace") add("cobblestone", 8u);
        else if (recipe == "wooden_door" || recipe == "trapdoor") add("planks", 6u);
        else if (recipe == "ladder") add("minefade_stick", 7u);
        else if (recipe == "fence") { add("planks", 4u); add("minefade_stick", 2u); }
        else if (recipe == "wooden_slab") add("planks", 3u);
        else if (recipe == "oak_stairs") add("planks", 6u);
        else if (recipe == "stone_stairs") add("cobblestone", 6u);
        else if (recipe == "lever") { add("cobblestone", 1u); add("minefade_stick", 1u); }
        else if (recipe == "wooden_pressure_plate") add("planks", 2u);
        else if (recipe == "stone_pressure_plate") add("cobblestone", 2u);
        else if (recipe == "wooden_button") add("planks", 1u);
        else if (recipe == "stone_button") add("cobblestone", 1u);
        else if (recipe == "standing_sign") { add("planks", 6u); add("minefade_stick", 1u); }
        else if (recipe == "rail") { add("minefade_iron_ingot", 6u); add("minefade_stick", 1u); }
        else if (recipe == "copper_ingot" || recipe == "iron_ingot" || recipe == "gold_ingot") {
            const std::string metal = recipe.substr(0u, recipe.find('_'));
            add("minefade_raw_" + metal, 1u); add("coal_ore", 1u);
        } else if (recipe == "diamond_gem" || recipe == "emerald_gem") {
            add(recipe.substr(0u, recipe.find('_')) + "_ore", 1u);
        } else if (recipe == "glass" || recipe == "stone") {
            add(recipe == "glass" ? "sand" : "cobblestone", 1u); add("coal_ore", 1u);
        } else if (recipe == "iron_block" || recipe == "gold_block" ||
                   recipe == "copper_block" || recipe == "diamond_block" ||
                   recipe == "emerald_block" || recipe == "coal_block" ||
                   recipe == "redstone_block") {
            std::string material = recipe.substr(0u, recipe.find('_'));
            if (material == "iron" || material == "gold" || material == "copper")
                material = "minefade_" + material + "_ingot";
            else if (material == "diamond" || material == "emerald")
                material = "minefade_" + material;
            else if (material == "redstone") material = "redstone_wire";
            else if (material == "coal") material = "coal_ore";
            add(material, 9u);
        } else if (recipe == "iron_bars") add("minefade_iron_ingot", 6u);
        else if (recipe == "glass_pane") add("glass", 6u);
        else if (recipe == "cobblestone_wall") add("cobblestone", 6u);
        else if (recipe == "nether_brick_fence") add("nether_brick", 6u);
        else if (recipe == "stonebrick") add("stone", 4u);
        else if (recipe == "stonecutter") { add("stone", 3u); add("minefade_iron_ingot", 1u); }
        else if (recipe == "hopper") { add("minefade_iron_ingot", 5u); add("chest", 1u); }
        else if (recipe == "anvil") { add("iron_block", 3u); add("minefade_iron_ingot", 4u); }
        else if (recipe == "dropper") { add("cobblestone", 7u); add("redstone_wire", 1u); }
        else if (recipe == "piston") {
            add("planks", 3u); add("cobblestone", 4u);
            add("minefade_iron_ingot", 1u); add("redstone_wire", 1u);
        } else if (recipe == "redstone_torch") { add("redstone_wire", 1u); add("minefade_stick", 1u); }
        else if (recipe == "redstone_lamp") { add("glowstone", 1u); add("redstone_wire", 4u); }
        else if (recipe == "fence_gate") { add("planks", 2u); add("minefade_stick", 4u); }
        else if (recipe == "sandstone") add("sand", 4u);
        else if (recipe == "stone_slab") add("stone", 3u);
        else if (recipe == "stone_brick_stairs" || recipe == "brick_stairs" ||
                 recipe == "nether_brick_stairs" || recipe == "sandstone_stairs") {
            const std::string material = recipe == "stone_brick_stairs" ? "stonebrick" :
                recipe == "brick_stairs" ? "brick_block" :
                recipe == "nether_brick_stairs" ? "nether_brick" : "sandstone";
            add(material, 6u);
        } else if (recipe == "spruce_stairs" || recipe == "birch_stairs" ||
                   recipe == "jungle_stairs" || recipe == "acacia_stairs" ||
                   recipe == "dark_oak_stairs" || recipe == "cherry_stairs") add("planks", 6u);
        else if (recipe == "spruce_door" || recipe == "birch_door" ||
                 recipe == "jungle_door" || recipe == "acacia_door" ||
                 recipe == "dark_oak_door") add("planks", 6u);
        else if (recipe == "spruce_fence_gate" || recipe == "birch_fence_gate" ||
                 recipe == "jungle_fence_gate" || recipe == "acacia_fence_gate" ||
                 recipe == "dark_oak_fence_gate") { add("planks", 2u); add("minefade_stick", 4u); }
        else if (recipe == "activator_rail") {
            add("minefade_iron_ingot", 6u); add("minefade_stick", 2u); add("redstone_wire", 1u);
        } else if (const ModRecipeDefinition* mod =
                       ModContentRegistry::Instance().FindRecipe(recipe)) {
            for (const ModRecipeIngredient& ingredient : mod->ingredients) {
                const BlockId id = ResolveModBlockId(ingredient.itemId);
                if (id != BlockId::Air && ingredient.count > 0u)
                    ingredients.emplace_back(static_cast<std::uint16_t>(id), ingredient.count);
            }
        } else {
            const std::size_t split = recipe.find('_');
            if (split != std::string::npos) {
                const std::string tier = recipe.substr(0u, split);
                const std::string kind = recipe.substr(split + 1u);
                const bool tool = kind == "pickaxe" || kind == "axe" || kind == "shovel" ||
                                  kind == "sword" || kind == "hoe";
                const bool armor = kind == "helmet" || kind == "chestplate" ||
                                   kind == "leggings" || kind == "boots";
                std::string material;
                if (tier == "wooden") material = "planks";
                else if (tier == "stone") material = "cobblestone";
                else if (tier == "copper" || tier == "iron" || tier == "gold")
                    material = "minefade_" + tier + "_ingot";
                else if (tier == "diamond" || tier == "emerald")
                    material = "minefade_" + tier;
                if (tool && !material.empty()) {
                    const std::uint16_t head = kind == "shovel" ? 1u :
                        (kind == "sword" || kind == "hoe" ? 2u : 3u);
                    const std::uint16_t sticks = kind == "sword" ? 1u : 2u;
                    add(material, head); add("minefade_stick", sticks);
                } else if (armor && !material.empty()) {
                    add(material, kind == "helmet" ? 5u : kind == "chestplate" ? 8u :
                        kind == "leggings" ? 7u : 4u);
                }
            }
        }
        return ingredients;
    };
    const auto recipeOutputCount = [](const std::string& recipe) -> std::uint16_t {
        if (recipe == "planks" || recipe == "sticks" || recipe == "torch") return 4u;
        if (recipe == "wooden_door" || recipe == "standing_sign") return 3u;
        if (recipe == "trapdoor") return 2u;
        if (recipe == "ladder" || recipe == "fence") return 3u;
        if (recipe == "stonebrick") return 4u;
        if (recipe == "wooden_slab" || recipe == "stone_slab") return 6u;
        if (recipe == "oak_stairs" || recipe == "stone_stairs" ||
            recipe.find("_stairs") != std::string::npos) return 4u;
        if (recipe == "rail") return 16u;
        if (recipe == "iron_bars" || recipe == "glass_pane") return 16u;
        const std::size_t split=recipe.find('_');
        if (split!=std::string::npos) {
            const std::string family=recipe.substr(0u,split), part=recipe.substr(split+1u);
            if (family=="redwood"||family=="autumn"||family=="alpine") {
                if (part=="planks"||part=="stairs") return 4u;
                if (part=="slab") return 6u;
                if (part=="fence"||part=="door"||part=="standing_sign"||part=="wall_sign") return 3u;
                if (part=="trapdoor") return 2u;
            }
        }
        return 1u;
    };
    const auto hasRequiredStation = [&](const std::string& recipe) {
        if (const ModRecipeDefinition* mod = ModContentRegistry::Instance().FindRecipe(recipe)) {
            if (mod->station == "crafting_table") return HasNearbyCraftingTable();
            if (mod->station == "furnace") return HasNearbyFurnace();
            if (mod->station == "stonecutter") return HasNearbyStonecutter();
            if (mod->station == "anvil") return HasNearbyAnvil();
        }
        if (recipe == "copper_ingot" || recipe == "iron_ingot" ||
            recipe == "gold_ingot" || recipe == "glass" || recipe == "stone")
            return HasNearbyFurnace();
        if (recipe == "stone_slab" || recipe == "stone_brick_stairs" ||
            recipe == "brick_stairs" || recipe == "nether_brick_stairs" ||
            recipe == "sandstone_stairs") return HasNearbyStonecutter();
        const std::size_t split=recipe.find('_');
        if (split!=std::string::npos) {
            const std::string family=recipe.substr(0u,split), part=recipe.substr(split+1u);
            if ((family=="redwood"||family=="autumn"||family=="alpine") &&
                part!="planks"&&part!="button"&&part!="pressure_plate") return HasNearbyCraftingTable();
        }
        return true;
    };
    const auto addRecipe = [&](const std::string& recipe, const std::string& label) {
        if (craftingFilter_ != 0 && craftingFilter_ != recipeCategory) return;
        if (craftingFavoritesOnly_ && inventoryFavorites_.find(recipe) == inventoryFavorites_.end()) return;
        const std::uint16_t outputId = recipeOutputId(recipe);
        const std::vector<Ingredient> ingredients = recipeIngredients(recipe);
        bool craftable = outputId > 0u && !ingredients.empty() && hasRequiredStation(recipe);
        for (const Ingredient& ingredient : ingredients)
            if (inventory_.CountItem(ingredient.first) < ingredient.second) craftable = false;
        if (craftingOnlyAvailable_ && !craftable) return;

        std::string searchable = lower(recipe + " " + label);
        for (const Ingredient& ingredient : ingredients) {
            if (const BlockDefinition* def = GetBlockDefinition(static_cast<BlockId>(ingredient.first)))
                searchable += " " + lower(def->nameEs);
        }
        if (!craftingSearch_.empty() && searchable.find(lower(craftingSearch_)) == std::string::npos)
            return;

        const int recipeIndex = index++;
        markup += "<button class='craft-recipe-card ";
        markup += craftable ? "recipe-craftable" : "recipe-unavailable";
        markup += "' id='crafting-recipe-" + std::to_string(recipeIndex) +
            "' data-action='craft-" + escapeMarkup(recipe) + "'>";
        std::uint16_t outputCount = recipeOutputCount(recipe);
        if (const ModRecipeDefinition* mod = ModContentRegistry::Instance().FindRecipe(recipe))
            outputCount = mod->outputCount;
        markup += "<span class='craft-recipe-output'>";
        if (outputId > 0u) {
            markup += "<img class='craft-recipe-icon' src='minefade://block/" +
                std::to_string(outputId) + "'/>";
        }
        markup += "<span class='craft-output-count'>×" +
            std::to_string(outputCount) + "</span></span>";
        markup += "<span class='craft-recipe-info'><span class='craft-recipe-name'>" +
            escapeMarkup(label) + "</span><span class='craft-recipe-ingredients'>";
        for (const Ingredient& ingredient : ingredients) {
            const BlockDefinition* definition =
                GetBlockDefinition(static_cast<BlockId>(ingredient.first));
            if (definition == nullptr) continue;
            markup += "<span class='craft-ingredient' title='" +
                escapeMarkup(definition->nameEs) + " × " +
                std::to_string(ingredient.second) + "'><img src='minefade://block/" +
                std::to_string(ingredient.first) + "'/><span class='craft-ingredient-count'>" +
                std::to_string(ingredient.second) + "</span></span>";
        }
        if (ingredients.empty())
            markup += "<span class='craft-recipe-status'>Ingredientes no disponibles</span>";
        else
            markup += "<span class='craft-recipe-status'>" +
                std::string(craftable ? "LISTA" : "FALTAN RECURSOS") + "</span>";
        markup += "</span></span><span class='craft-recipe-tools'>";
        markup += "<span class='craft-favorite-star' id='crafting-favorite-" +
            std::to_string(recipeIndex) + "' data-action='favorite-recipe:" +
            escapeMarkup(recipe) + "'>";
        markup += inventoryFavorites_.find(recipe) != inventoryFavorites_.end() ? "★" : "☆";
        markup += "</span><span class='craft-transfer' id='crafting-transfer-" +
            std::to_string(recipeIndex) + "' data-action='transfer-recipe:" +
            escapeMarkup(recipe) + "'>＋</span></span></button>";
    };

    if (craftingFilter_ == 0 || craftingFilter_ == 1)
        markup += "<div class='recipe-category'>BÁSICOS</div>";
    recipeCategory = 1;
    addRecipe("planks", "Tronco → Tablones");
    addRecipe("sticks", "Tablones → Palos");
    addRecipe("table", "Tablones → Mesa");

    recipeCategory = 2;
    if (craftingFilter_ == 0 || craftingFilter_ == 2)
        markup += "<div class='recipe-category'>SUPERVIVENCIA Y CONSTRUCCIÓN</div>";
    addRecipe("torch", "Antorcha");
    addRecipe("chest", "Cofre");
    addRecipe("furnace", "Horno");
    addRecipe("wooden_door", "Puerta de madera");
    addRecipe("trapdoor", "Trampilla");
    addRecipe("ladder", "Escalera de mano");
    addRecipe("fence", "Valla");
    addRecipe("wooden_slab", "Losa de madera");
    addRecipe("oak_stairs", "Escaleras de madera");
    addRecipe("stone_stairs", "Escaleras de piedra");
    const std::array<std::pair<const char*, const char*>, 3> phase2Wood{{
        {"redwood", "Secuoya"}, {"autumn", "Otoñal"}, {"alpine", "Alpino"}
    }};
    for (const auto& family : phase2Wood) {
        const std::string prefix=family.first, label=family.second;
        addRecipe(prefix+"_planks","Tronco de "+label+" → Tablones");
        addRecipe(prefix+"_stairs","Escaleras de "+label);
        addRecipe(prefix+"_slab","Losa de "+label);
        addRecipe(prefix+"_fence","Valla de "+label);
        addRecipe(prefix+"_fence_gate","Puerta de valla de "+label);
        addRecipe(prefix+"_door","Puerta de "+label);
        addRecipe(prefix+"_trapdoor","Trampilla de "+label);
        addRecipe(prefix+"_button","Botón de "+label);
        addRecipe(prefix+"_pressure_plate","Placa de presión de "+label);
        addRecipe(prefix+"_standing_sign","Cartel de "+label);
        addRecipe(prefix+"_wall_sign","Cartel de pared de "+label);
    }

    recipeCategory = 3;
    if (craftingFilter_ == 0 || craftingFilter_ == 3)
        markup += "<div class='recipe-category'>MECANISMOS</div>";
    addRecipe("lever", "Palanca");
    addRecipe("wooden_pressure_plate", "Placa de presión de madera");
    addRecipe("stone_pressure_plate", "Placa de presión de piedra");
    addRecipe("wooden_button", "Botón de madera");
    addRecipe("stone_button", "Botón de piedra");
    addRecipe("standing_sign", "Cartel");
    addRecipe("rail", "Raíles");

    recipeCategory = 4;
    if (craftingFilter_ == 0 || craftingFilter_ == 4)
        markup += "<div class='recipe-category'>MINERALES Y PROCESADO</div>";
    addRecipe("copper_ingot", "Lingote de cobre");
    addRecipe("iron_ingot", "Lingote de hierro");
    addRecipe("gold_ingot", "Lingote de oro");
    addRecipe("diamond_gem", "Diamante");
    addRecipe("emerald_gem", "Esmeralda");

    const std::array<std::pair<const char*, const char*>, 7> tiers{{
        {"wooden","MADERA"},{"stone","PIEDRA"},{"copper","COBRE"},
        {"iron","HIERRO"},{"gold","ORO"},{"diamond","DIAMANTE"},{"emerald","ESMERALDA"}
    }};
    const std::array<std::pair<const char*, const char*>, 9> gear{{
        {"pickaxe","Pico"},{"axe","Hacha"},{"shovel","Pala"},{"sword","Espada"},{"hoe","Azada"},
        {"helmet","Casco"},{"chestplate","Pechera"},{"leggings","Grebas"},{"boots","Botas"}
    }};
    recipeCategory = 5;
    for (const auto& tier : tiers) {
        if (craftingFilter_ == 0 || craftingFilter_ == 5)
            markup += "<div class='recipe-category'>" + std::string(tier.second) +
                " · HERRAMIENTAS Y ARMADURA</div>";
        for (const auto& item : gear) {
            const std::string recipe = std::string(tier.first) + "_" + item.first;
            const std::string label = std::string(item.second) + " de " + tier.second;
            addRecipe(recipe, label);
        }
    }

    recipeCategory = 6;
    const auto& modRecipes = ModContentRegistry::Instance().Recipes();
    if (!modRecipes.empty()) {
        if (craftingFilter_ == 0 || craftingFilter_ == 6)
            markup += "<div class='recipe-category'>RECETAS DE MODS</div>";
        for (const ModRecipeDefinition& recipe : modRecipes) {
            const BlockId outputId = ResolveModBlockId(recipe.outputId);
            const BlockDefinition* output = GetBlockDefinition(outputId);
            const std::string outputName = output != nullptr ? output->nameEs : recipe.outputId;
            const std::string label = recipe.name + " → " +
                std::to_string(recipe.outputCount) + " " + outputName;
            addRecipe(recipe.id, label);
        }
    }
    std::string inventoryMarkup = markup;
    const auto replaceAll = [](std::string& value, const std::string& from, const std::string& to) {
        std::size_t position = 0u;
        while ((position = value.find(from, position)) != std::string::npos) {
            value.replace(position, from.size(), to);
            position += to.size();
        }
    };
    replaceAll(inventoryMarkup, "crafting-recipe-", "inventory-recipe-");
    replaceAll(inventoryMarkup, "crafting-favorite-", "inventory-favorite-");
    replaceAll(inventoryMarkup, "crafting-transfer-", "inventory-transfer-");
    ui_.SetInventoryCatalogContents(inventoryMarkup);
    ui_.SetCraftingContents(markup);

    if (craftingTransferPending_) {
        craftingTransferPending_ = false;
        const auto ingredients = recipeIngredients(craftingInputRecipe_);
        std::map<std::uint16_t, std::uint32_t> required;
        bool valid = !ingredients.empty() && ingredients.size() <= 9u;
        for (const auto& ingredient : ingredients) required[ingredient.first] += ingredient.second;
        for (const auto& item : required) {
            if (item.second == 0u || item.second > 999u ||
                inventory_.CountItem(item.first) < item.second) valid = false;
        }
        Inventory stagedInventory = inventory_;
        if (valid) {
            for (const auto& item : required) {
                if (!stagedInventory.ConsumeItem(item.first, static_cast<std::uint16_t>(item.second))) {
                    valid = false;
                    break;
                }
            }
        }
        if (valid && required.size() <= craftingInputSlots_.size()) {
            inventory_ = stagedInventory;
            ui_.SetChatMessage("Ingredientes transferidos al taller. Se consumen al fabricar.");
            craftingInputSlots_.fill(0u);
            std::size_t slot = 0u;
            for (const auto& item : required)
                craftingInputSlots_[slot++] = static_cast<std::uint32_t>(item.first) * 1000u + item.second;
            RefreshInventoryUi();
        } else {
            craftingInputRecipe_.clear();
            craftingInputSlots_.fill(0u);
            ui_.SetChatMessage("No hay materiales suficientes para transferir esta receta.");
        }
    }

    std::string inputMarkup;
    for (std::size_t slot = 0u; slot < craftingInputSlots_.size(); ++slot) {
        inputMarkup += "<div class='craft-input-slot'>";
        const std::uint16_t itemId = static_cast<std::uint16_t>(craftingInputSlots_[slot] / 1000u);
        const std::uint32_t count = craftingInputSlots_[slot] % 1000u;
        if (itemId != 0u && count != 0u) {
            const auto* item = GetBlockDefinition(static_cast<BlockId>(itemId));
            inputMarkup += "<img src='minefade://block/" + std::to_string(itemId) + "'/>";
            inputMarkup += "<span>×" + std::to_string(count) + "</span>";
            if (item != nullptr) inputMarkup += "<i>" + escapeMarkup(item->nameEs) + "</i>";
        }
        inputMarkup += "</div>";
    }
    ui_.SetCraftingInputContents(inputMarkup);
}

void Engine::LoadInventoryFavorites() {
    inventoryFavorites_.clear();
    if (storagePath_.empty()) return;
    const std::filesystem::path path(storagePath_ + ".favorites");
    std::error_code error;
    const auto status = std::filesystem::symlink_status(path, error);
    if (error || std::filesystem::is_symlink(status) ||
        !std::filesystem::is_regular_file(status)) return;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size == 0u || size > 32u * 1024u) return;
    std::ifstream input(path, std::ios::binary);
    std::string line;
    if (!std::getline(input, line) || line != "MFFAV1") return;
    while (std::getline(input, line) && inventoryFavorites_.size() < 256u) {
        if (line.empty() || line.size() > 128u) continue;
        const bool valid = std::all_of(line.begin(), line.end(), [](unsigned char c) {
            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                   c == '_' || c == '-' || c == '.' || c == ':';
        });
        if (valid) inventoryFavorites_.insert(line);
    }
}

bool Engine::SaveInventoryFavorites() const {
    if (storagePath_.empty()) return false;
    const std::filesystem::path path(storagePath_ + ".favorites");
    const std::filesystem::path temporary(path.string() + ".tmp");
    std::error_code error;
    const bool targetExists = std::filesystem::exists(path, error);
    if (error || (targetExists && std::filesystem::is_symlink(path, error)) || error) return false;
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) return false;
        output << "MFFAV1\n";
        std::size_t written = 0u;
        for (const std::string& id : inventoryFavorites_) {
            if (written++ >= 256u) break;
            output << id << '\n';
        }
        output.flush();
        if (!output) { output.close(); std::filesystem::remove(temporary, error); return false; }
    }
    std::filesystem::rename(temporary, path, error);
    if (error) { std::filesystem::remove(temporary, error); return false; }
    return true;
}

bool Engine::ReturnCraftingInputs() {
    bool hasInputs = false;
    for (const std::uint32_t value : craftingInputSlots_) hasInputs = hasInputs || value != 0u;
    if (!hasInputs) {
        craftingInputRecipe_.clear();
        craftingTransferPending_ = false;
        return true;
    }
    Inventory stagedInventory = inventory_;
    for (const std::uint32_t encoded : craftingInputSlots_) {
        const std::uint16_t itemId = static_cast<std::uint16_t>(encoded / 1000u);
        const std::uint16_t count = static_cast<std::uint16_t>(encoded % 1000u);
        if (itemId != 0u && count != 0u && !stagedInventory.Add(itemId, count)) {
            ui_.SetChatMessage("No hay espacio para devolver los ingredientes; el taller permanece abierto.");
            return false;
        }
    }
    inventory_ = stagedInventory;
    craftingInputSlots_.fill(0u);
    craftingInputRecipe_.clear();
    craftingTransferPending_ = false;
    RefreshInventoryUi();
    return true;
}

bool Engine::SaveWorld() {
    if (!ReturnCraftingInputs()) return false;
    if (multiplayerMode_ && multiplayerSlot_ != 0) return true;
    if (storagePath_.empty()) {
        ENGINE_LOGE("Cannot save: Android private storage path has not been supplied");
        return false;
    }
    // Persistence errors must never be reported as a graphics/world startup failure.
    // A user should still be able to enter and play while the storage problem is visible
    // in Logcat; the original world file remains untouched if the atomic save fails.
    try {
        if (!world_.Save(storagePath_, player_.position, inventory_.counts)) {
            ENGINE_LOGE("Failed to save world to %s", storagePath_.c_str());
            return false;
        } else {
            ENGINE_LOGI("World saved to private app storage");
            if (spawnPointSet_) {
                const std::string path = storagePath_ + ".spawn";
                const std::string temp = path + ".tmp";
                const std::uint32_t magic = 0x4D465350u, version = 1u;
                std::ofstream output(temp, std::ios::binary | std::ios::trunc);
                if (output) {
                    output.write(reinterpret_cast<const char*>(&magic), sizeof(magic));
                    output.write(reinterpret_cast<const char*>(&version), sizeof(version));
                    output.write(reinterpret_cast<const char*>(&spawnPoint_), sizeof(spawnPoint_));
                    output.flush(); output.close();
                    std::error_code error;
                    std::filesystem::rename(temp, path, error);
                    if (error) {
                        std::filesystem::remove(path, error); error.clear();
                        std::filesystem::rename(temp, path, error);
                    }
                    if (error) std::filesystem::remove(temp);
                }
            }
            {
                const std::string idsPath = storagePath_ + ".modids";
                const std::string idsTemp = idsPath + ".tmp";
                const auto validNamespacedKey = [](const std::string& key) {
                    const std::size_t split = key.find(':');
                    if (split == std::string::npos || split == 0u ||
                        split + 1u >= key.size() || key.size() > 129u ||
                        key.find(':', split + 1u) != std::string::npos) return false;
                    for (const unsigned char value : key) {
                        const bool allowed = (value >= 'a' && value <= 'z') ||
                            (value >= '0' && value <= '9') ||
                            value == '_' || value == '-' || value == '.' || value == ':';
                        if (!allowed) return false;
                    }
                    return true;
                };

                // Keep old mappings too: blocks belonging to an absent mod are still
                // stored as their original numeric IDs in the world file.
                std::map<std::uint16_t, std::string> usedModIds;
                bool idsValid = true;
                std::error_code readError;
                const bool idsExist = std::filesystem::exists(idsPath, readError);
                if (readError || std::filesystem::is_symlink(idsPath, readError) || readError)
                    idsValid = false;
                if (idsValid && idsExist) {
                    std::ifstream existingIds(idsPath, std::ios::binary);
                    char oldMagic[8]{};
                    std::uint32_t oldVersion = 0u;
                    std::uint32_t oldCount = 0u;
                    if (!existingIds ||
                        !existingIds.read(oldMagic, sizeof(oldMagic)) ||
                        std::memcmp(oldMagic, "MFMODID1", sizeof(oldMagic)) != 0 ||
                        !existingIds.read(reinterpret_cast<char*>(&oldVersion), sizeof(oldVersion)) ||
                        !existingIds.read(reinterpret_cast<char*>(&oldCount), sizeof(oldCount)) ||
                        oldVersion != 1u || oldCount > 4096u) {
                        idsValid = false;
                    } else {
                        std::set<std::string> existingKeys;
                        for (std::uint32_t index = 0u; index < oldCount && idsValid; ++index) {
                            std::uint16_t runtimeId = 0u;
                            std::uint16_t keyLength = 0u;
                            if (!existingIds.read(reinterpret_cast<char*>(&runtimeId), sizeof(runtimeId)) ||
                                !existingIds.read(reinterpret_cast<char*>(&keyLength), sizeof(keyLength)) ||
                                runtimeId < static_cast<std::uint16_t>(BlockId::Count) ||
                                keyLength < 3u || keyLength > 129u) {
                                idsValid = false;
                                break;
                            }
                            std::string key(keyLength, '\0');
                            if (!existingIds.read(key.data(), static_cast<std::streamsize>(keyLength)) ||
                                !validNamespacedKey(key) || !existingKeys.insert(key).second) {
                                idsValid = false;
                                break;
                            }
                            const auto inserted = usedModIds.emplace(runtimeId, key);
                            if (!inserted.second && inserted.first->second != key) idsValid = false;
                        }
                        if (idsValid && existingIds.peek() != std::char_traits<char>::eof())
                            idsValid = false;
                    }
                }

                const auto keepMapping = [&usedModIds, &validNamespacedKey, &idsValid](
                                             std::uint16_t runtimeId, const std::string& key) {
                    if (!validNamespacedKey(key) ||
                        runtimeId < static_cast<std::uint16_t>(BlockId::Count)) {
                        idsValid = false;
                        return;
                    }
                    const auto inserted = usedModIds.emplace(runtimeId, key);
                    if (!inserted.second && inserted.first->second != key) idsValid = false;
                };
                if (idsValid) {
                    for (const UsedModBlockId& entry : world_.UsedModBlocks())
                        keepMapping(entry.runtimeId, entry.namespacedId);
                    const auto addInventoryModId = [&keepMapping](std::uint32_t encoded) {
                        const std::uint16_t itemId = static_cast<std::uint16_t>(encoded / 1000u);
                        if (itemId == 0u) return;
                        const BlockDefinition* definition = GetBlockDefinition(static_cast<BlockId>(itemId));
                        if (definition != nullptr && definition->key != nullptr &&
                            std::string_view(definition->key).find(':') != std::string_view::npos)
                            keepMapping(itemId, definition->key);
                    };
                    for (std::uint32_t encoded : inventory_.counts) addInventoryModId(encoded);
                    for (std::uint16_t itemId : inventory_.equippedArmor)
                        addInventoryModId(static_cast<std::uint32_t>(itemId) * 1000u + 1u);
                }

                if (!idsValid || usedModIds.size() > 4096u) {
                    ENGINE_LOGE("World mod ID registry is invalid; preserving previous mapping file");
                } else {
                    std::ofstream idsFile(idsTemp, std::ios::binary | std::ios::trunc);
                    const char idsMagic[8] = {'M','F','M','O','D','I','D','1'};
                    const std::uint32_t idsVersion = 1u;
                    const std::uint32_t idsCount = static_cast<std::uint32_t>(usedModIds.size());
                    if (idsFile) {
                        idsFile.write(idsMagic, sizeof(idsMagic));
                        idsFile.write(reinterpret_cast<const char*>(&idsVersion), sizeof(idsVersion));
                        idsFile.write(reinterpret_cast<const char*>(&idsCount), sizeof(idsCount));
                        for (const auto& entry : usedModIds) {
                            const std::uint16_t keyLength = static_cast<std::uint16_t>(entry.second.size());
                            idsFile.write(reinterpret_cast<const char*>(&entry.first), sizeof(entry.first));
                            idsFile.write(reinterpret_cast<const char*>(&keyLength), sizeof(keyLength));
                            idsFile.write(entry.second.data(), keyLength);
                        }
                        idsFile.flush();
                        idsFile.close();
                        if (!idsFile) {
                            ENGINE_LOGE("Could not write world mod ID registry");
                            std::filesystem::remove(idsTemp);
                        } else {
                            std::error_code idsError;
                            std::filesystem::rename(idsTemp, idsPath, idsError);
                            if (idsError) {
                                const std::string idsBackup = idsPath + ".bak";
                                std::error_code backupError;
                                std::filesystem::remove(idsBackup, backupError);
                                backupError.clear();
                                const bool hadIds = std::filesystem::exists(idsPath, backupError) && !backupError;
                                if (!backupError && hadIds)
                                    std::filesystem::rename(idsPath, idsBackup, backupError);
                                if (!backupError) {
                                    idsError.clear();
                                    std::filesystem::rename(idsTemp, idsPath, idsError);
                                } else {
                                    idsError = backupError;
                                }
                                if (idsError) {
                                    if (hadIds) {
                                        std::error_code restoreError;
                                        std::filesystem::rename(idsBackup, idsPath, restoreError);
                                    }
                                    std::filesystem::remove(idsTemp);
                                    ENGINE_LOGE("Could not atomically replace world mod ID registry");
                                } else if (hadIds) {
                                    std::error_code cleanupError;
                                    std::filesystem::remove(idsBackup, cleanupError);
                                }
                            }
                        }
                    } else {
                        ENGINE_LOGE("Could not create world mod ID registry");
                    }
                }
            }
            if (!protection_.Save())
                ENGINE_LOGW("Protection claims could not be saved; existing claims file was preserved");
            {
                const std::string progressionPath = storagePath_ + ".progression";
                const std::string progressionTemp = progressionPath + ".tmp";
                const std::uint32_t magic = 0x4D465052u;
                const std::uint32_t version = 1u;
                const std::uint32_t entered = progressionWorldEntered_ ? 1u : 0u;
                std::ofstream progressionFile(progressionTemp, std::ios::binary | std::ios::trunc);
                if (progressionFile) {
                    progressionFile.write(reinterpret_cast<const char*>(&magic), sizeof(magic));
                    progressionFile.write(reinterpret_cast<const char*>(&version), sizeof(version));
                    progressionFile.write(reinterpret_cast<const char*>(&progressionXp_), sizeof(progressionXp_));
                    progressionFile.write(reinterpret_cast<const char*>(&progressionBlocksMined_), sizeof(progressionBlocksMined_));
                    progressionFile.write(reinterpret_cast<const char*>(&progressionBlocksPlaced_), sizeof(progressionBlocksPlaced_));
                    progressionFile.write(reinterpret_cast<const char*>(&progressionItemsCollected_), sizeof(progressionItemsCollected_));
                    progressionFile.write(reinterpret_cast<const char*>(&progressionJumps_), sizeof(progressionJumps_));
                    progressionFile.write(reinterpret_cast<const char*>(&entered), sizeof(entered));
                    progressionFile.flush();
                    progressionFile.close();
                    std::error_code progressionError;
                    std::filesystem::rename(progressionTemp, progressionPath, progressionError);
                    if (progressionError) {
                        std::filesystem::remove(progressionPath, progressionError);
                        progressionError.clear();
                        std::filesystem::rename(progressionTemp, progressionPath, progressionError);
                    }
                    if (progressionError) {
                        ENGINE_LOGE("Could not atomically save progression: %s", progressionError.message().c_str());
                        std::filesystem::remove(progressionTemp);
                    }
                } else {
                    ENGINE_LOGE("Could not create progression sidecar temporary file");
                }
            }
            {
                const std::string gearPath = storagePath_ + ".armor";
                const std::string gearTemp = gearPath + ".tmp";
                std::ofstream gearFile(gearTemp, std::ios::binary | std::ios::trunc);
                if (gearFile) {
                    gearFile.write(reinterpret_cast<const char*>(inventory_.equippedArmor.data()),
                                   static_cast<std::streamsize>(sizeof(inventory_.equippedArmor)));
                    gearFile.flush();
                    gearFile.close();
                    std::error_code gearError;
                    std::filesystem::rename(gearTemp, gearPath, gearError);
                    if (gearError) {
                        std::filesystem::remove(gearPath, gearError);
                        gearError.clear();
                        std::filesystem::rename(gearTemp, gearPath, gearError);
                    }
                    if (gearError) std::filesystem::remove(gearTemp);
                }
            }
            {
                const std::string modePath = storagePath_ + ".mode";
                const std::string modeTemp = modePath + ".tmp";
                std::ofstream modeFile(modeTemp, std::ios::binary | std::ios::trunc);
                if (modeFile) {
                    const std::int32_t value = static_cast<std::int32_t>(gameMode_);
                    modeFile.write(reinterpret_cast<const char*>(&value), sizeof(value));
                    modeFile.flush();
                    modeFile.close();
                    std::error_code error;
                    std::filesystem::rename(modeTemp, modePath, error);
                    if (error) {
                        std::filesystem::remove(modePath, error);
                        error.clear();
                        std::filesystem::rename(modeTemp, modePath, error);
                    }
                    if (error) std::filesystem::remove(modeTemp);
                }
            }
            {
                const std::string survivalPath = storagePath_ + ".survival";
                const std::string survivalTemp = survivalPath + ".tmp";
                const std::uint32_t magic = 0x4D465356u;
                const std::uint32_t version = 1u;
                std::ofstream survivalFile(survivalTemp, std::ios::binary | std::ios::trunc);
                if (survivalFile) {
                    survivalFile.write(reinterpret_cast<const char*>(&magic), sizeof(magic));
                    survivalFile.write(reinterpret_cast<const char*>(&version), sizeof(version));
                    survivalFile.write(reinterpret_cast<const char*>(&playerHealth_), sizeof(playerHealth_));
                    survivalFile.write(reinterpret_cast<const char*>(&playerHunger_), sizeof(playerHunger_));
                    survivalFile.flush();
                    survivalFile.close();
                    std::error_code error;
                    std::filesystem::rename(survivalTemp, survivalPath, error);
                    if (error) {
                        std::filesystem::remove(survivalPath, error);
                        error.clear();
                        std::filesystem::rename(survivalTemp, survivalPath, error);
                    }
                    if (error) {
                        ENGINE_LOGE("Could not atomically save survival stats: %s", error.message().c_str());
                        std::filesystem::remove(survivalTemp);
                    }
                } else {
                    ENGINE_LOGE("Could not create survival sidecar temporary file");
                }
            }
            {
                const std::string durabilityPath = storagePath_ + ".durability";
                const std::string durabilityTemp = durabilityPath + ".tmp";
                const std::uint32_t magic = 0x4D464459u;
                const std::uint32_t version = 1u;
                std::ofstream durabilityFile(durabilityTemp, std::ios::binary | std::ios::trunc);
                if (durabilityFile) {
                    durabilityFile.write(reinterpret_cast<const char*>(&magic), sizeof(magic));
                    durabilityFile.write(reinterpret_cast<const char*>(&version), sizeof(version));
                    durabilityFile.write(reinterpret_cast<const char*>(inventory_.toolDurability.data()),
                        static_cast<std::streamsize>(sizeof(inventory_.toolDurability)));
                    durabilityFile.flush();
                    durabilityFile.close();
                    std::error_code error;
                    std::filesystem::rename(durabilityTemp, durabilityPath, error);
                    if (error) {
                        std::filesystem::remove(durabilityPath, error);
                        error.clear();
                        std::filesystem::rename(durabilityTemp, durabilityPath, error);
                    }
                    if (error) {
                        ENGINE_LOGE("Could not atomically save tool durability: %s", error.message().c_str());
                        std::filesystem::remove(durabilityTemp);
                    }
                } else {
                    ENGINE_LOGE("Could not create tool durability temporary file");
                }
            }
            if (starterChestEnabled_) {
                const std::string chestPath = storagePath_ + ".chest";
                const std::string tempPath = chestPath + ".tmp";
                std::ofstream chestFile(tempPath, std::ios::binary | std::ios::trunc);
                if (chestFile) {
                    chestFile.write(reinterpret_cast<const char*>(starterChestContents_.data()),
                                    static_cast<std::streamsize>(sizeof(starterChestContents_)));
                    chestFile.flush();
                    chestFile.close();
                    std::error_code error;
                    std::filesystem::rename(tempPath, chestPath, error);
                    if (error) {
                        std::filesystem::remove(chestPath, error);
                        error.clear();
                        std::filesystem::rename(tempPath, chestPath, error);
                    }
                    if (error) std::filesystem::remove(tempPath);
                }
            }
            if (!SaveContainers()) {
                ENGINE_LOGE("Could not atomically save world containers");
                return false;
            }
        }
    } catch (const std::exception& error) {
        ENGINE_LOGE("World save raised an exception: %s", error.what());
        return false;
    } catch (...) {
        ENGINE_LOGE("World save raised an unknown exception");
        return false;
    }
    return true;
}

bool Engine::Pause() {
    if (!ready_) return true;
    // Save and world transitions must not race a worker reading generation
    // settings from this VoxelWorld instance.
    world_.CancelBackgroundWork();
    const bool saved = SaveWorld();
    if (saved) {
        const int keepRadius = std::clamp(renderDistanceChunks_ + 2, 2, 18);
        world_.PruneResidentChunks(static_cast<int>(std::floor(player_.position.x)),
                                   static_cast<int>(std::floor(player_.position.z)),
                                   keepRadius);
        // ChunkMeshView stores pointers into the CPU mesh cache. Drop the view
        // list before PruneResidentChunks frees those vectors.
        worldChunkViews_.clear();
        meshBuildScratch_.clear();
        ENGINE_LOGI("World cache checkpoint: chunks=%zu residentBytes=%zu meshBytes=%zu",
                    world_.ChunkCount(), world_.ChunkStorageBytes(),
                    world_.MeshCacheMemoryBytes());
    }
    paused_ = true;
    player_.SetMovement(0.0f, 0.0f);
    return saved;
}

void Engine::Resume() {
    if (!ready_) return;
    paused_ = dead_ || pauseVisible_ || inventoryVisible_ || craftingVisible_;
    if (!paused_) {
        world_.RequestGenerateAround(static_cast<int>(std::floor(player_.position.x)),
                                     static_cast<int>(std::floor(player_.position.z)),
                                     renderDistanceChunks_,
                                     player_.Forward().x, player_.Forward().z);
        chunkMeshAccumulator_ = 1.0f / 30.0f;
    }
}

void Engine::SetStoragePath(std::string path) {
    if (path.size() >= 8u && path.compare(path.size() - 8u, 8u, ".mfworld") == 0)
        storagePath_ = std::move(path);
    else
        storagePath_ = std::move(path) + "/worlds/default.mfworld";
    LoadMinimapPreferences();
}

void Engine::LoadMinimapPreferences() {
    if (storagePath_.empty()) return;
    const std::filesystem::path path(storagePath_ + ".hud");
    std::error_code error;
    if (!std::filesystem::exists(path, error) || error) return;
    const auto status = std::filesystem::symlink_status(path, error);
    if (error || std::filesystem::is_symlink(status) ||
        !std::filesystem::is_regular_file(status)) return;
    const auto bytes = std::filesystem::file_size(path, error);
    if (error || bytes == 0u || bytes > 64u) return;
    std::ifstream input(path, std::ios::binary);
    std::string magic;
    int visible = 0, shape = 0, position = 0;
    if (!(input >> magic >> visible >> shape >> position) || magic != "MFMAP1" ||
        (visible != 0 && visible != 1) || shape < 0 || shape > 1 ||
        position < 0 || position > 3) return;
    minimapVisible_ = visible != 0;
    minimapShape_ = shape;
    minimapPosition_ = position;
}

bool Engine::SaveMinimapPreferences() const {
    if (storagePath_.empty()) return false;
    const std::filesystem::path path(storagePath_ + ".hud");
    const std::filesystem::path temporary(path.string() + ".tmp");
    std::error_code error;
    const bool exists = std::filesystem::exists(path, error);
    if (error || (exists && std::filesystem::is_symlink(path, error)) || error) return false;
    if (std::filesystem::exists(temporary, error) &&
        (error || std::filesystem::is_symlink(temporary, error) || error)) return false;
    if (error) return false;
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) return false;
        output << "MFMAP1\n" << (minimapVisible_ ? 1 : 0) << ' '
               << minimapShape_ << ' ' << minimapPosition_ << '\n';
        output.flush();
        if (!output) { output.close(); std::filesystem::remove(temporary, error); return false; }
    }
    // Sidecar preferences must have the same crash-safe write ordering as the
    // main MFVOX world: sync bytes before publishing the replacement.
    const int tempFd = ::open(temporary.c_str(), O_RDONLY | O_CLOEXEC);
    if (tempFd < 0) { std::filesystem::remove(temporary, error); return false; }
    const int syncResult = ::fsync(tempFd);
    const int closeResult = ::close(tempFd);
    if (syncResult != 0 || closeResult != 0) {
        std::filesystem::remove(temporary, error);
        return false;
    }
    std::filesystem::rename(temporary, path, error);
    if (error) { std::filesystem::remove(temporary, error); return false; }
    const std::filesystem::path parent = path.has_parent_path()
        ? path.parent_path() : std::filesystem::path(".");
    const int directoryFd = ::open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (directoryFd >= 0) { (void)::fsync(directoryFd); (void)::close(directoryFd); }
    return true;
}

void Engine::SetWorldOptions(int gameMode, bool allowCheats, bool starterChest, std::uint32_t seed, bool flatWorld, int difficulty, bool generateStructures) {
    // Setters are called before the next nativeInit, while the previous world may
    // still be ready/paused. Stage these values so they cannot be discarded or
    // applied to the outgoing world during a world transition.
    pendingGameMode_ = std::clamp(gameMode, 0, 2);
    pendingAllowCheats_ = allowCheats;
    pendingStarterChestEnabled_ = starterChest;
    pendingWorldSeed_ = seed == 0u ? 0x4D464445u : seed;
    pendingFlatWorld_ = flatWorld;
    pendingDifficulty_ = std::clamp(difficulty, 0, 3);
    pendingGenerateStructures_ = generateStructures;
}

void Engine::SetModsDirectory(std::string path) {
    if (!ready_) modsDirectory_ = std::move(path);
}

void Engine::LoadEnabledMods() {
    // Reset modifiers, then apply only gameplay settings from packages already
    // verified and activated by the Rust-backed MFMod v1 content registry.
    modSheepSpawns_ = modCowSpawns_ = modBirdSpawns_ = modPigSpawns_ = 0;
    modRabbitSpawns_ = modZombieSpawns_ = modSkeletonSpawns_ = 0;
    modPlayerSpeed_ = 1.0f;
    modDaySpeed_ = 1.0f;
    modEntitySpeed_ = 1.0f;
    modPlayerJump_ = 1.0f;
    modCrouchSpeed_ = 0.46f;
    modPassiveEntitySpeed_ = 1.0f;
    modHostileEntitySpeed_ = 1.0f;
    modFleeRadius_ = 6.0f;
    modAlertRadius_ = 15.0f;
    modSpawnRadius_ = 1.8f;
    modPickupRadius_ = 1.65f;
    modDropLifetime_ = 300.0f;
    modMiningSpeed_ = 1.0f;
    modDropQuantity_ = 1;
    modEntityCap_ = 128;
    modSpawnInterval_ = 0.0f;
    modSpawnDistance_ = 18.0f;
    modPassiveEntityCap_ = 24;

    const auto& registered = ModContentRegistry::Instance().GameplaySettings();
    std::vector<const ModGameplaySettings*> ordered;
    ordered.reserve(registered.size());
    for (const ModGameplaySettings& package : registered)
        ordered.push_back(&package);
    // Keep the old lexical package order so floating-point combination and
    // minimum-cap aggregation remain deterministic between installations.
    std::sort(ordered.begin(), ordered.end(),
        [](const ModGameplaySettings* a, const ModGameplaySettings* b) {
            return a->modId < b->modId;
        });

    bool hasExplicitSpawnDistance = false;
    bool hasExplicitPassiveCap = false;
    for (const ModGameplaySettings* package : ordered) {
        if (package == nullptr) continue;
        const auto& values = package->values;
        const auto has = [&values](const char* key) {
            return values.find(key) != values.end();
        };
        const auto readNumber = [&values](const char* key, double fallback) {
            const auto found = values.find(key);
            if (found == values.end() || !std::isfinite(found->second))
                return static_cast<float>(fallback);
            return static_cast<float>(found->second);
        };
        const auto readInteger = [&values](const char* key, int fallback) {
            const auto found = values.find(key);
            if (found == values.end() || !std::isfinite(found->second) ||
                std::floor(found->second) != found->second)
                return fallback;
            return static_cast<int>(found->second);
        };

        const int sheep = readInteger("spawn.sheep", 0);
        const int cows = readInteger("spawn.cow", 0);
        const int birds = readInteger("spawn.bird", 0);
        const int pigs = readInteger("spawn.pig", 0);
        const int rabbits = readInteger("spawn.rabbit", 0);
        const int zombies = readInteger("spawn.zombie", 0);
        const int skeletons = readInteger("spawn.skeleton", 0);
        const int dropQuantity = readInteger("drops.quantity", 1);
        const int entityCap = readInteger("world.entity_cap", 128);
        const int passiveEntityCap = readInteger("world.passive_cap", 24);
        const float playerSpeed = readNumber("player.speed", 1.0);
        const float playerJump = readNumber("player.jump", 1.0);
        const float daySpeed = readNumber("world.day_speed", 1.0);
        const float entitySpeed = readNumber("entity.speed", 1.0);
        const float crouchSpeed = readNumber("player.crouch_speed", 0.46);
        const float passiveSpeed = readNumber("entity.passive_speed", 1.0);
        const float hostileSpeed = readNumber("entity.hostile_speed", 1.0);
        const float fleeRadius = readNumber("entity.flee_radius", 6.0);
        const float alertRadius = readNumber("entity.alert_radius", 15.0);
        const float spawnRadius = readNumber("entity.spawn_radius", 1.8);
        const float pickupRadius = readNumber("drops.pickup_radius", 1.65);
        const float dropLifetime = readNumber("drops.lifetime", 300.0);
        const float miningSpeed = readNumber("mining.speed", 1.0);
        const float spawnInterval = readNumber("world.spawn_interval", 0.0);
        const float spawnDistance = readNumber("world.spawn_distance", 18.0);

        modSheepSpawns_ = std::clamp(modSheepSpawns_ + sheep, 0, 24);
        modCowSpawns_ = std::clamp(modCowSpawns_ + cows, 0, 24);
        modBirdSpawns_ = std::clamp(modBirdSpawns_ + birds, 0, 24);
        modPigSpawns_ = std::clamp(modPigSpawns_ + pigs, 0, 24);
        modRabbitSpawns_ = std::clamp(modRabbitSpawns_ + rabbits, 0, 16);
        modZombieSpawns_ = std::clamp(modZombieSpawns_ + zombies, 0, 8);
        modSkeletonSpawns_ = std::clamp(modSkeletonSpawns_ + skeletons, 0, 8);
        modPlayerSpeed_ = std::clamp(modPlayerSpeed_ * playerSpeed, 0.5f, 2.0f);
        modPlayerJump_ = std::clamp(modPlayerJump_ * playerJump, 0.75f, 1.5f);
        modCrouchSpeed_ = std::clamp(modCrouchSpeed_ * (crouchSpeed / 0.46f), 0.25f, 1.0f);
        modEntitySpeed_ = std::clamp(modEntitySpeed_ * entitySpeed, 0.5f, 2.0f);
        modPassiveEntitySpeed_ = std::clamp(modPassiveEntitySpeed_ * passiveSpeed, 0.5f, 2.0f);
        modHostileEntitySpeed_ = std::clamp(modHostileEntitySpeed_ * hostileSpeed, 0.5f, 2.0f);
        modFleeRadius_ = std::clamp(modFleeRadius_ * (fleeRadius / 6.0f), 2.0f, 16.0f);
        modAlertRadius_ = std::clamp(modAlertRadius_ * (alertRadius / 15.0f), 4.0f, 32.0f);
        modSpawnRadius_ = std::clamp(modSpawnRadius_ * (spawnRadius / 1.8f), 1.0f, 8.0f);
        modDaySpeed_ = std::clamp(modDaySpeed_ * daySpeed, 0.25f, 4.0f);
        modPickupRadius_ = std::clamp(modPickupRadius_ * (pickupRadius / 1.65f), 0.8f, 4.0f);
        modDropLifetime_ = std::clamp(modDropLifetime_ * (dropLifetime / 300.0f), 30.0f, 900.0f);
        modDropQuantity_ = std::clamp(modDropQuantity_ * dropQuantity, 1, 4);
        modMiningSpeed_ = std::clamp(modMiningSpeed_ * miningSpeed, 0.5f, 3.0f);
        modEntityCap_ = std::min(modEntityCap_, entityCap);
        if (spawnInterval > 0.0f)
            modSpawnInterval_ = modSpawnInterval_ <= 0.0f ? spawnInterval
                : std::min(modSpawnInterval_, spawnInterval);
        if (has("world.spawn_distance")) {
            modSpawnDistance_ = hasExplicitSpawnDistance
                ? std::min(modSpawnDistance_, spawnDistance) : spawnDistance;
            hasExplicitSpawnDistance = true;
        }
        if (has("world.passive_cap")) {
            modPassiveEntityCap_ = hasExplicitPassiveCap
                ? std::min(modPassiveEntityCap_, passiveEntityCap) : passiveEntityCap;
            hasExplicitPassiveCap = true;
        }
    }
}

bool Engine::ConsumeExitRequest() {
    return exitRequested_.exchange(false, std::memory_order_acq_rel);
}

void Engine::SetPlayerIdentity(std::string identity) {
    if (!ProtectionManager::ValidIdentity(identity)) identity = "local-device";
    pendingPlayerIdentity_ = identity;
    if (!ready_) playerIdentity_ = identity;
}

bool Engine::CanRemoteModifyBlockForIdentity(const std::string& identity, int x, int z) const {
    return ProtectionManager::ValidIdentity(identity) && protection_.CanBuild(identity, x, z);
}

void Engine::SetMultiplayerMode(bool enabled, int playerSlot) {
    pendingMultiplayerMode_ = enabled;
    pendingMultiplayerSlot_ = std::clamp(playerSlot, 0, 31);
    if (!ready_) {
        multiplayerMode_ = pendingMultiplayerMode_;
        multiplayerSlot_ = pendingMultiplayerSlot_;
    }
    remotePlayers_.clear();
    pendingBlockEdits_.clear();
}

void Engine::SetGraphicsOptions(int quality,int renderDistanceChunks,bool waterWaves,
                                 float fieldOfView,bool contactShadows,bool lodEnabled) {
    pendingGraphicsQuality_=std::clamp(quality,0,2);
    pendingRenderDistanceChunks_=std::clamp(renderDistanceChunks,2,16);
    pendingWaterWaves_=waterWaves;
    pendingFieldOfView_=std::clamp(fieldOfView,60.0f,100.0f);
    pendingContactShadows_=contactShadows;
    pendingLodEnabled_=lodEnabled;
    graphicsQuality_=pendingGraphicsQuality_;
    renderDistanceChunks_=pendingRenderDistanceChunks_;
    waterWaves_=pendingWaterWaves_;
    fieldOfView_=pendingFieldOfView_;
    contactShadows_=pendingContactShadows_;
    lodEnabled_=pendingLodEnabled_;
    if(ready_) {
        player_.SetContactShadows(contactShadows_);
        entities_.SetContactShadows(contactShadows_);
        world_.RequestGenerateAround(static_cast<int>(std::floor(player_.position.x)),
                                     static_cast<int>(std::floor(player_.position.z)),
                                     renderDistanceChunks_,
                                     player_.Forward().x, player_.Forward().z);
        RebuildWorldMesh();
        UploadWorldMesh();
        UploadTransparentWorldMesh();
        RebuildEntityMesh();
        UploadEntityMesh();
    }
}

void Engine::SetShaderOptions(bool lavaAnimations, bool leafWind, float leafWindStrength) {
    lavaAnimations_ = lavaAnimations;
    leafWind_ = leafWind;
    leafWindStrength_ = std::clamp(leafWindStrength, 0.0f, 0.12f);
}

void Engine::SetLightingOptions(float exposure, int toneMapping) {
    lightingExposure_ = std::isfinite(exposure) ? std::clamp(exposure, 0.65f, 1.50f) : 1.0f;
    lightingToneMapping_ = std::clamp(toneMapping, 0, 2);
}

void Engine::SetTargetFps(int fps) {
    targetFps_ = (fps == 30 || fps == 60 || fps == 120) ? fps : 0;
    const std::string label = targetFps_ == 0 ? "unlimited" : std::to_string(targetFps_);
    ENGINE_LOGI("Frame-rate limit set to %s", label.c_str());
}

void Engine::SetParticleOptions(bool enabled, int quality) {
    surfaceParticlesEnabled_ = enabled;
    particleQuality_ = std::clamp(quality, 0, 2);
    if (!surfaceParticlesEnabled_) surfaceParticles_.clear();
}

void Engine::SetInputOptions(float sensitivityX, float sensitivityY, float joystickDeadzone, bool invertLookY, bool leftHanded, int controlMode, bool autoJump) {
    pendingLookSensitivityX_ = std::clamp(sensitivityX, 0.35f, 1.50f);
    pendingLookSensitivityY_ = std::clamp(sensitivityY, 0.35f, 1.50f);
    pendingJoystickDeadzone_ = std::clamp(joystickDeadzone, 0.05f, 0.30f);
    pendingInvertLookY_ = invertLookY;
    pendingLeftHandedControls_ = leftHanded;
    lookSensitivityX_ = pendingLookSensitivityX_;
    lookSensitivityY_ = pendingLookSensitivityY_;
    invertLookY_ = pendingInvertLookY_;
    leftHandedControls_ = pendingLeftHandedControls_;
    // Keep the legacy argument for old preferences; the visible scheme is now one D-pad.
    controlMode_ = 0;
    pendingAutoJump_ = autoJump;
    autoJump_ = autoJump;
    if (!autoJump_) autoJumpCooldown_ = 0.0f;
    ui_.SetLeftHanded(leftHandedControls_);
    ui_.SetControlMode(controlMode_);
}

void Engine::SetHudOptions(bool showStats) {
    pendingShowHudStats_ = showStats;
    showHudStats_ = showStats;
    ui_.SetStatusVisible(showHudStats_);
}

void Engine::SetHudControlLayout(const std::array<float, 12>& values) {
    for (std::size_t i = 0; i < values.size(); ++i) {
        const float value = std::isfinite(values[i]) ? values[i] : 0.0f;
        hudControlLayout_[i] = std::clamp(value, 0.0f, 1.0f);
    }
    ui_.SetHudControlLayout(hudControlLayout_);
}

void Engine::SetMinimapShape(int shape) {
    minimapShape_ = std::clamp(shape, 0, 1);
    ui_.SetMinimapShape(minimapShape_);
}

void Engine::SetAnimationOptions(int quality, bool enabled) {
    pendingAnimationQuality_ = std::clamp(quality, 0, 2);
    pendingAnimationsEnabled_ = enabled;
    animationQuality_ = pendingAnimationQuality_;
    animationsEnabled_ = pendingAnimationsEnabled_;
    player_.SetAnimationOptions(static_cast<std::uint8_t>(animationQuality_), animationsEnabled_);
    entities_.SetAnimationOptions(static_cast<std::uint8_t>(animationQuality_), animationsEnabled_);
    if (ready_) {
        RebuildEntityMesh();
        UploadEntityMesh();
    }
}

void Engine::SetAvatarAppearance(const int* values,std::size_t count) {
    if(values==nullptr||count<avatarAppearance_.size())return;
    for(std::size_t i=0;i<avatarAppearance_.size();++i)
        avatarAppearance_[i]=std::clamp(values[i],0,5);
    player_.SetAppearance(avatarAppearance_);
    if(ready_) {
        RebuildEntityMesh();
        UploadEntityMesh();
    }
}

void Engine::GetPlayerState(float output[6]) const {
    if (output == nullptr) return;
    output[0] = player_.position.x;
    output[1] = player_.position.y;
    output[2] = player_.position.z;
    output[3] = player_.yaw;
    output[4] = player_.movementX;
    output[5] = player_.movementY;
}

void Engine::SetRemotePlayers(const float* values, std::size_t floatCount) {
    if (values == nullptr || floatCount < 6u) {
        remotePlayers_.clear();
        return;
    }
    const std::size_t count = std::min<std::size_t>(floatCount - (floatCount % 6u), static_cast<std::size_t>(42u));
    remotePlayers_.assign(values, values + count);
}

void Engine::ApplyRemoteBlockEdits(const int* values, std::size_t valueCount) {
    if (values == nullptr || valueCount < 4u) return;
    bool changed = false;
    for (std::size_t i = 0; i + 3u < valueCount; i += 4u) {
        const int x = values[i], y = values[i + 1u], z = values[i + 2u], id = values[i + 3u];
        if (id < 0 || id > 65535 ||
            GetBlockDefinition(static_cast<BlockId>(id)) == nullptr) continue;
        const BlockId previous = world_.GetBlock(x, y, z);
        if (world_.SetBlock(x, y, z, static_cast<BlockId>(id))) {
            changed = true;
            if (multiplayerMode_ && multiplayerSlot_ == 0 && id == static_cast<int>(BlockId::Air)
                    && previous != BlockId::Air) {
                const BlockDefinition* definition = GetBlockDefinition(previous);
                if (definition != nullptr && definition->dropId > 0u) {
                    droppedItems_.Spawn({static_cast<float>(x) + 0.5f,
                                         static_cast<float>(y) + 0.55f,
                                         static_cast<float>(z) + 0.5f},
                                        definition->dropId, 1u);
                }
            }
        }
    }
    if (changed && ready_) {
        RebuildWorldMesh();
        UploadWorldMesh();
        UploadTransparentWorldMesh();
    }
}

std::vector<int> Engine::ConsumeLocalBlockEdits() {
    std::vector<int> result;
    result.swap(pendingBlockEdits_);
    return result;
}

} // namespace minefade
