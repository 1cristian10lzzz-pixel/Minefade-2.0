#pragma once

#include <RmlUi/Core.h>
#include <GLES3/gl3.h>

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace minefade {

class RmlUiOpenGLES final : public Rml::RenderInterface {
public:
    RmlUiOpenGLES() = default;
    ~RmlUiOpenGLES() override;

    bool Initialise();
    void Shutdown();
    void SetViewport(int width, int height);
    void SetBlockAtlas(const std::uint8_t* pixels, std::size_t bytes, int width, int height);
    void SetMinimapPixels(const std::uint8_t* pixels, std::size_t bytes, int width, int height);
    using ModTextureLoader = std::function<bool(const std::string&, std::vector<std::uint8_t>&, int&, int&)>;
    void SetModTextureLoader(ModTextureLoader loader) { modTextureLoader_ = std::move(loader); }
    const std::string& LastError() const { return lastError_; }

    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
                                                Rml::Span<const int> indices) override;
    void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
                        Rml::TextureHandle texture) override;
    void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override;
    Rml::TextureHandle LoadTexture(Rml::Vector2i& textureDimensions, const Rml::String& source) override;
    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source,
                                       Rml::Vector2i sourceDimensions) override;
    void ReleaseTexture(Rml::TextureHandle texture) override;
    void EnableScissorRegion(bool enable) override;
    void SetScissorRegion(Rml::Rectanglei region) override;

private:
    struct Geometry {
        GLuint vao{0};
        GLuint vbo{0};
        GLuint ebo{0};
        GLsizei indexCount{0};
    };

    struct TextureResource {
        GLuint object{0};
        std::size_t references{1};
        std::string cacheKey;
    };

    GLuint CompileShader(GLenum type, const char* source);
    void ReleaseGeometryObject(Geometry& geometry);
    Rml::TextureHandle CreateTexture(Rml::Span<const Rml::byte> source,
                                     Rml::Vector2i sourceDimensions, GLint filter);

    GLuint program_{0};
    GLint viewportLocation_{-1};
    GLint translationLocation_{-1};
    GLint texturedLocation_{-1};
    GLint samplerLocation_{-1};
    int width_{1};
    int height_{1};
    bool scissorEnabled_{false};
    std::uintptr_t nextGeometry_{1};
    std::uintptr_t nextTexture_{1};
    std::unordered_map<std::uintptr_t, Geometry> geometries_;
    std::unordered_map<std::uintptr_t, TextureResource> textures_;
    std::unordered_map<std::string, std::uintptr_t> textureCache_;
    std::vector<std::uint8_t> blockAtlasPixels_;
    std::vector<std::uint8_t> minimapPixels_;
    std::uintptr_t minimapTextureId_{0};
    int minimapWidth_{32};
    int minimapHeight_{32};
    ModTextureLoader modTextureLoader_;
    std::string lastError_;
    int blockAtlasWidth_{0};
    int blockAtlasHeight_{0};
    std::uint64_t blockAtlasVersion_{0};
};

} // namespace minefade
