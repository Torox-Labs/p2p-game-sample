#include "rox_viewer/NativeToolWindow.h"

#ifdef __APPLE__

#include "rox_viewer/ImGuiRoxBackend.h"

#include <RoxInput/RoxButtonCodes.h>
#include <RoxRender/RoxRenderMetal.h>

#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

#include <algorithm>
#include <cstring>
#include <imgui.h>

namespace
{

// Inline macOS virtual keycodes (matches RoxMacAdapter.mm, avoids Carbon dependency)
unsigned int mapMacKeyCode(unsigned short keyCode)
{
    switch (keyCode)
    {
    case 0x00: return ::RoxInput::KEY_A;
    case 0x0B: return ::RoxInput::KEY_B;
    case 0x08: return ::RoxInput::KEY_C;
    case 0x02: return ::RoxInput::KEY_D;
    case 0x0E: return ::RoxInput::KEY_E;
    case 0x03: return ::RoxInput::KEY_F;
    case 0x05: return ::RoxInput::KEY_G;
    case 0x04: return ::RoxInput::KEY_H;
    case 0x22: return ::RoxInput::KEY_I;
    case 0x26: return ::RoxInput::KEY_J;
    case 0x28: return ::RoxInput::KEY_K;
    case 0x25: return ::RoxInput::KEY_L;
    case 0x2E: return ::RoxInput::KEY_M;
    case 0x2D: return ::RoxInput::KEY_N;
    case 0x1F: return ::RoxInput::KEY_O;
    case 0x23: return ::RoxInput::KEY_P;
    case 0x0C: return ::RoxInput::KEY_Q;
    case 0x0F: return ::RoxInput::KEY_R;
    case 0x01: return ::RoxInput::KEY_S;
    case 0x11: return ::RoxInput::KEY_T;
    case 0x20: return ::RoxInput::KEY_U;
    case 0x09: return ::RoxInput::KEY_V;
    case 0x0D: return ::RoxInput::KEY_W;
    case 0x07: return ::RoxInput::KEY_X;
    case 0x10: return ::RoxInput::KEY_Y;
    case 0x06: return ::RoxInput::KEY_Z;

    case 0x1D: return ::RoxInput::KEY_0;
    case 0x12: return ::RoxInput::KEY_1;
    case 0x13: return ::RoxInput::KEY_2;
    case 0x14: return ::RoxInput::KEY_3;
    case 0x15: return ::RoxInput::KEY_4;
    case 0x17: return ::RoxInput::KEY_5;
    case 0x16: return ::RoxInput::KEY_6;
    case 0x1A: return ::RoxInput::KEY_7;
    case 0x1C: return ::RoxInput::KEY_8;
    case 0x19: return ::RoxInput::KEY_9;

    case 0x24: return ::RoxInput::KEY_RETURN;
    case 0x4C: return ::RoxInput::KEY_RETURN;
    case 0x30: return ::RoxInput::KEY_TAB;
    case 0x31: return ::RoxInput::KEY_SPACE;
    case 0x33: return ::RoxInput::KEY_BACKSPACE;
    case 0x35: return ::RoxInput::KEY_ESCAPE;
    case 0x75: return ::RoxInput::KEY_DELETE;
    case 0x73: return ::RoxInput::KEY_HOME;
    case 0x77: return ::RoxInput::KEY_END;
    case 0x74: return ::RoxInput::KEY_PAGE_UP;
    case 0x79: return ::RoxInput::KEY_PAGE_DOWN;
    case 0x7B: return ::RoxInput::KEY_LEFT;
    case 0x7C: return ::RoxInput::KEY_RIGHT;
    case 0x7D: return ::RoxInput::KEY_DOWN;
    case 0x7E: return ::RoxInput::KEY_UP;

    case 0x2B: return ::RoxInput::KEY_COMMA;
    case 0x2F: return ::RoxInput::KEY_PERIOD;
    case 0x21: return ::RoxInput::KEY_BRACKET_LEFT;
    case 0x1E: return ::RoxInput::KEY_BRACKET_RIGHT;

    case 0x7A: return ::RoxInput::KEY_F1;
    case 0x78: return ::RoxInput::KEY_F2;
    case 0x63: return ::RoxInput::KEY_F3;
    case 0x76: return ::RoxInput::KEY_F4;
    case 0x60: return ::RoxInput::KEY_F5;
    case 0x61: return ::RoxInput::KEY_F6;
    case 0x62: return ::RoxInput::KEY_F7;
    case 0x64: return ::RoxInput::KEY_F8;
    case 0x65: return ::RoxInput::KEY_F9;
    case 0x6D: return ::RoxInput::KEY_F10;
    case 0x67: return ::RoxInput::KEY_F11;
    case 0x6F: return ::RoxInput::KEY_F12;

    case 0x38: return ::RoxInput::KEY_SHIFT;
    case 0x3C: return ::RoxInput::KEY_SHIFT_R;
    case 0x3B: return ::RoxInput::KEY_CONTROL;
    case 0x3E: return ::RoxInput::KEY_CONTROL_R;
    case 0x3A: return ::RoxInput::KEY_ALT;
    case 0x3D: return ::RoxInput::KEY_ALT_R;
    case 0x39: return ::RoxInput::KEY_CAPITAL;

    default:   return 0;
    }
}

class ScopedImGuiContextGuard
{
public:
    ScopedImGuiContextGuard() : m_prev(ImGui::GetCurrentContext()) {}
    ~ScopedImGuiContextGuard() { ImGui::SetCurrentContext(m_prev); }
    ScopedImGuiContextGuard(const ScopedImGuiContextGuard&) = delete;
    ScopedImGuiContextGuard& operator=(const ScopedImGuiContextGuard&) = delete;

private:
    ImGuiContext* m_prev;
};

} // namespace

