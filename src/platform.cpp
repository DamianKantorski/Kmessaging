#include "platform.h"

namespace
{
Platform s_none;
Platform *s_platform = &s_none;
}

Platform &Platform::get()
{
    return *s_platform;
}

void Platform::set(Platform *platform)
{
    s_platform = platform ? platform : &s_none;
}
