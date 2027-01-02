#ifndef COMPOSITORBYPASS_HPP
#define COMPOSITORBYPASS_HPP

class QWidget;

namespace Utilities
{

// Asks the desktop to stop drawing the screen itself while this window is on it
// (_NET_WM_BYPASS_COMPOSITOR), or takes that back. A desktop that does so saves
// the time a picture waits for the desktop's own drawing. KWin on X11 is one;
// others decide for themselves. Does nothing on Wayland.
#ifdef __APPLE__
// macOS has no such request
inline void SetCompositorBypass(QWidget*, bool)
{
}
#else
void SetCompositorBypass(QWidget* window, bool bypass);
#endif // __APPLE__

} // namespace Utilities

#endif // COMPOSITORBYPASS_HPP
