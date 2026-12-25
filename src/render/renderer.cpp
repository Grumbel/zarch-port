// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "render/renderer.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace render {

namespace {

constexpr float SCREEN_W = 320, SCREEN_H = 256;
// The game's camera, in pixels: focal length, and what is straight ahead.
constexpr float FOCAL = 256, CENTER_X = 160, CENTER_Y = 80;
constexpr float NEAR = 1, FAR = 400;
constexpr float FADE = 0.25f;  // the part of a longer view that ends in darkness

// A quad; `at` goes from (0, 0) at the top left to (1, 1).
constexpr char PICTURE_VERTEX[] = R"(
uniform vec4 place;  // left, top, width, height in clip space
out vec2 at;
void main() {
  at = vec2(gl_VertexID & 1, gl_VertexID >> 1);
  gl_Position = vec4(place.xy + at * place.zw, 0.0, 1.0);
})";

constexpr char PICTURE_FRAGMENT[] = R"(
uniform sampler2D image;
uniform bool smooth_pixels;  // or only their edges
in vec2 at;
out vec4 color;
vec4 texel(ivec2 p) {
  vec4 t = texelFetch(image, clamp(p, ivec2(0), textureSize(image, 0) - 1), 0);
  return vec4(t.bgr * t.a, t.a);
}
void main() {
  vec2 p = at * vec2(textureSize(image, 0)) - 0.5;
  ivec2 i = ivec2(floor(p));
  vec2 f = p - floor(p);
  if (!smooth_pixels) f = clamp((f - 0.5) / max(fwidth(p), vec2(1e-4)) + 0.5, 0.0, 1.0);
  color = mix(mix(texel(i), texel(i + ivec2(1, 0)), f.x), mix(texel(i + ivec2(0, 1)), texel(i + ivec2(1, 1)), f.x), f.y);
})";

constexpr char MESH_VERTEX[] = R"(
layout(location = 0) in vec4 vertex;
layout(location = 1) in vec4 vertex_color;
uniform vec4 projection;  // scale and offset of x / z and y / z
uniform vec2 depth;
uniform vec2 fade;  // where it gets dark: begin, end
flat out vec4 shade;
out float light;
void main() {
  shade = vertex_color;
  light = 1.0 - clamp((vertex.z - fade.x) / (fade.y - fade.x), 0.0, 1.0);
  float z = vertex.z * (1.0 - 0.0015 * vertex.w);  // the layers
  gl_Position = vec4(vertex.xy * projection.xy + vertex.z * projection.zw, (z * depth.x + depth.y) / z * vertex.z, vertex.z);
})";

constexpr char MESH_FRAGMENT[] = R"(
flat in vec4 shade;
in float light;
out vec4 color;
void main() { color = vec4(shade.rgb * light, 1.0); })";

}  // namespace

// Everything is loaded by name, as OpenGL and OpenGL ES are in different libraries.
#define GL_FUNCTIONS(F) \
  F(PFNGLCREATESHADERPROC, CreateShader) F(PFNGLSHADERSOURCEPROC, ShaderSource) F(PFNGLCOMPILESHADERPROC, CompileShader) \
  F(PFNGLGETSHADERIVPROC, GetShaderiv) F(PFNGLGETSHADERINFOLOGPROC, GetShaderInfoLog) F(PFNGLDELETESHADERPROC, DeleteShader) \
  F(PFNGLCREATEPROGRAMPROC, CreateProgram) F(PFNGLATTACHSHADERPROC, AttachShader) F(PFNGLLINKPROGRAMPROC, LinkProgram) \
  F(PFNGLGETPROGRAMIVPROC, GetProgramiv) F(PFNGLGETPROGRAMINFOLOGPROC, GetProgramInfoLog) F(PFNGLDELETEPROGRAMPROC, DeleteProgram) \
  F(PFNGLUSEPROGRAMPROC, UseProgram) F(PFNGLGETUNIFORMLOCATIONPROC, GetUniformLocation) F(PFNGLUNIFORM1IPROC, Uniform1i) \
  F(PFNGLUNIFORM2FPROC, Uniform2f) F(PFNGLUNIFORM4FPROC, Uniform4f) \
  F(PFNGLGENVERTEXARRAYSPROC, GenVertexArrays) F(PFNGLBINDVERTEXARRAYPROC, BindVertexArray) F(PFNGLDELETEVERTEXARRAYSPROC, DeleteVertexArrays) \
  F(PFNGLGENBUFFERSPROC, GenBuffers) F(PFNGLBINDBUFFERPROC, BindBuffer) F(PFNGLBUFFERDATAPROC, BufferData) F(PFNGLDELETEBUFFERSPROC, DeleteBuffers) \
  F(PFNGLVERTEXATTRIBPOINTERPROC, VertexAttribPointer) F(PFNGLENABLEVERTEXATTRIBARRAYPROC, EnableVertexAttribArray)
