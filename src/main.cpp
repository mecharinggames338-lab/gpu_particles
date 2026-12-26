#define GLFW_INCLUDE_NONE
#include "gl45.h"
#include <GLFW/glfw3.h>
#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "audio.h"
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <cstdio>
#include <vector>
#include <string>
#include <fstream>
#include <sstream>
#include <random>
#include <cmath>
#include <algorithm>

static std::string readFile(const std::string& p){
  std::ifstream f(p, std::ios::binary);
  std::stringstream ss; ss << f.rdbuf(); return ss.str();
}

static GLuint compileShader(GLenum type, const std::string& src){
  GLuint s = glp_glCreateShader(type);
  const char* c = src.c_str();
  glp_glShaderSource(s, 1, &c, nullptr);
  glp_glCompileShader(s);
  GLint ok = 0; glp_glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok){
    GLint l = 0; glp_glGetShaderiv(s, GL_INFO_LOG_LENGTH, &l);
    std::string log((size_t)l, 0); glp_glGetShaderInfoLog(s, l, nullptr, log.data());
    fprintf(stderr, "Shader error: %s\n", log.c_str());
  }
  return s;
}

static GLuint linkProgram(GLuint v, GLuint f){
  GLuint p = glp_glCreateProgram();
  glp_glAttachShader(p, v); glp_glAttachShader(p, f); glp_glLinkProgram(p);
  GLint ok = 0; glp_glGetProgramiv(p, GL_LINK_STATUS, &ok);
  if (!ok){
    GLint l = 0; glp_glGetProgramiv(p, GL_INFO_LOG_LENGTH, &l);
    std::string log((size_t)l, 0); glp_glGetProgramInfoLog(p, l, nullptr, log.data());
    fprintf(stderr, "Link error: %s\n", log.c_str());
  }
  return p;
}

static void checkLink(GLuint p, const char* name){
  GLint ok = 0; glp_glGetProgramiv(p, GL_LINK_STATUS, &ok);
  if (!ok){
    GLint l = 0; glp_glGetProgramiv(p, GL_INFO_LOG_LENGTH, &l);
    std::string log((size_t)l, 0); glp_glGetProgramInfoLog(p, l, nullptr, log.data());
    fprintf(stderr, "[ERROR] %s: link failed: %s\n", name, log.c_str());
  } else {
    printf("[OK] %s: linked\n", name);
  }
}

static void dumpGLErrors(const char* where){
  GLenum e;
  while ((e = glp_glGetError()) != 0) fprintf(stderr, "[GL error] 0x%04X at %s\n", e, where);
}

// fullscreen post-fx shaders live in shaders/ (fullscreen.vert + decay/bright/blur/composite .frag)

struct Particle { glm::vec4 pos; glm::vec4 vel; };

static std::mt19937 rng(1234567);
static float rnd(){ std::uniform_real_distribution<float> d(0.0f, 1.0f); return d(rng); }

static std::vector<Particle> makePreset(int mode, int count){
  std::vector<Particle> v((size_t)count);
  for (int i = 0; i < count; i++){
    glm::vec3 p(0.0f), vel(0.0f);
    switch (mode){
      case 0: { // Spiral galaxy: Gaussian arms + circular orbital velocity
        std::normal_distribution<float> g(0.0f, 1.0f);
        float rad = 4.0f + 26.0f * std::sqrt(rnd());
        // natural Gaussian scatter along the arms instead of hard thin spirals
        float ang = (i % 3) * 2.094f + rad * 0.28f + g(rng) * 0.22f;
        float y = g(rng) * 1.6f * std::exp(-rad * 0.05f);
        p = glm::vec3(std::cos(ang) * rad, y, std::sin(ang) * rad);
        // circular orbital speed for gravity a = G/(r^2+4): v = sqrt(a*r),
        // directed perpendicular to the radius vector (tangent)
        float v = std::sqrt(1500.0f * rad / (rad * rad + 4.0f));
        glm::vec3 radial = glm::vec3(std::cos(ang), 0.0f, std::sin(ang));
        glm::vec3 tang = glm::normalize(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), radial));
        vel = tang * v * (1.0f + 0.06f * g(rng));
        break; }
      case 1: { // Сфера
        float th = rnd() * 6.2831853f, ph = std::acos(2.0f * rnd() - 1.0f);
        float rad = 25.0f * std::cbrt(rnd());
        p = glm::vec3(std::sin(ph) * std::cos(th), std::sin(ph) * std::sin(th), std::cos(ph)) * rad;
        break; }
      case 2: { // Куб
        p = glm::vec3(rnd() * 2 - 1, rnd() * 2 - 1, rnd() * 2 - 1) * 25.0f;
        break; }
      case 3: { // Тор
        float u = rnd() * 6.2831853f, w = rnd() * 6.2831853f;
        float R = 20.0f, rr = 8.0f;
        p = glm::vec3((R + rr * std::cos(w)) * std::cos(u), rr * std::sin(w), (R + rr * std::cos(w)) * std::sin(u));
        break; }
      case 4: { // Большой взрыв
        vel = glm::vec3(rnd() * 2 - 1, rnd() * 2 - 1, rnd() * 2 - 1);
        if (glm::length(vel) < 1e-4f) vel = glm::vec3(1, 0, 0);
        vel = glm::normalize(vel) * (40.0f * std::sqrt(rnd()));
        break; }
    }
    v[(size_t)i].pos = glm::vec4(p, rnd());
    v[(size_t)i].vel = glm::vec4(vel, 0.0f);
  }
  return v;
}

