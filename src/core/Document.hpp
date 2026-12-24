#pragma once

#include "core/Math.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace wkak {

enum class ToolType : uint8_t {
    Ink,
    Highlighter,
    Eraser,
    Text,
};

struct StrokePoint {
    Vec2 pos{};
    float pressure = 1.0f;
    float timestamp = 0.0f;
};

struct Stroke {
    uint64_t id = 0;
    std::vector<StrokePoint> points;
    ColorRGBA color = ColorRGBA::FromHex(0x38BDF8);
    float baseWidth = 3.0f;
    ToolType tool = ToolType::Ink;
    bool hasPressure = false;
};

struct TextNode {
    uint64_t id = 0;
    Vec2 pos{};
    std::string utf8Text;
    ColorRGBA color = ColorRGBA::FromHex(0xF1F5F9);
    float fontSize = 15.0f;
};

struct DocumentSnapshot {
    std::vector<Stroke> strokes;
    std::vector<TextNode> texts;
};

class CardDocument {
public:
    static constexpr size_t kMaxHistory = 64;

    void BeginStroke(const Vec2& pos, float pressure, float timestamp, const ColorRGBA& color,
                     float baseWidth, ToolType tool = ToolType::Ink, bool hasPressure = false);
    void AppendStrokePoint(const Vec2& pos, float pressure, float timestamp);
    void EndStroke();
    void CancelActiveStroke() noexcept;

    // Group continuous eraser dragging into a single atomic Undo entry.
    void BeginEraseSession();
    bool EraseNear(const Vec2& pos, float radius);
    void EndEraseSession();

    bool Clear();

    bool Undo();
    bool Redo();

    [[nodiscard]] bool CanUndo() const noexcept { return !m_undoStack.empty(); }
    [[nodiscard]] bool CanRedo() const noexcept { return !m_redoStack.empty(); }
    [[nodiscard]] bool HasActiveStroke() const noexcept { return m_hasActiveStroke; }
    [[nodiscard]] bool IsEmpty() const noexcept {
        return m_strokes.empty() && m_texts.empty() && !m_hasActiveStroke;
    }
    [[nodiscard]] bool IsDirty() const noexcept { return m_dirty; }
    void MarkClean() noexcept { m_dirty = false; }

    [[nodiscard]] const std::vector<Stroke>& Strokes() const noexcept { return m_strokes; }
    [[nodiscard]] const Stroke& ActiveStroke() const noexcept { return m_activeStroke; }
    [[nodiscard]] const std::vector<TextNode>& Texts() const noexcept { return m_texts; }

private:
    [[nodiscard]] DocumentSnapshot CaptureSnapshot() const;
    void PushUndo(DocumentSnapshot snapshot);
    void RestoreSnapshot(const DocumentSnapshot& snapshot);
    [[nodiscard]] static bool StrokeIntersectsCircle(const Stroke& stroke, const Vec2& center, float radius);

    uint64_t m_nextId = 1;
    std::vector<Stroke> m_strokes;
    std::vector<TextNode> m_texts;

    bool m_hasActiveStroke = false;
    Stroke m_activeStroke;

    bool m_eraseSessionActive = false;
    bool m_eraseSessionMutated = false;
    DocumentSnapshot m_eraseSessionBackup;

    std::vector<DocumentSnapshot> m_undoStack;
    std::vector<DocumentSnapshot> m_redoStack;
    bool m_dirty = false;
};

}  // namespace wkak