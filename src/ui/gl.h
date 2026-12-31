// The OpenGL 3.2 functions the canvas uses, loaded at run time, so the program starts without libGL being linked in.
#pragma once

#define GL_GLEXT_PROTOTYPES
#include <SDL3/SDL_opengl.h>

#define MBOX_GL(X) \
  X(glActiveTexture) X(glAttachShader) X(glBindAttribLocation) X(glBindBuffer) X(glBindBufferRange) X(glBindTexture) \
  X(glBindVertexArray) X(glBlendFuncSeparate) X(glBufferData) X(glColorMask) X(glCompileShader) X(glCreateProgram) \
  X(glCreateShader) X(glCullFace) X(glDeleteBuffers) X(glDeleteProgram) X(glDeleteShader) X(glDeleteTextures) \
  X(glDeleteVertexArrays) X(glDisable) X(glDisableVertexAttribArray) X(glDrawArrays) X(glEnable) \
  X(glEnableVertexAttribArray) X(glFinish) X(glFrontFace) X(glGenBuffers) X(glGenTextures) X(glGenVertexArrays) \
  X(glGenerateMipmap) X(glGetError) X(glGetIntegerv) X(glGetProgramInfoLog) X(glGetProgramiv) X(glGetShaderInfoLog) \
  X(glGetShaderiv) X(glGetUniformBlockIndex) X(glGetUniformLocation) X(glLinkProgram) X(glPixelStorei) \
  X(glShaderSource) X(glStencilFunc) X(glStencilMask) X(glStencilOp) X(glStencilOpSeparate) X(glTexImage2D) \
  X(glTexParameteri) X(glTexSubImage2D) X(glUniform1i) X(glUniform2fv) X(glUniform4fv) X(glUniformBlockBinding) \
  X(glUseProgram) X(glVertexAttribPointer) X(glViewport) X(glClearColor) X(glClear) X(glReadPixels)

namespace gl {
#define X(name) extern decltype(&::name) p_##name;
MBOX_GL(X)
#undef X
bool Load();
}  // namespace gl
