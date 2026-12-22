#pragma once

#include "Document/Document.hpp"
#include <QObject>
#include <QSet>
#include <QUndoStack>
#include <functional>
#include <optional>

namespace unform {
struct EditorState {
    Document document;
    QSet<ObjectId> selection;
};

class Editor : public QObject {
    Q_OBJECT
public:
    using Edit = std::function<void(EditorState&)>;
    explicit Editor(QObject* parent = nullptr);
    const EditorState& state() const { return state_; }
    const Document& document() const { return state_.document; }
    const QSet<ObjectId>& selection() const { return state_.selection; }
    QUndoStack& history() { return history_; }

    void reset(Document document);
    void select(QSet<ObjectId> selection);
    void change(const QString& label, const Edit& edit, const QString& mergeKey = {});
    void changeObject(ObjectId id, const QString& label, const std::function<void(Object&)>& edit,
                      const QString& mergeKey = {});
    void preview(EditorState state);
    void finishPreview(const QString& label, EditorState before);
    void insert(Object object);
    void removeSelected();
    void duplicateSelected();
    void moveLayers(int direction);
    void convertToPath();
    void groupSelection(bool boolean = false, BooleanOp operation = BooleanOp::Union);
    void separateDivide();
    void ungroupSelection();
    void makeMask(bool inverted);
    void clearMasks();
    void align(int axis, int edge, bool toCanvas, bool distribute = false);
    QByteArray copySelection() const;
    bool pasteObjects(const QByteArray& data);
    void copyStyle();
    void pasteStyle();
    void copyModifiers();
    void pasteModifiers();

signals:
    void changed();

private:
    EditorState state_;
    QUndoStack history_;
    std::optional<Object> copiedStyle_;
    std::optional<std::vector<Modifier>> copiedModifiers_;
};
}