// ---- runtime state ----
static int    g_count = 1000000;
static GLuint g_ssbo = 0, g_vao = 0;
static GLuint g_compProg = 0, g_drawProg = 0;
static GLuint g_decayProg = 0, g_brightProg = 0, g_blurProg = 0, g_compositeProg = 0;
// ping-pong HDR trail buffers: scene render target + motion trails
static GLuint g_trailTex[2] = {0, 0}, g_trailFbo[2] = {0, 0};
// half-resolution ping-pong buffers for the bloom blur chain
static GLuint g_bloomTex[2] = {0, 0}, g_bloomFbo[2] = {0, 0};
static int g_rtW = -1, g_rtH = -1;
static int g_trailIdx = 0;
static std::vector<Particle> g_cpu;

// tunable params
static float p_gravity = 1500.0f;
static float p_turbulence = 1.0f;
static float p_damping = 0.0f;
static float p_pointSize = 1.4f;
static float p_brightness = 0.12f;
static float p_mouseForce = 300.0f;
static float p_maxSpeed = 140.0f;
static int   p_palette = 0;
// post-fx params
static float p_trailDecay = 0.94f;
static float p_bloomIntensity = 0.8f;
static float p_bloomThreshold = 1.0f;
static float p_exposure = 1.0f;
// audio reactive params
static bool  p_audioReactive = true;
static int   p_audioSource = 0;   // 0 = system loopback, 1 = microphone, 2 = file (drag & drop)
static float p_audioGain = 1.0f;

// orbit camera
static float camDist = 130.0f, camYaw = 0.7f, camPitch = 0.5f;
static bool paused = false;
static bool showUI = true;

static void uploadParticles(){
  glp_glBindBuffer(GL_SHADER_STORAGE_BUFFER, g_ssbo);
  glp_glBufferData(GL_SHADER_STORAGE_BUFFER,
                   (intptr_t)(g_cpu.size() * sizeof(Particle)),
                   g_cpu.data(), GL_DYNAMIC_COPY);
  glp_glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, g_ssbo);
}

// (re)create trail + bloom render targets; called on resize via the GLFW callback
static void ensureRenderTargets(int w, int h){
  if (w <= 0 || h <= 0 || (w == g_rtW && h == g_rtH)) return;
  g_rtW = w; g_rtH = h;
  const int hw = std::max(1, w / 2), hh = std::max(1, h / 2);
  for (int i = 0; i < 2; i++){
    if (!g_trailTex[i]) glp_glGenTextures(1, &g_trailTex[i]);
    glp_glBindTexture(GL_TEXTURE_2D, g_trailTex[i]);
    glp_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
    glp_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glp_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glp_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glp_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if (!g_trailFbo[i]) glp_glGenFramebuffers(1, &g_trailFbo[i]);
    glp_glBindFramebuffer(GL_FRAMEBUFFER, g_trailFbo[i]);
    glp_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_trailTex[i], 0);
  }
  for (int i = 0; i < 2; i++){
    if (!g_bloomTex[i]) glp_glGenTextures(1, &g_bloomTex[i]);
    glp_glBindTexture(GL_TEXTURE_2D, g_bloomTex[i]);
    glp_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, hw, hh, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
    glp_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glp_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glp_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glp_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if (!g_bloomFbo[i]) glp_glGenFramebuffers(1, &g_bloomFbo[i]);
    glp_glBindFramebuffer(GL_FRAMEBUFFER, g_bloomFbo[i]);
    glp_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_bloomTex[i], 0);
  }
  glp_glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

