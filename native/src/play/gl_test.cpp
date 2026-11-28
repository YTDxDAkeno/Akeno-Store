// Akeno Gaming Hub - "--gl-test": a GPU diagnostic for the GL foundation (native/tools/opengl.sh).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Play mode is a fresh process, so the hub's software-rendered SDL window does not exist here:
// on the PS5 the test owns the screen through ps5-opengl's EGL (native window 0, as its SDK
// requires) and never initialises SDL video; on the host it uses an SDL OpenGL window. It clears
// the screen in changing colours for a few seconds, reads one pixel back, and writes
// <data>/launch/gl-test.txt with the GL strings and the result.
#ifdef AKENO_WITH_GL
#include "core/fs.hpp"
#include "platform/platform.hpp"
#include "play/play.hpp"

#include <SDL.h>
#include <cstdint>
#include <cstdlib>
#include <string>

#ifndef AKENO_HOST
#include <EGL/egl.h>
#endif

namespace akeno::play
{
namespace
{

// GL 1.x entry points, resolved at run time on both platforms (no GL headers needed).
using GLenum = unsigned int;
using GLbitfield = unsigned int;
using GLint = int;
using GLsizei = int;
using GLfloat = float;
constexpr GLenum kVendor = 0x1F00, kRenderer = 0x1F01, kVersion = 0x1F02, kRgba = 0x1908, kUnsignedByte = 0x1401;
constexpr GLbitfield kColorBufferBit = 0x00004000;

struct Gl
{
    void (*ClearColor)(GLfloat, GLfloat, GLfloat, GLfloat) = nullptr;
    void (*Clear)(GLbitfield) = nullptr;
    void (*Viewport)(GLint, GLint, GLsizei, GLsizei) = nullptr;
    void (*Finish)() = nullptr;
    void (*ReadPixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *) = nullptr;
    const unsigned char *(*GetString)(GLenum) = nullptr;

    template <typename Lookup> bool load(Lookup lookup)
    {
        ClearColor = reinterpret_cast<decltype(ClearColor)>(lookup("glClearColor"));
        Clear = reinterpret_cast<decltype(Clear)>(lookup("glClear"));
        Viewport = reinterpret_cast<decltype(Viewport)>(lookup("glViewport"));
        Finish = reinterpret_cast<decltype(Finish)>(lookup("glFinish"));
        ReadPixels = reinterpret_cast<decltype(ReadPixels)>(lookup("glReadPixels"));
        GetString = reinterpret_cast<decltype(GetString)>(lookup("glGetString"));
        return ClearColor && Clear && Viewport && Finish && ReadPixels && GetString;
    }
    std::string string(GLenum name) const
    {
        const unsigned char *text = GetString(name);
        return text ? reinterpret_cast<const char *>(text) : "?";
    }
};

// The platform half: a fullscreen GL context and its swap.
struct Surface
{
#ifdef AKENO_HOST
    SDL_Window *window = nullptr;
    SDL_GLContext context = nullptr;
#else
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLSurface surface = EGL_NO_SURFACE;
    EGLContext context = EGL_NO_CONTEXT;
#endif
    int width = 1920, height = 1080;