#define GL_1_FUNCTIONS(F) \
  F(GenTextures) F(BindTexture) F(TexImage2D) F(TexParameteri) F(DeleteTextures) F(Viewport) F(Enable) F(Disable) F(DepthFunc) \
  F(ClearColor) F(Clear) F(BlendFunc) F(DrawArrays) F(ReadPixels) F(PixelStorei) F(GetError)

struct Renderer::Gl {
#define DECLARE(type, name) type name = nullptr;
#define DECLARE_1(name) decltype(&::gl##name) name = nullptr;
  GL_FUNCTIONS(DECLARE)
  GL_1_FUNCTIONS(DECLARE_1)
#undef DECLARE
#undef DECLARE_1
  GLuint picture = 0, mesh = 0, texture = 0, vao = 0, vbo = 0;
  std::string error;

  bool load() {
#define LOAD(type, name) if (!(name = reinterpret_cast<type>(SDL_GL_GetProcAddress("gl" #name)))) return false;
#define LOAD_1(name) if (!(name = reinterpret_cast<decltype(name)>(SDL_GL_GetProcAddress("gl" #name)))) return false;
    GL_FUNCTIONS(LOAD)
    GL_1_FUNCTIONS(LOAD_1)
#undef LOAD
#undef LOAD_1
    return true;
  }

  GLuint compile(GLenum kind, const char* source) {
    int profile = 0;
    SDL_GL_GetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, &profile);
    const char* header = profile == SDL_GL_CONTEXT_PROFILE_ES ? "#version 300 es\nprecision highp float;\nprecision highp int;\n" : "#version 330 core\n";
    const char* parts[] = {header, source};
    const GLuint shader = CreateShader(kind);
    ShaderSource(shader, 2, parts, nullptr);
    CompileShader(shader);
    GLint ok = 0;
    GetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
      char log[1024] = "";
      GetShaderInfoLog(shader, sizeof log, nullptr, log);
      error += log;
    }
    return shader;
  }

  GLuint link(const char* vertex, const char* fragment) {
    const GLuint program = CreateProgram();
    for (const GLuint shader : {compile(GL_VERTEX_SHADER, vertex), compile(GL_FRAGMENT_SHADER, fragment)}) {
      AttachShader(program, shader);
      DeleteShader(shader);  // when the program is
    }
    LinkProgram(program);
    GLint ok = 0;
    GetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
      char log[1024] = "";
      GetProgramInfoLog(program, sizeof log, nullptr, log);
      error += log;
    }
    return program;
  }

  GLint at(GLuint program, const char* name) const { return GetUniformLocation(program, name); }
};

Renderer::Renderer() : gl_(std::make_unique<Gl>()) {}

Renderer::~Renderer() {
  if (!gl_->vbo) return;
  gl_->DeleteProgram(gl_->picture);
  gl_->DeleteProgram(gl_->mesh);
  gl_->DeleteTextures(1, &gl_->texture);
  gl_->DeleteBuffers(1, &gl_->vbo);
  gl_->DeleteVertexArrays(1, &gl_->vao);
}

