// Pictures drawn through a shader of their owner's on OpenGL 3.3 and ES 3.0 (imlui.image.shader_picture).
//
// A draw callback puts the shader's program, its uniforms and the planes after the first in place of what ImGui's
// backend has set; the first plane is the draw command's texture, which the backend binds itself. ImGui's callback that
// resets the state undoes it.
module;

#include <SDL3/SDL.h>
#if defined(__ANDROID__) || defined(__EMSCRIPTEN__)
#include <GLES3/gl3.h>
#if !defined(APIENTRY)
#define APIENTRY GL_APIENTRY
#endif
// Core in no ES 3.0: 16 bits a channel are half floats there (deepTextures).
#define GL_R16 0x822A
#define GL_RG16 0x822C
#else
#include <SDL3/SDL_opengl.h>
#endif
#include "imgui.h"

export module imlui.platform.opengl_shader_pictures;

import std;

import imlui.diag.cache_registry;
import imlui.image.shader_picture;
import imlui.log;

export namespace imlui::platform {

class OpenGLShaderPictures final : public ShaderPictures {
public:
    /// With the context current, as for every other call, and for good.
    OpenGLShaderPictures();
    ~OpenGLShaderPictures() override;
    OpenGLShaderPictures(const OpenGLShaderPictures&) = delete;
    OpenGLShaderPictures& operator=(const OpenGLShaderPictures&) = delete;
    OpenGLShaderPictures(OpenGLShaderPictures&&) = delete;
    OpenGLShaderPictures& operator=(OpenGLShaderPictures&&) = delete;

    [[nodiscard]] std::unique_ptr<ShaderPicture> make(const PictureShader& shader,
                                                      std::span<const PlaneFormat> planes) override;
    /// As a frame starts: what went in the one before is let go.
    void newFrame();

    struct State;
    struct Program;

private:
    [[nodiscard]] const Program* programOf(const PictureShader& shader);

    std::shared_ptr<State> m_state; ///< the pictures' too, weakly
    diag::CacheRegistration m_registration;
};

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace {

/// It has textures of 16 bits a channel that filter; half floats filter everywhere (toHalfFloats()).
#if defined(__ANDROID__) || defined(__EMSCRIPTEN__)
constexpr bool deepTextures = false;
constexpr const char* shaderFront = "#version 300 es\nprecision highp float;\nprecision highp sampler2D;\n";
#else
constexpr bool deepTextures = true;
constexpr const char* shaderFront = "#version 330\n";
#endif

constexpr const char* planeVertexShader = R"(uniform vec4 P;
in vec2 position;
in vec2 at;
in vec4 color;
out vec4 tint;
out vec2 uv;
void main() {
tint = color;
uv = at;
gl_Position = vec4(position * P.xy + P.zw, 0.0, 1.0);
})";

struct ShaderGl {
    void(APIENTRY* activeTexture)(GLenum) = nullptr;
    void(APIENTRY* attachShader)(GLuint, GLuint) = nullptr;
    void(APIENTRY* bindAttribLocation)(GLuint, GLuint, const char*) = nullptr;
    void(APIENTRY* bindTexture)(GLenum, GLuint) = nullptr;
    void(APIENTRY* compileShader)(GLuint) = nullptr;
    GLuint(APIENTRY* createProgram)() = nullptr;
    GLuint(APIENTRY* createShader)(GLenum) = nullptr;
    void(APIENTRY* deleteProgram)(GLuint) = nullptr;
    void(APIENTRY* deleteShader)(GLuint) = nullptr;
    void(APIENTRY* deleteTextures)(GLsizei, const GLuint*) = nullptr;
    void(APIENTRY* enableVertexAttribArray)(GLuint) = nullptr;
    void(APIENTRY* genTextures)(GLsizei, GLuint*) = nullptr;
    GLenum(APIENTRY* getError)() = nullptr;
    void(APIENTRY* getProgramInfoLog)(GLuint, GLsizei, GLsizei*, char*) = nullptr;
    void(APIENTRY* getProgramiv)(GLuint, GLenum, GLint*) = nullptr;
    void(APIENTRY* getShaderInfoLog)(GLuint, GLsizei, GLsizei*, char*) = nullptr;
    GLint(APIENTRY* getUniformLocation)(GLuint, const char*) = nullptr;
    void(APIENTRY* linkProgram)(GLuint) = nullptr;
    void(APIENTRY* pixelStorei)(GLenum, GLint) = nullptr;
    void(APIENTRY* shaderSource)(GLuint, GLsizei, const char* const*, const GLint*) = nullptr;
    void(APIENTRY* texImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*) = nullptr;
    void(APIENTRY* texParameteri)(GLenum, GLenum, GLint) = nullptr;
    void(APIENTRY* texSubImage2D)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*) = nullptr;
    void(APIENTRY* uniform1i)(GLint, GLint) = nullptr;
    void(APIENTRY* uniform4fv)(GLint, GLsizei, const GLfloat*) = nullptr;
    void(APIENTRY* useProgram)(GLuint) = nullptr;
    void(APIENTRY* vertexAttribPointer)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*) = nullptr;

    /// False when the driver lacks one.
    bool load();
};