static void clearTrails(){
  if (!g_trailFbo[0]) return;
  glp_glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
  for (int i = 0; i < 2; i++){
    glp_glBindFramebuffer(GL_FRAMEBUFFER, g_trailFbo[i]);
    glp_glClear(GL_COLOR_BUFFER_BIT);
  }
  glp_glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

static void applyPreset(int mode){
  g_cpu = makePreset(mode, g_count);
  uploadParticles();
  clearTrails();  // old trails must not hang in the air after a preset change
}

static ImVec4 paletteSwatch(int i){
  switch (i){
    case 1:  return ImVec4(1.00f, 0.55f, 0.15f, 1.0f); // Огонь
    case 2:  return ImVec4(0.25f, 1.00f, 0.45f, 1.0f); // Матрица
    default: return ImVec4(0.45f, 0.55f, 1.00f, 1.0f); // Космос
  }
}

int main(){
  setvbuf(stdout, nullptr, _IONBF, 0);
  if (!glfwInit()) { fprintf(stderr, "glfwInit failed\n"); return 1; }
  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
  glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
  glfwWindowHint(GLFW_SAMPLES, 0);

  GLFWwindow* win = glfwCreateWindow(1280, 720, "GPU Particles 1M (OpenGL 4.5)", nullptr, nullptr);
  if (!win) { fprintf(stderr, "window failed\n"); glfwTerminate(); return 1; }
  glfwMakeContextCurrent(win);
  glfwSwapInterval(1);

  if (!loadGL45()) { fprintf(stderr, "GL loader failed\n"); return 1; }
  printf("GL vendor: %s\n", glp_glGetString(0x1F00));

  // shaders
  std::string compSrc = readFile("shaders/particle.comp");
  std::string vertSrc = readFile("shaders/particle.vert");
  std::string fragSrc = readFile("shaders/particle.frag");
  GLuint cs = compileShader(GL_COMPUTE_SHADER, compSrc);
  GLuint vs = compileShader(GL_VERTEX_SHADER, vertSrc);
  GLuint fs = compileShader(GL_FRAGMENT_SHADER, fragSrc);
  g_compProg = glp_glCreateProgram(); glp_glAttachShader(g_compProg, cs); glp_glLinkProgram(g_compProg);
  checkLink(g_compProg, "compute");
  g_drawProg = linkProgram(vs, fs);
  checkLink(g_drawProg, "draw");
  // fullscreen post-fx passes share one vertex shader
  GLuint fsVert = compileShader(GL_VERTEX_SHADER, readFile("shaders/fullscreen.vert"));
  auto linkFS = [&](const char* fragFile)->GLuint{
    GLuint f = compileShader(GL_FRAGMENT_SHADER, readFile(fragFile));
    GLuint p = glp_glCreateProgram();
    glp_glAttachShader(p, fsVert); glp_glAttachShader(p, f); glp_glLinkProgram(p);
    return p;
  };
  g_decayProg     = linkFS("shaders/decay.frag");     checkLink(g_decayProg, "decay");
  g_brightProg    = linkFS("shaders/bright.frag");    checkLink(g_brightProg, "bright");
  g_blurProg      = linkFS("shaders/blur.frag");      checkLink(g_blurProg, "blur");
  g_compositeProg = linkFS("shaders/composite.frag"); checkLink(g_compositeProg, "composite");

  // SSBO + VAO
  glp_glGenBuffers(1, &g_ssbo);
  glp_glGenVertexArrays(1, &g_vao);
  g_cpu = makePreset(0, g_count);
  uploadParticles();
  glp_glBindVertexArray(g_vao);

  glp_glEnable(GL_BLEND);
  glp_glBlendFunc(GL_SRC_ALPHA, GL_ONE);
  glp_glEnable(GL_PROGRAM_POINT_SIZE);

  // imgui
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO(); (void)io;
  ImGui::StyleColorsDark();
  {
    // rounded corners + galaxy accent colors for a polished UI
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 10.0f; st.ChildRounding = 6.0f; st.FrameRounding = 6.0f;
    st.GrabRounding = 6.0f; st.TabRounding = 6.0f; st.ScrollbarRounding = 8.0f;
    st.WindowPadding = ImVec2(14.0f, 14.0f); st.FramePadding = ImVec2(10.0f, 6.0f);
    st.ItemSpacing = ImVec2(8.0f, 8.0f); st.ItemInnerSpacing = ImVec2(6.0f, 4.0f);
    st.Colors[ImGuiCol_Header]           = ImVec4(0.30f, 0.36f, 0.70f, 0.45f);
    st.Colors[ImGuiCol_HeaderHovered]    = ImVec4(0.38f, 0.45f, 0.85f, 0.55f);
    st.Colors[ImGuiCol_HeaderActive]     = ImVec4(0.42f, 0.50f, 0.95f, 0.65f);
    st.Colors[ImGuiCol_Button]           = ImVec4(0.28f, 0.34f, 0.66f, 0.55f);
    st.Colors[ImGuiCol_ButtonHovered]    = ImVec4(0.36f, 0.44f, 0.85f, 0.70f);
    st.Colors[ImGuiCol_ButtonActive]     = ImVec4(0.42f, 0.50f, 0.95f, 0.80f);
    st.Colors[ImGuiCol_CheckMark]        = ImVec4(0.55f, 0.65f, 1.00f, 1.0f);
    st.Colors[ImGuiCol_SliderGrab]       = ImVec4(0.55f, 0.65f, 1.00f, 1.0f);
    st.Colors[ImGuiCol_SliderGrabActive] = ImVec4(0.65f, 0.75f, 1.00f, 1.0f);
    st.Colors[ImGuiCol_Border]           = ImVec4(0.45f, 0.55f, 1.00f, 0.35f);
    st.Colors[ImGuiCol_Separator]        = ImVec4(0.45f, 0.55f, 1.00f, 0.35f);
    st.Colors[ImGuiCol_TitleBgActive]    = ImVec4(0.20f, 0.24f, 0.45f, 0.85f);
    st.Colors[ImGuiCol_PopupBg]          = ImVec4(0.10f, 0.12f, 0.22f, 0.92f);
  }
  {
    // ImGui renders with Fonts[0] by default, so the FIRST font added must be
    // one that actually contains Cyrillic - otherwise every Russian glyph
    // falls back to the '?' replacement of the built-in default font.
    ImFontConfig fc; fc.SizePixels = 16.0f;
    const char* candidates[] = {
      "C:/Windows/Fonts/arial.ttf",
      "C:/Windows/Fonts/segoeui.ttf",
      "C:/Windows/Fonts/tahoma.ttf",
      "C:/Windows/Fonts/verdana.ttf",
    };
    ImFont* font = nullptr;
    for (const char* path : candidates){
      std::ifstream f(path, std::ios::binary);
      if (!f.good()) continue;
      font = io.Fonts->AddFontFromFileTTF(path, 16.0f, &fc, io.Fonts->GetGlyphRangesCyrillic());
      if (font){ printf("Font: %s + Cyrillic loaded\n", path); break; }
    }
    if (font){
      // deterministic check: the atlas font must actually contain Cyrillic glyphs,
      // otherwise ImGui would render them as '?'
      const ImWchar test[] = { 0x0423, 0x043F, 0x0430, 0x0432, 0 }; // "У п а в"
      bool ok = true;
      for (int i = 0; test[i] != 0; i++) if (!font->IsGlyphInFont(test[i])) ok = false;
      printf("Font glyph check (Cyrillic): %s\n", ok ? "OK" : "FAIL");
    }
    if (!font){
      io.Fonts->AddFontDefault();
      printf("WARNING: no system font with Cyrillic found - using default font\n");
    }
  }
  ImGui_ImplGlfw_InitForOpenGL(win, true);
  ImGui_ImplOpenGL3_Init("#version 330");
  glfwSetScrollCallback(win, [](GLFWwindow*, double, double dy){ camDist *= (dy > 0) ? 0.9f : 1.1f; });

  glfwSetFramebufferSizeCallback(win, [](GLFWwindow*, int w, int h){ ensureRenderTargets(w, h); });
  { int w0 = 0, h0 = 0; glfwGetFramebufferSize(win, &w0, &h0); ensureRenderTargets(w0, h0); }
  dumpGLErrors("init");

  // audio: init context, start loopback by default, drag & drop for files
  if (audio::init() && p_audioReactive && p_audioSource == 0) audio::startLoopback();
  glfwSetDropCallback(win, [](GLFWwindow*, int count, const char** paths){
    for (int i = 0; i < count; i++){
      std::string p = paths[i];
      std::string ext;
      const size_t dot = p.find_last_of('.');
      if (dot != std::string::npos) ext = p.substr(dot);
      std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
      if (ext == ".mp3" || ext == ".wav" || ext == ".flac"){
        p_audioSource = 2;
        p_audioReactive = true;
        audio::startFile(p);
        break;
      }
    }
  });

  double lastX = 0, lastY = 0; bool haveLast = false;
  double prevT = glfwGetTime();
  int frames = 0; double fpsTimer = 0; float fps = 0, frameMs = 0;
  static float fpsHist[120] = {0}; static int fpsHistHead = 0;

  while (!glfwWindowShouldClose(win)){
    static int frameNo = 0; frameNo++;
    double t = glfwGetTime();
    double delta = t - prevT; prevT = t;
    if (delta < 0.001) delta = 0.001;  // don't let physics explode on the first frame
    if (delta > 0.033) delta = 0.033;  // clamp dt
    fpsHist[fpsHistHead] = (float)(1.0 / delta);
    fpsHistHead = (fpsHistHead + 1) % IM_ARRAYSIZE(fpsHist);

    int fbW, fbH; glfwGetFramebufferSize(win, &fbW, &fbH);
    ensureRenderTargets(fbW, fbH);
    const int curr = g_trailIdx, prev = 1 - g_trailIdx;

    // camera
    glm::vec3 eye = glm::vec3(
      camDist * std::cos(camPitch) * std::sin(camYaw),
      camDist * std::sin(camPitch),
      camDist * std::cos(camPitch) * std::cos(camYaw));
    glm::mat4 view = glm::lookAt(eye, glm::vec3(0.0f), glm::vec3(0, 1, 0));
    glm::mat4 proj = glm::perspective(glm::radians(60.0f), (float)fbW / (float)fbH, 0.1f, 2000.0f);

    // mouse ray (only when not over imgui)
    glm::vec3 rayOrigin = eye, rayDir = glm::vec3(0, 0, -1);
    int mouseMode = 0;
    double mx, my; glfwGetCursorPos(win, &mx, &my);
    bool overImGui = io.WantCaptureMouse;
    if (!overImGui){
      glm::mat4 invVP = glm::inverse(proj * view);
      glm::vec2 ndc((float)mx / fbW * 2 - 1, 1 - (float)my / fbH * 2);
      glm::vec4 n = invVP * glm::vec4(ndc, -1, 1); n /= n.w;
      glm::vec4 f = invVP * glm::vec4(ndc, 1, 1); f /= f.w;
      rayOrigin = glm::vec3(n); rayDir = glm::normalize(glm::vec3(f) - glm::vec3(n));
      if (glfwGetMouseButton(win, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS) mouseMode = 1;
      else if (glfwGetMouseButton(win, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS) mouseMode = 2;
    }

    // camera rotate: middle mouse or Alt+LMB
    bool rotate = (glfwGetMouseButton(win, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS) ||
                  (glfwGetMouseButton(win, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS && io.KeyAlt);
    if (rotate){
      if (haveLast){ camYaw   += (float)(mx - lastX) * 0.005f; camPitch += (float)(my - lastY) * 0.005f; }
      if (camPitch > 1.5f) camPitch = 1.5f; if (camPitch < -1.5f) camPitch = -1.5f;
    }
    haveLast = true; lastX = mx; lastY = my;
    // clamp zoom
    if (camDist < 10.0f) camDist = 10.0f;
    if (camDist > 800.0f) camDist = 800.0f;

    // hotkeys: Space - pause/resume, R - reset camera
    static bool spPrev = false, rPrev = false;
    bool spNow = glfwGetKey(win, GLFW_KEY_SPACE) == GLFW_PRESS;
    if (spNow && !spPrev) paused = !paused;
    spPrev = spNow;
    bool rNow = glfwGetKey(win, GLFW_KEY_R) == GLFW_PRESS;
    if (rNow && !rPrev){ camYaw = 0.7f; camPitch = 0.5f; camDist = 130.0f; }
    rPrev = rNow;
    static bool hPrev = false;
    bool hNow = glfwGetKey(win, GLFW_KEY_H) == GLFW_PRESS;
    if (hNow && !hPrev) showUI = !showUI;
    hPrev = hNow;
    static bool cPrev = false;
    bool cNow = glfwGetKey(win, GLFW_KEY_C) == GLFW_PRESS;
    if (cNow && !cPrev) clearTrails();
    cPrev = cNow;

    // ---- audio reactive: source management + band analysis ----
    static int prevSource = -1; static bool prevReactive = false;
    if (p_audioReactive != prevReactive || p_audioSource != prevSource){
      prevReactive = p_audioReactive; prevSource = p_audioSource;
      if (!p_audioReactive){ audio::stopLoopback(); audio::stopMic(); audio::stopFile(); }
      else if (p_audioSource == 0){ audio::stopMic(); audio::stopFile(); audio::startLoopback(); }
      else if (p_audioSource == 1){ audio::stopLoopback(); audio::stopFile(); audio::startMic(); }
      else { audio::stopLoopback(); audio::stopMic(); }
    }
    audio::Bands ab{};
    if (p_audioReactive) ab = audio::update(p_audioGain);
    const float aReact = p_audioReactive ? 1.0f : 0.0f;

    // ---- compute pass: runs every frame unless paused ----
    if (!paused){
      glp_glUseProgram(g_compProg);
      glp_glUniform1f(glp_glGetUniformLocation(g_compProg, "uDelta"), (float)delta);
      glp_glUniform1f(glp_glGetUniformLocation(g_compProg, "uTime"), (float)t);
      glp_glUniform1ui(glp_glGetUniformLocation(g_compProg, "uCount"), (GLuint)g_count);
      glp_glUniform1f(glp_glGetUniformLocation(g_compProg, "uCentralGravity"), p_gravity);
      glp_glUniform1f(glp_glGetUniformLocation(g_compProg, "uTurbulence"), p_turbulence);
      glp_glUniform1f(glp_glGetUniformLocation(g_compProg, "uDamping"), p_damping);
      glp_glUniform1f(glp_glGetUniformLocation(g_compProg, "uMaxSpeed"), p_maxSpeed);
      glp_glUniform3f(glp_glGetUniformLocation(g_compProg, "uRayOrigin"), rayOrigin.x, rayOrigin.y, rayOrigin.z);
      glp_glUniform3f(glp_glGetUniformLocation(g_compProg, "uRayDir"), rayDir.x, rayDir.y, rayDir.z);
      glp_glUniform1f(glp_glGetUniformLocation(g_compProg, "uMouseForce"), p_mouseForce);
      glp_glUniform1i(glp_glGetUniformLocation(g_compProg, "uMouseMode"), mouseMode);
      glp_glUniform1f(glp_glGetUniformLocation(g_compProg, "uMouseRadius"), 40.0f);
      glp_glUniform1f(glp_glGetUniformLocation(g_compProg, "uBound"), 400.0f);
      glp_glUniform1f(glp_glGetUniformLocation(g_compProg, "uAudioBass"), ab.bass);
      glp_glUniform1f(glp_glGetUniformLocation(g_compProg, "uAudioMid"), ab.mid);
      glp_glUniform1f(glp_glGetUniformLocation(g_compProg, "uAudioHigh"), ab.high);
      glp_glUniform1f(glp_glGetUniformLocation(g_compProg, "uAudioReact"), aReact);
      glp_glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, g_ssbo);
      glp_glDispatchCompute((GLuint)((g_count + 255) / 256), 1, 1);
      glp_glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);
      if (frameNo <= 2) dumpGLErrors("compute");
    }

    // ---- trail pass 1: fade the previous frame into the current trail buffer ----
    glp_glBindFramebuffer(GL_FRAMEBUFFER, g_trailFbo[curr]);
    glp_glViewport(0, 0, fbW, fbH);
    glp_glDisable(GL_BLEND);
    glp_glUseProgram(g_decayProg);
    glp_glActiveTexture(GL_TEXTURE0);
    glp_glBindTexture(GL_TEXTURE_2D, g_trailTex[prev]);
    glp_glUniform1i(glp_glGetUniformLocation(g_decayProg, "uTex"), 0);
    glp_glUniform1f(glp_glGetUniformLocation(g_decayProg, "uDecay"), p_trailDecay);
    glp_glDrawArrays(GL_TRIANGLES, 0, 3);

    // ---- trail pass 2: current particles, additive, on top of the faded frame ----
    glp_glEnable(GL_BLEND);
    glp_glBlendFunc(GL_ONE, GL_ONE);
    glp_glUseProgram(g_drawProg);
    glp_glUniformMatrix4fv(glp_glGetUniformLocation(g_drawProg, "uView"), 1, GL_FALSE, glm::value_ptr(view));
    glp_glUniformMatrix4fv(glp_glGetUniformLocation(g_drawProg, "uProj"), 1, GL_FALSE, glm::value_ptr(proj));
    glp_glUniform1f(glp_glGetUniformLocation(g_drawProg, "uPointSize"), p_pointSize);
    glp_glUniform1f(glp_glGetUniformLocation(g_drawProg, "uMaxSpeed"), p_maxSpeed);
    glp_glUniform1f(glp_glGetUniformLocation(g_drawProg, "uBrightness"), p_brightness);
    glp_glUniform1i(glp_glGetUniformLocation(g_drawProg, "uPalette"), p_palette);
    glp_glUniform1f(glp_glGetUniformLocation(g_drawProg, "uAudioBass"), ab.bass);
    glp_glUniform1f(glp_glGetUniformLocation(g_drawProg, "uAudioHigh"), ab.high);
    glp_glUniform1f(glp_glGetUniformLocation(g_drawProg, "uAudioReact"), aReact);
    glp_glBindVertexArray(g_vao);
    glp_glDrawArrays(GL_POINTS, 0, g_count);
    if (frameNo <= 2) dumpGLErrors("draw");

    // ---- bloom: extract bright pixels into the half-res buffer ----
    const int hw = std::max(1, fbW / 2), hh = std::max(1, fbH / 2);
    glp_glBindFramebuffer(GL_FRAMEBUFFER, g_bloomFbo[0]);
    glp_glViewport(0, 0, hw, hh);
    glp_glDisable(GL_BLEND);
    glp_glUseProgram(g_brightProg);
    glp_glActiveTexture(GL_TEXTURE0);
    glp_glBindTexture(GL_TEXTURE_2D, g_trailTex[curr]);
    glp_glUniform1i(glp_glGetUniformLocation(g_brightProg, "uTex"), 0);
    glp_glUniform1f(glp_glGetUniformLocation(g_brightProg, "uThreshold"), p_bloomThreshold);
    glp_glDrawArrays(GL_TRIANGLES, 0, 3);

    // ---- bloom: 4 iterations of separable Gaussian blur (8 passes, H+V) ----
    for (int i = 0; i < 4; i++){
      const float radius = 1.0f + 0.75f * (float)i;  // widen the blur each iteration
      glp_glBindFramebuffer(GL_FRAMEBUFFER, g_bloomFbo[1]);
      glp_glUseProgram(g_blurProg);
      glp_glActiveTexture(GL_TEXTURE0);
      glp_glBindTexture(GL_TEXTURE_2D, g_bloomTex[0]);
      glp_glUniform1i(glp_glGetUniformLocation(g_blurProg, "uTex"), 0);
      glp_glUniform2f(glp_glGetUniformLocation(g_blurProg, "uDir"), radius / (float)hw, 0.0f);
      glp_glDrawArrays(GL_TRIANGLES, 0, 3);

      glp_glBindFramebuffer(GL_FRAMEBUFFER, g_bloomFbo[0]);
      glp_glBindTexture(GL_TEXTURE_2D, g_bloomTex[1]);
      glp_glUniform2f(glp_glGetUniformLocation(g_blurProg, "uDir"), 0.0f, radius / (float)hh);
      glp_glDrawArrays(GL_TRIANGLES, 0, 3);
    }

    // ---- composite to screen: scene + bloom, exposure, ACES, gamma ----
    glp_glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glp_glViewport(0, 0, fbW, fbH);
    glp_glDisable(GL_BLEND);
    glp_glUseProgram(g_compositeProg);
    glp_glActiveTexture(GL_TEXTURE0);
    glp_glBindTexture(GL_TEXTURE_2D, g_trailTex[curr]);
    glp_glUniform1i(glp_glGetUniformLocation(g_compositeProg, "uScene"), 0);
    glp_glActiveTexture(GL_TEXTURE1);
    glp_glBindTexture(GL_TEXTURE_2D, g_bloomTex[0]);
    glp_glUniform1i(glp_glGetUniformLocation(g_compositeProg, "uBloom"), 1);
    glp_glUniform1f(glp_glGetUniformLocation(g_compositeProg, "uIntensity"), p_bloomIntensity);
    glp_glUniform1f(glp_glGetUniformLocation(g_compositeProg, "uExposure"), p_exposure);
    glp_glUniform1f(glp_glGetUniformLocation(g_compositeProg, "uAudioHigh"), ab.high);
    glp_glUniform1f(glp_glGetUniformLocation(g_compositeProg, "uAudioReact"), aReact);
    glp_glDrawArrays(GL_TRIANGLES, 0, 3);
    glp_glActiveTexture(GL_TEXTURE0);

    g_trailIdx = prev;  // ping-pong swap for the next frame

    static bool errDumped = false;
    if (!errDumped){ errDumped = true; dumpGLErrors("end-of-frame"); }

    // ---- imgui ----
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();

    // semi-transparent controls window, top-left corner
    if (showUI){
      ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_FirstUseEver);
      ImGui::SetNextWindowBgAlpha(0.45f);
      ImGui::Begin("Управление / Controls", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
      if (ImGui::BeginTable("keys", 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoBordersInBody)){
        auto row = [&](const char* k, const char* d){
          ImGui::TableNextRow();
          ImGui::TableSetColumnIndex(0);
          ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.75f, 1.0f, 1.0f));
          ImGui::Text("%s", k);
          ImGui::PopStyleColor();
          ImGui::TableSetColumnIndex(1);
          ImGui::Text("%s", d);
        };
        row("ЛКМ",            "притяжение частиц к курсору");
        row("ПКМ",            "ударная волна (отталкивание)");
        row("СКМ / Alt+ЛКМ",  "вращение камеры");
        row("Колесо",         "приближение / отдаление");
        row("Пробел",         "пауза / продолжить");
        row("R",              "сброс камеры");
        row("H",              "скрыть / показать интерфейс");
        row("C",              "очистить шлейфы");
        row("Drag&Drop",      "перетащите MP3/WAV в окно для воспроизведения");
        ImGui::EndTable();
      }
      if (paused) ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "ПАУЗА");
      ImGui::End();
    }

    // settings window on the right: FPS graph + collapsible sections
    if (showUI){
      ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - 410.0f, 10.0f), ImGuiCond_FirstUseEver);
      ImGui::SetNextWindowSize(ImVec2(400.0f, 0.0f), ImGuiCond_FirstUseEver);
      ImGui::Begin("GPU Particles");
      ImGui::Text("%.1f FPS   |   %.2f ms", fps, frameMs);
      ImGui::PlotLines("##fps", fpsHist, IM_ARRAYSIZE(fpsHist), fpsHistHead, nullptr, 0.0f, 200.0f, ImVec2(-1.0f, 42.0f));
      ImGui::Text("Частиц: %d", g_count);
      ImGui::Spacing();
      if (ImGui::CollapsingHeader("Симуляция", ImGuiTreeNodeFlags_DefaultOpen)){
        ImGui::SliderFloat("Сила курсора", &p_mouseForce, 0.0f, 2000.0f);
        ImGui::SliderFloat("Центральная гравитация", &p_gravity, 0.0f, 5000.0f);
        ImGui::SliderFloat("Турбулентность", &p_turbulence, 0.0f, 5.0f);
        ImGui::SliderFloat("Демпфирование", &p_damping, 0.0f, 2.0f);
      }
      if (ImGui::CollapsingHeader("Внешность", ImGuiTreeNodeFlags_DefaultOpen)){
        ImGui::SliderFloat("Размер точки", &p_pointSize, 0.5f, 10.0f);
        ImGui::SliderFloat("Яркость", &p_brightness, 0.1f, 3.0f);
        // palette combo with a color swatch on the left
        ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddRectFilled(p0, ImVec2(p0.x + 16.0f, p0.y + 16.0f),
                                                  ImGui::GetColorU32(paletteSwatch(p_palette)), 4.0f);
        ImGui::SetCursorScreenPos(ImVec2(p0.x + 24.0f, p0.y));
        const char* pals[] = { "Космос", "Огонь", "Матрица" };
        ImGui::Combo("Палитра", &p_palette, pals, IM_ARRAYSIZE(pals));
      }
      if (ImGui::CollapsingHeader("Эффекты", ImGuiTreeNodeFlags_DefaultOpen)){
        ImGui::SliderFloat("Длина шлейфов (Trail Decay)", &p_trailDecay, 0.0f, 0.98f);
        ImGui::SliderFloat("Интенсивность Bloom", &p_bloomIntensity, 0.0f, 2.5f);
        ImGui::SliderFloat("Порог свечения", &p_bloomThreshold, 0.5f, 3.0f);
        ImGui::SliderFloat("Экспозиция", &p_exposure, 0.5f, 3.0f);
      }
      if (ImGui::CollapsingHeader("Аудио / Audio Reactive", ImGuiTreeNodeFlags_DefaultOpen)){
        ImGui::Checkbox("Включить реакцию на звук", &p_audioReactive);
        const char* srcs[] = { "Системный звук (Loopback)", "Микрофон (Capture)", "Файл (Drag & Drop)" };
        ImGui::Combo("Источник", &p_audioSource, srcs, IM_ARRAYSIZE(srcs));
        if (p_audioSource == 1){
          ImGui::TextDisabled("Вход с микрофона, без вывода на динамики");
        }
        if (p_audioSource == 2){
          if (audio::fileActive()){
            ImGui::Text("Трек: %s", audio::currentTrack().c_str());
            if (ImGui::Button(audio::filePaused() ? "Продолжить" : "Пауза")) audio::pauseFile(!audio::filePaused());
            ImGui::SameLine();
            if (ImGui::Button("Стоп")) audio::stopFile();
          } else {
            ImGui::TextDisabled("Перетащите MP3/WAV в окно для воспроизведения");
          }
        }
        ImGui::SliderFloat("Чувствительность (Audio Gain)", &p_audioGain, 0.0f, 3.0f);
        ImGui::ProgressBar(ab.bass, ImVec2(-1.0f, 0.0f), "Bass");
        ImGui::ProgressBar(ab.mid,  ImVec2(-1.0f, 0.0f), "Mid");
        ImGui::ProgressBar(ab.high, ImVec2(-1.0f, 0.0f), "High");
      }
      if (ImGui::CollapsingHeader("Пресеты", ImGuiTreeNodeFlags_DefaultOpen)){
        if (ImGui::Button("Галактика"))     applyPreset(0); ImGui::SameLine();
        if (ImGui::Button("Сфера"))         applyPreset(1); ImGui::SameLine();
        if (ImGui::Button("Куб"))           applyPreset(2);
        if (ImGui::Button("Тор"))           applyPreset(3); ImGui::SameLine();
        if (ImGui::Button("Большой взрыв")) applyPreset(4);
      }
      if (ImGui::CollapsingHeader("Частицы")){
        static int newCount = 1000000;
        ImGui::InputInt("Количество", &newCount);
        if (newCount < 100000) newCount = 100000;
        if (newCount > 3000000) newCount = 3000000;
        ImGui::SameLine();
        if (ImGui::Button("Применить")) { g_count = newCount; applyPreset(0); }
      }
      ImGui::End();
    }
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

    // fps
    frames++; fpsTimer += delta;
    if (fpsTimer >= 0.5){ fps = (float)(frames / fpsTimer); frameMs = (float)(fpsTimer * 1000.0 / frames); frames = 0; fpsTimer = 0;
      static double lastPrint = 0; if (t - lastPrint > 1.0){ printf("FPS %.1f  frame %.2f ms  particles %d\n", fps, frameMs, g_count); lastPrint = t; } }

    glfwSwapBuffers(win);
    glfwPollEvents();
  }

  audio::shutdown();
  ImGui_ImplOpenGL3_Shutdown();
  ImGui_ImplGlfw_Shutdown();
  ImGui::DestroyContext();
  glfwDestroyWindow(win);
  glfwTerminate();
  return 0;
}