struct RoxToolWindowState
{
    RoxViewer::NativeToolWindow* owner = nullptr;
    RoxViewer::ImGuiRoxBackend imgui;
    NSWindow* window = nil;
    NSView* view = nil;
    CAMetalLayer* metal_layer = nil;
    id<MTLCommandBuffer> last_cmd_buffer = nil;
    unsigned int* width_ptr = nullptr;
    unsigned int* height_ptr = nullptr;
    bool* visible_ptr = nullptr;
    bool key_down[256] = {};
    NSEventModifierFlags prev_modifiers = 0;

    void notifyResize()
    {
        if (!view || !window)
            return;

        const CGFloat scale = window.backingScaleFactor > 0.0 ? window.backingScaleFactor : 1.0;
        const NSSize backing = [view convertSizeToBacking:view.bounds.size];
        const unsigned int w = static_cast<unsigned int>(std::max<CGFloat>(1.0, backing.width));
        const unsigned int h = static_cast<unsigned int>(std::max<CGFloat>(1.0, backing.height));

        if (metal_layer)
        {
            metal_layer.contentsScale = scale;
            metal_layer.drawableSize = CGSizeMake(w, h);
        }

        if (width_ptr) *width_ptr = w;
        if (height_ptr) *height_ptr = h;
    }

    void sendMousePosition(NSEvent* event)
    {
        if (!view || !window)
            return;

        const NSPoint pt = [view convertPoint:event.locationInWindow fromView:nil];
        const CGFloat scale = window.backingScaleFactor > 0.0 ? window.backingScaleFactor : 1.0;
        const NSSize bounds = view.bounds.size;
        const int x = static_cast<int>(pt.x * scale);
        const int y = static_cast<int>((bounds.height - pt.y) * scale);
        imgui.onMouseMove(x, y);
    }

    void handleModifierFlags(NSEvent* event)
    {
        const NSEventModifierFlags cur = event.modifierFlags;
        struct ModPair { NSEventModifierFlags flag; unsigned int key; };
        const ModPair mods[] = {
            { NSEventModifierFlagShift,    ::RoxInput::KEY_SHIFT },
            { NSEventModifierFlagControl,  ::RoxInput::KEY_CONTROL },
            { NSEventModifierFlagOption,   ::RoxInput::KEY_ALT },
            { NSEventModifierFlagCapsLock, ::RoxInput::KEY_CAPITAL },
        };

        for (const auto& m : mods)
        {
            const bool was_down = (prev_modifiers & m.flag) != 0;
            const bool is_down = (cur & m.flag) != 0;
            if (was_down != is_down)
                imgui.onKey(m.key, is_down);
        }
        prev_modifiers = cur;
    }

    void resetInput()
    {
        std::memset(key_down, 0, sizeof(key_down));
        prev_modifiers = 0;
        imgui.clearInputState();
    }

    void hideOnClose()
    {
        if (visible_ptr)
            *visible_ptr = false;
        if (window)
            [window orderOut:nil];
        resetInput();
    }
};

@interface RoxToolMetalView : NSView
@property (nonatomic, assign) RoxToolWindowState* state;
@end

@implementation RoxToolMetalView

- (BOOL)wantsUpdateLayer
{
    return YES;
}