bool ShaderGl::load() {
    bool all = true;
    const auto find = [&](auto& entry, const char* name) {
        entry = reinterpret_cast<std::remove_reference_t<decltype(entry)>>(SDL_GL_GetProcAddress(name));
        all = all && entry;
    };
    find(activeTexture, "glActiveTexture");
    find(attachShader, "glAttachShader");
    find(bindAttribLocation, "glBindAttribLocation");
    find(bindTexture, "glBindTexture");
    find(compileShader, "glCompileShader");
    find(createProgram, "glCreateProgram");
    find(createShader, "glCreateShader");
    find(deleteProgram, "glDeleteProgram");
    find(deleteShader, "glDeleteShader");
    find(deleteTextures, "glDeleteTextures");
    find(enableVertexAttribArray, "glEnableVertexAttribArray");
    find(genTextures, "glGenTextures");
    find(getError, "glGetError");
    find(getProgramInfoLog, "glGetProgramInfoLog");
    find(getProgramiv, "glGetProgramiv");
    find(getShaderInfoLog, "glGetShaderInfoLog");
    find(getUniformLocation, "glGetUniformLocation");
    find(linkProgram, "glLinkProgram");
    find(pixelStorei, "glPixelStorei");
    find(shaderSource, "glShaderSource");
    find(texImage2D, "glTexImage2D");
    find(texParameteri, "glTexParameteri");
    find(texSubImage2D, "glTexSubImage2D");
    find(uniform1i, "glUniform1i");
    find(uniform4fv, "glUniform4fv");
    find(useProgram, "glUseProgram");
    find(vertexAttribPointer, "glVertexAttribPointer");
    return all;
}

/// What a picture has in the context.
struct GlPlanes {
    std::vector<PlaneFormat> formats;
    std::vector<GLuint> textures;
    std::vector<std::uint8_t> halves; ///< a plane's samples on their way, where they aren't uploaded as they are
    bool gone = false;                ///< its picture is
};

GLenum glLayout(const PlaneFormat& plane) { return plane.channels == 2 ? GL_RG : GL_RED; }
GLenum glType(const PlaneFormat& plane) {
    if (plane.bytes == 2) return deepTextures ? GL_UNSIGNED_SHORT : GL_HALF_FLOAT;
    return GL_UNSIGNED_BYTE;
}
GLint glFormat(const PlaneFormat& plane) {
    if (plane.bytes == 2 && !deepTextures) return plane.channels == 2 ? GL_RG16F : GL_R16F;
    if (plane.bytes == 2) return plane.channels == 2 ? GL_RG16 : GL_R16;
    return plane.channels == 2 ? GL_RG8 : GL_R8;
}

} // namespace

struct OpenGLShaderPictures::Program {
    const PictureShader* shader = nullptr;
    GLuint name = 0;
    GLint place = -1; ///< of the vertices' scale and offset
    GLint constants = -1;
};

struct OpenGLShaderPictures::State {
    ShaderGl gl;
    bool usable = false;
    std::vector<std::unique_ptr<Program>> programs;
    std::vector<std::unique_ptr<GlPlanes>> planes;

    void release(const GlPlanes& p) const {
        gl.deleteTextures(static_cast<GLsizei>(p.textures.size()), p.textures.data());
    }
};

