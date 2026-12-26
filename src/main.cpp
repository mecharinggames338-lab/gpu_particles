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

// gl45.h is a hand-rolled loader subset: a couple of enums we need are missing there
#ifndef GL_UNIFORM_BUFFER
#define GL_UNIFORM_BUFFER 0x8A11
#endif
#ifndef GL_ONE_MINUS_SRC_ALPHA
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#endif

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

// ---- black holes: up to 16 gravity centers (static or N-body dynamic) ----
struct BlackHole {
  glm::vec4 posAndMass;     // xyz = position, w = mass
  glm::vec4 colorAndFlags;  // xyz = disk color, w = flags (+1 attract / -1 repel / 0 off)
  glm::vec3 vel{0.0f};      // N-body velocity (CPU only, not uploaded to the GPU)
  bool pinned = false;      // hold the hole in place: physics skips it
};
static BlackHole g_bhs[16];
static float     g_bhSpin[16];
static int       g_bhCount = 0;
static int       g_selBH = -1;    // selected in the UI list
static int       g_hoverBH = -1;  // hovered by the mouse in 3D
static int       g_dragBH = -1;   // being dragged
static int       g_mouseMode = 1; // 1 = normal cursor, 2 = place / move holes
static GLuint    g_bhUbo = 0, g_bhProg = 0;
static float     g_bhStaging[16 * 8 + 16];  // 16 holes * (posAndMass + colorAndFlags) + spin
// N-body dynamics of the holes themselves (CPU side)
static bool  p_bhNBody = true;     // dynamic orbits around the common center of mass
static float p_bhNBodyG = 60.0f;   // gravity between the holes
static float p_bhSoftening = 2.0f; // collision softening for hole-hole pairs
static bool  p_bhAutoOrbit = true; // tangential spawn velocity for new holes

static int addBlackHole(const glm::vec3& pos, float mass = 2.5f, float spin = 1.0f,
                        const glm::vec3& col = glm::vec3(1.0f, 0.55f, 0.15f), float flags = 1.0f,
                        const glm::vec3& vel = glm::vec3(0.0f)){
  if (g_bhCount >= 16) return -1;
  BlackHole& bh = g_bhs[g_bhCount];
  bh.posAndMass = glm::vec4(pos, mass);
  bh.colorAndFlags = glm::vec4(col, flags);
  bh.vel = vel;
  bh.pinned = false;
  g_bhSpin[g_bhCount] = spin;
  return g_bhCount++;
}
static void removeBlackHole(int i){
  if (i < 0 || i >= g_bhCount) return;
  g_bhs[i] = g_bhs[g_bhCount - 1];
  g_bhSpin[i] = g_bhSpin[g_bhCount - 1];
  g_bhCount--;
  if (g_selBH >= g_bhCount) g_selBH = -1;
  if (g_dragBH == i) g_dragBH = -1;
  if (g_hoverBH == i) g_hoverBH = -1;
}
static void clearBlackHoles(){ g_bhCount = 0; g_selBH = -1; g_dragBH = -1; g_hoverBH = -1; }
static void presetBinary(){
  clearBlackHoles();
  const float R = 7.0f, M = 3.0f;
  // circular orbit of two equal masses: v = sqrt(G_bh * M / (4 * R))
  const float v = std::sqrt(p_bhNBodyG * M / (4.0f * R));
  addBlackHole(glm::vec3(-R, 0.0f, 0.0f), M,  1.0f, glm::vec3(1.00f, 0.55f, 0.15f),  1.0f, glm::vec3(0.0f, 0.0f,  v));
  addBlackHole(glm::vec3( R, 0.0f, 0.0f), M, -1.0f, glm::vec3(0.35f, 0.75f, 1.00f),  1.0f, glm::vec3(0.0f, 0.0f, -v));
}
static void presetTriangle(){
  clearBlackHoles();
  const float R = 8.0f, M = 2.5f;
  // equilateral triangle spinning about the common center of mass:
  // v^2 = G_bh * M / (sqrt(3) * R)
  const float v = std::sqrt(p_bhNBodyG * M / (1.7320508f * R));
  for (int i = 0; i < 3; i++){
    float a = 1.5707963f + i * 2.0943951f;
    glm::vec3 p(std::cos(a) * R, 0.0f, std::sin(a) * R);
    // tangential direction of a rotation about the +Y axis: (0,1,0) x p
    glm::vec3 t(p.z, 0.0f, -p.x);
    glm::vec3 vel = t / glm::length(t) * v;
    addBlackHole(p, M, 1.0f, glm::vec3(1.0f, 0.5f, 0.2f), 1.0f, vel);
  }
}
static void uploadBlackHoles(){
  if (!g_bhUbo) return;
  for (int i = 0; i < 16; i++){
    float* s = &g_bhStaging[i * 8];
    const BlackHole& bh = g_bhs[i];
    s[0] = bh.posAndMass.x; s[1] = bh.posAndMass.y; s[2] = bh.posAndMass.z; s[3] = bh.posAndMass.w;
    s[4] = bh.colorAndFlags.x; s[5] = bh.colorAndFlags.y; s[6] = bh.colorAndFlags.z; s[7] = bh.colorAndFlags.w;
    g_bhStaging[128 + i] = g_bhSpin[i];
  }
  glp_glBindBuffer(GL_UNIFORM_BUFFER, g_bhUbo);
  glp_glBufferData(GL_UNIFORM_BUFFER, sizeof(g_bhStaging), g_bhStaging, GL_DYNAMIC_COPY);
}