- (CALayer*)makeBackingLayer
{
    CAMetalLayer* layer = [CAMetalLayer layer];
    layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    layer.framebufferOnly = YES;
    layer.displaySyncEnabled = NO;
    return layer;
}

- (BOOL)acceptsFirstResponder
{
    return YES;
}

- (BOOL)isOpaque
{
    return YES;
}

- (void)viewDidChangeBackingProperties
{
    [super viewDidChangeBackingProperties];
    if (_state)
        _state->notifyResize();
}

- (void)setFrameSize:(NSSize)newSize
{
    [super setFrameSize:newSize];
    if (_state)
        _state->notifyResize();
}

- (void)mouseMoved:(NSEvent*)event
{
    if (_state)
        _state->sendMousePosition(event);
}

- (void)mouseDragged:(NSEvent*)event
{
    if (_state)
        _state->sendMousePosition(event);
}

- (void)rightMouseDragged:(NSEvent*)event
{
    if (_state)
        _state->sendMousePosition(event);
}

- (void)otherMouseDragged:(NSEvent*)event
{
    if (_state)
        _state->sendMousePosition(event);
}

- (void)mouseDown:(NSEvent*)event
{
    if (_state)
    {
        _state->sendMousePosition(event);
        _state->imgui.onMouseButton(::RoxInput::MOUSE_LEFT, true);
    }
}

- (void)mouseUp:(NSEvent*)event
{
    if (_state)
    {
        _state->sendMousePosition(event);
        _state->imgui.onMouseButton(::RoxInput::MOUSE_LEFT, false);
    }
}

- (void)rightMouseDown:(NSEvent*)event
{
    if (_state)
    {
        _state->sendMousePosition(event);
        _state->imgui.onMouseButton(::RoxInput::MOUSE_RIGHT, true);
    }
}

- (void)rightMouseUp:(NSEvent*)event
{
    if (_state)
    {
        _state->sendMousePosition(event);
        _state->imgui.onMouseButton(::RoxInput::MOUSE_RIGHT, false);
    }
}

- (void)otherMouseDown:(NSEvent*)event
{
    if (_state && event.buttonNumber == 2)
    {
        _state->sendMousePosition(event);
        _state->imgui.onMouseButton(::RoxInput::MOUSE_MIDDLE, true);
    }
}

- (void)otherMouseUp:(NSEvent*)event
{
    if (_state && event.buttonNumber == 2)
    {
        _state->sendMousePosition(event);
        _state->imgui.onMouseButton(::RoxInput::MOUSE_MIDDLE, false);
    }
}

- (void)scrollWheel:(NSEvent*)event
{
    if (!_state)
        return;

    int dx = 0;
    int dy = 0;
    if (event.hasPreciseScrollingDeltas)
    {
        if (event.scrollingDeltaX > 0.5) dx = 1;
        else if (event.scrollingDeltaX < -0.5) dx = -1;
        if (event.scrollingDeltaY > 0.5) dy = 1;
        else if (event.scrollingDeltaY < -0.5) dy = -1;
    }
    else
    {
        dx = static_cast<int>(event.scrollingDeltaX);
        dy = static_cast<int>(event.scrollingDeltaY);
        if (dx == 0 && event.scrollingDeltaX != 0.0)
            dx = (event.scrollingDeltaX > 0.0) ? 1 : -1;
        if (dy == 0 && event.scrollingDeltaY != 0.0)
            dy = (event.scrollingDeltaY > 0.0) ? 1 : -1;
    }

    if (dx != 0 || dy != 0)
        _state->imgui.onMouseScroll(dx, dy);
}

- (void)keyDown:(NSEvent*)event
{
    if (!_state)
        return;

    const unsigned short kc = event.keyCode;
    const bool is_repeat = (kc < 256 && _state->key_down[kc]) || event.isARepeat;
    if (kc < 256)
        _state->key_down[kc] = true;

    const unsigned int roxKey = mapMacKeyCode(kc);
    if (roxKey != 0 && !is_repeat)
        _state->imgui.onKey(roxKey, true);

    NSString* chars = event.characters;
    if (chars && chars.length > 0)
    {
        for (NSUInteger i = 0; i < chars.length; ++i)
        {
            const unichar ch = [chars characterAtIndex:i];
            unsigned int codepoint = ch;
            if (ch >= 0xD800 && ch <= 0xDBFF && i + 1 < chars.length)
            {
                const unichar low = [chars characterAtIndex:i + 1];
                if (low >= 0xDC00 && low <= 0xDFFF)
                {
                    codepoint = 0x10000 + (((unsigned int)(ch - 0xD800) << 10) | (unsigned int)(low - 0xDC00));
                    ++i;
                }
            }
            if (codepoint >= 32 && codepoint != 127)
                _state->imgui.onCharcode(codepoint, true, is_repeat);
        }
    }
}

