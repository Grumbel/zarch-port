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
constexpr float NEAR_HEADSET = 0.02f;  // meters
constexpr float FADE = 0.25f;  // the part of a longer view that ends in darkness

// A quad; `at` goes from (0, 0) at the top left to (1, 1).
constexpr char PICTURE_VERTEX[] = R"(
uniform vec4 place;  // left, top, width, height in clip space
out vec2 at;
void main() {
  at = vec2(gl_VertexID & 1, gl_VertexID >> 1);
  gl_Position = vec4(place.xy + at * place.zw, 0.0, 1.0);
})";

// The same on a rectangle in space.
constexpr char PANEL_VERTEX[] = R"(
uniform vec4 projection;
uniform vec2 depth;
uniform vec3 corner, across, along;  // from the eye: right, down, forward
uniform vec4 part;  // of the picture: left, top, width, height, from 0 to 1
out vec2 at;
void main() {
  vec2 q = vec2(gl_VertexID & 1, gl_VertexID >> 1);
  at = part.xy + q * part.zw;
  vec3 p = corner + across * q.x + along * q.y;
  gl_Position = vec4(p.xy * projection.xy + p.z * projection.zw, p.z * depth.x + depth.y, p.z);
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

// What an eye in the headset saw, in the window.
constexpr char MIRROR_FRAGMENT[] = R"(
uniform sampler2D image;
uniform vec4 part;  // left, bottom, width, height, from 0 to 1
uniform bool encode;  // reading the texture has made its colors linear
in vec2 at;
out vec4 color;
void main() {
  vec3 c = texture(image, part.xy + vec2(at.x, 1.0 - at.y) * part.zw).rgb;
  if (encode) c = mix(c * 12.92, 1.055 * pow(max(c, vec3(1e-6)), vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c));
  color = vec4(c, 1.0);
})";

constexpr char MESH_VERTEX[] = R"(
layout(location = 0) in vec4 vertex;
layout(location = 1) in vec4 vertex_color;
uniform vec4 projection;  // scale and offset of x / z and y / z
uniform mat3 rotation;
uniform vec3 viewer;
uniform vec2 depth;
uniform vec3 fade;  // where it gets dark: begin, end; 1: to all sides, 0: ahead
flat out vec4 shade;
out float light;
void main() {
  shade = vertex_color;
  light = 1.0 - clamp((mix(vertex.z, length(vertex.xz), fade.z) - fade.x) / (fade.y - fade.x), 0.0, 1.0);
  vec3 p = rotation * (vertex.xyz - viewer);
  gl_Position = vec4(p.xy * projection.xy + p.z * projection.zw, p.z * depth.x + depth.y / (1.0 - 0.0015 * vertex.w), p.z);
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
  F(PFNGLUNIFORM2FPROC, Uniform2f) F(PFNGLUNIFORM4FPROC, Uniform4f) F(PFNGLUNIFORM3FPROC, Uniform3f) \
  F(PFNGLUNIFORMMATRIX3FVPROC, UniformMatrix3fv) F(PFNGLGENFRAMEBUFFERSPROC, GenFramebuffers) F(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer) \
  F(PFNGLDELETEFRAMEBUFFERSPROC, DeleteFramebuffers) F(PFNGLFRAMEBUFFERTEXTURE2DPROC, FramebufferTexture2D) \
  F(PFNGLCHECKFRAMEBUFFERSTATUSPROC, CheckFramebufferStatus) F(PFNGLGENRENDERBUFFERSPROC, GenRenderbuffers) \
  F(PFNGLBINDRENDERBUFFERPROC, BindRenderbuffer) F(PFNGLDELETERENDERBUFFERSPROC, DeleteRenderbuffers) \
  F(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC, RenderbufferStorageMultisample) \
  F(PFNGLFRAMEBUFFERRENDERBUFFERPROC, FramebufferRenderbuffer) F(PFNGLBLITFRAMEBUFFERPROC, BlitFramebuffer) \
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
  GLuint picture = 0, mesh = 0, panel = 0, mirror = 0, texture = 0, vao = 0, vbo = 0;
  GLuint samples[2] = {}, buffers[2] = {};  // color and depth; framebuffers: of these, of the target
  GLuint seen = 0, seen_buffer = 0;  // what the first eye sees, for the window
  float ahead_x = 0.5f, ahead_y = 0.5f;  // where straight ahead is in it, from the bottom left
  int samples_width = 0, samples_height = 0;
  unsigned samples_format = 0;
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

  void upload(const Picture& p) {
    BindTexture(GL_TEXTURE_2D, texture);
    // Red and blue are exchanged in the shader: OpenGL ES has no BGRA.
    TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, int(SCREEN_W), int(SCREEN_H), 0, GL_RGBA, GL_UNSIGNED_BYTE, p.pixels);
  }

  GLint at(GLuint program, const char* name) const { return GetUniformLocation(program, name); }
};

