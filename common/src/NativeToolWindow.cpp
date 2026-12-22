#include "rox_viewer/NativeToolWindow.h"
#include "rox_viewer/ImGuiRoxBackend.h"

#include <RoxInput/RoxButtonCodes.h>
#include <RoxLogger/RoxLogger.h>
#include <algorithm>
#include <cstring>
#include <imgui.h>
#include <imgui_impl_opengl3_loader.h>

#if defined(__linux__)

#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <clocale>
#include <dlfcn.h>
#include <unistd.h>

namespace
{
    typedef struct __GLXcontextRec* GLXContext;
    typedef struct __GLXFBConfigRec* GLXFBConfig;
    typedef XID GLXDrawable;

    constexpr int kGlxDoubleBuffer             = 5;
    constexpr int kGlxRedSize                  = 8;
    constexpr int kGlxGreenSize                = 9;
    constexpr int kGlxBlueSize                 = 10;
    constexpr int kGlxAlphaSize                = 11;
    constexpr int kGlxDepthSize                = 12;
    constexpr int kGlxStencilSize              = 13;
    constexpr int kGlxXVisualType              = 0x22;
    constexpr int kGlxTrueColor                = 0x8002;
    constexpr int kGlxDrawableType             = 0x8010;
    constexpr int kGlxRenderType               = 0x8011;
    constexpr int kGlxXRenderable              = 0x8012;
    constexpr int kGlxRgbaType                 = 0x8014;
    constexpr int kGlxWindowBit                = 0x00000001;
    constexpr int kGlxRgbaBit                  = 0x00000001;

    constexpr int kGlxContextMajorVersionArb   = 0x2091;
    constexpr int kGlxContextMinorVersionArb   = 0x2092;
    constexpr int kGlxContextFlagsArb          = 0x2094;
    constexpr int kGlxContextProfileMaskArb    = 0x9126;
    constexpr int kGlxContextCoreProfileBitArb = 0x00000001;

    typedef Bool         (*PFNGLXQUERYVERSIONPROC)(Display*, int*, int*);
    typedef GLXFBConfig* (*PFNGLXCHOOSEFBCONFIGPROC)(Display*, int, const int*, int*);
    typedef XVisualInfo* (*PFNGLXGETVISUALFROMFBCONFIGPROC)(Display*, GLXFBConfig);
    typedef GLXContext   (*PFNGLXCREATENEWCONTEXTPROC)(Display*, GLXFBConfig, int, GLXContext, Bool);
    typedef Bool         (*PFNGLXMAKECURRENTPROC)(Display*, GLXDrawable, GLXContext);
    typedef void         (*PFNGLXSWAPBUFFERSPROC)(Display*, GLXDrawable);
    typedef void         (*PFNGLXDESTROYCONTEXTPROC)(Display*, GLXContext);
    typedef const char*  (*PFNGLXQUERYEXTENSIONSSTRINGPROC)(Display*, int);
    typedef void*        (*PFNGLXGETPROCADDRESSPROC)(const unsigned char*);
    typedef Display*     (*PFNGLXGETCURRENTDISPLAYPROC)();
    typedef GLXDrawable  (*PFNGLXGETCURRENTDRAWABLEPROC)();
    typedef GLXContext   (*PFNGLXGETCURRENTCONTEXTPROC)();

    typedef GLXContext   (*PFNGLXCREATECONTEXTATTRIBSARBPROC)(Display*, GLXFBConfig, GLXContext, Bool, const int*);
    typedef void         (*PFNGLXSWAPINTERVALEXTPROC)(Display*, GLXDrawable, int);
    typedef int          (*PFNGLXSWAPINTERVALMESAPROC)(unsigned int);
    typedef int          (*PFNGLXSWAPINTERVALSGIPROC)(int);

    struct ToolGLXApi
    {
        void* lib = nullptr;

        PFNGLXQUERYVERSIONPROC          glxQueryVersion = nullptr;
        PFNGLXCHOOSEFBCONFIGPROC        glxChooseFBConfig = nullptr;
        PFNGLXGETVISUALFROMFBCONFIGPROC glxGetVisualFromFBConfig = nullptr;
        PFNGLXCREATENEWCONTEXTPROC      glxCreateNewContext = nullptr;
        PFNGLXMAKECURRENTPROC           glxMakeCurrent = nullptr;
        PFNGLXSWAPBUFFERSPROC           glxSwapBuffers = nullptr;
        PFNGLXDESTROYCONTEXTPROC        glxDestroyContext = nullptr;
        PFNGLXQUERYEXTENSIONSSTRINGPROC glxQueryExtensionsString = nullptr;
        PFNGLXGETPROCADDRESSPROC        glxGetProcAddress = nullptr;
        PFNGLXGETCURRENTDISPLAYPROC     glxGetCurrentDisplay = nullptr;
        PFNGLXGETCURRENTDRAWABLEPROC    glxGetCurrentDrawable = nullptr;
        PFNGLXGETCURRENTCONTEXTPROC     glxGetCurrentContext = nullptr;

