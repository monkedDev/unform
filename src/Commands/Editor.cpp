#include "Editor.hpp"
#include <QDateTime>
#include <QUndoCommand>

namespace unform {
namespace {
class StateCommand final : public QUndoCommand {
public:
    StateCommand(Editor& editor, const QString& label, EditorState before, EditorState after, QString key = {})
        : QUndoCommand(label), editor_(editor), before_(std::move(before)), after_(std::move(after)), key_(std::move(key)) {}
    void undo() override { editor_.preview(before_); }
    void redo() override { editor_.preview(after_); }
    int id() const override { return key_.isEmpty() ? -1 : 1; }
    bool mergeWith(const QUndoCommand* command) override {
        const auto* next = static_cast<const StateCommand*>(command);
        if (next->key_ != key_ || next->time_ - time_ > 500) return false;
        after_ = next->after_;
        time_ = next->time_;
        return true;
    }

private:
    Editor& editor_;
    EditorState before_;
    EditorState after_;
    QString key_;
    qint64 time_ = QDateTime::currentMSecsSinceEpoch();
};

bool editable(const EditorState& state, const Object& object) {
    return state.selection.contains(object.id) && !state.document.scene.isLocked(object);
}
}

Editor::Editor(QObject* parent) : QObject(parent) { history_.setUndoLimit(64); }

void Editor::reset(Document document) {
    history_.clear();
    preview({std::move(document), {}});
}

void Editor::select(QSet<ObjectId> selection) {
    if (selection == state_.selection) return;
    state_.selection = std::move(selection);
    emit changed();
}

void Editor::change(const QString& label, const Edit& edit, const QString& mergeKey) {
    auto after = state_;
    edit(after);
    history_.push(new StateCommand(*this, label, state_, std::move(after), mergeKey));
}

void Editor::changeObject(ObjectId id, const QString& label, const std::function<void(Object&)>& edit,
                          const QString& mergeKey) {
    if (!state_.document.scene.find(id)) return;
    change(label, [&](EditorState& state) { edit(*state.document.scene.find(id)); },
           mergeKey.isEmpty() ? QString{} : id.toString() + mergeKey);
}

void Editor::preview(EditorState state) {
    state_ = std::move(state);
    emit changed();
}

void Editor::finishPreview(const QString& label, EditorState before) {
    history_.push(new StateCommand(*this, label, std::move(before), state_));
}

void Editor::insert(Object object) {
    const auto label = "Create " + shapeName(object.source.shape);
    change(label, [&](EditorState& state) {
        state.selection = {object.id};
        state.document.scene.objects.push_back(std::move(object));
    });
}

void Editor::removeSelected() {
    if (!std::ranges::any_of(state_.document.scene.objects, [&](const Object& o) { return editable(state_, o); })) return;
    change("Delete objects", [](EditorState& state) {
        auto& scene = state.document.scene;
        QSet<ObjectId> removing;
        for (const auto& object : scene.objects)
            if (editable(state, object)) removing.insert(object.id);
        const auto roots = removing;
        for (const auto& object : scene.objects)
            if (std::ranges::any_of(roots, [&](ObjectId id) { return scene.descendsFrom(object, id); })) removing.insert(object.id);
        std::erase_if(scene.objects, [&](const Object& object) { return removing.contains(object.id); });
        for (auto& object : scene.objects) if (removing.contains(object.mask)) object.mask = ObjectId{};
        state.selection = {};
    });
}

void Editor::duplicateSelected() {
    if (!std::ranges::any_of(state_.document.scene.objects, [&](const Object& o) { return editable(state_, o); })) return;
    change("Duplicate objects", [](EditorState& state) {
        auto& scene = state.document.scene;
        QHash<ObjectId, ObjectId> ids;
        for (const auto& object : scene.objects) {
            if (editable(state, object) || std::ranges::any_of(state.selection, [&](ObjectId id) {
                const auto* parent = scene.find(id);
                return parent && editable(state, *parent) && scene.descendsFrom(object, id);
            })) ids.insert(object.id, ObjectId::createUuid());
        }
        std::vector<Object> copies;
        QSet<ObjectId> nextSelection;
        for (const auto& object : scene.objects) {
            if (!ids.contains(object.id)) continue;
            auto copy = object;
            copy.id = ids.value(object.id);
            if (ids.contains(object.parent)) copy.parent = ids.value(object.parent);
            else {
                copy.name += " copy";
                copy.transform.base *= QTransform::fromTranslate(16, 16);
                nextSelection.insert(copy.id);
            }
            if (ids.contains(object.mask)) copy.mask = ids.value(object.mask);
            copies.push_back(std::move(copy));
        }
        state.selection = std::move(nextSelection);
        for (auto& copy : copies) scene.objects.push_back(std::move(copy));
    });
}

void Editor::moveLayers(int direction) {
    auto after = state_;
    auto& list = after.document.scene.objects;
    bool moved = false;
    const auto swapNeighbor = [&](size_t i) {
        if (!editable(after, list[i])) return;
        for (auto j = qsizetype(i) + direction; j >= 0 && j < qsizetype(list.size()); j += direction) {
            if (list[i].parent != list[j].parent) continue;
            if (!after.selection.contains(list[j].id)) {
                std::swap(list[i], list[j]);
                moved = true;
            }
            return;
        }
    };
    if (direction > 0) {
        for (size_t i = list.size(); i > 1; --i) swapNeighbor(i - 2);
    } else {
        for (size_t i = 1; i < list.size(); ++i) swapNeighbor(i);
    }
    if (moved) history_.push(new StateCommand(*this, "Reorder layers", state_, std::move(after)));
}
}