Renderer::Renderer() : gl_(std::make_unique<Gl>()) {}

Renderer::~Renderer() {
  if (!gl_->vbo) return;
  gl_->DeleteProgram(gl_->picture);
  gl_->DeleteProgram(gl_->mesh);
  gl_->DeleteProgram(gl_->panel);
  gl_->DeleteProgram(gl_->mirror);
  gl_->DeleteFramebuffers(2, gl_->buffers);
  gl_->DeleteFramebuffers(1, &gl_->seen_buffer);
  gl_->DeleteTextures(1, &gl_->seen);
  gl_->DeleteRenderbuffers(2, gl_->samples);
  gl_->DeleteTextures(1, &gl_->texture);
  gl_->DeleteBuffers(1, &gl_->vbo);
  gl_->DeleteVertexArrays(1, &gl_->vao);
}

std::string Renderer::init() {
  Gl& gl = *gl_;
  if (!gl.load()) return "functions of OpenGL are missing";
  gl.picture = gl.link(PICTURE_VERTEX, PICTURE_FRAGMENT);
  gl.mesh = gl.link(MESH_VERTEX, MESH_FRAGMENT);
  gl.panel = gl.link(PANEL_VERTEX, PICTURE_FRAGMENT);
  gl.mirror = gl.link(PICTURE_VERTEX, MIRROR_FRAGMENT);
  gl.GenFramebuffers(2, gl.buffers);
  gl.GenRenderbuffers(2, gl.samples);
  gl.GenFramebuffers(1, &gl.seen_buffer);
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

struct Renderer::View {
  float projection[4];  // scale and offset of x / z and y / z
  float near = NEAR;
  game::Matrix rotation;
  game::Vec3 at;  // in tiles
  float fade_start = FAR, fade_end = 2 * FAR;

  float depth_scale() const { return (FAR + near) / (FAR - near); }
  float depth_offset() const { return -2 * FAR * near / (FAR - near); }
};

void Renderer::draw_scene(const Picture& picture, const Extent& extent, const View& view, bool build_mesh) {
  Gl& gl = *gl_;
  if (build_mesh) {
    build(*picture.scene, *picture.world, extent, mesh_);
    gl.BufferData(GL_ARRAY_BUFFER, GLsizeiptr(mesh_.size() * sizeof(Vertex)), mesh_.data(), GL_STREAM_DRAW);
  }
  gl.Enable(GL_DEPTH_TEST);
  gl.DepthFunc(GL_LEQUAL);
  gl.UseProgram(gl.mesh);
  gl.Uniform4f(gl.at(gl.mesh, "projection"), view.projection[0], view.projection[1], view.projection[2], view.projection[3]);
  gl.UniformMatrix3fv(gl.at(gl.mesh, "rotation"), 1, GL_TRUE, &view.rotation.x.x);
  gl.Uniform3f(gl.at(gl.mesh, "viewer"), view.at.x, view.at.y, view.at.z);
  gl.Uniform3f(gl.at(gl.mesh, "fade"), view.fade_start, view.fade_end, extent.all_sides ? 1 : 0);
  gl.Uniform2f(gl.at(gl.mesh, "depth"), view.depth_scale(), view.depth_offset());
  gl.DrawArrays(GL_TRIANGLES, 0, GLsizei(mesh_.size()));
  gl.Disable(GL_DEPTH_TEST);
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
    View view;
    view.projection[0] = 2 * FOCAL * scale / w;
    view.projection[1] = -2 * FOCAL * scale / h;
    view.projection[2] = 2 * (left + CENTER_X * scale) / w - 1;
    view.projection[3] = 1 - 2 * (top + CENTER_Y * scale) / h;
    if (picture.rows > 9) {
      extent.far_edge = extent.near_edge + float(picture.rows);
      extent.near_edge = 4;  // below the screen
      extent.spread = w / 2 / (FOCAL * scale);
      extent.side = extent.spread * extent.far_edge + 2;
      view.fade_end = extent.far_edge;
      view.fade_start = std::max(18.0f, view.fade_end * (1 - FADE));
    }
    draw_scene(picture, extent, view, true);
  }

  gl.upload(picture);
  gl.Enable(GL_BLEND);
  gl.BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  gl.UseProgram(gl.picture);
  gl.Uniform4f(gl.at(gl.picture, "place"), 2 * left / w - 1, 1 - 2 * top / h, 2 * SCREEN_W * scale / w, -2 * SCREEN_H * scale / h);
  gl.Uniform1i(gl.at(gl.picture, "smooth_pixels"), picture.smooth);
  gl.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  gl.Disable(GL_BLEND);
}

