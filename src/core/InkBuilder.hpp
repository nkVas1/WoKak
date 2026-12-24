#pragma once

#include "core/Document.hpp"

#include <vector>

namespace wkak {

// Builds smooth closed polygon ribbons for expressive variable-width ink and
// chisel-smooth highlighter strokes. Pure C++20 (zero Win32 dependencies).
class InkBuilder {
public:
    static std::vector<Vec2> BuildRibbonPolygon(const Stroke& stroke, bool isComplete);

private:
    struct Sample {
        Vec2 pos{};
        float width = 3.0f;
    };

    static std::vector<Sample> ResampleSmooth(const Stroke& stroke, bool isComplete);
    static void AppendSemicircleCap(std::vector<Vec2>& out, const Vec2& center, const Vec2& startNormal,
                                    const Vec2& outDir, float radius, int segments);
};

}  // namespace wkak