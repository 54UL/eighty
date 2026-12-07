#pragma once

// Unified OpenGL / OpenGL ES header inclusion.
// On Android/iOS, uses GLES3; on desktop, uses GLEW + GL.
// Define IMGUI_IMPL_OPENGL_ES3 in CMake for mobile targets.

#if defined(IMGUI_IMPL_OPENGL_ES3)
#  include <GLES3/gl3.h>
#elif defined(IMGUI_IMPL_OPENGL_ES2)
#  include <GLES2/gl2.h>
#else
#  include <GL/glew.h>
#  include <GL/gl.h>
#  define EIGHTY_HAS_GLEW 1
#endif
