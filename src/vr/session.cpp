// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "vr/session.hpp"

#include "vr/pose.hpp"

#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/glx.h>
#include <EGL/egl.h>
#define XR_USE_PLATFORM_XLIB
#define XR_USE_PLATFORM_EGL
#define XR_USE_GRAPHICS_API_OPENGL
#include <openxr/openxr_platform.h>

#include <dlfcn.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace vr {

namespace {

constexpr XrViewConfigurationType STEREO = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
using Clock = std::chrono::steady_clock;

template <class T> T make(XrStructureType type) {
  T t{};
  t.type = type;
  return t;
}

// The current context, by GLX or EGL.
struct Binding {
  XrGraphicsBindingOpenGLXlibKHR glx = make<XrGraphicsBindingOpenGLXlibKHR>(XR_TYPE_GRAPHICS_BINDING_OPENGL_XLIB_KHR);
  XrGraphicsBindingEGLMNDX egl = make<XrGraphicsBindingEGLMNDX>(XR_TYPE_GRAPHICS_BINDING_EGL_MNDX);
  bool is_glx = false;

  bool find() {
    if ((glx.glxContext = glXGetCurrentContext())) {
      is_glx = true;
      Display* const d = glx.xDisplay = glXGetCurrentDisplay();
      glx.glxDrawable = glXGetCurrentDrawable();
      int id = 0, screen = 0, n = 0;
      if (glXQueryContext(d, glx.glxContext, GLX_FBCONFIG_ID, &id) || glXQueryContext(d, glx.glxContext, GLX_SCREEN, &screen)) return false;
      const int attributes[] = {GLX_FBCONFIG_ID, id, None};
      GLXFBConfig* const list = glXChooseFBConfig(d, screen, attributes, &n);
      if (!list) return false;
      if (n) glx.glxFBConfig = list[0];
      XVisualInfo* const visual = n ? glXGetVisualFromFBConfig(d, list[0]) : nullptr;
      XFree(list);
      if (!visual) return false;
      glx.visualid = uint32_t(visual->visualid);
      XFree(visual);
      return true;
    }
    egl.display = eglGetCurrentDisplay();
    egl.context = eglGetCurrentContext();
    egl.getProcAddress = eglGetProcAddress;
    EGLint id = 0, n = 0;
    if (!eglQueryContext(egl.display, egl.context, EGL_CONFIG_ID, &id)) return false;
    const EGLint attributes[] = {EGL_CONFIG_ID, id, EGL_NONE};
    return eglChooseConfig(egl.display, attributes, &egl.config, 1, &n) && n;
  }
};

struct Target {
  XrSwapchain chain = XR_NULL_HANDLE;
  std::vector<XrSwapchainImageOpenGLKHR> images;
  int width = 0, height = 0;
};

}  // namespace

struct Session::Xr {
  XrInstance instance = XR_NULL_HANDLE;
  XrSystemId system = XR_NULL_SYSTEM_ID;
  XrSession session = XR_NULL_HANDLE;
  XrSpace space = XR_NULL_HANDLE;
  XrEnvironmentBlendMode blend = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
  int64_t format = 0;
  Target targets[2];
  Seat seat;
  bool running = false, ended = false, recenter = false;
  Clock::time_point next_size_check;
  std::string error;

  ~Xr() {
    for (Target& t : targets) destroy(t);
    if (space) xrDestroySpace(space);
    if (session) xrDestroySession(session);
    if (instance) xrDestroyInstance(instance);
  }

  bool ok(XrResult result, const char* what) {
    if (XR_SUCCEEDED(result)) return true;
    char text[XR_MAX_RESULT_STRING_SIZE] = "";
    if (instance) xrResultToString(instance, result, text);
    error = std::string(what) + ": " + (text[0] ? text : std::to_string(int(result)));
    return false;
  }

  static void destroy(Target& t) {
    if (t.chain) xrDestroySwapchain(t.chain);
    t = {};
  }

