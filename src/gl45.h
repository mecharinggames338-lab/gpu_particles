#pragma once
#include <GLFW/glfw3.h>
#include <cstdint>

#if defined(_WIN32)
#define GLAPI __stdcall
#else
#define GLAPI
#endif

using GLenum     = unsigned int;
using GLuint     = unsigned int;
using GLint      = int;
using GLsizei    = int;
using GLchar     = char;
using GLfloat    = float;
using GLbitfield = unsigned int;
using GLboolean  = unsigned char;

#define GL_POINTS               0x0000
#define GL_TRIANGLES            0x0004
#define GL_FALSE                0
#define GL_TRUE                 1
#define GL_COLOR_BUFFER_BIT     0x00004000
#define GL_SRC_ALPHA            0x0302
#define GL_ONE                  1
#define GL_BLEND                0x0BE2
#define GL_PROGRAM_POINT_SIZE   0x8642
#define GL_DYNAMIC_COPY         0x88EA
#define GL_SHADER_STORAGE_BUFFER 0x90D2
#define GL_READ_WRITE           0x88BA
#define GL_COMPUTE_SHADER       0x91B9
#define GL_VERTEX_SHADER        0x8B31
#define GL_FRAGMENT_SHADER      0x8B30
#define GL_COMPILE_STATUS       0x8B81
#define GL_LINK_STATUS          0x8B82
#define GL_INFO_LOG_LENGTH      0x8B84
#define GL_FLOAT                0x1406
#define GL_RGBA                 0x1908
#define GL_UNSIGNED_BYTE        0x1401
#define GL_SHADER_STORAGE_BARRIER_BIT 0x2000
#define GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT 0x00000001
#define GL_TEXTURE_2D               0x0DE1
#define GL_NEAREST                  0x2600
#define GL_TEXTURE_MAG_FILTER       0x2800
#define GL_TEXTURE_MIN_FILTER       0x2801
#define GL_TEXTURE0                 0x84C0
#define GL_RGBA16F                  0x881A
#define GL_COLOR_ATTACHMENT0        0x8CE0
#define GL_FRAMEBUFFER              0x8D40
#define GL_HALF_FLOAT               0x140B
#define GL_LINEAR                   0x2601
#define GL_TEXTURE_WRAP_S            0x2802
#define GL_TEXTURE_WRAP_T            0x2803
#define GL_CLAMP_TO_EDGE             0x812F
#define GL_TEXTURE1                  0x84C1

// prefixed pointers to avoid clashing with imgui's internal loader
#define GLFN(ret, name, params) typedef ret (GLAPI *PFN_##name) params; PFN_##name glp_##name = nullptr;

