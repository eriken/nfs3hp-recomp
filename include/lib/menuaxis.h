#ifndef LIB_MENUAXIS_H_
#define LIB_MENUAXIS_H_

#include <cstdint>

namespace win32
{

// Sampled every presented frame, so a deliberate reversal can register even
// if the stick stops moving while the rebound guard is active.
class MenuAxis
{
public:
    std::int16_t update(std::int16_t value, std::uint64_t now)
    {
        constexpr int pressThreshold = 16384;
        constexpr int releaseThreshold = 8192;
        constexpr std::uint64_t reboundMs = 80;

        if (m_direction && value * m_direction <= releaseThreshold)
        {
            m_lastDirection = m_direction;
            m_releasedAt = now;
            m_direction = 0;
        }
        if (!m_direction)
        {
            const int direction = value >= pressThreshold ? 1 : value <= -pressThreshold ? -1 : 0;
            if (direction && (direction != -m_lastDirection || now - m_releasedAt >= reboundMs))
                m_direction = direction;
        }
        return static_cast<std::int16_t>(m_direction * 32767);
    }

private:
    int m_direction = 0;
    int m_lastDirection = 0;
    std::uint64_t m_releasedAt = 0;
};

}

#endif
