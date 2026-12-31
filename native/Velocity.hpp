#pragma once

#include <cstdint>
#include <deque>
#include <utility>

namespace {

// Least-squares linear slope over samples within a sliding window (default 100 ms).
// Avoids jitter from a single two-point delta, matching subline's VelocityTracker.
class CVelocityTracker {
  public:
    explicit CVelocityTracker(uint32_t windowMs = 100) : m_windowMs(windowMs) {}

    void clear() {
        m_samples.clear();
    }

    void push(uint32_t timeMs, double value) {
        if (!m_samples.empty() && timeMs < m_samples.back().first)
            m_samples.clear();
        m_samples.emplace_back(timeMs, value);
        while (!m_samples.empty() && timeMs - m_samples.front().first > m_windowMs)
            m_samples.pop_front();
    }

    // Units per second (e.g. logical px/s). Returns 0 with fewer than 2 samples.
    double velocity() const {
        const size_t n = m_samples.size();
        if (n < 2)
            return 0.0;
        const uint32_t t0 = m_samples.front().first;
        double         sumT = 0.0, sumV = 0.0;
        for (const auto& [t, v] : m_samples) {
            sumT += static_cast<double>(t - t0) * 1e-3;
            sumV += v;
        }
        const double meanT = sumT / static_cast<double>(n);
        const double meanV = sumV / static_cast<double>(n);
        double       num = 0.0, den = 0.0;
        for (const auto& [t, v] : m_samples) {
            const double dt = static_cast<double>(t - t0) * 1e-3 - meanT;
            num += dt * (v - meanV);
            den += dt * dt;
        }
        return den == 0.0 ? 0.0 : num / den;
    }

  private:
    uint32_t                             m_windowMs;
    std::deque<std::pair<uint32_t, double>> m_samples;
};

} // namespace