        bool load()
        {
            if (lib)
                return true;

            const char* names[] = { "libGL.so.1", "libGL.so" };
            for (const char* name : names)
            {
                lib = dlopen(name, RTLD_NOW | RTLD_GLOBAL);
                if (lib)
                    break;
            }
            if (!lib)
                return false;

            glxQueryVersion          = (PFNGLXQUERYVERSIONPROC)dlsym(lib, "glXQueryVersion");
            glxChooseFBConfig        = (PFNGLXCHOOSEFBCONFIGPROC)dlsym(lib, "glXChooseFBConfig");
            glxGetVisualFromFBConfig = (PFNGLXGETVISUALFROMFBCONFIGPROC)dlsym(lib, "glXGetVisualFromFBConfig");
            glxCreateNewContext      = (PFNGLXCREATENEWCONTEXTPROC)dlsym(lib, "glXCreateNewContext");
            glxMakeCurrent           = (PFNGLXMAKECURRENTPROC)dlsym(lib, "glXMakeCurrent");
            glxSwapBuffers           = (PFNGLXSWAPBUFFERSPROC)dlsym(lib, "glXSwapBuffers");
            glxDestroyContext        = (PFNGLXDESTROYCONTEXTPROC)dlsym(lib, "glXDestroyContext");
            glxQueryExtensionsString = (PFNGLXQUERYEXTENSIONSSTRINGPROC)dlsym(lib, "glXQueryExtensionsString");
            glxGetProcAddress        = (PFNGLXGETPROCADDRESSPROC)dlsym(lib, "glXGetProcAddressARB");
            glxGetCurrentDisplay     = (PFNGLXGETCURRENTDISPLAYPROC)dlsym(lib, "glXGetCurrentDisplay");
            glxGetCurrentDrawable    = (PFNGLXGETCURRENTDRAWABLEPROC)dlsym(lib, "glXGetCurrentDrawable");
            glxGetCurrentContext     = (PFNGLXGETCURRENTCONTEXTPROC)dlsym(lib, "glXGetCurrentContext");

            if (!glxQueryVersion || !glxChooseFBConfig || !glxGetVisualFromFBConfig ||
                !glxCreateNewContext || !glxMakeCurrent || !glxSwapBuffers ||
                !glxDestroyContext || !glxQueryExtensionsString || !glxGetProcAddress ||
                !glxGetCurrentDisplay || !glxGetCurrentDrawable || !glxGetCurrentContext)
            {
                dlclose(lib);
                lib = nullptr;
                return false;
            }
            return true;
        }
    };

    ToolGLXApi& glxApi()
    {
        static ToolGLXApi api;
        return api;
    }

    bool hasGlxExt(const char* list, const char* ext)
    {
        if (!list || !ext)
            return false;
        const size_t len = std::strlen(ext);
        for (const char* p = std::strstr(list, ext); p; p = std::strstr(p + len, ext))
        {
            const bool start_ok = (p == list) || (p[-1] == ' ');
            const bool end_ok = (p[len] == ' ') || (p[len] == '\0');
            if (start_ok && end_ok)
                return true;
        }
        return false;
    }

    bool s_x_error = false;
    int trapXError(Display*, XErrorEvent*)
    {
        s_x_error = true;
        return 0;
    }

    class ScopedGlAndImGuiContext
    {
    public:
        ScopedGlAndImGuiContext()
            : m_glx(glxApi()),
              m_prev_dpy(m_glx.lib ? m_glx.glxGetCurrentDisplay() : nullptr),
              m_prev_drawable(m_glx.lib ? m_glx.glxGetCurrentDrawable() : 0),
              m_prev_gl_ctx(m_glx.lib ? m_glx.glxGetCurrentContext() : nullptr),
              m_prev_imgui(ImGui::GetCurrentContext())
        {
        }

        ~ScopedGlAndImGuiContext()
        {
            if (m_glx.lib)
            {
                if (m_prev_dpy && m_prev_gl_ctx && m_prev_drawable)
                    m_glx.glxMakeCurrent(m_prev_dpy, m_prev_drawable, m_prev_gl_ctx);
            }
            ImGui::SetCurrentContext(m_prev_imgui);
        }

        ScopedGlAndImGuiContext(const ScopedGlAndImGuiContext&) = delete;
        ScopedGlAndImGuiContext& operator=(const ScopedGlAndImGuiContext&) = delete;

    private:
        ToolGLXApi& m_glx;
        Display* m_prev_dpy;
        GLXDrawable m_prev_drawable;
        GLXContext m_prev_gl_ctx;
        ImGuiContext* m_prev_imgui;
    };

    template<typename Callback>
    void forEachCodepoint(const char* str, int length, Callback callback)
    {
        const unsigned char* cur = reinterpret_cast<const unsigned char*>(str);
        const unsigned char* end = cur + length;
        while (cur < end)
        {
            unsigned int cp = *cur++;
            int extra = 0;
            if (cp >= 0xF0)      { cp &= 0x07; extra = 3; }
            else if (cp >= 0xE0) { cp &= 0x0F; extra = 2; }
            else if (cp >= 0xC0) { cp &= 0x1F; extra = 1; }
            for (; extra > 0 && cur < end; --extra)
                cp = (cp << 6) | (*cur++ & 0x3F);
            callback(cp);
        }
    }

