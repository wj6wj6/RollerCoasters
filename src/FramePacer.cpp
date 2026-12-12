/************************************************************************
     File:        FramePacer.cpp

     Comment:     See FramePacer.h.

*************************************************************************/
#include "FramePacer.h"

#include <algorithm>

const std::vector<int> &FramePacer::choices()
{
    static const std::vector<int> kChoices = {30, 60, 90, 120, 144, 0};
    return kChoices;
}

std::string FramePacer::label(int fps)
{
    return fps <= 0 ? std::string("Display") : std::to_string(fps);
}

int FramePacer::valid(int fps)
{
    const std::vector<int> &all = choices();
    return std::find(all.begin(), all.end(), fps) != all.end() ? fps : kDefault;
}

void FramePacer::setLimit(int fps)
{
    fps = fps > 0 ? fps : 0;
    if (fps == m_fps)
        return;
    m_fps = fps;
    m_next = 0.0;
}

double FramePacer::wait(double now) const
{
    if (m_fps <= 0)
        return 0.0;
    return std::max(0.0, m_next - now);
}

void FramePacer::drew(double now)
{
    if (m_fps <= 0)
        return;
    const double period = 1.0 / m_fps;
    const double next = m_next + period;
    m_next = next < now ? now + period : next;
}
