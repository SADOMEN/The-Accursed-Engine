// Made by AI
#pragma once

// What Platform::nativeWindow() points to on Linux.

#include <memory>

struct _XDisplay; // from X11, which has names that are in the way of others

namespace accursed {

struct LinuxWindow {
    std::shared_ptr<_XDisplay> display; // stays open for as long as anyone holds it
    unsigned long window = 0;
    bool visible = true;
};

} // namespace accursed
