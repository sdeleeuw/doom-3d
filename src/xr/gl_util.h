/* Ported unchanged from .claude/skills/xbx-a01-plus/reference/ (tested on the XBX A01+). */
#pragma once
#include <GLES3/gl3.h>
#include <stdbool.h>

/* Compiles and links a shader program; exits the program on error. */
GLuint gl_program(const char *vs, const char *fs);

/* true if the GL context has the extension. */
bool gl_has_extension(const char *name);
