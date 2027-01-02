/*
 * Rosalie's Mupen GUI - https://github.com/Rosalie241/RMG
 *  Copyright (C) 2020-2025 Rosalie Wanders <rosalie@mailbox.org>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3.
 *  You should have received a copy of the GNU General Public License
 *  along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
#include "OGLWidget.hpp"

#include <QGuiApplication>

#include <RMG-Core/Callback.hpp>
#include <RMG-Core/Video.hpp>

#include <string>

#ifdef __APPLE__
// The macOS parts of this file are based on the RMG port in
// https://github.com/estefan3112/RMG-macOS (GPLv3).
//
// macOS allows [NSOpenGLContext setView:] and [NSOpenGLContext update] only
// on the main thread, and QOpenGLContext::makeCurrent() calls both. So the
// emulation thread uses CGL to make the context current and to swap buffers,
// which is allowed on any thread. A resized window needs an update on the main
// thread, but never while the emulation thread draws a frame: the resize only
// sets a flag, and the emulation thread has the update done after a swap.
#include <QMetaObject>
#include <QOpenGLFunctions>

#include <OpenGL/OpenGL.h>
#include <objc/message.h>
#include <objc/runtime.h>

static id get_ns_context(QOpenGLContext* context)
{
    auto* nativeContext = context->nativeInterface<QNativeInterface::QCocoaGLContext>();
    if (nativeContext == nullptr)
    {
        return nullptr;
    }
    return (id)nativeContext->nativeContext();
}

static CGLContextObj get_cgl_context(QOpenGLContext* context)
{
    id nsContext = get_ns_context(context);
    if (nsContext == nullptr)
    {
        return nullptr;
    }
    return ((CGLContextObj (*)(id, SEL))objc_msgSend)(nsContext, sel_registerName("CGLContextObj"));
}
#endif // __APPLE__

using namespace UserInterface::Widget;

static std::string describeFormat(const QSurfaceFormat& format)
{
    const bool gles = format.renderableType() == QSurfaceFormat::OpenGLES;
    std::string text = gles ? "OpenGL ES " : "OpenGL ";
    text += std::to_string(format.majorVersion()) + "." + std::to_string(format.minorVersion());
    if (!gles && format.profile() == QSurfaceFormat::CompatibilityProfile)
    {
        text += " compatibility profile";
    }
    else if (!gles && format.profile() == QSurfaceFormat::CoreProfile)
    {
        text += " core profile";
    }
    return text;
}

OGLWidget::OGLWidget(QWidget *parent)
{
    // create window container
    this->widgetContainer = QWidget::createWindowContainer(this, parent);

    // on wayland we have to make sure that the widget
    // has a black background palette set, else
    // the window will have the theme as background color
    if (QGuiApplication::platformName() == "wayland")
    {
        QPalette blackPalette;
        blackPalette.setColor(QPalette::Window, Qt::black);
        this->widgetContainer->setAutoFillBackground(true); 
        this->widgetContainer->setPalette(blackPalette);
    }

    this->setSurfaceType(QWindow::OpenGLSurface);
    this->openGLcontext = new QOpenGLContext();
}

OGLWidget::~OGLWidget(void)
{
    this->openGLcontext->deleteLater();
}

void OGLWidget::MoveContextToThread(QThread* thread, const QSurfaceFormat* retryFormat)
{
    QOpenGLContext* context = this->GetContext();
    context->doneCurrent();
#ifndef _WIN32
    // The emulation thread gives the context back after a game, and then the
    // widget is deleted with it, so it doesn't need a new one. Creating it here
    // could also crash: Qt (on macOS, and on X11) looks at the context's screen
    // for it, and it tells the context that a screen is gone with a queued
    // signal, which the emulation thread never handles. So after a monitor was
    // unplugged or a remote desktop disconnected during the game, that screen
    // is a deleted object.
    if (QThread::currentThread() != QGuiApplication::instance()->thread())
    {
#ifdef __APPLE__
        CGLSetCurrentContext(nullptr); // MakeCurrent() made it current without Qt
#endif // __APPLE__
        context->moveToThread(thread);
        return;
    }
#endif // _WIN32
    if (!context->create() && retryFormat != nullptr)
    {
        // The context asks for the default format (no profile). Before giving
        // up, ask for exactly what the plugin set for the surface instead.
        CoreAddCallbackMessage(CoreDebugMessageType::Warning,
            "Couldn't create an OpenGL context with " + describeFormat(context->format()) +
            ", retrying with " + describeFormat(*retryFormat));
        context->setFormat(*retryFormat);
        context->create();
    }
#ifdef __APPLE__
    // attach the context to this window while on the main thread: Qt does that
    // the first time the context is made current on a window (see above)
    this->nativeSwapInterval = -1;
    if (context->isValid())
    {
        if (this->handle() == nullptr)
        {
            this->create();
        }
        if (context->makeCurrent(this))
        {
            // Qt only sets these up for a context it made current itself,
            // which it never does on the emulation thread
            context->functions();
            context->doneCurrent();
        }
    }
#endif // __APPLE__
    context->moveToThread(thread);
}

QOpenGLContext* OGLWidget::GetContext()
{
    return this->openGLcontext;
}

bool OGLWidget::MakeCurrent(void)
{
#ifdef __APPLE__
    CGLContextObj context = get_cgl_context(this->GetContext());
    if (context == nullptr || CGLSetCurrentContext(context) != kCGLNoError)
    {
        return false;
    }

    // Qt sets the swap interval from the context's format,
    // the graphics plugin's choice is in the window's format
    const GLint interval = this->requestedFormat().swapInterval() > 0 ? 1 : 0;
    if (interval != this->nativeSwapInterval)
    {
        CGLSetParameter(context, kCGLCPSwapInterval, &interval);
        this->nativeSwapInterval = interval;
    }
    return true;
#else
    return this->GetContext()->makeCurrent(this);
#endif // __APPLE__
}

void OGLWidget::SwapBuffers(void)
{
#ifdef __APPLE__
    CGLContextObj context = get_cgl_context(this->GetContext());
    if (context != nullptr)
    {
        CGLFlushDrawable(context);
    }

    // between two frames: let the main thread update the
    // context when the window was resized, and wait for it
    if (this->nativeContextNeedsUpdate.exchange(false))
    {
        QMetaObject::invokeMethod(this, [this]() { this->updateNativeContext(); }, Qt::BlockingQueuedConnection);
    }
#else
    this->GetContext()->swapBuffers(this);
#endif // __APPLE__
}

#ifdef __APPLE__
void OGLWidget::updateNativeContext(void)
{
    id nsContext = get_ns_context(this->GetContext());
    if (nsContext != nullptr)
    {
        ((void (*)(id, SEL))objc_msgSend)(nsContext, sel_registerName("update"));
    }
}
#endif // __APPLE__

void OGLWidget::SetHideCursor(bool hide)
{
    this->setCursor(hide ? Qt::BlankCursor : Qt::ArrowCursor);
}

QWidget* OGLWidget::GetWidget(void)
{
    return this->widgetContainer;
}

void OGLWidget::resizeEvent(QResizeEvent *event)
{
    if (!this->isVisible())
    {
        return;
    }

#ifdef __APPLE__
    this->nativeContextNeedsUpdate = true;
#endif // __APPLE__

    if (this->timerId != 0)
    {
        this->killTimer(this->timerId);
        this->timerId = 0;
    }

    this->timerId = this->startTimer(100);

    // account for HiDPI scaling
    // see https://github.com/Rosalie241/RMG/issues/2
    this->width  = event->size().width() * this->devicePixelRatio();
    this->height = event->size().height() * this->devicePixelRatio();
}

void OGLWidget::timerEvent(QTimerEvent *event)
{
    if (!this->isVisible())
    {
        this->killTimer(this->timerId);
        this->timerId = 0;
        return;
    }

    // only remove current timer
    // when setting the video size succeeds
    if (CoreSetVideoSize(this->width, this->height))
    {
        this->killTimer(this->timerId);
        this->timerId = 0;
    }
}