GLFN(void,   glGenBuffers,          (GLsizei, GLuint*))
GLFN(void,   glBindBuffer,          (GLenum, GLuint))
GLFN(void,   glBufferData,          (GLenum, intptr_t, const void*, GLenum))
GLFN(void,   glBufferSubData,       (GLenum, intptr_t, intptr_t, const void*))
GLFN(void,   glGenVertexArrays,     (GLsizei, GLuint*))
GLFN(void,   glBindVertexArray,     (GLuint))
GLFN(GLuint, glCreateShader,        (GLenum))
GLFN(void,   glShaderSource,        (GLuint, GLsizei, const GLchar**, const GLint*))
GLFN(void,   glCompileShader,       (GLuint))
GLFN(void,   glGetShaderiv,         (GLuint, GLenum, GLint*))
GLFN(void,   glGetShaderInfoLog,    (GLuint, GLsizei, GLsizei*, GLchar*))
GLFN(void,   glDeleteShader,        (GLuint))
GLFN(GLuint, glCreateProgram,       (void))
GLFN(void,   glAttachShader,        (GLuint, GLuint))
GLFN(void,   glLinkProgram,         (GLuint))
GLFN(void,   glGetProgramiv,        (GLuint, GLenum, GLint*))
GLFN(void,   glGetProgramInfoLog,   (GLuint, GLsizei, GLsizei*, GLchar*))
GLFN(void,   glUseProgram,          (GLuint))
GLFN(GLint,  glGetUniformLocation,  (GLuint, const GLchar*))
GLFN(void,   glUniform1f,           (GLint, GLfloat))
GLFN(void,   glUniform2f,           (GLint, GLfloat, GLfloat))
GLFN(void,   glUniform3f,           (GLint, GLfloat, GLfloat, GLfloat))
GLFN(void,   glUniform4f,           (GLint, GLfloat, GLfloat, GLfloat, GLfloat))
GLFN(void,   glUniform1i,           (GLint, GLint))
GLFN(void,   glUniform1ui,          (GLint, GLuint))
GLFN(void,   glUniformMatrix4fv,    (GLint, GLsizei, GLboolean, const GLfloat*))
GLFN(void,   glEnable,              (GLenum))
GLFN(void,   glDisable,             (GLenum))
GLFN(void,   glViewport,            (GLint, GLint, GLsizei, GLsizei))
GLFN(void,   glClearColor,          (GLfloat, GLfloat, GLfloat, GLfloat))
GLFN(void,   glClear,               (GLbitfield))
GLFN(void,   glDrawArrays,          (GLenum, GLint, GLsizei))
GLFN(void,   glBlendFunc,           (GLenum, GLenum))
GLFN(void,   glDispatchCompute,     (GLuint, GLuint, GLuint))
GLFN(void,   glMemoryBarrier,       (GLbitfield))
GLFN(void,   glBindBufferBase,      (GLenum, GLuint, GLuint))
GLFN(const unsigned char*, glGetString, (GLenum))
GLFN(GLenum, glGetError,            (void))
GLFN(void,   glReadPixels,          (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*))
GLFN(void,   glGenTextures,         (GLsizei, GLuint*))
GLFN(void,   glBindTexture,         (GLenum, GLuint))
GLFN(void,   glTexImage2D,          (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*))
GLFN(void,   glTexParameteri,       (GLenum, GLenum, GLint))
GLFN(void,   glGenFramebuffers,     (GLsizei, GLuint*))
GLFN(void,   glBindFramebuffer,     (GLenum, GLuint))
GLFN(void,   glFramebufferTexture2D,(GLenum, GLenum, GLenum, GLuint, GLint))
GLFN(void,   glActiveTexture,       (GLenum))

inline bool loadGL45(){
  #define LOAD(name) glp_##name = (PFN_##name)glfwGetProcAddress(#name); if(!glp_##name) return false;
  LOAD(glGenBuffers) LOAD(glBindBuffer) LOAD(glBufferData) LOAD(glBufferSubData)
  LOAD(glGenVertexArrays) LOAD(glBindVertexArray)
  LOAD(glCreateShader) LOAD(glShaderSource) LOAD(glCompileShader) LOAD(glGetShaderiv) LOAD(glGetShaderInfoLog) LOAD(glDeleteShader)
  LOAD(glCreateProgram) LOAD(glAttachShader) LOAD(glLinkProgram) LOAD(glGetProgramiv) LOAD(glGetProgramInfoLog) LOAD(glUseProgram)
  LOAD(glGetUniformLocation) LOAD(glUniform1f) LOAD(glUniform2f) LOAD(glUniform3f) LOAD(glUniform4f) LOAD(glUniform1i) LOAD(glUniform1ui) LOAD(glUniformMatrix4fv)
  LOAD(glEnable) LOAD(glDisable) LOAD(glViewport) LOAD(glClearColor) LOAD(glClear) LOAD(glDrawArrays) LOAD(glBlendFunc)
  LOAD(glDispatchCompute) LOAD(glMemoryBarrier) LOAD(glBindBufferBase) LOAD(glGetString) LOAD(glGetError) LOAD(glReadPixels)
  LOAD(glGenTextures) LOAD(glBindTexture) LOAD(glTexImage2D) LOAD(glTexParameteri)
  LOAD(glGenFramebuffers) LOAD(glBindFramebuffer) LOAD(glFramebufferTexture2D) LOAD(glActiveTexture)
  #undef LOAD
  return true;
}