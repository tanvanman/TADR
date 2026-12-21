#pragma once

#include "config.h"
#include <Windows.h>
#include <GL/gl.h>

// The display context and all model GL calls must use the same provider.
// Validate a complete core dispatch before issuing the first model draw.
namespace ModelGl
{
#define TDRAW_GL_CORE(X) \
    X(glBegin) X(glBindTexture) X(glBlendFunc) X(glClear) \
    X(glClearColor) X(glClearDepth) X(glColor4f) X(glColorMask) \
    X(glCullFace) X(glDeleteTextures) X(glDepthFunc) X(glDepthMask) \
    X(glDepthRange) X(glDisable) X(glDrawArrays) X(glDrawBuffer) \
    X(glEnable) X(glEnd) X(glFrontFace) X(glGenTextures) \
    X(glGetBooleanv) X(glGetError) X(glGetIntegerv) X(glGetString) \
    X(glGetTexImage) X(glGetTexLevelParameteriv) X(glInterleavedArrays) X(glIsEnabled) \
    X(glIsTexture) X(glLineWidth) X(glLoadIdentity) X(glMatrixMode) \
    X(glOrtho) X(glPixelStorei) X(glPixelTransferf) X(glPixelTransferi) \
    X(glPopAttrib) X(glPopClientAttrib) X(glPopMatrix) X(glPushAttrib) \
    X(glPushClientAttrib) X(glPushMatrix) X(glReadPixels) X(glScissor) \
    X(glTexCoord2f) X(glTexCoord3f) X(glTexImage2D) X(glTexParameteri) \
    X(glTexSubImage2D) X(glVertex2f) X(glVertex3f) X(glViewport) \
    X(wglGetCurrentContext) X(wglGetProcAddress)

    struct Dispatch
    {
#define DECLARE(name) decltype(&::name) p_##name=nullptr;
        TDRAW_GL_CORE(DECLARE)
#undef DECLARE
    };

    template<class Lookup>
    bool Resolve(Dispatch& output,Lookup lookup,const char*& missing)
    {
        missing=nullptr;
        Dispatch next;
#define RESOLVE(name) next.p_##name=reinterpret_cast<decltype(next.p_##name)>(lookup(#name)); \
        if(!next.p_##name){missing=#name;return false;}
        TDRAW_GL_CORE(RESOLVE)
#undef RESOLVE
        output=next;
        return true;
    }

    inline Dispatch& Core()
    {
        static Dispatch core;
        return core;
    }
#undef TDRAW_GL_CORE
}

#if defined(TDRAW_OWNED_DISPLAY) && !defined(TADR_MODEL_TEST)
#define glBegin (::ModelGl::Core().p_glBegin)
#define glBindTexture (::ModelGl::Core().p_glBindTexture)
#define glBlendFunc (::ModelGl::Core().p_glBlendFunc)
#define glClear (::ModelGl::Core().p_glClear)
#define glClearColor (::ModelGl::Core().p_glClearColor)
#define glClearDepth (::ModelGl::Core().p_glClearDepth)
#define glColor4f (::ModelGl::Core().p_glColor4f)
#define glColorMask (::ModelGl::Core().p_glColorMask)
#define glCullFace (::ModelGl::Core().p_glCullFace)
#define glDeleteTextures (::ModelGl::Core().p_glDeleteTextures)
#define glDepthFunc (::ModelGl::Core().p_glDepthFunc)
#define glDepthMask (::ModelGl::Core().p_glDepthMask)
#define glDepthRange (::ModelGl::Core().p_glDepthRange)
#define glDisable (::ModelGl::Core().p_glDisable)
#define glDrawArrays (::ModelGl::Core().p_glDrawArrays)
#define glDrawBuffer (::ModelGl::Core().p_glDrawBuffer)
#define glEnable (::ModelGl::Core().p_glEnable)
#define glEnd (::ModelGl::Core().p_glEnd)
#define glFrontFace (::ModelGl::Core().p_glFrontFace)
#define glGenTextures (::ModelGl::Core().p_glGenTextures)
#define glGetBooleanv (::ModelGl::Core().p_glGetBooleanv)
#define glGetError (::ModelGl::Core().p_glGetError)
#define glGetIntegerv (::ModelGl::Core().p_glGetIntegerv)
#define glGetString (::ModelGl::Core().p_glGetString)
#define glGetTexImage (::ModelGl::Core().p_glGetTexImage)
#define glGetTexLevelParameteriv (::ModelGl::Core().p_glGetTexLevelParameteriv)
#define glInterleavedArrays (::ModelGl::Core().p_glInterleavedArrays)
#define glIsEnabled (::ModelGl::Core().p_glIsEnabled)
#define glIsTexture (::ModelGl::Core().p_glIsTexture)
#define glLineWidth (::ModelGl::Core().p_glLineWidth)
#define glLoadIdentity (::ModelGl::Core().p_glLoadIdentity)
#define glMatrixMode (::ModelGl::Core().p_glMatrixMode)
#define glOrtho (::ModelGl::Core().p_glOrtho)
#define glPixelStorei (::ModelGl::Core().p_glPixelStorei)
#define glPixelTransferf (::ModelGl::Core().p_glPixelTransferf)
#define glPixelTransferi (::ModelGl::Core().p_glPixelTransferi)
#define glPopAttrib (::ModelGl::Core().p_glPopAttrib)
#define glPopClientAttrib (::ModelGl::Core().p_glPopClientAttrib)
#define glPopMatrix (::ModelGl::Core().p_glPopMatrix)
#define glPushAttrib (::ModelGl::Core().p_glPushAttrib)
#define glPushClientAttrib (::ModelGl::Core().p_glPushClientAttrib)
#define glPushMatrix (::ModelGl::Core().p_glPushMatrix)
#define glReadPixels (::ModelGl::Core().p_glReadPixels)
#define glScissor (::ModelGl::Core().p_glScissor)
#define glTexCoord2f (::ModelGl::Core().p_glTexCoord2f)
#define glTexCoord3f (::ModelGl::Core().p_glTexCoord3f)
#define glTexImage2D (::ModelGl::Core().p_glTexImage2D)
#define glTexParameteri (::ModelGl::Core().p_glTexParameteri)
#define glTexSubImage2D (::ModelGl::Core().p_glTexSubImage2D)
#define glVertex2f (::ModelGl::Core().p_glVertex2f)
#define glVertex3f (::ModelGl::Core().p_glVertex3f)
#define glViewport (::ModelGl::Core().p_glViewport)
#define wglGetCurrentContext (::ModelGl::Core().p_wglGetCurrentContext)
#define wglGetProcAddress (::ModelGl::Core().p_wglGetProcAddress)
#endif