    unsigned int translateX11Key(unsigned long keysym)
    {
        if (keysym >= XK_a && keysym <= XK_z)
            return ::RoxInput::KEY_A + static_cast<unsigned int>(keysym - XK_a);
        if (keysym >= XK_A && keysym <= XK_Z)
            return ::RoxInput::KEY_A + static_cast<unsigned int>(keysym - XK_A);
        if (keysym >= XK_0 && keysym <= XK_9)
            return ::RoxInput::KEY_0 + static_cast<unsigned int>(keysym - XK_0);
        if (keysym >= XK_F1 && keysym <= XK_F12)
            return ::RoxInput::KEY_F1 + static_cast<unsigned int>(keysym - XK_F1);

        switch (keysym)
        {
        case XK_Shift_L:      return ::RoxInput::KEY_SHIFT;
        case XK_Shift_R:      return ::RoxInput::KEY_SHIFT_R;
        case XK_Control_L:    return ::RoxInput::KEY_CONTROL;
        case XK_Control_R:    return ::RoxInput::KEY_CONTROL_R;
        case XK_Alt_L:        return ::RoxInput::KEY_ALT;
        case XK_Alt_R:        return ::RoxInput::KEY_ALT_R;
        case XK_Caps_Lock:    return ::RoxInput::KEY_CAPITAL;
        case XK_Escape:       return ::RoxInput::KEY_ESCAPE;
        case XK_space:        return ::RoxInput::KEY_SPACE;
        case XK_Return:
        case XK_KP_Enter:     return ::RoxInput::KEY_RETURN;
        case XK_Tab:
        case XK_ISO_Left_Tab: return ::RoxInput::KEY_TAB;
        case XK_Pause:        return ::RoxInput::KEY_PAUSE;
        case XK_Page_Up:      return ::RoxInput::KEY_PAGE_UP;
        case XK_Page_Down:    return ::RoxInput::KEY_PAGE_DOWN;
        case XK_End:          return ::RoxInput::KEY_END;
        case XK_Home:         return ::RoxInput::KEY_HOME;
        case XK_Insert:       return ::RoxInput::KEY_INSERT;
        case XK_Delete:       return ::RoxInput::KEY_DELETE;
        case XK_BackSpace:    return ::RoxInput::KEY_BACKSPACE;
        case XK_Up:           return ::RoxInput::KEY_UP;
        case XK_Down:         return ::RoxInput::KEY_DOWN;
        case XK_Left:         return ::RoxInput::KEY_LEFT;
        case XK_Right:        return ::RoxInput::KEY_RIGHT;
        case XK_comma:        return ::RoxInput::KEY_COMMA;
        case XK_period:       return ::RoxInput::KEY_PERIOD;
        case XK_bracketleft:  return ::RoxInput::KEY_BRACKET_LEFT;
        case XK_bracketright: return ::RoxInput::KEY_BRACKET_RIGHT;
        default:              return 0;
        }
    }
} // namespace

namespace RoxViewer
{

struct NativeToolWindow::Impl
{
    Display* display = nullptr;
    Window window = 0;
    Colormap colormap = 0;
    Atom wm_delete = 0;
    GLXContext context = nullptr;
    XIM input_method = nullptr;
    XIC input_context = nullptr;
    bool key_down[256] = {};
    ImGuiRoxBackend imgui;

    void applyTitle(const std::string& title)
    {
        if (!display || !window)
            return;
        XStoreName(display, window, title.c_str());
        Atom net_wm_name = XInternAtom(display, "_NET_WM_NAME", False);
        Atom utf8_string = XInternAtom(display, "UTF8_STRING", False);
        XChangeProperty(display, window, net_wm_name, utf8_string, 8, PropModeReplace,
                        reinterpret_cast<const unsigned char*>(title.c_str()),
                        static_cast<int>(title.size()));
        XFlush(display);
    }