    bool open(Gl &gl, std::string &error)
    {
#ifdef AKENO_HOST
        if (SDL_Init(SDL_INIT_VIDEO) != 0)
            return error = std::string("SDL_Init: ") + SDL_GetError(), false;
        window = SDL_CreateWindow("Akeno GL-Test", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 720,
                                  SDL_WINDOW_OPENGL);
        if (!window || !(context = SDL_GL_CreateContext(window)))
            return error = std::string("OpenGL-Kontext: ") + SDL_GetError(), false;
        SDL_GL_GetDrawableSize(window, &width, &height);
        return gl.load([](const char *name) { return SDL_GL_GetProcAddress(name); }) ||
               (error = "GL-Funktionen fehlen", false);
#else
        // ps5-opengl: EGL_DEFAULT_DISPLAY, native window 0 and NULL attributes; 1080p60 by default.
        display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (display == EGL_NO_DISPLAY || !eglInitialize(display, nullptr, nullptr))
            return error = "eglInitialize fehlgeschlagen", false;
        eglBindAPI(EGL_OPENGL_API);
        const EGLint config_attributes[] = {EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_SURFACE_TYPE,
                                            EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE};
        EGLConfig config = nullptr;
        EGLint count = 0;
        if (!eglChooseConfig(display, config_attributes, &config, 1, &count) || count < 1)
            return error = "eglChooseConfig: keine passende Konfiguration", false;
        surface = eglCreateWindowSurface(display, config, 0, nullptr);
        if (surface == EGL_NO_SURFACE)
            return error = "eglCreateWindowSurface fehlgeschlagen", false;
        const EGLint context_attributes[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 3, EGL_NONE};
        context = eglCreateContext(display, config, EGL_NO_CONTEXT, context_attributes);
        if (context == EGL_NO_CONTEXT || !eglMakeCurrent(display, surface, surface, context))
            return error = "eglCreateContext/eglMakeCurrent fehlgeschlagen", false;
        eglQuerySurface(display, surface, EGL_WIDTH, &width);
        eglQuerySurface(display, surface, EGL_HEIGHT, &height);
        return gl.load([](const char *name) { return reinterpret_cast<void *>(eglGetProcAddress(name)); }) ||
               (error = "GL-Funktionen fehlen", false);
#endif
    }
    void swap()
    {
#ifdef AKENO_HOST
        SDL_GL_SwapWindow(window);
#else
        eglSwapBuffers(display, surface);
#endif
    }
    void close()
    {
#ifdef AKENO_HOST
        if (context)
            SDL_GL_DeleteContext(context);
        if (window)
            SDL_DestroyWindow(window);
        SDL_Quit();
#else
        if (display != EGL_NO_DISPLAY)
        {
            eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            if (context != EGL_NO_CONTEXT)
                eglDestroyContext(display, context);
            if (surface != EGL_NO_SURFACE)
                eglDestroySurface(display, surface);
            eglTerminate(display);
        }
#endif
    }
};

} // namespace

int run_gl_test(std::string &error)
{
    const std::string report_path = fs::join(platform::data_dir(), "launch/gl-test.txt");
    fs::make_dirs(fs::join(platform::data_dir(), "launch"));
    int frames = 300; // five seconds at 60 Hz
    if (const char *forced = std::getenv("AKENO_GL_TEST_FRAMES"); forced && std::atoi(forced) > 0)
        frames = std::atoi(forced);
    Gl gl;
    Surface surface;
    std::string report;
    int code = -1;
    if (surface.open(gl, error))
    {
        report = "GL_VENDOR: " + gl.string(kVendor) + "\nGL_RENDERER: " + gl.string(kRenderer) +
                 "\nGL_VERSION: " + gl.string(kVersion) + "\nOberfläche: " + std::to_string(surface.width) + "x" +
                 std::to_string(surface.height) + "\n";
        platform::log("[gl-test] %s", report.c_str());
        gl.Viewport(0, 0, surface.width, surface.height);
        std::uint8_t pixel[4] = {0, 0, 0, 0};
        const std::uint64_t start = SDL_GetTicks64();
        for (int frame = 0; frame < frames; ++frame)
        {
            // Red, green, blue, one second each, then again; the last frame is pure green.
            const int phase = frame == frames - 1 ? 1 : (frame / 60) % 3;
            gl.ClearColor(phase == 0 ? 1.0f : 0.0f, phase == 1 ? 1.0f : 0.0f, phase == 2 ? 1.0f : 0.0f, 1.0f);
            gl.Clear(kColorBufferBit);
            if (frame == frames - 1)
            {
                gl.Finish();
                gl.ReadPixels(surface.width / 2, surface.height / 2, 1, 1, kRgba, kUnsignedByte, pixel);
            }
            surface.swap();
        }
        const double seconds = (SDL_GetTicks64() - start) / 1000.0;
        const bool green = pixel[0] < 16 && pixel[1] > 240 && pixel[2] < 16;
        report += "Bilder: " + std::to_string(frames) + " in " + std::to_string(seconds) + " s\nPixel (Mitte): " +
                  std::to_string(pixel[0]) + "," + std::to_string(pixel[1]) + "," + std::to_string(pixel[2]) +
                  "\nErgebnis: " + (green ? "bestanden" : "Pixel falsch") + "\n";
        code = green ? 0 : 1;
        if (!green)
            error = "OpenGL-Test: das zurückgelesene Pixel ist nicht grün";
    }
    surface.close();
    if (code < 0)
        report += "Ergebnis: fehlgeschlagen (" + error + ")\n";
    fs::write_atomic(report_path, report);
    platform::log("[gl-test] %s", code == 0 ? "passed" : error.c_str());
    return code;
}

} // namespace akeno::play
#endif
