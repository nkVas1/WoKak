#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace wkak {

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    constexpr Vec2 operator+(const Vec2& o) const noexcept { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(const Vec2& o) const noexcept { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator*(float s) const noexcept { return {x * s, y * s}; }

    [[nodiscard]] float LengthSq() const noexcept { return x * x + y * y; }
    [[nodiscard]] float Length() const noexcept { return std::sqrt(LengthSq()); }
    [[nodiscard]] float DistanceTo(const Vec2& o) const noexcept { return (*this - o).Length(); }
};

struct Rect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    [[nodiscard]] constexpr float Right() const noexcept { return x + w; }
    [[nodiscard]] constexpr float Bottom() const noexcept { return y + h; }
    [[nodiscard]] constexpr bool Contains(const Vec2& p) const noexcept {
        return p.x >= x && p.x <= Right() && p.y >= y && p.y <= Bottom();
    }
};

struct ColorRGBA {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;

    [[nodiscard]] static constexpr ColorRGBA FromHex(uint32_t rgb, float alpha = 1.0f) noexcept {
        return {
            static_cast<float>((rgb >> 16) & 0xFFu) / 255.0f,
            static_cast<float>((rgb >> 8) & 0xFFu) / 255.0f,
            static_cast<float>(rgb & 0xFFu) / 255.0f,
            alpha,
        };
    }
};

[[nodiscard]] constexpr float Clamp(float v, float lo, float hi) noexcept {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

[[nodiscard]] constexpr float Lerp(float a, float b, float t) noexcept {
    return a + (b - a) * t;
}

[[nodiscard]] inline float PointToSegmentDistance(const Vec2& p, const Vec2& a, const Vec2& b) noexcept {
    const Vec2 ab = b - a;
    const float lenSq = ab.LengthSq();
    if (lenSq <= 1e-6f) {
        return p.DistanceTo(a);
    }
    const float t = Clamp(((p.x - a.x) * ab.x + (p.y - a.y) * ab.y) / lenSq, 0.0f, 1.0f);
    const Vec2 proj{a.x + ab.x * t, a.y + ab.y * t};
    return p.DistanceTo(proj);
}

// Sub-stepped damped harmonic oscillator for responsive, explosion-free UI motion.
struct Spring1D {
    float value = 0.0f;
    float velocity = 0.0f;
    float target = 0.0f;
    float stiffness = 420.0f;
    float damping = 28.0f;

    void Snap(float v) noexcept {
        value = v;
        target = v;
        velocity = 0.0f;
    }

    void SetTarget(float t) noexcept { target = t; }

    [[nodiscard]] bool IsSettled(float posEps = 0.001f, float velEps = 0.005f) const noexcept {
        return std::fabs(target - value) <= posEps && std::fabs(velocity) <= velEps;
    }

    void Step(float dt) noexcept {
        if (dt <= 0.0f) {
            return;
        }
        constexpr float kMaxSubstep = 0.004f;
        float remaining = std::min(dt, 0.05f);
        while (remaining > 0.0f) {
            const float h = std::min(remaining, kMaxSubstep);
            const float force = (target - value) * stiffness;
            const float drag = velocity * damping;
            velocity += (force - drag) * h;
            value += velocity * h;
            remaining -= h;
        }
        if (IsSettled()) {
            value = target;
            velocity = 0.0f;
        }
    }
};

}  // namespace wkak