std::string Renderer::init() {
  Gl& gl = *gl_;
  if (!gl.load()) return "functions of OpenGL are missing";
  gl.picture = gl.link(PICTURE_VERTEX, PICTURE_FRAGMENT);
  gl.mesh = gl.link(MESH_VERTEX, MESH_FRAGMENT);
  gl.GenTextures(1, &gl.texture);
  gl.BindTexture(GL_TEXTURE_2D, gl.texture);
  gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  gl.GenVertexArrays(1, &gl.vao);
  gl.BindVertexArray(gl.vao);
  gl.GenBuffers(1, &gl.vbo);
  gl.BindBuffer(GL_ARRAY_BUFFER, gl.vbo);
  gl.VertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
  gl.VertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vertex), reinterpret_cast<const void*>(offsetof(Vertex, color)));
  gl.EnableVertexAttribArray(0);
  gl.EnableVertexAttribArray(1);
  if (gl.error.empty() && gl.GetError() != GL_NO_ERROR) return "OpenGL reports an error";
  return gl.error;
}

void Renderer::draw(const Picture& picture, int width, int height) {
  Gl& gl = *gl_;
  if (width <= 0 || height <= 0) return;
  const float w = float(width), h = float(height), scale = std::min(w / SCREEN_W, h / SCREEN_H);
  const float left = (w - SCREEN_W * scale) / 2, top = (h - SCREEN_H * scale) / 2;
  gl.Viewport(0, 0, width, height);
  gl.ClearColor(0, 0, 0, 1);
  gl.Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

  if (picture.scene) {
    Extent extent;
    float fade_start = FAR, fade_end = 2 * FAR;
    if (picture.rows > 9) {
      extent.far_edge = extent.near_edge + float(picture.rows);
      extent.near_edge = 4;  // below the screen
      extent.spread = w / 2 / (FOCAL * scale);
      extent.side = extent.spread * extent.far_edge + 2;
      fade_end = extent.far_edge;
      fade_start = std::max(18.0f, fade_end * (1 - FADE));
    }
    build(*picture.scene, *picture.world, extent, mesh_);
    gl.Enable(GL_DEPTH_TEST);
    gl.DepthFunc(GL_LEQUAL);
    gl.UseProgram(gl.mesh);
    gl.Uniform4f(gl.at(gl.mesh, "projection"), 2 * FOCAL * scale / w, -2 * FOCAL * scale / h, 2 * (left + CENTER_X * scale) / w - 1,
                 1 - 2 * (top + CENTER_Y * scale) / h);
    gl.Uniform2f(gl.at(gl.mesh, "fade"), fade_start, fade_end);
    gl.Uniform2f(gl.at(gl.mesh, "depth"), (FAR + NEAR) / (FAR - NEAR), -2 * FAR * NEAR / (FAR - NEAR));
    gl.BufferData(GL_ARRAY_BUFFER, GLsizeiptr(mesh_.size() * sizeof(Vertex)), mesh_.data(), GL_STREAM_DRAW);
    gl.DrawArrays(GL_TRIANGLES, 0, GLsizei(mesh_.size()));
    gl.Disable(GL_DEPTH_TEST);
  }

  gl.BindTexture(GL_TEXTURE_2D, gl.texture);
  // Red and blue are exchanged in the shader: OpenGL ES has no BGRA.
  gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, int(SCREEN_W), int(SCREEN_H), 0, GL_RGBA, GL_UNSIGNED_BYTE, picture.pixels);
  gl.Enable(GL_BLEND);
  gl.BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  gl.UseProgram(gl.picture);
  gl.Uniform4f(gl.at(gl.picture, "place"), 2 * left / w - 1, 1 - 2 * top / h, 2 * SCREEN_W * scale / w, -2 * SCREEN_H * scale / h);
  gl.Uniform1i(gl.at(gl.picture, "smooth_pixels"), picture.smooth);
  gl.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  gl.Disable(GL_BLEND);
}

std::vector<uint32_t> Renderer::read_pixels(int width, int height) {
  std::vector<uint32_t> raw(size_t(width * height)), out(raw.size());
  gl_->PixelStorei(GL_PACK_ALIGNMENT, 4);
  gl_->ReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, raw.data());
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x) {
      const uint32_t c = raw[size_t((height - 1 - y) * width + x)];
      out[size_t(y * width + x)] = (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF);
    }
  return out;
}

}  // namespace render