- (void)keyUp:(NSEvent*)event
{
    if (!_state)
        return;

    const unsigned short kc = event.keyCode;
    if (kc < 256)
        _state->key_down[kc] = false;

    const unsigned int roxKey = mapMacKeyCode(kc);
    if (roxKey != 0)
        _state->imgui.onKey(roxKey, false);
}

- (void)flagsChanged:(NSEvent*)event
{
    if (_state)
        _state->handleModifierFlags(event);
}

@end

@interface RoxToolWindowDelegate : NSObject <NSWindowDelegate>
@property (nonatomic, assign) RoxToolWindowState* state;
@end

@implementation RoxToolWindowDelegate

- (BOOL)windowShouldClose:(NSWindow*)sender
{
    (void)sender;
    if (_state)
        _state->hideOnClose();
    return NO;
}

- (void)windowDidResize:(NSNotification*)notification
{
    (void)notification;
    if (_state)
        _state->notifyResize();
}

- (void)windowDidResignKey:(NSNotification*)notification
{
    (void)notification;
    if (_state)
        _state->resetInput();
}

@end

namespace RoxViewer
{

struct NativeToolWindow::Impl
{
    RoxToolWindowState state;
    RoxToolWindowDelegate* delegate = nil;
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
    if (m_created)
        return true;

    id<MTLDevice> device = (__bridge id<MTLDevice>)RoxRender::RoxRenderMetal::get().getMetalDevice();
    id<MTLCommandQueue> queue = (__bridge id<MTLCommandQueue>)RoxRender::RoxRenderMetal::get().getMetalCommandQueue();
    if (!device || !queue)
        return false;

    m_title = title ? title : "";

    NSScreen* primary = [[NSScreen screens] firstObject];
    const CGFloat primaryHeight = primary ? primary.frame.size.height : 1080.0;
    const NSRect contentRect = NSMakeRect(
        static_cast<CGFloat>(x),
        primaryHeight - static_cast<CGFloat>(y) - static_cast<CGFloat>(std::max(100u, h)),
        static_cast<CGFloat>(std::max(100u, w)),
        static_cast<CGFloat>(std::max(100u, h)));

    const NSWindowStyleMask style = NSWindowStyleMaskTitled |
                                    NSWindowStyleMaskClosable |
                                    NSWindowStyleMaskMiniaturizable |
                                    NSWindowStyleMaskResizable;

    NSWindow* window = [[NSWindow alloc] initWithContentRect:contentRect
                                                   styleMask:style
                                                     backing:NSBackingStoreBuffered
                                                       defer:NO];
    if (!window)
        return false;

    window.title = [NSString stringWithUTF8String:m_title.c_str()];
    window.acceptsMouseMovedEvents = YES;
    window.opaque = YES;
    window.releasedWhenClosed = NO;

    m_impl->state.owner = this;
    m_impl->state.width_ptr = &m_width;
    m_impl->state.height_ptr = &m_height;
    m_impl->state.visible_ptr = &m_visible;

    RoxToolWindowDelegate* delegate = [[RoxToolWindowDelegate alloc] init];
    delegate.state = &m_impl->state;
    window.delegate = delegate;

    RoxToolMetalView* view = [[RoxToolMetalView alloc] initWithFrame:NSMakeRect(0, 0, contentRect.size.width, contentRect.size.height)];
    view.state = &m_impl->state;
    view.wantsLayer = YES;
    view.layerContentsRedrawPolicy = NSViewLayerContentsRedrawDuringViewResize;

    CAMetalLayer* layer = static_cast<CAMetalLayer*>(view.layer);
    layer.device = device;
    layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    layer.framebufferOnly = YES;
    layer.displaySyncEnabled = NO;

    window.contentView = view;
    [window makeFirstResponder:view];

    m_impl->delegate = delegate;
    m_impl->state.window = window;
    m_impl->state.view = view;
    m_impl->state.metal_layer = layer;

    m_impl->state.notifyResize();

    if (!m_impl->state.imgui.init(m_width, m_height, false))
    {
        destroy();
        return false;
    }