// ---- headset ----------------------------------------------------------------

namespace {

constexpr Rect ALL{0, 0, 320, 256}, STATUS{0, 0, 320, 24}, RADAR{0, 24, 64, 64};

bool inside(const Rect& r, int x, int y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

// Text over the 3D picture, or none of it: then status and radar can stand apart.
bool has_text(const uint32_t* pixels) {
  for (int y = 0; y < ALL.h; ++y)
    for (int x = 0; x < ALL.w; ++x)
      if (pixels[y * ALL.w + x] >> 24 && !inside(STATUS, x, y) && !inside(RADAR, x, y)) return true;
  return false;
}

}  // namespace

bool Renderer::draw_headset(const Picture& picture, const Headset& headset, unsigned texture, unsigned format) {
  Gl& gl = *gl_;
  gl.BindFramebuffer(GL_FRAMEBUFFER, gl.buffers[0]);
  if (headset.width != gl.samples_width || headset.height != gl.samples_height || format != gl.samples_format) {
    const GLenum kind[] = {format, GL_DEPTH_COMPONENT24}, use[] = {GL_COLOR_ATTACHMENT0, GL_DEPTH_ATTACHMENT};
    for (int i = 0; i < 2; ++i) {
      gl.BindRenderbuffer(GL_RENDERBUFFER, gl.samples[i]);
      gl.RenderbufferStorageMultisample(GL_RENDERBUFFER, 4, kind[i], headset.width, headset.height);
      gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, use[i], GL_RENDERBUFFER, gl.samples[i]);
    }
    if (gl.seen) gl.DeleteTextures(1, &gl.seen);
    gl.GenTextures(1, &gl.seen);
    gl.BindTexture(GL_TEXTURE_2D, gl.seen);
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl.TexImage2D(GL_TEXTURE_2D, 0, GLint(format), headset.width, headset.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    gl.samples_width = headset.width;
    gl.samples_height = headset.height;
    gl.samples_format = format;
  }
  if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { gl.BindFramebuffer(GL_FRAMEBUFFER, 0); return false; }
  gl.Viewport(0, 0, headset.width, headset.height);
  gl.ClearColor(0, 0, 0, 1);
  gl.Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

  const float w = headset.right - headset.left, h = headset.up - headset.down;
  View view;
  view.projection[0] = 2 / w;
  view.projection[1] = -2 / h;
  view.projection[2] = -(headset.right + headset.left) / w;
  view.projection[3] = -(headset.up + headset.down) / h;
  view.near = NEAR_HEADSET / headset.tile;
  view.rotation = headset.eye.rotation;
  view.at = (headset.eye.position - game::Vec3{0, picture.scene && picture.scene->ground ? headset.raised : 0, 0}) * (1 / headset.tile);
  if (picture.scene) {
    Extent extent;
    extent.all_sides = true;
    extent.viewer = view.at;
    if (picture.rows > 9) {
      extent.side = extent.far_edge = float(picture.rows) + 9;
      extent.near_edge = -extent.far_edge;
      view.fade_end = extent.far_edge;
      view.fade_start = view.fade_end * (1 - FADE);
    } else {
      extent.near_edge = 5;
      extent.far_edge = 29;
      extent.side = 12;
    }
    draw_scene(picture, extent, view, !headset.second);
  }

  // Parts of the emulated picture in front of the seat; places in meters. In depth
  // they are among the things of the scene.
  gl.upload(picture);
  gl.Enable(GL_DEPTH_TEST);
  gl.Enable(GL_BLEND);
  gl.BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  gl.UseProgram(gl.panel);
  gl.Uniform1i(gl.at(gl.panel, "smooth_pixels"), picture.smooth);
  gl.Uniform4f(gl.at(gl.panel, "projection"), view.projection[0], view.projection[1], view.projection[2], view.projection[3]);
  gl.Uniform2f(gl.at(gl.panel, "depth"), view.depth_scale(), view.depth_offset());
  const auto panel = [&](const Rect& part, float left, float top, float width, float distance) {
    const float one = 1 / headset.tile;
    const game::Matrix axes = transposed(view.rotation);  // its rows are the images of the axes
    const game::Vec3 corner = view.rotation * (game::Vec3{left, top, distance} - headset.eye.position) * one;
    const game::Vec3 across = axes.x * (width * one), along = axes.y * (width * float(part.h) / float(part.w) * one);
    gl.Uniform4f(gl.at(gl.panel, "part"), float(part.x) / SCREEN_W, float(part.y) / SCREEN_H, float(part.w) / SCREEN_W, float(part.h) / SCREEN_H);
    gl.Uniform3f(gl.at(gl.panel, "corner"), corner.x, corner.y, corner.z);
    gl.Uniform3f(gl.at(gl.panel, "across"), across.x, across.y, across.z);
    gl.Uniform3f(gl.at(gl.panel, "along"), along.x, along.y, along.z);
    gl.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  };
  if (!picture.scene) {
    panel(ALL, -0.7f, -0.56f, 1.4f, 1.5f);
  } else if (has_text(picture.pixels)) {
    panel(ALL, -0.45f, -0.46f, 0.9f, 0.95f);
  } else {
    panel(STATUS, -0.5f, -0.42f, 1, 1.3f);
    panel(RADAR, -0.95f, -0.3f, 0.34f, 1.3f);
  }
  gl.Disable(GL_BLEND);
  gl.Disable(GL_DEPTH_TEST);

  gl.BindFramebuffer(GL_READ_FRAMEBUFFER, gl.buffers[0]);
  gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, gl.buffers[1]);
  gl.FramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
  gl.BlitFramebuffer(0, 0, headset.width, headset.height, 0, 0, headset.width, headset.height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  if (!headset.second) {
    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, gl.seen_buffer);
    gl.FramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gl.seen, 0);
    gl.BlitFramebuffer(0, 0, headset.width, headset.height, 0, 0, headset.width, headset.height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    gl.ahead_x = -headset.left / w;
    gl.ahead_y = -headset.down / h;
  }
  gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
  return true;
}