    void pollEvents(NativeToolWindow& owner)
    {
        if (!display || !window)
            return;

        while (XPending(display))
        {
            XEvent ev;
            XNextEvent(display, &ev);

            if (input_context && XFilterEvent(&ev, None))
                continue;

            switch (ev.type)
            {
            case ClientMessage:
                if (static_cast<unsigned long>(ev.xclient.data.l[0]) == wm_delete)
                    owner.setVisible(false);
                break;

            case ConfigureNotify:
                owner.m_width = static_cast<unsigned int>(std::max(1, ev.xconfigure.width));
                owner.m_height = static_cast<unsigned int>(std::max(1, ev.xconfigure.height));
                break;

            case FocusIn:
                if (input_context)
                    XSetICFocus(input_context);
                break;

            case FocusOut:
                if (input_context)
                    XUnsetICFocus(input_context);
                std::memset(key_down, 0, sizeof(key_down));
                imgui.clearInputState();
                break;

            case MotionNotify:
                imgui.onMouseMove(ev.xmotion.x, ev.xmotion.y);
                break;

            case ButtonPress:
            case ButtonRelease:
            {
                const bool pressed = (ev.type == ButtonPress);
                switch (ev.xbutton.button)
                {
                case Button1: imgui.onMouseButton(::RoxInput::MOUSE_LEFT, pressed); break;
                case Button2: imgui.onMouseButton(::RoxInput::MOUSE_MIDDLE, pressed); break;
                case Button3: imgui.onMouseButton(::RoxInput::MOUSE_RIGHT, pressed); break;
                case Button4: if (pressed) imgui.onMouseScroll(0, 1); break;
                case Button5: if (pressed) imgui.onMouseScroll(0, -1); break;
                case 6:       if (pressed) imgui.onMouseScroll(-1, 0); break;
                case 7:       if (pressed) imgui.onMouseScroll(1, 0); break;
                default: break;
                }
                break;
            }

            case KeyPress:
            {
                const unsigned int kc = ev.xkey.keycode & 0xff;
                const bool autorepeat = key_down[kc];
                key_down[kc] = true;

                const unsigned int rox_key = translateX11Key(XLookupKeysym(&ev.xkey, 0));
                if (rox_key)
                    imgui.onKey(rox_key, true);

                char buf[64];
                KeySym ks = 0;
                int len = 0;
                if (input_context)
                {
                    Status status = 0;
                    len = Xutf8LookupString(input_context, &ev.xkey, buf, sizeof(buf) - 1, &ks, &status);
                    if (status != XLookupChars && status != XLookupBoth)
                        len = 0;
                }
                else
                {
                    len = XLookupString(&ev.xkey, buf, sizeof(buf) - 1, &ks, nullptr);
                }

                if (len > 0)
                {
                    forEachCodepoint(buf, len, [&](unsigned int cp) {
                        if (cp >= 32)
                            imgui.onCharcode(cp, true, autorepeat);
                    });
                }
                break;
            }

            case KeyRelease:
            {
                const unsigned int kc = ev.xkey.keycode & 0xff;
                key_down[kc] = false;
                const unsigned int rox_key = translateX11Key(XLookupKeysym(&ev.xkey, 0));
                if (rox_key)
                    imgui.onKey(rox_key, false);
                break;
            }

            default:
                break;
            }
        }
    }
};

NativeToolWindow::NativeToolWindow()
    : m_impl(new Impl()),
      m_width(0),
      m_height(0),
      m_created(false),
      m_visible(false)
{
}

NativeToolWindow::~NativeToolWindow()
{
    destroy();
    delete m_impl;
    m_impl = nullptr;
}

bool NativeToolWindow::create(const char* title, int x, int y, unsigned int w, unsigned int h)
{
    destroy();

    m_title = title ? title : "Rox Tool Window";
    m_width = std::max(280u, w);
    m_height = std::max(240u, h);

    ToolGLXApi& glx = glxApi();
    if (!glx.load())
    {
        RoxLogger::log() << "[ToolWindow] ERROR: Failed to load libGL.so.1 for '" << m_title << "'\n";
        return false;
    }

    ScopedGlAndImGuiContext saved_ctx;
    std::setlocale(LC_CTYPE, "");

    m_impl->display = XOpenDisplay(nullptr);
    if (!m_impl->display)
    {
        RoxLogger::log() << "[ToolWindow] ERROR: XOpenDisplay failed for '" << m_title << "'\n";
        return false;
    }

    int glx_major = 0, glx_minor = 0;
    if (!glx.glxQueryVersion(m_impl->display, &glx_major, &glx_minor) || (glx_major == 1 && glx_minor < 3))
    {
        RoxLogger::log() << "[ToolWindow] ERROR: GLX 1.3+ required for '" << m_title << "'\n";
        destroy();
        return false;
    }

    const int screen = DefaultScreen(m_impl->display);
    const Window root = RootWindow(m_impl->display, screen);

    const int fb_attribs[] = {
        kGlxXRenderable,  True,
        kGlxDrawableType, kGlxWindowBit,
        kGlxRenderType,   kGlxRgbaBit,
        kGlxXVisualType,  kGlxTrueColor,
        kGlxRedSize,      8,
        kGlxGreenSize,    8,
        kGlxBlueSize,     8,
        kGlxAlphaSize,    8,
        kGlxDepthSize,    0,
        kGlxStencilSize,  0,
        kGlxDoubleBuffer, True,
        None
    };

    int count = 0;
    GLXFBConfig* configs = glx.glxChooseFBConfig(m_impl->display, screen, fb_attribs, &count);
    GLXFBConfig fb_config = (configs && count > 0) ? configs[0] : nullptr;
    if (configs)
        XFree(configs);

    if (!fb_config)
    {
        RoxLogger::log() << "[ToolWindow] ERROR: No suitable GLXFBConfig for '" << m_title << "'\n";
        destroy();
        return false;
    }

    XVisualInfo* visual = glx.glxGetVisualFromFBConfig(m_impl->display, fb_config);
    if (!visual)
    {
        destroy();
        return false;
    }

    m_impl->colormap = XCreateColormap(m_impl->display, root, visual->visual, AllocNone);

    XSetWindowAttributes swa;
    std::memset(&swa, 0, sizeof(swa));
    swa.colormap = m_impl->colormap;
    swa.background_pixel = 0;
    swa.border_pixel = 0;
    swa.event_mask = ExposureMask | StructureNotifyMask | FocusChangeMask |
                     KeyPressMask | KeyReleaseMask |
                     ButtonPressMask | ButtonReleaseMask | PointerMotionMask;

    m_impl->window = XCreateWindow(
        m_impl->display, root, x, y, m_width, m_height, 0, visual->depth, InputOutput,
        visual->visual, CWColormap | CWBorderPixel | CWBackPixel | CWEventMask, &swa);
    XFree(visual);

    if (!m_impl->window)
    {
        RoxLogger::log() << "[ToolWindow] ERROR: XCreateWindow failed for '" << m_title << "'\n";
        destroy();
        return false;
    }

    XSizeHints* hints = XAllocSizeHints();
    if (hints)
    {
        hints->flags = USPosition | USSize | PMinSize;
        hints->x = x;
        hints->y = y;
        hints->width = static_cast<int>(m_width);
        hints->height = static_cast<int>(m_height);
        hints->min_width = 280;
        hints->min_height = 240;
        XSetWMNormalHints(m_impl->display, m_impl->window, hints);
        XFree(hints);
    }

    XClassHint* class_hint = XAllocClassHint();
    if (class_hint)
    {
        class_hint->res_name = const_cast<char*>("rox_tool_window");
        class_hint->res_class = const_cast<char*>("RoxEngine");
        XSetClassHint(m_impl->display, m_impl->window, class_hint);
        XFree(class_hint);
    }

    m_impl->wm_delete = XInternAtom(m_impl->display, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(m_impl->display, m_impl->window, &m_impl->wm_delete, 1);

    const unsigned long pid = static_cast<unsigned long>(getpid());
    Atom net_wm_pid = XInternAtom(m_impl->display, "_NET_WM_PID", False);
    XChangeProperty(m_impl->display, m_impl->window, net_wm_pid, XA_CARDINAL, 32, PropModeReplace,
                    reinterpret_cast<const unsigned char*>(&pid), 1);

    m_impl->applyTitle(m_title);

    Bool detectable = False;
    XkbSetDetectableAutoRepeat(m_impl->display, True, &detectable);

    XIM im = XOpenIM(m_impl->display, nullptr, nullptr, nullptr);
    if (im)
    {
        XIC ic = XCreateIC(im, XNInputStyle, XIMPreeditNothing | XIMStatusNothing,
                           XNClientWindow, m_impl->window, XNFocusWindow, m_impl->window,
                           static_cast<char*>(nullptr));
        m_impl->input_method = im;
        m_impl->input_context = ic;
    }

    // Create OpenGL 3.3 Core context
    s_x_error = false;
    int (*prev_handler)(Display*, XErrorEvent*) = XSetErrorHandler(trapXError);

    const char* glx_exts = glx.glxQueryExtensionsString(m_impl->display, screen);
    PFNGLXCREATECONTEXTATTRIBSARBPROC create_attribs = nullptr;
    if (hasGlxExt(glx_exts, "GLX_ARB_create_context"))
    {
        create_attribs = reinterpret_cast<PFNGLXCREATECONTEXTATTRIBSARBPROC>(
            glx.glxGetProcAddress(reinterpret_cast<const unsigned char*>("glXCreateContextAttribsARB")));
    }

    if (create_attribs)
    {
        const int ctx_attribs[] = {
            kGlxContextMajorVersionArb, 3,
            kGlxContextMinorVersionArb, 3,
            kGlxContextFlagsArb,        0,
            kGlxContextProfileMaskArb,  kGlxContextCoreProfileBitArb,
            None
        };
        m_impl->context = create_attribs(m_impl->display, fb_config, nullptr, True, ctx_attribs);
        XSync(m_impl->display, False);
        if (s_x_error || !m_impl->context)
        {
            if (m_impl->context)
                glx.glxDestroyContext(m_impl->display, m_impl->context);
            m_impl->context = nullptr;
            s_x_error = false;
        }
    }

    if (!m_impl->context)
    {
        m_impl->context = glx.glxCreateNewContext(m_impl->display, fb_config, kGlxRgbaType, nullptr, True);
        XSync(m_impl->display, False);
    }

    XSetErrorHandler(prev_handler);

    if (!m_impl->context || s_x_error)
    {
        RoxLogger::log() << "[ToolWindow] ERROR: Failed to create GLX context for '" << m_title << "'\n";
        destroy();
        return false;
    }

    XMapWindow(m_impl->display, m_impl->window);
    XFlush(m_impl->display);

    if (!glx.glxMakeCurrent(m_impl->display, m_impl->window, m_impl->context))
    {
        RoxLogger::log() << "[ToolWindow] ERROR: glXMakeCurrent failed for '" << m_title << "'\n";
        destroy();
        return false;
    }

    // Disable VSync on secondary windows so they never throttle Window 1
    bool vsync_off = false;
    if (hasGlxExt(glx_exts, "GLX_EXT_swap_control"))
    {
        auto fn = reinterpret_cast<PFNGLXSWAPINTERVALEXTPROC>(
            glx.glxGetProcAddress(reinterpret_cast<const unsigned char*>("glXSwapIntervalEXT")));
        if (fn)
        {
            fn(m_impl->display, m_impl->window, 0);
            vsync_off = true;
        }
    }
    if (!vsync_off && hasGlxExt(glx_exts, "GLX_MESA_swap_control"))
    {
        auto fn = reinterpret_cast<PFNGLXSWAPINTERVALMESAPROC>(
            glx.glxGetProcAddress(reinterpret_cast<const unsigned char*>("glXSwapIntervalMESA")));
        if (fn)
            vsync_off = (fn(0) == 0);
    }
    if (!vsync_off && hasGlxExt(glx_exts, "GLX_SGI_swap_control"))
    {
        auto fn = reinterpret_cast<PFNGLXSWAPINTERVALSGIPROC>(
            glx.glxGetProcAddress(reinterpret_cast<const unsigned char*>("glXSwapIntervalSGI")));
        if (fn)
            vsync_off = (fn(0) == 0);
    }

    if (!m_impl->imgui.init(m_width, m_height, false))
    {
        RoxLogger::log() << "[ToolWindow] ERROR: ImGui init failed for '" << m_title << "'\n";
        destroy();
        return false;
    }

    m_created = true;
    m_visible = true;
    return true;
}

void NativeToolWindow::destroy()
{
    if (!m_impl)
        return;

    ToolGLXApi& glx = glxApi();
    if (m_impl->display)
    {
        ScopedGlAndImGuiContext saved_ctx;
        if (m_impl->context && m_impl->window && glx.lib)
        {
            glx.glxMakeCurrent(m_impl->display, m_impl->window, m_impl->context);
            m_impl->imgui.shutdown();
            glx.glxMakeCurrent(m_impl->display, None, nullptr);
            glx.glxDestroyContext(m_impl->display, m_impl->context);
        }
        else
        {
            m_impl->imgui.shutdown();
        }

        if (m_impl->input_context)
            XDestroyIC(m_impl->input_context);
        if (m_impl->input_method)
            XCloseIM(m_impl->input_method);
        if (m_impl->window)
            XDestroyWindow(m_impl->display, m_impl->window);
        if (m_impl->colormap)
            XFreeColormap(m_impl->display, m_impl->colormap);

        XCloseDisplay(m_impl->display);
    }

    m_impl->display = nullptr;
    m_impl->window = 0;
    m_impl->colormap = 0;
    m_impl->context = nullptr;
    m_impl->input_method = nullptr;
    m_impl->input_context = nullptr;
    std::memset(m_impl->key_down, 0, sizeof(m_impl->key_down));
    m_created = false;
    m_visible = false;
}

void NativeToolWindow::setVisible(bool visible)
{
    if (!m_created || m_visible == visible)
        return;

    m_visible = visible;
    if (m_impl->display && m_impl->window)
    {
        if (visible)
            XMapWindow(m_impl->display, m_impl->window);
        else
            XUnmapWindow(m_impl->display, m_impl->window);
        XFlush(m_impl->display);
    }
}

void NativeToolWindow::focus()
{
    if (!m_created || !m_impl->display || !m_impl->window)
        return;

    m_visible = true;
    XMapRaised(m_impl->display, m_impl->window);
    XFlush(m_impl->display);
}

void NativeToolWindow::setPosition(int x, int y)
{
    if (!m_created || !m_impl->display || !m_impl->window)
        return;

    XMoveWindow(m_impl->display, m_impl->window, x, y);
    XFlush(m_impl->display);
}

void NativeToolWindow::setTitle(const char* title)
{
    m_title = title ? title : "";
    if (m_created)
        m_impl->applyTitle(m_title);
}

uintptr_t NativeToolWindow::getNativeHandle() const
{
    return m_impl ? static_cast<uintptr_t>(m_impl->window) : 0;
}

void NativeToolWindow::render(unsigned int dt_ms, const std::function<void()>& draw_contents)
{
    if (!m_created)
        return;

    m_impl->pollEvents(*this);

    if (!m_visible || m_width == 0 || m_height == 0)
        return;

    ToolGLXApi& glx = glxApi();
    if (!glx.lib)
        return;

    ScopedGlAndImGuiContext saved_ctx;
    if (!glx.glxMakeCurrent(m_impl->display, m_impl->window, m_impl->context))
        return;

    m_impl->imgui.newFrame(dt_ms, m_width, m_height);

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(static_cast<float>(m_width), static_cast<float>(m_height)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f));

    const ImGuiWindowFlags root_flags =
        ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoBringToFrontOnFocus;

    if (ImGui::Begin("##ToolWindowRoot", nullptr, root_flags))
    {
        if (draw_contents)
            draw_contents();
    }
    ImGui::End();
    ImGui::PopStyleVar(3);

    glViewport(0, 0, static_cast<GLsizei>(m_width), static_cast<GLsizei>(m_height));
    glClearColor(0.10f, 0.11f, 0.14f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    m_impl->imgui.renderDrawData();
    glx.glxSwapBuffers(m_impl->display, m_impl->window);
}

} // namespace RoxViewer

#elif defined(_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>

namespace
{
    constexpr int kWglContextMajorVersionArb   = 0x2091;
    constexpr int kWglContextMinorVersionArb   = 0x2092;
    constexpr int kWglContextFlagsArb          = 0x2094;
    constexpr int kWglContextCoreProfileBitArb = 0x00000001;
    constexpr int kWglContextProfileMaskArb    = 0x9126;