    m_created = true;
    m_visible = true;
    [window orderFront:nil];
    return true;
}

void NativeToolWindow::destroy()
{
    if (!m_impl)
        return;

    if (m_impl->state.last_cmd_buffer)
    {
        if (m_impl->state.last_cmd_buffer.status < MTLCommandBufferStatusCompleted)
            [m_impl->state.last_cmd_buffer waitUntilCompleted];
        m_impl->state.last_cmd_buffer = nil;
    }

    m_impl->state.imgui.shutdown();

    if (m_impl->state.view)
    {
        RoxToolMetalView* tv = static_cast<RoxToolMetalView*>(m_impl->state.view);
        tv.state = nullptr;
        m_impl->state.view = nil;
    }
    m_impl->state.metal_layer = nil;

    if (m_impl->state.window)
    {
        m_impl->state.window.delegate = nil;
        [m_impl->state.window close];
        m_impl->state.window = nil;
    }

    if (m_impl->delegate)
    {
        m_impl->delegate.state = nullptr;
        m_impl->delegate = nil;
    }

    m_impl->state.owner = nullptr;
    m_impl->state.width_ptr = nullptr;
    m_impl->state.height_ptr = nullptr;
    m_impl->state.visible_ptr = nullptr;
    m_created = false;
    m_visible = false;
}

void NativeToolWindow::setVisible(bool visible)
{
    if (!m_created || m_visible == visible)
        return;

    m_visible = visible;
    if (visible)
    {
        [m_impl->state.window orderFront:nil];
    }
    else
    {
        [m_impl->state.window orderOut:nil];
        m_impl->state.resetInput();
    }
}

void NativeToolWindow::focus()
{
    if (!m_created || !m_impl->state.window)
        return;

    m_visible = true;
    [m_impl->state.window makeKeyAndOrderFront:nil];
}

void NativeToolWindow::setPosition(int x, int y)
{
    if (!m_created || !m_impl->state.window)
        return;

    NSScreen* primary = [[NSScreen screens] firstObject];
    const CGFloat primaryHeight = primary ? primary.frame.size.height : 1080.0;
    const CGFloat frameHeight = m_impl->state.window.frame.size.height;
    [m_impl->state.window setFrameOrigin:NSMakePoint(
        static_cast<CGFloat>(x),
        primaryHeight - static_cast<CGFloat>(y) - frameHeight)];
}

void NativeToolWindow::setTitle(const char* title)
{
    m_title = title ? title : "";
    if (m_created && m_impl->state.window)
        m_impl->state.window.title = [NSString stringWithUTF8String:m_title.c_str()];
}

uintptr_t NativeToolWindow::getNativeHandle() const
{
    return (m_impl && m_impl->state.window)
               ? reinterpret_cast<uintptr_t>((__bridge void*)m_impl->state.window)
               : 0;
}

void NativeToolWindow::render(unsigned int dt_ms, const std::function<void()>& draw_contents)
{
    if (!m_created || !m_visible || m_width == 0 || m_height == 0)
        return;

    id<MTLCommandQueue> queue = (__bridge id<MTLCommandQueue>)RoxRender::RoxRenderMetal::get().getMetalCommandQueue();
    if (!queue || !m_impl->state.metal_layer)
        return;

    @autoreleasepool
    {
        id<CAMetalDrawable> drawable = [m_impl->state.metal_layer nextDrawable];
        if (!drawable || !drawable.texture)
            return;

        const unsigned int draw_w = static_cast<unsigned int>(drawable.texture.width);
        const unsigned int draw_h = static_cast<unsigned int>(drawable.texture.height);
        if (draw_w == 0 || draw_h == 0)
            return;

        MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = drawable.texture;
        rp.colorAttachments[0].loadAction = MTLLoadActionClear;
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        rp.colorAttachments[0].clearColor = MTLClearColorMake(0.10, 0.11, 0.14, 1.0);

        ScopedImGuiContextGuard saved_ctx;
        m_impl->state.imgui.newFrameMetal(dt_ms, draw_w, draw_h, (__bridge void*)rp);

        ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
        ImGui::SetNextWindowSize(ImVec2(static_cast<float>(draw_w), static_cast<float>(draw_h)));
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

        id<MTLCommandBuffer> cb = [queue commandBuffer];
        id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
        m_impl->state.imgui.renderDrawDataMetal((__bridge void*)cb, (__bridge void*)enc);
        [enc endEncoding];
        [cb presentDrawable:drawable];
        [cb commit];
        m_impl->state.last_cmd_buffer = cb;
    }
}

} // namespace RoxViewer

#endif // __APPLE__