void Renderer::mirror(int width, int height) {
  Gl& gl = *gl_;
  if (!gl.seen || width <= 0 || height <= 0) return;
  // The largest part with the shape of the window, around straight ahead if possible.
  const float w = float(gl.samples_width), h = float(gl.samples_height), aspect = float(width) / float(height);
  const float part_w = std::min(w, h * aspect), part_h = part_w / aspect;
  const float x = std::clamp(gl.ahead_x * w - part_w / 2, 0.0f, w - part_w), y = std::clamp(gl.ahead_y * h - part_h / 2, 0.0f, h - part_h);
  gl.Viewport(0, 0, width, height);
  gl.BindTexture(GL_TEXTURE_2D, gl.seen);
  gl.UseProgram(gl.mirror);
  gl.Uniform4f(gl.at(gl.mirror, "place"), -1, 1, 2, -2);
  gl.Uniform4f(gl.at(gl.mirror, "part"), x / w, y / h, part_w / w, part_h / h);
  gl.Uniform1i(gl.at(gl.mirror, "encode"), gl.samples_format == GL_SRGB8_ALPHA8);
  gl.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

unsigned Renderer::make_texture(int width, int height) {
  GLuint t = 0;
  gl_->GenTextures(1, &t);
  gl_->BindTexture(GL_TEXTURE_2D, t);
  gl_->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  gl_->TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
  return t;
}

std::vector<uint32_t> Renderer::read_texture(unsigned texture, int width, int height) {
  gl_->BindFramebuffer(GL_FRAMEBUFFER, gl_->buffers[1]);
  gl_->FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
  auto out = read_pixels(width, height);
  gl_->BindFramebuffer(GL_FRAMEBUFFER, 0);
  return out;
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