  bool create(Target& t, const XrViewConfigurationView& config) {
    t.width = int(config.recommendedImageRectWidth);
    t.height = int(config.recommendedImageRectHeight);
    auto info = make<XrSwapchainCreateInfo>(XR_TYPE_SWAPCHAIN_CREATE_INFO);
    info.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
    info.format = format;
    info.width = uint32_t(t.width);
    info.height = uint32_t(t.height);
    info.sampleCount = info.faceCount = info.arraySize = info.mipCount = 1;
    uint32_t n = 0;
    if (!ok(xrCreateSwapchain(session, &info, &t.chain), "xrCreateSwapchain") ||
        !ok(xrEnumerateSwapchainImages(t.chain, 0, &n, nullptr), "xrEnumerateSwapchainImages")) return false;
    t.images.assign(n, make<XrSwapchainImageOpenGLKHR>(XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR));
    return ok(xrEnumerateSwapchainImages(t.chain, n, &n, reinterpret_cast<XrSwapchainImageBaseHeader*>(t.images.data())), "xrEnumerateSwapchainImages");
  }

  // The resolution can be changed in the runtime's settings at any time. The old
  // images are kept if there is no memory for the new ones.
  bool resize() {
    XrViewConfigurationView config[2] = {make<XrViewConfigurationView>(XR_TYPE_VIEW_CONFIGURATION_VIEW),
                                         make<XrViewConfigurationView>(XR_TYPE_VIEW_CONFIGURATION_VIEW)};
    uint32_t n = 0;
    if (!ok(xrEnumerateViewConfigurationViews(instance, system, STEREO, 2, &n, config), "xrEnumerateViewConfigurationViews")) return false;
    bool same = true;
    for (int i = 0; i < 2; ++i)
      same = same && int(config[i].recommendedImageRectWidth) == targets[i].width && int(config[i].recommendedImageRectHeight) == targets[i].height;
    if (same) return true;
    Target next[2];
    if (!create(next[0], config[0]) || !create(next[1], config[1])) {
      for (Target& t : next) destroy(t);
      return false;
    }
    for (int i = 0; i < 2; ++i) {
      destroy(targets[i]);
      targets[i] = std::move(next[i]);
    }
    fprintf(stderr, "zarch: VR with %dx%d pixels for each eye\n", targets[0].width, targets[0].height);
    return true;
  }

  bool open() {
    // SteamVR's runtime loads these by name; here they are found by our own search path.
    for (const char* name : {"libuuid.so.1", "libGL.so.1", "libEGL.so.1", "libvulkan.so.1"}) dlopen(name, RTLD_NOW | RTLD_GLOBAL);

    Binding binding;
    if (!binding.find()) { error = "it needs OpenGL through GLX or EGL"; return false; }
    std::vector<const char*> extensions{XR_KHR_OPENGL_ENABLE_EXTENSION_NAME};
    if (!binding.is_glx) extensions.push_back(XR_MNDX_EGL_ENABLE_EXTENSION_NAME);
    auto info = make<XrInstanceCreateInfo>(XR_TYPE_INSTANCE_CREATE_INFO);
    std::strcpy(info.applicationInfo.applicationName, "Zarch");
    info.applicationInfo.apiVersion = XR_API_VERSION_1_0;
    info.enabledExtensionCount = uint32_t(extensions.size());
    info.enabledExtensionNames = extensions.data();
    const XrResult result = xrCreateInstance(&info, &instance);
    if (result == XR_ERROR_RUNTIME_UNAVAILABLE) { error = "no OpenXR runtime is running or set up (see XR_RUNTIME_JSON)"; return false; }
    if (result == XR_ERROR_EXTENSION_NOT_PRESENT) {
      error = binding.is_glx ? "the OpenXR runtime does not support OpenGL" : "the OpenXR runtime does not support OpenGL with EGL; try SDL_VIDEO_DRIVER=x11";
      return false;
    }
    if (!ok(result, "xrCreateInstance")) return false;

    auto get = make<XrSystemGetInfo>(XR_TYPE_SYSTEM_GET_INFO);
    get.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    const XrResult found = xrGetSystem(instance, &get, &system);
    if (found == XR_ERROR_FORM_FACTOR_UNAVAILABLE) { error = "no headset is connected"; return false; }
    if (!ok(found, "xrGetSystem")) return false;

    PFN_xrGetOpenGLGraphicsRequirementsKHR requirements = nullptr;
    auto needed = make<XrGraphicsRequirementsOpenGLKHR>(XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_KHR);
    if (!ok(xrGetInstanceProcAddr(instance, "xrGetOpenGLGraphicsRequirementsKHR", reinterpret_cast<PFN_xrVoidFunction*>(&requirements)), "xrGetInstanceProcAddr") ||
        !ok(requirements(instance, system, &needed), "xrGetOpenGLGraphicsRequirementsKHR")) return false;
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (XR_MAKE_VERSION(major, minor, 0) < needed.minApiVersionSupported) {
      error = "the OpenXR runtime needs OpenGL " + std::to_string(XR_VERSION_MAJOR(needed.minApiVersionSupported)) + "." +
              std::to_string(XR_VERSION_MINOR(needed.minApiVersionSupported));
      return false;
    }

    uint32_t n = 0;
    XrEnvironmentBlendMode modes[3];
    if (ok(xrEnumerateEnvironmentBlendModes(instance, system, STEREO, 3, &n, modes), "xrEnumerateEnvironmentBlendModes") && n) blend = modes[0];
    auto create_session = make<XrSessionCreateInfo>(XR_TYPE_SESSION_CREATE_INFO);
    create_session.systemId = system;
    if (binding.is_glx) create_session.next = &binding.glx;
    else create_session.next = &binding.egl;
    auto create_space = make<XrReferenceSpaceCreateInfo>(XR_TYPE_REFERENCE_SPACE_CREATE_INFO);
    create_space.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    create_space.poseInReferenceSpace.orientation.w = 1;
    if (!ok(xrCreateSession(instance, &create_session, &session), "xrCreateSession") ||
        !ok(xrCreateReferenceSpace(session, &create_space, &space), "xrCreateReferenceSpace") ||
        !ok(xrEnumerateSwapchainFormats(session, 0, &n, nullptr), "xrEnumerateSwapchainFormats")) return false;
    std::vector<int64_t> formats(n);
    if (!ok(xrEnumerateSwapchainFormats(session, n, &n, formats.data()), "xrEnumerateSwapchainFormats")) return false;
    // The game's colors are sRGB. OpenGL writes them as they are.
    for (int64_t f : formats)
      if (f == GL_SRGB8_ALPHA8 || (!format && f == GL_RGBA8)) format = f;
    if (!format) { error = "the OpenXR runtime has no images with 8 bits per color"; return false; }
    next_size_check = Clock::now();
    return resize();
  }