namespace {

/// What a draw callback is given, copied into the draw list.
struct GlShaderDraw {
    const OpenGLShaderPictures::State* state = nullptr;
    const OpenGLShaderPictures::Program* program = nullptr;
    std::array<GLuint, ShaderPicture::mostPlanes - 1> textures{}; ///< after the first
    int count = 0;                                                ///< of `textures`
    ShaderPicture::Constants constants{};
};

/// The window's that `list` is drawn in.
const ImDrawData* drawDataOf(const ImDrawList* list) {
    for (const ImGuiViewport* viewport : ImGui::GetPlatformIO().Viewports)
        if (viewport->DrawData && viewport->DrawData->CmdLists.contains(const_cast<ImDrawList*>(list)))
            return viewport->DrawData;
    return ImGui::GetDrawData();
}

void bindGlShader(const ImDrawList* list, const ImDrawCmd* command) {
    GlShaderDraw draw;
    std::memcpy(&draw, command->UserCallbackData, sizeof draw); // not aligned there
    const ShaderGl& gl = draw.state->gl;
    const ImDrawData& data = *drawDataOf(list);
    const float across = 2.0f / data.DisplaySize.x;
    const float down = -2.0f / data.DisplaySize.y;
    const std::array<float, 4> place{across, down, -1.0f - data.DisplayPos.x * across, 1.0f - data.DisplayPos.y * down};
    gl.useProgram(draw.program->name);
    gl.uniform4fv(draw.program->place, 1, place.data());
    gl.uniform4fv(draw.program->constants, static_cast<GLsizei>(draw.constants.size()), draw.constants.front().data());
    // The backend's buffers are bound; its attributes are where the driver put them in its own program.
    const auto attribute = [&](GLuint index, GLint size, GLenum type, GLboolean normalized, std::size_t offset) {
        gl.enableVertexAttribArray(index);
        gl.vertexAttribPointer(index, size, type, normalized, sizeof(ImDrawVert),
                               reinterpret_cast<const void*>(offset));
    };
    attribute(0, 2, GL_FLOAT, GL_FALSE, offsetof(ImDrawVert, pos));
    attribute(1, 2, GL_FLOAT, GL_FALSE, offsetof(ImDrawVert, uv));
    attribute(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, offsetof(ImDrawVert, col));
    for (int i = 0; i < draw.count; ++i) {
        gl.activeTexture(static_cast<GLenum>(GL_TEXTURE1 + i));
        gl.bindTexture(GL_TEXTURE_2D, draw.textures[static_cast<std::size_t>(i)]);
    }
    gl.activeTexture(GL_TEXTURE0); // where the backend binds the first
}

class GlShaderPicture final : public ShaderPicture {
public:
    GlShaderPicture(std::weak_ptr<OpenGLShaderPictures::State> state, GlPlanes& planes, GlShaderDraw draw)
        : m_state{std::move(state)}, m_planes{&planes}, m_draw{draw} {}
    ~GlShaderPicture() override {
        if (alive()) m_planes->gone = true;
    }
    GlShaderPicture(const GlShaderPicture&) = delete;
    GlShaderPicture& operator=(const GlShaderPicture&) = delete;
    GlShaderPicture(GlShaderPicture&&) = delete;
    GlShaderPicture& operator=(GlShaderPicture&&) = delete;

    [[nodiscard]] bool alive() const override { return !m_state.expired(); }
    [[nodiscard]] bool update(std::span<const std::uint8_t> pixels) override;
    [[nodiscard]] ImTextureRef texture() const override { return {ImTextureID{m_planes->textures.front()}}; }
    void begin(ImDrawList& list, const Constants& constants) const override {
        GlShaderDraw draw = m_draw;
        draw.constants = constants;
        list.AddCallback(&bindGlShader, &draw, sizeof draw);
    }

private:
    std::weak_ptr<OpenGLShaderPictures::State> m_state;
    GlPlanes* m_planes; ///< the state's
    GlShaderDraw m_draw;
};

bool GlShaderPicture::update(std::span<const std::uint8_t> pixels) {
    const auto state = m_state.lock();
    if (!state) return false;
    const ShaderGl& gl = state->gl;
    gl.pixelStorei(GL_UNPACK_ALIGNMENT, 1);
    gl.pixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    for (std::size_t i = 0; i < m_planes->textures.size(); ++i) {
        const PlaneFormat& plane = m_planes->formats[i];
        const std::uint8_t* samples = pixels.data();
        if (plane.bytes == 2 && !deepTextures) {
            m_planes->halves.resize(std::max(m_planes->halves.size(), plane.size()));
            toHalfFloats(pixels.first(plane.size()), m_planes->halves);
            samples = m_planes->halves.data();
        }
        gl.bindTexture(GL_TEXTURE_2D, m_planes->textures[i]);
        gl.texSubImage2D(GL_TEXTURE_2D, 0, 0, 0, plane.width, plane.height, glLayout(plane), glType(plane), samples);
        pixels = pixels.subspan(plane.size());
    }
    gl.bindTexture(GL_TEXTURE_2D, 0);
    gl.pixelStorei(GL_UNPACK_ALIGNMENT, 4);
    return true;
}

} // namespace

OpenGLShaderPictures::OpenGLShaderPictures()
    : m_state{std::make_shared<State>()}, m_registration{"image.shader_pictures", diag::Bound::ownedByElement(),
                                                         [state = m_state.get()](const diag::CacheContext&) {
                                                             return diag::CacheSize{.entries = state->planes.size()};
                                                         }} {
    m_state->usable = m_state->gl.load();
}