// pairwise N-body acceleration on hole i (Plummer-softened, sign of the other hole)
static void bhAccel(int i, glm::vec3& out){
  out = glm::vec3(0.0f);
  const BlackHole& a = g_bhs[i];
  const float soft2 = p_bhSoftening * p_bhSoftening;
  for (int j = 0; j < g_bhCount; j++){
    if (j == i) continue;
    const BlackHole& b = g_bhs[j];
    const float mj = b.posAndMass.w;
    if (mj == 0.0f) continue;
    glm::vec3 r = glm::vec3(b.posAndMass) - glm::vec3(a.posAndMass);
    const float d2 = glm::dot(r, r) + soft2;
    // F = G_bh * m_i * m_j / (r^2 + softening^2); the other hole's sign decides
    // whether it pulls (attractor) or pushes (repulsor)
    out += r * (p_bhNBodyG * mj * b.colorAndFlags.w / (d2 * std::sqrt(d2)));
  }
  // weak returning barrier so the holes never leave the camera view
  const float r = glm::length(glm::vec3(a.posAndMass));
  if (r > 25.0f) out -= glm::vec3(a.posAndMass) / r * (r - 25.0f) * 1.5f;
}

// Velocity Verlet with 4 substeps; pinned / dragged holes are frozen
static void stepBlackHoles(float dt){
  if (!p_bhNBody || g_bhCount == 0) return;
  const int SUB = 4;
  const float h = dt / (float)SUB;
  glm::vec3 aOld[16], aNew[16];
  for (int i = 0; i < g_bhCount; i++) bhAccel(i, aOld[i]);
  for (int s = 0; s < SUB; s++){
    for (int i = 0; i < g_bhCount; i++){
      BlackHole& bh = g_bhs[i];
      if (bh.pinned || i == g_dragBH){ bh.vel = glm::vec3(0.0f); continue; }
      bh.posAndMass += glm::vec4(bh.vel * h + aOld[i] * (0.5f * h * h), 0.0f);
    }
    for (int i = 0; i < g_bhCount; i++) bhAccel(i, aNew[i]);
    for (int i = 0; i < g_bhCount; i++){
      BlackHole& bh = g_bhs[i];
      if (bh.pinned || i == g_dragBH) continue;
      bh.vel += (aOld[i] + aNew[i]) * (0.5f * h);
      aOld[i] = aNew[i];
    }
  }
}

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

  // black hole billboards: UBO + program (quad corners come from gl_VertexID)
  glp_glGenBuffers(1, &g_bhUbo);
  g_bhProg = linkProgram(compileShader(GL_VERTEX_SHADER, readFile("shaders/bh.vert")),
                         compileShader(GL_FRAGMENT_SHADER, readFile("shaders/bh.frag")));
  checkLink(g_bhProg, "blackhole");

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
    bool lmb = glfwGetMouseButton(win, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
    bool rmb = glfwGetMouseButton(win, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
    bool shift = glfwGetKey(win, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ||
                 glfwGetKey(win, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS;
    static bool m2LmbPrev = false, m2RmbPrev = false;
    if (!overImGui){
      glm::mat4 invVP = glm::inverse(proj * view);
      glm::vec2 ndc((float)mx / fbW * 2 - 1, 1 - (float)my / fbH * 2);
      glm::vec4 n = invVP * glm::vec4(ndc, -1, 1); n /= n.w;
      glm::vec4 f = invVP * glm::vec4(ndc, 1, 1); f /= f.w;
      rayOrigin = glm::vec3(n); rayDir = glm::normalize(glm::vec3(f) - glm::vec3(n));
      // hover highlight under the cursor (any mode)
      g_hoverBH = -1;
      {
        glm::mat4 VP = proj * view;
        float mxf = (float)mx, myf = (float)my;
        float bestD2 = 900.0f;  // ~30 px pick radius
        for (int i = 0; i < g_bhCount; i++){
          const BlackHole& bh = g_bhs[i];
          glm::vec4 cp = VP * glm::vec4(bh.posAndMass.x, bh.posAndMass.y, bh.posAndMass.z, 1.0f);
          if (cp.w <= 0.0f) continue;
          glm::vec2 s((cp.x / cp.w * 0.5f + 0.5f) * (float)fbW,
                      (1.0f - (cp.y / cp.w * 0.5f + 0.5f)) * (float)fbH);
          float d2 = (s.x - mxf) * (s.x - mxf) + (s.y - myf) * (s.y - myf);
          if (d2 < bestD2){ bestD2 = d2; g_hoverBH = i; }
        }
      }
      if (g_mouseMode == 1){
        if (lmb) mouseMode = 1;
        else if (rmb) mouseMode = 2;
      } else {
        // mode 2: place / drag / delete black holes; cursor particle forces off
        mouseMode = 0;
        if (lmb && !m2LmbPrev){
          if (g_hoverBH >= 0) g_dragBH = g_hoverBH;
          else if (g_bhCount < 16){
            // optional auto-orbit: tangential velocity around the common center of mass
            glm::vec3 pos = rayOrigin + rayDir * camDist;
            glm::vec3 vel(0.0f);
            if (p_bhAutoOrbit && g_bhCount > 0){
              glm::vec3 com(0.0f); float mSum = 0.0f;
              for (int i = 0; i < g_bhCount; i++){
                com += glm::vec3(g_bhs[i].posAndMass) * g_bhs[i].posAndMass.w;
                mSum += g_bhs[i].posAndMass.w;
              }
              com /= std::max(mSum, 1e-3f);
              glm::vec3 r = pos - com;
              float rl = glm::length(r);
              if (rl > 0.5f){
                glm::vec3 t = glm::normalize(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), r));
                vel = t * std::sqrt(p_bhNBodyG * mSum / rl);
              }
            }
            int idx = addBlackHole(pos, 2.5f, 1.0f, glm::vec3(1.0f, 0.55f, 0.15f), 1.0f, vel);
            if (idx >= 0){ g_dragBH = idx; g_selBH = idx; }
          }
        }
        if (!lmb) g_dragBH = -1;
        if (lmb && g_dragBH >= 0 && g_dragBH < g_bhCount){
          // drag in the camera-parallel plane through the hole position
          glm::vec3 nrm = glm::normalize(-rayOrigin);  // camera forward (orbit target = origin)
          float denom = glm::dot(rayDir, nrm);
          if (std::fabs(denom) > 1e-4f){
            glm::vec3 hp = glm::vec3(g_bhs[g_dragBH].posAndMass);
            float tt = glm::dot(hp - rayOrigin, nrm) / denom;
            if (tt > 0.0f)
              g_bhs[g_dragBH].posAndMass =
                glm::vec4(rayOrigin + rayDir * tt, g_bhs[g_dragBH].posAndMass.w);
          }
        }
        if (rmb && !m2RmbPrev && shift && g_hoverBH >= 0) removeBlackHole(g_hoverBH);
      }
    }
    m2LmbPrev = lmb; m2RmbPrev = rmb;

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
    // hotkeys 1 / 2: mouse mode (normal cursor / black holes)
    static bool k1Prev = false, k2Prev = false;
    bool k1 = glfwGetKey(win, GLFW_KEY_1) == GLFW_PRESS;
    if (k1 && !k1Prev && !io.WantCaptureKeyboard) g_mouseMode = 1;
    k1Prev = k1;
    bool k2 = glfwGetKey(win, GLFW_KEY_2) == GLFW_PRESS;
    if (k2 && !k2Prev && !io.WantCaptureKeyboard) g_mouseMode = 2;
    k2Prev = k2;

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
      stepBlackHoles((float)delta);
      uploadBlackHoles();
      glp_glUniform1i(glp_glGetUniformLocation(g_compProg, "uBHCount"), g_bhCount);
      glp_glBindBufferBase(GL_UNIFORM_BUFFER, 0, g_bhUbo);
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

    // ---- black hole billboards: dark horizon + glowing accretion disk (HDR, feeds bloom) ----
    if (g_bhCount > 0){
      glp_glEnable(GL_BLEND);
      glp_glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
      glp_glUseProgram(g_bhProg);
      auto uloc = [&](const char* n){ return glp_glGetUniformLocation(g_bhProg, n); };
      glm::vec3 camRight(view[0][0], view[1][0], view[2][0]);
      glm::vec3 camUp   (view[0][1], view[1][1], view[2][1]);
      glp_glUniformMatrix4fv(uloc("uView"), 1, GL_FALSE, glm::value_ptr(view));
      glp_glUniformMatrix4fv(uloc("uProj"), 1, GL_FALSE, glm::value_ptr(proj));
      glp_glUniform3f(uloc("uRight"), camRight.x, camRight.y, camRight.z);
      glp_glUniform3f(uloc("uUp"), camUp.x, camUp.y, camUp.z);
      glp_glUniform1f(uloc("uTime"), (float)t);
      glp_glUniform1f(uloc("uReact"), aReact);
      glp_glUniform1f(uloc("uBass"), ab.bass);
      for (int i = 0; i < g_bhCount; i++){
        const BlackHole& bh = g_bhs[i];
        if (bh.colorAndFlags.w == 0.0f) continue;  // disabled hole: no visual
        float size = (2.0f + bh.posAndMass.w * 0.55f) * (1.0f + aReact * ab.bass * 0.35f);
        glp_glUniform1f(uloc("uSize"), size);
        glp_glUniform3f(uloc("uCenter"), bh.posAndMass.x, bh.posAndMass.y, bh.posAndMass.z);
        glp_glUniform3f(uloc("uColor"), bh.colorAndFlags.x, bh.colorAndFlags.y, bh.colorAndFlags.z);
        glp_glUniform1f(uloc("uSpin"), g_bhSpin[i]);
        glp_glUniform1f(uloc("uHighlight"), (i == g_selBH || i == g_hoverBH) ? 1.0f : 0.0f);
        glp_glDrawArrays(GL_TRIANGLES, 0, 6);
      }
      // NOTE: keep the (empty) particle VAO bound - drawing with default VAO 0
      // raises GL_INVALID_OPERATION on this driver.
      glp_glDisable(GL_BLEND);
    }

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
        row("1 / 2",          "режим мыши: обычный / чёрные дыры");
        row("Shift+ЛКМ",      "поставить чёрную дыру (режим 2)");
        row("Shift+ПКМ",      "удалить чёрную дыру (режим 2)");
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
      if (ImGui::CollapsingHeader("Чёрные дыры / Black Holes", ImGuiTreeNodeFlags_DefaultOpen)){
        if (ImGui::RadioButton("1 — Обычный", g_mouseMode == 1)) g_mouseMode = 1;
        ImGui::SameLine();
        if (ImGui::RadioButton("2 — Чёрные дыры", g_mouseMode == 2)) g_mouseMode = 2;
        ImGui::TextDisabled(g_mouseMode == 1
          ? "ЛКМ — гравитация курсора, ПКМ — ударная волна"
          : "Shift+ЛКМ — поставить, ЛКМ по дыре — тащить, Shift+ПКМ — удалить");
        ImGui::Text("Активных чёрных дыр: %d / 16", g_bhCount);
        if (ImGui::Button("Добавить в центр")) addBlackHole(glm::vec3(0.0f, 0.0f, 0.0f));
        ImGui::SameLine();
        if (ImGui::Button("Удалить все")) clearBlackHoles();
        if (ImGui::Button("Двойная система")) presetBinary();
        ImGui::SameLine();
        if (ImGui::Button("Тройной треугольник")) presetTriangle();
        ImGui::SameLine();
        if (ImGui::Button("Очистить все дыры")) clearBlackHoles();
        ImGui::Checkbox("Динамические орбиты (N-Body)", &p_bhNBody);
        if (p_bhNBody){
          ImGui::SliderFloat("Гравитация между дырами (N-Body G)", &p_bhNBodyG, 0.0f, 300.0f, "%.1f");
          ImGui::SliderFloat("Мягкость столкновений (Softening)", &p_bhSoftening, 0.1f, 10.0f, "%.2f");
        }
        ImGui::Checkbox("Авто-орбита при спавне", &p_bhAutoOrbit);
        if (g_bhCount > 0){
          ImGui::Separator();
          for (int i = 0; i < g_bhCount; i++){
            const BlackHole& bh = g_bhs[i];
            const char* kind = bh.colorAndFlags.w > 0.5f ? "аттрактор" :
                               (bh.colorAndFlags.w < -0.5f ? "репульсор" : "выкл");
            char label[96];
            snprintf(label, sizeof(label), "Дыра %d — %s, m=%.1f", i + 1, kind, bh.posAndMass.w);
            if (ImGui::Selectable(label, i == g_selBH)) g_selBH = i;
          }
          if (g_selBH >= 0 && g_selBH < g_bhCount){
            ImGui::Separator();
            BlackHole& bh = g_bhs[g_selBH];
            ImGui::SliderFloat("Масса / сила", &bh.posAndMass.w, 0.0f, 10.0f);
            int type = bh.colorAndFlags.w > 0.5f ? 0 : (bh.colorAndFlags.w < -0.5f ? 1 : 2);
            const char* types[] = { "Аттрактор (притяжение)", "Репульсор (отталкивание)", "Выключена" };
            if (ImGui::Combo("Тип", &type, types, IM_ARRAYSIZE(types)))
              bh.colorAndFlags.w = (type == 0) ? 1.0f : (type == 1 ? -1.0f : 0.0f);
            ImGui::SliderFloat("Закручивание (Vortex spin)", &g_bhSpin[g_selBH], -3.0f, 3.0f);
            ImGui::ColorEdit3("Цвет аккреционного диска", &bh.colorAndFlags[0]);
            ImGui::Checkbox("Закрепить позицию (Pin)", &bh.pinned);
            if (ImGui::Button("Обнулить скорость")) bh.vel = glm::vec3(0.0f);
            if (ImGui::Button("Удалить")) removeBlackHole(g_selBH);
          }
        }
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