  bool poll() {
    for (;;) {
      auto event = make<XrEventDataBuffer>(XR_TYPE_EVENT_DATA_BUFFER);
      const XrResult result = xrPollEvent(instance, &event);
      if (result == XR_EVENT_UNAVAILABLE) return true;
      if (!ok(result, "xrPollEvent")) return false;
      if (event.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) return false;
      if (event.type != XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) continue;
      const XrSessionState state = reinterpret_cast<const XrEventDataSessionStateChanged*>(&event)->state;
      if (state == XR_SESSION_STATE_READY) {
        auto begin = make<XrSessionBeginInfo>(XR_TYPE_SESSION_BEGIN_INFO);
        begin.primaryViewConfigurationType = STEREO;
        if (!ok(xrBeginSession(session, &begin), "xrBeginSession")) return false;
        running = true;
      } else if (state == XR_SESSION_STATE_STOPPING) {
        running = false;
        if (!ok(xrEndSession(session), "xrEndSession")) return false;
      } else if (state == XR_SESSION_STATE_EXITING || state == XR_SESSION_STATE_LOSS_PENDING) {
        return false;
      }
    }
  }

  // Both eyes; 0 = nothing to show, -1 = failed.
  int draw_eyes(XrTime time, const Draw& draw, XrCompositionLayerProjectionView (&out)[2]) {
    XrView views[2] = {make<XrView>(XR_TYPE_VIEW), make<XrView>(XR_TYPE_VIEW)};
    auto locate = make<XrViewLocateInfo>(XR_TYPE_VIEW_LOCATE_INFO);
    locate.space = space;
    locate.displayTime = time;
    locate.viewConfigurationType = STEREO;
    auto state = make<XrViewState>(XR_TYPE_VIEW_STATE);
    uint32_t n = 0;
    if (!ok(xrLocateViews(session, &locate, &state, 2, &n, views), "xrLocateViews")) return -1;
    if (n != 2 || !(state.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT)) return 0;
    if (!(state.viewStateFlags & XR_VIEW_STATE_POSITION_VALID_BIT))
      for (int i = 0; i < 2; ++i) views[i].pose.position = {i ? 0.032f : -0.032f, 0, 0};
    if (recenter) {
      seat = vr::seat(views[0].pose, views[1].pose);
      recenter = false;
    }
    bool drawn = true;
    for (int i = 0; i < 2; ++i) {
      Target& t = targets[i];
      const auto acquire = make<XrSwapchainImageAcquireInfo>(XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO);
      auto wait = make<XrSwapchainImageWaitInfo>(XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO);
      wait.timeout = XR_INFINITE_DURATION;
      const auto release = make<XrSwapchainImageReleaseInfo>(XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO);
      uint32_t index = 0;
      if (!ok(xrAcquireSwapchainImage(t.chain, &acquire, &index), "xrAcquireSwapchainImage") ||
          !ok(xrWaitSwapchainImage(t.chain, &wait), "xrWaitSwapchainImage")) return -1;
      const XrFovf& fov = views[i].fov;
      render::Headset h;
      h.second = i == 1;
      h.width = t.width;
      h.height = t.height;
      h.left = std::tan(fov.angleLeft);
      h.right = std::tan(fov.angleRight);
      h.up = std::tan(fov.angleUp);
      h.down = std::tan(fov.angleDown);
      h.eye = eye(views[i].pose, seat);
      drawn = draw(h, t.images[index].image, unsigned(format)) && drawn;
      glFlush();
      if (!ok(xrReleaseSwapchainImage(t.chain, &release), "xrReleaseSwapchainImage")) return -1;
      out[i] = make<XrCompositionLayerProjectionView>(XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW);
      out[i].pose = views[i].pose;
      out[i].fov = fov;
      out[i].subImage.swapchain = t.chain;
      out[i].subImage.imageRect.extent = {t.width, t.height};
    }
    if (!drawn) { error = "OpenGL cannot draw into the runtime's images"; return -1; }
    return 1;
  }

