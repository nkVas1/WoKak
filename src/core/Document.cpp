#include "core/Document.hpp"

#include <algorithm>

namespace wkak {

void CardDocument::BeginStroke(const Vec2& pos, float pressure, float timestamp, const ColorRGBA& color,
                               float baseWidth, ToolType tool, bool hasPressure) {
    if (m_hasActiveStroke) {
        EndStroke();
    }
    m_activeStroke = Stroke{};
    m_activeStroke.id = m_nextId++;
    m_activeStroke.color = color;
    m_activeStroke.baseWidth = std::max(0.5f, baseWidth);
    m_activeStroke.tool = tool;
    m_activeStroke.hasPressure = hasPressure;
    m_activeStroke.points.push_back({pos, Clamp(pressure, 0.05f, 1.0f), timestamp});
    m_hasActiveStroke = true;
}

void CardDocument::AppendStrokePoint(const Vec2& pos, float pressure, float timestamp) {
    if (!m_hasActiveStroke || m_activeStroke.points.empty()) {
        return;
    }
    const Vec2& prev = m_activeStroke.points.back().pos;
    if (prev.DistanceTo(pos) < 0.75f) {
        return;
    }
    m_activeStroke.points.push_back({pos, Clamp(pressure, 0.05f, 1.0f), timestamp});
}

void CardDocument::EndStroke() {
    if (!m_hasActiveStroke) {
        return;
    }
    PushUndo(CaptureSnapshot());
    m_strokes.push_back(std::move(m_activeStroke));
    m_activeStroke = Stroke{};
    m_hasActiveStroke = false;
    m_redoStack.clear();
    m_dirty = true;
}

void CardDocument::CancelActiveStroke() noexcept {
    m_activeStroke = Stroke{};
    m_hasActiveStroke = false;
}

void CardDocument::BeginEraseSession() {
    if (m_eraseSessionActive) {
        return;
    }
    m_eraseSessionActive = true;
    m_eraseSessionMutated = false;
    m_eraseSessionBackup = CaptureSnapshot();
}

bool CardDocument::EraseNear(const Vec2& pos, float radius) {
    const float r = std::max(1.0f, radius);
    const auto oldSize = m_strokes.size();
    std::erase_if(m_strokes, [&](const Stroke& s) {
        return StrokeIntersectsCircle(s, pos, r + s.baseWidth * 0.5f);
    });
    const bool erased = (m_strokes.size() != oldSize);
    if (!erased) {
        return false;
    }
    if (m_eraseSessionActive) {
        m_eraseSessionMutated = true;
    } else {
        PushUndo(CaptureSnapshot());  // Shouldn't happen when session is used.
    }
    m_redoStack.clear();
    m_dirty = true;
    return true;
}

void CardDocument::EndEraseSession() {
    if (!m_eraseSessionActive) {
        return;
    }
    if (m_eraseSessionMutated) {
        PushUndo(std::move(m_eraseSessionBackup));
    }
    m_eraseSessionBackup = DocumentSnapshot{};
    m_eraseSessionActive = false;
    m_eraseSessionMutated = false;
}

bool CardDocument::Clear() {
    if (m_strokes.empty() && m_texts.empty()) {
        return false;
    }
    PushUndo(CaptureSnapshot());
    m_strokes.clear();
    m_texts.clear();
    m_activeStroke = Stroke{};
    m_hasActiveStroke = false;
    m_redoStack.clear();
    m_dirty = true;
    return true;
}

bool CardDocument::Undo() {
    if (m_undoStack.empty()) {
        return false;
    }
    m_redoStack.push_back(CaptureSnapshot());
    RestoreSnapshot(m_undoStack.back());
    m_undoStack.pop_back();
    m_dirty = true;
    return true;
}

bool CardDocument::Redo() {
    if (m_redoStack.empty()) {
        return false;
    }
    m_undoStack.push_back(CaptureSnapshot());
    RestoreSnapshot(m_redoStack.back());
    m_redoStack.pop_back();
    m_dirty = true;
    return true;
}

DocumentSnapshot CardDocument::CaptureSnapshot() const {
    return {m_strokes, m_texts};
}

void CardDocument::PushUndo(DocumentSnapshot snapshot) {
    if (m_undoStack.size() >= kMaxHistory) {
        m_undoStack.erase(m_undoStack.begin());
    }
    m_undoStack.push_back(std::move(snapshot));
}

void CardDocument::RestoreSnapshot(const DocumentSnapshot& snapshot) {
    m_strokes = snapshot.strokes;
    m_texts = snapshot.texts;
    m_hasActiveStroke = false;
    m_activeStroke = Stroke{};
}

bool CardDocument::StrokeIntersectsCircle(const Stroke& stroke, const Vec2& center, float radius) {
    if (stroke.points.empty()) {
        return false;
    }
    if (stroke.points.size() == 1) {
        return stroke.points[0].pos.DistanceTo(center) <= radius;
    }
    for (size_t i = 0; i + 1 < stroke.points.size(); ++i) {
        if (PointToSegmentDistance(center, stroke.points[i].pos, stroke.points[i + 1].pos) <= radius) {
            return true;
        }
    }
    return false;
}

}  // namespace wkak