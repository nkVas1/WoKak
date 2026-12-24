#include "core/InkBuilder.hpp"

#include <algorithm>
#include <cmath>

namespace wkak {

namespace {

constexpr float kPi = 3.14159265358979323846f;

Vec2 EvalQuadratic(const Vec2& p0, const Vec2& p1, const Vec2& p2, float t) noexcept {
    const float u = 1.0f - t;
    return p0 * (u * u) + p1 * (2.0f * u * t) + p2 * (t * t);
}

Vec2 SafeNormalize(const Vec2& v, const Vec2& fallback) noexcept {
    const float lenSq = v.LengthSq();
    if (lenSq <= 1e-8f) {
        return fallback;
    }
    return v * (1.0f / std::sqrt(lenSq));
}

float ComputeInstantSpeed(const StrokePoint& a, const StrokePoint& b) noexcept {
    const float dist = b.pos.DistanceTo(a.pos);
    const float dt = std::max(0.002f, b.timestamp - a.timestamp);
    return Clamp(dist / dt, 0.0f, 3000.0f);
}

float ComputeTargetWidth(const Stroke& stroke, float pressure, float smoothedSpeed) noexcept {
    if (stroke.tool == ToolType::Highlighter) {
        return stroke.baseWidth * 3.8f;
    }
    if (stroke.hasPressure) {
        const float p = Clamp(pressure, 0.08f, 1.0f);
        return stroke.baseWidth * Lerp(0.32f, 1.32f, std::pow(p, 0.85f));
    }
    // Slow deliberate line -> fuller (1.12x). Fast flick -> sleek & tapered (0.52x).
    const float velT = Clamp((smoothedSpeed - 120.0f) / 1400.0f, 0.0f, 1.0f);
    return stroke.baseWidth * Lerp(1.12f, 0.52f, velT);
}

}  // namespace

std::vector<InkBuilder::Sample> InkBuilder::ResampleSmooth(const Stroke& stroke, bool isComplete) {
    const auto& pts = stroke.points;
    std::vector<Sample> out;
    if (pts.empty()) {
        return out;
    }
    if (pts.size() == 1) {
        const float w = (stroke.tool == ToolType::Highlighter) ? stroke.baseWidth * 3.8f : stroke.baseWidth;
        out.push_back({pts[0].pos, w});
        return out;
    }

    out.reserve(pts.size() * 3);
    float emaSpeed = ComputeInstantSpeed(pts[0], pts[1]);
    float smoothW = (stroke.tool == ToolType::Highlighter)
                        ? stroke.baseWidth * 3.8f
                        : (stroke.hasPressure ? stroke.baseWidth * Lerp(0.35f, 1.25f, pts[0].pressure)
                                              : stroke.baseWidth * 0.88f);
    out.push_back({pts[0].pos, smoothW});

    if (pts.size() == 2) {
        const float targetW = ComputeTargetWidth(stroke, pts[1].pressure, emaSpeed);
        out.push_back({pts[1].pos, Lerp(smoothW, targetW, 0.50f)});
    } else {
        for (size_t i = 1; i + 1 < pts.size(); ++i) {
            const Vec2 p0 = (i == 1) ? pts[0].pos : (pts[i - 1].pos + pts[i].pos) * 0.5f;
            const Vec2 p1 = pts[i].pos;
            const Vec2 p2 = (pts[i].pos + pts[i + 1].pos) * 0.5f;

            const float segLen = p0.DistanceTo(p1) + p1.DistanceTo(p2);
            const int steps = std::clamp(static_cast<int>(segLen / 4.5f), 1, 6);

            const float instSpeed = ComputeInstantSpeed(pts[i - 1], pts[i]);
            emaSpeed = Lerp(emaSpeed, instSpeed, 0.22f);
            const float targetW = ComputeTargetWidth(stroke, pts[i].pressure, emaSpeed);

            for (int s = 1; s <= steps; ++s) {
                const float t = static_cast<float>(s) / static_cast<float>(steps);
                const Vec2 pos = EvalQuadratic(p0, p1, p2, t);
                // Rate-limit width drift so slow strokes look silky and never bulge.
                const float maxStep = stroke.baseWidth * 0.14f;
                const float desired = Lerp(smoothW, targetW, 0.24f);
                smoothW = Clamp(desired, smoothW - maxStep, smoothW + maxStep);
                if (out.back().pos.DistanceTo(pos) >= 0.45f) {
                    out.push_back({pos, smoothW});
                }
            }
        }
        const float endSpeed = ComputeInstantSpeed(pts[pts.size() - 2], pts.back());
        emaSpeed = Lerp(emaSpeed, endSpeed, 0.22f);
        const float endTargetW = ComputeTargetWidth(stroke, pts.back().pressure, emaSpeed);
        smoothW = Lerp(smoothW, endTargetW, 0.35f);
        if (out.back().pos.DistanceTo(pts.back().pos) >= 0.25f) {
            out.push_back({pts.back().pos, smoothW});
        }
    }

    // Subtle calligraphic start/end taper (ink strokes only).
    if (stroke.tool == ToolType::Ink && out.size() >= 4) {
        const size_t startTaper = std::min<size_t>(4, out.size() / 3);
        for (size_t i = 0; i < startTaper; ++i) {
            const float u = static_cast<float>(i + 1) / static_cast<float>(startTaper + 1);
            out[i].width *= Lerp(0.60f, 1.0f, u);
        }
        if (isComplete && !stroke.hasPressure) {
            const size_t endTaper = std::min<size_t>(5, out.size() / 3);
            for (size_t i = 0; i < endTaper; ++i) {
                const float u = static_cast<float>(i + 1) / static_cast<float>(endTaper + 1);
                out[out.size() - 1 - i].width *= Lerp(0.50f, 1.0f, u);
            }
        }
    }

    return out;
}

// Explicit orthogonal basis guarantees convex outward caps in ANY coordinate system (y-up or y-down).
void InkBuilder::AppendSemicircleCap(std::vector<Vec2>& out, const Vec2& center, const Vec2& startNormal,
                                     const Vec2& outDir, float radius, int segments) {
    for (int i = 1; i < segments; ++i) {
        const float angle = (static_cast<float>(i) / static_cast<float>(segments)) * kPi;
        const Vec2 dir = startNormal * std::cos(angle) + outDir * std::sin(angle);
        out.push_back(center + dir * radius);
    }
}

std::vector<Vec2> InkBuilder::BuildRibbonPolygon(const Stroke& stroke, bool isComplete) {
    const auto samples = ResampleSmooth(stroke, isComplete);
    if (samples.size() < 2) {
        return {};
    }

    const size_t n = samples.size();
    std::vector<Vec2> left;
    std::vector<Vec2> right;
    left.reserve(n);
    right.reserve(n);

    Vec2 startTangent{1.0f, 0.0f};
    Vec2 endTangent{1.0f, 0.0f};
    Vec2 lastTangent{1.0f, 0.0f};

    for (size_t i = 0; i < n; ++i) {
        Vec2 rawT{};
        if (i == 0) {
            rawT = samples[1].pos - samples[0].pos;
        } else if (i + 1 == n) {
            rawT = samples[n - 1].pos - samples[n - 2].pos;
        } else {
            rawT = samples[i + 1].pos - samples[i - 1].pos;
        }
        const Vec2 t = SafeNormalize(rawT, lastTangent);
        if (i == 0) {
            startTangent = t;
        }
        if (i + 1 == n) {
            endTangent = t;
        }
        lastTangent = t;

        const Vec2 normal{-t.y, t.x};
        const float halfW = std::max(0.35f, samples[i].width * 0.5f);
        left.push_back(samples[i].pos + normal * halfW);
        right.push_back(samples[i].pos - normal * halfW);
    }

    std::vector<Vec2> polygon;
    polygon.reserve(n * 2 + 16);

    // Forward along left edge.
    for (const Vec2& p : left) {
        polygon.push_back(p);
    }

    // Convex rounded end cap curving strictly outward (+endTangent).
    const Vec2 endCenter = samples.back().pos;
    const Vec2 endLeftDir = SafeNormalize(left.back() - endCenter, {0.0f, 1.0f});
    AppendSemicircleCap(polygon, endCenter, endLeftDir, endTangent,
                        std::max(0.35f, samples.back().width * 0.5f), 8);

    // Backward along right edge.
    for (size_t i = n; i-- > 0;) {
        polygon.push_back(right[i]);
    }

    // Convex rounded start cap curving strictly outward (-startTangent).
    const Vec2 startCenter = samples.front().pos;
    const Vec2 startRightDir = SafeNormalize(right.front() - startCenter, {0.0f, -1.0f});
    AppendSemicircleCap(polygon, startCenter, startRightDir, startTangent * -1.0f,
                        std::max(0.35f, samples.front().width * 0.5f), 8);

    return polygon;
}

}  // namespace wkak