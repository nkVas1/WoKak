#include "core/Document.hpp"
#include "core/Math.hpp"
#include "core/InkBuilder.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace {

int g_failures = 0;

void Check(bool cond, const char* expr, int line) {
    if (!cond) {
        std::cerr << "[FAIL] line " << line << ": " << expr << '\n';
        ++g_failures;
    }
}

#define CHECK(expr) Check((expr), #expr, __LINE__)

bool Approx(float a, float b, float eps = 1e-3f) {
    return std::fabs(a - b) <= eps;
}

void TestMathAndGeometry() {
    wkak::Vec2 a{0.0f, 0.0f};
    wkak::Vec2 b{10.0f, 0.0f};
    CHECK(Approx(wkak::PointToSegmentDistance({5.0f, 3.0f}, a, b), 3.0f));
    CHECK(Approx(wkak::PointToSegmentDistance({-3.0f, 4.0f}, a, b), 5.0f));
    CHECK(Approx(wkak::PointToSegmentDistance({10.0f, 0.0f}, a, a), 10.0f));

    wkak::Rect r{10.0f, 20.0f, 100.0f, 50.0f};
    CHECK(r.Contains({10.0f, 20.0f}));
    CHECK(r.Contains({110.0f, 70.0f}));
    CHECK(!r.Contains({111.0f, 40.0f}));
}

void TestSpringConvergenceAndStability() {
    wkak::Spring1D s;
    s.Snap(0.0f);
    s.SetTarget(1.0f);
    for (int i = 0; i < 200; ++i) {
        s.Step(0.016f);
    }
    CHECK(s.IsSettled());
    CHECK(Approx(s.value, 1.0f));

    // Large frame hitch must never explode.
    wkak::Spring1D hitch;
    hitch.Snap(0.0f);
    hitch.SetTarget(10.0f);
    hitch.Step(5.0f);
    CHECK(std::isfinite(hitch.value));
    CHECK(std::isfinite(hitch.velocity));
}

void TestDocumentLifecycleAndUndoRedo() {
    wkak::CardDocument doc;
    CHECK(doc.IsEmpty());
    CHECK(!doc.CanUndo());
    CHECK(!doc.Clear());

    doc.BeginStroke({10.0f, 10.0f}, 0.8f, 0.0f, wkak::ColorRGBA::FromHex(0x38BDF8), 3.0f);
    doc.AppendStrokePoint({10.1f, 10.1f}, 0.8f, 0.01f);  // sub-pixel jitter filtered out
    doc.AppendStrokePoint({50.0f, 10.0f}, 1.0f, 0.02f);
    CHECK(doc.HasActiveStroke());
    CHECK(doc.ActiveStroke().points.size() == 2);
    doc.EndStroke();

    CHECK(!doc.HasActiveStroke());
    CHECK(doc.Strokes().size() == 1);
    CHECK(doc.CanUndo());

    // Undo and redo stroke.
    CHECK(doc.Undo());
    CHECK(doc.Strokes().empty());
    CHECK(doc.CanRedo());
    CHECK(doc.Redo());
    CHECK(doc.Strokes().size() == 1);

    // Second stroke & atomic erase session.
    doc.BeginStroke({10.0f, 40.0f}, 1.0f, 0.1f, wkak::ColorRGBA::FromHex(0xFB7185), 3.0f);
    doc.AppendStrokePoint({50.0f, 40.0f}, 1.0f, 0.2f);
    doc.EndStroke();
    CHECK(doc.Strokes().size() == 2);

    doc.BeginEraseSession();
    CHECK(doc.EraseNear({30.0f, 10.0f}, 8.0f));
    CHECK(doc.EraseNear({30.0f, 40.0f}, 8.0f));
    doc.EndEraseSession();
    CHECK(doc.Strokes().empty());

    // One undo restores both erased strokes.
    CHECK(doc.Undo());
    CHECK(doc.Strokes().size() == 2);

    // Clear + undo.
    CHECK(doc.Clear());
    CHECK(doc.IsEmpty());
    CHECK(doc.Undo());
    CHECK(doc.Strokes().size() == 2);
}

void TestInkRibbonBuilder() {
    wkak::Stroke slow;
    slow.baseWidth = 6.0f;
    slow.points = {
        {{0.0f, 0.0f}, 1.0f, 0.0f},
        {{20.0f, 0.0f}, 1.0f, 0.4f},
        {{40.0f, 0.0f}, 1.0f, 0.8f},
    };
    wkak::Stroke fast;
    fast.baseWidth = 6.0f;
    fast.points = {
        {{0.0f, 0.0f}, 1.0f, 0.0f},
        {{20.0f, 0.0f}, 1.0f, 0.015f},
        {{40.0f, 0.0f}, 1.0f, 0.030f},
    };

    const auto slowPoly = wkak::InkBuilder::BuildRibbonPolygon(slow, true);
    const auto fastPoly = wkak::InkBuilder::BuildRibbonPolygon(fast, true);
    CHECK(slowPoly.size() >= 16);
    CHECK(fastPoly.size() >= 16);

    float maxSlowY = 0.0f;
    float maxFastY = 0.0f;
    for (const auto& p : slowPoly) {
        CHECK(std::isfinite(p.x) && std::isfinite(p.y));
        maxSlowY = std::max(maxSlowY, std::fabs(p.y));
    }
    for (const auto& p : fastPoly) {
        CHECK(std::isfinite(p.x) && std::isfinite(p.y));
        maxFastY = std::max(maxFastY, std::fabs(p.y));
    }
    // Faster flick must yield a sleeker ribbon than slow deliberate stroke.
    CHECK(fastPoly.size() > 0 && maxSlowY > maxFastY);

    bool extendsPastStart = false;
    bool extendsPastEnd = false;
    for (const auto& p : slowPoly) {
        if (p.x < -0.5f) extendsPastStart = true;
        if (p.x > 40.5f) extendsPastEnd = true;
    }
    CHECK(extendsPastStart);
    CHECK(extendsPastEnd);
}

}  // namespace

int main() {
    TestMathAndGeometry();
    TestSpringConvergenceAndStability();
    TestInkRibbonBuilder();
    TestDocumentLifecycleAndUndoRedo();
    if (g_failures == 0) {
        std::cout << "All WoKak core tests passed.\n";
        return EXIT_SUCCESS;
    }
    return EXIT_FAILURE;
}