  bool frame(const Draw& draw) {
    if (Clock::now() >= next_size_check) {
      next_size_check = Clock::now() + std::chrono::seconds(2);
      if (!resize()) fprintf(stderr, "zarch: VR stays at its resolution: %s\n", error.c_str());
    }
    auto state = make<XrFrameState>(XR_TYPE_FRAME_STATE);
    const auto wait = make<XrFrameWaitInfo>(XR_TYPE_FRAME_WAIT_INFO);
    const auto begin = make<XrFrameBeginInfo>(XR_TYPE_FRAME_BEGIN_INFO);
    if (!ok(xrWaitFrame(session, &wait, &state), "xrWaitFrame") || !ok(xrBeginFrame(session, &begin), "xrBeginFrame")) return false;
    XrCompositionLayerProjectionView views[2];
    const int drawn = state.shouldRender ? draw_eyes(state.predictedDisplayTime, draw, views) : 0;
    auto layer = make<XrCompositionLayerProjection>(XR_TYPE_COMPOSITION_LAYER_PROJECTION);
    layer.space = space;
    layer.viewCount = 2;
    layer.views = views;
    const XrCompositionLayerBaseHeader* const layers[] = {reinterpret_cast<const XrCompositionLayerBaseHeader*>(&layer)};
    auto end = make<XrFrameEndInfo>(XR_TYPE_FRAME_END_INFO);
    end.displayTime = state.predictedDisplayTime;
    end.environmentBlendMode = blend;
    end.layerCount = drawn > 0 ? 1 : 0;
    end.layers = layers;
    const XrResult result = xrEndFrame(session, &end);
    return drawn >= 0 && ok(result, "xrEndFrame");
  }
};

Session::Session() : xr_(std::make_unique<Xr>()) {}
Session::~Session() = default;
std::string Session::open() { return xr_->open() ? "" : xr_->error; }
bool Session::ended() const { return xr_->ended; }
const std::string& Session::error() const { return xr_->error; }
void Session::recenter() { xr_->recenter = true; }

bool Session::frame(const Draw& draw) {
  if (xr_->ended) return false;
  xr_->error.clear();
  if (!xr_->poll() || (xr_->running && !xr_->frame(draw))) {
    xr_->ended = true;
    return false;
  }
  return xr_->running;
}

}  // namespace vr