    typedef HGLRC(WINAPI* PFNWGLCREATECONTEXTATTRIBSARBPROC)(HDC, HGLRC, const int*);
    typedef BOOL(WINAPI* PFNWGLSWAPINTERVALEXTPROC)(int);

    unsigned int translateWinKey(unsigned int key)
    {
        if (key >= 'A' && key <= 'Z')
            return ::RoxInput::KEY_A + (key - 'A');
        if (key >= '0' && key <= '9')
            return ::RoxInput::KEY_0 + (key - '0');
        if (key >= VK_F1 && key <= VK_F12)
            return ::RoxInput::KEY_F1 + (key - VK_F1);

        switch (key)
        {
        case VK_SHIFT:      return ::RoxInput::KEY_SHIFT;
        case VK_CONTROL:    return ::RoxInput::KEY_CONTROL;
        case VK_MENU:       return ::RoxInput::KEY_ALT;
        case VK_CAPITAL:    return ::RoxInput::KEY_CAPITAL;
        case VK_ESCAPE:     return ::RoxInput::KEY_ESCAPE;
        case VK_SPACE:      return ::RoxInput::KEY_SPACE;
        case VK_RETURN:     return ::RoxInput::KEY_RETURN;
        case VK_TAB:        return ::RoxInput::KEY_TAB;
        case VK_PRIOR:      return ::RoxInput::KEY_PAGE_UP;
        case VK_NEXT:       return ::RoxInput::KEY_PAGE_DOWN;
        case VK_END:        return ::RoxInput::KEY_END;
        case VK_HOME:       return ::RoxInput::KEY_HOME;
        case VK_INSERT:     return ::RoxInput::KEY_INSERT;
        case VK_DELETE:     return ::RoxInput::KEY_DELETE;
        case VK_BACK:       return ::RoxInput::KEY_BACKSPACE;
        case VK_UP:         return ::RoxInput::KEY_UP;
        case VK_DOWN:       return ::RoxInput::KEY_DOWN;
        case VK_LEFT:       return ::RoxInput::KEY_LEFT;
        case VK_RIGHT:      return ::RoxInput::KEY_RIGHT;
        case VK_OEM_4:      return ::RoxInput::KEY_BRACKET_LEFT;
        case VK_OEM_6:      return ::RoxInput::KEY_BRACKET_RIGHT;
        case VK_OEM_COMMA:  return ::RoxInput::KEY_COMMA;
        case VK_OEM_PERIOD: return ::RoxInput::KEY_PERIOD;
        default:            return 0;
        }
    }