OpenGLShaderPictures::~OpenGLShaderPictures() {
    for (const auto& planes : m_state->planes)
        m_state->release(*planes);
    for (const auto& program : m_state->programs)
        m_state->gl.deleteProgram(program->name);
}

void OpenGLShaderPictures::newFrame() {
    std::erase_if(m_state->planes, [&](const std::unique_ptr<GlPlanes>& planes) {
        if (planes->gone) m_state->release(*planes);
        return planes->gone;
    });
}

std::unique_ptr<ShaderPicture> OpenGLShaderPictures::make(const PictureShader& shader,
                                                          std::span<const PlaneFormat> planes) {
    State& state = *m_state;
    if (!state.usable || shader.glsl.empty()) return nullptr;
    const Program* const program = programOf(shader);
    if (!program) return nullptr;
    const ShaderGl& gl = state.gl;
    auto made = std::make_unique<GlPlanes>();
    made->formats.assign(planes.begin(), planes.end());
    made->textures.resize(planes.size());
    gl.genTextures(static_cast<GLsizei>(planes.size()), made->textures.data());
    while (gl.getError() != GL_NO_ERROR) {} // someone else's
    for (std::size_t i = 0; i < planes.size(); ++i) {
        const PlaneFormat& plane = planes[i];
        gl.bindTexture(GL_TEXTURE_2D, made->textures[i]);
        gl.texImage2D(GL_TEXTURE_2D, 0, glFormat(plane), plane.width, plane.height, 0, glLayout(plane), glType(plane),
                      nullptr);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    gl.bindTexture(GL_TEXTURE_2D, 0);
    if (const GLenum error = gl.getError(); error != GL_NO_ERROR) {
        log::warn("a picture's shader: no textures of {} x {}: OpenGL's error 0x{:X}", planes.front().width,
                  planes.front().height, error);
        state.release(*made);
        return nullptr;
    }
    GlShaderDraw draw{.state = &state, .program = program, .count = shader.textures - 1};
    for (std::size_t i = 0; i < static_cast<std::size_t>(draw.count); ++i) // every place of the shader's has one
        draw.textures[i] = made->textures[std::min(i + 1, made->textures.size() - 1)];
    state.planes.push_back(std::move(made));
    return std::make_unique<GlShaderPicture>(m_state, *state.planes.back(), draw);
}

const OpenGLShaderPictures::Program* OpenGLShaderPictures::programOf(const PictureShader& shader) {
    State& state = *m_state;
    for (const auto& known : state.programs)
        if (known->shader == &shader) return known.get();
    const ShaderGl& gl = state.gl;
    const GLuint name = gl.createProgram();
    std::array<char, 1024> message{};
    const auto add = [&](GLenum kind, std::string_view text) {
        const GLuint part = gl.createShader(kind);
        const std::array<const char*, 2> texts{shaderFront, text.data()};
        const std::array<GLint, 2> lengths{-1, static_cast<GLint>(text.size())};
        gl.shaderSource(part, static_cast<GLsizei>(texts.size()), texts.data(), lengths.data());
        gl.compileShader(part);
        gl.attachShader(name, part);
        if (message.front() == '\0') gl.getShaderInfoLog(part, message.size(), nullptr, message.data());
        gl.deleteShader(part); // with the program
    };
    add(GL_VERTEX_SHADER, planeVertexShader);
    const std::vector<std::uint8_t> glsl = shaderCode(shader.glsl);
    add(GL_FRAGMENT_SHADER, {reinterpret_cast<const char*>(glsl.data()), glsl.size()});
    gl.bindAttribLocation(name, 0, "position");
    gl.bindAttribLocation(name, 1, "at");
    gl.bindAttribLocation(name, 2, "color");
    gl.linkProgram(name);
    GLint linked = 0;
    gl.getProgramiv(name, GL_LINK_STATUS, &linked);
    if (!linked) {
        if (message.front() == '\0') gl.getProgramInfoLog(name, message.size(), nullptr, message.data());
        log::warn("a picture's shader: the {} one doesn't compile: {}", shader.name, message.data());
        gl.deleteProgram(name);
        return nullptr;
    }
    gl.useProgram(name); // ImGui's backend sets its own before it draws
    for (int i = 0; i < shader.textures; ++i)
        gl.uniform1i(gl.getUniformLocation(name, std::format("T{}", i).c_str()), i);
    gl.useProgram(0);
    state.programs.push_back(std::make_unique<Program>(Program{.shader = &shader,
                                                               .name = name,
                                                               .place = gl.getUniformLocation(name, "P"),
                                                               .constants = gl.getUniformLocation(name, "C")}));
    return state.programs.back().get();
}

} // namespace imlui::platform