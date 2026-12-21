/************************************************************************
     File:        SystemGL.h

     Comment:     The system's OpenGL 1.1 and GLU headers, for the course's
                  fixed-function code. Windows spells them GL/GL.h and
                  GL/GLU.h (include/GL, with the import libraries in lib/)
                  and needs windows.h before them; Linux has GL/gl.h and
                  GL/glu.h from Mesa (libglu1-mesa-dev).

*************************************************************************/
#pragma once

#ifdef _WIN32
#include <windows.h>
#include <GL/GL.h>
#include <GL/GLU.h>
#else
#include <GL/gl.h>
#include <GL/glu.h>
#endif