    class ScopedWglAndImGuiContext
    {
    public:
        ScopedWglAndImGuiContext()
            : m_prev_hdc(wglGetCurrentDC()),
              m_prev_hglrc(wglGetCurrentContext()),
              m_prev_imgui(ImGui::GetCurrentContext())
        {
        }

        ~ScopedWglAndImGuiContext()
        {
            if (m_prev_hdc && m_prev_hglrc)
                wglMakeCurrent(m_prev_hdc, m_prev_hglrc);
            ImGui::SetCurrentContext(m_prev_imgui);
        }

    private:
        HDC m_prev_hdc;
        HGLRC m_prev_hglrc;
        ImGuiContext* m_prev_imgui;
    };
} // namespace

namespace RoxViewer
{

struct NativeToolWindow::Impl
{
    NativeToolWindow* owner = nullptr;
    HINSTANCE hinst = nullptr;
    HWND hwnd = nullptr;
    HDC hdc = nullptr;
    HGLRC hglrc = nullptr;
    ImGuiRoxBackend imgui;

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
    {
        Impl* self = reinterpret_cast<Impl*>(GetWindowLongPtrA(hwnd, GWLP_USERDATA));
        if (!self || !self->owner)
            return DefWindowProcA(hwnd, msg, wp, lp);

        switch (msg)
        {
        case WM_CLOSE:
            self->owner->setVisible(false);
            return 0;
        case WM_SIZE:
            self->owner->m_width = static_cast<unsigned int>(LOWORD(lp));
            self->owner->m_height = static_cast<unsigned int>(HIWORD(lp));
            return 0;
        case WM_KILLFOCUS:
            self->imgui.clearInputState();
            return 0;
        case WM_MOUSEMOVE:
            self->imgui.onMouseMove(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            return 0;
        case WM_LBUTTONDOWN: self->imgui.onMouseButton(::RoxInput::MOUSE_LEFT, true); return 0;
        case WM_LBUTTONUP:   self->imgui.onMouseButton(::RoxInput::MOUSE_LEFT, false); return 0;
        case WM_MBUTTONDOWN: self->imgui.onMouseButton(::RoxInput::MOUSE_MIDDLE, true); return 0;
        case WM_MBUTTONUP:   self->imgui.onMouseButton(::RoxInput::MOUSE_MIDDLE, false); return 0;
        case WM_RBUTTONDOWN: self->imgui.onMouseButton(::RoxInput::MOUSE_RIGHT, true); return 0;
        case WM_RBUTTONUP:   self->imgui.onMouseButton(::RoxInput::MOUSE_RIGHT, false); return 0;
        case WM_MOUSEWHEEL:
            self->imgui.onMouseScroll(0, GET_WHEEL_DELTA_WPARAM(wp) / 60);
            return 0;
        case WM_KEYDOWN:
        {
            const unsigned int k = translateWinKey(static_cast<unsigned int>(wp));
            if (k) self->imgui.onKey(k, true);
            return 0;
        }
        case WM_KEYUP:
        {
            const unsigned int k = translateWinKey(static_cast<unsigned int>(wp));
            if (k) self->imgui.onKey(k, false);
            return 0;
        }
        case WM_CHAR:
            if (wp >= 32)
                self->imgui.onCharcode(static_cast<unsigned int>(wp), true, (lp & 0xff) != 0);
            return 0;
        default:
            break;
        }
        return DefWindowProcA(hwnd, msg, wp, lp);
    }

    void pollMessages()
    {
        if (!hwnd)
            return;
        MSG msg;
        while (PeekMessageA(&msg, hwnd, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
    }
};

NativeToolWindow::NativeToolWindow()
    : m_impl(new Impl()),
      m_width(0),
      m_height(0),
      m_created(false),
      m_visible(false)
{
    m_impl->owner = this;
}

NativeToolWindow::~NativeToolWindow()
{
    destroy();
    delete m_impl;
    m_impl = nullptr;
}

bool NativeToolWindow::create(const char* title, int x, int y, unsigned int w, unsigned int h)
{
    destroy();

    m_title = title ? title : "Rox Tool Window";
    m_width = std::max(280u, w);
    m_height = std::max(240u, h);

    ScopedWglAndImGuiContext saved_ctx;

    m_impl->hinst = GetModuleHandleA(nullptr);
    static const char* kClassName = "rox_viewer_tool_window";
    static bool s_registered = false;
    if (!s_registered)
    {
        WNDCLASSA wc = {};
        wc.style = CS_OWNDC;
        wc.lpfnWndProc = Impl::wndProc;
        wc.hInstance = m_impl->hinst;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        if (RegisterClassA(&wc) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS)
            s_registered = true;
    }

    RECT rc = { 0, 0, static_cast<LONG>(m_width), static_cast<LONG>(m_height) };
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);

    m_impl->hwnd = CreateWindowExA(
        0, kClassName, m_title.c_str(), WS_OVERLAPPEDWINDOW,
        x, y, rc.right - rc.left, rc.bottom - rc.top,
        nullptr, nullptr, m_impl->hinst, nullptr);
    if (!m_impl->hwnd)
        return false;

    SetWindowLongPtrA(m_impl->hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(m_impl));
    m_impl->hdc = GetDC(m_impl->hwnd);
    if (!m_impl->hdc)
    {
        destroy();
        return false;
    }

    PIXELFORMATDESCRIPTOR pfd = {};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_SUPPORT_OPENGL | PFD_DRAW_TO_WINDOW | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cAlphaBits = 8;
    pfd.iLayerType = PFD_MAIN_PLANE;

    const int pf = ChoosePixelFormat(m_impl->hdc, &pfd);
    if (!pf || !SetPixelFormat(m_impl->hdc, pf, &pfd))
    {
        destroy();
        return false;
    }

    HGLRC temp = wglCreateContext(m_impl->hdc);
    if (!temp || !wglMakeCurrent(m_impl->hdc, temp))
    {
        if (temp) wglDeleteContext(temp);
        destroy();
        return false;
    }

    auto create_attribs = reinterpret_cast<PFNWGLCREATECONTEXTATTRIBSARBPROC>(
        wglGetProcAddress("wglCreateContextAttribsARB"));
    if (create_attribs)
    {
        const int attribs[] = {
            kWglContextMajorVersionArb, 3,
            kWglContextMinorVersionArb, 3,
            kWglContextFlagsArb,        0,
            kWglContextProfileMaskArb,  kWglContextCoreProfileBitArb,
            0
        };
        m_impl->hglrc = create_attribs(m_impl->hdc, nullptr, attribs);
    }

    if (m_impl->hglrc)
    {
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(temp);
        if (!wglMakeCurrent(m_impl->hdc, m_impl->hglrc))
        {
            destroy();
            return false;
        }
    }
    else
    {
        m_impl->hglrc = temp;
    }

    auto swap_interval = reinterpret_cast<PFNWGLSWAPINTERVALEXTPROC>(
        wglGetProcAddress("wglSwapIntervalEXT"));
    if (swap_interval)
        swap_interval(0);

    ShowWindow(m_impl->hwnd, SW_SHOWNOACTIVATE);

    if (!m_impl->imgui.init(m_width, m_height, false))
    {
        destroy();
        return false;
    }

    m_created = true;
    m_visible = true;
    return true;
}

void NativeToolWindow::destroy()
{
    if (!m_impl)
        return;

    if (m_impl->hwnd || m_impl->hglrc)
    {
        ScopedWglAndImGuiContext saved_ctx;
        if (m_impl->hdc && m_impl->hglrc)
        {
            wglMakeCurrent(m_impl->hdc, m_impl->hglrc);
            m_impl->imgui.shutdown();
            wglMakeCurrent(nullptr, nullptr);
            wglDeleteContext(m_impl->hglrc);
        }
        else
        {
            m_impl->imgui.shutdown();
        }
        if (m_impl->hdc && m_impl->hwnd)
            ReleaseDC(m_impl->hwnd, m_impl->hdc);
        if (m_impl->hwnd)
        {
            SetWindowLongPtrA(m_impl->hwnd, GWLP_USERDATA, 0);
            DestroyWindow(m_impl->hwnd);
        }
    }

    m_impl->hwnd = nullptr;
    m_impl->hdc = nullptr;
    m_impl->hglrc = nullptr;
    m_created = false;
    m_visible = false;
}

void NativeToolWindow::setVisible(bool visible)
{
    if (!m_created || m_visible == visible)
        return;
    m_visible = visible;
    ShowWindow(m_impl->hwnd, visible ? SW_SHOW : SW_HIDE);
}

void NativeToolWindow::focus()
{
    if (!m_created || !m_impl->hwnd)
        return;
    m_visible = true;
    ShowWindow(m_impl->hwnd, SW_SHOW);
    SetForegroundWindow(m_impl->hwnd);
}

void NativeToolWindow::setPosition(int x, int y)
{
    if (!m_created || !m_impl->hwnd)
        return;
    SetWindowPos(m_impl->hwnd, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void NativeToolWindow::setTitle(const char* title)
{
    m_title = title ? title : "";
    if (m_created && m_impl->hwnd)
        SetWindowTextA(m_impl->hwnd, m_title.c_str());
}

uintptr_t NativeToolWindow::getNativeHandle() const
{
    return m_impl ? reinterpret_cast<uintptr_t>(m_impl->hwnd) : 0;
}

void NativeToolWindow::render(unsigned int dt_ms, const std::function<void()>& draw_contents)
{
    if (!m_created)
        return;

    m_impl->pollMessages();
    if (!m_visible || m_width == 0 || m_height == 0)
        return;

    ScopedWglAndImGuiContext saved_ctx;
    if (!wglMakeCurrent(m_impl->hdc, m_impl->hglrc))
        return;

    m_impl->imgui.newFrame(dt_ms, m_width, m_height);

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(static_cast<float>(m_width), static_cast<float>(m_height)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f));

    const ImGuiWindowFlags root_flags =
        ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoBringToFrontOnFocus;

    if (ImGui::Begin("##ToolWindowRoot", nullptr, root_flags))
    {
        if (draw_contents)
            draw_contents();
    }
    ImGui::End();
    ImGui::PopStyleVar(3);

    glViewport(0, 0, static_cast<GLsizei>(m_width), static_cast<GLsizei>(m_height));
    glClearColor(0.10f, 0.11f, 0.14f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    m_impl->imgui.renderDrawData();
    SwapBuffers(m_impl->hdc);
}

} // namespace RoxViewer

#else

namespace RoxViewer
{

struct NativeToolWindow::Impl {};

NativeToolWindow::NativeToolWindow()
    : m_impl(new Impl()), m_width(0), m_height(0), m_created(false), m_visible(false) {}
NativeToolWindow::~NativeToolWindow() { delete m_impl; }
bool NativeToolWindow::create(const char*, int, int, unsigned int, unsigned int) { return false; }
void NativeToolWindow::destroy() {}
void NativeToolWindow::setVisible(bool) {}
void NativeToolWindow::focus() {}
void NativeToolWindow::setPosition(int, int) {}
void NativeToolWindow::setTitle(const char*) {}
uintptr_t NativeToolWindow::getNativeHandle() const { return 0; }
void NativeToolWindow::render(unsigned int, const std::function<void()>&) {}

} // namespace RoxViewer

#endif
