// Implementations of single-header libraries. Compiled without warnings (see Makefile).
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"
#define CGLTF_IMPLEMENTATION
#include "cgltf.h"
#include "opl3.c" // Nuked-OPL3 (task 06.1)
