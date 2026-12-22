#pragma once

#include "Canvas.hpp"
#include <QMainWindow>
#include <QPointer>
#include <functional>

class QBoxLayout;
class QFormLayout;
class QMenu;
class QPlainTextEdit;
class QScrollArea;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace unform {
class EmojiPalette;
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(bool showSample = true, QWidget* parent = nullptr);
    ~MainWindow() override;
    Editor& editor() { return editor_; }
    Canvas& canvas() { return *canvas_; }
    bool openProject(const QString& path);
    bool importImage(const QString& path);

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void makeLayout();
    void buildHeader(QBoxLayout* root);
    void buildWorkspace(QBoxLayout* root);
    void buildFooter(QBoxLayout* root);
    void updateUi();
    void updateStatus();
    void updateLayers();
    void updateInspector();
    void populateInspector(const Object& object);
    void setInspectorPanel(QWidget* panel);
    void editModifier(ObjectId id, size_t index, const QString& field, const std::function<void(Modifier&)>& edit);
    void reorderModifier(ObjectId id, size_t index, int direction);
    void colorField(QFormLayout* form, const QString& label, QColor Object::* member, ObjectId id);
    void newProject();
    bool save(bool saveAs = false);
    bool confirmClose();
    void documentSettings(bool create);
    void exportPng();
    void importImage();
    void dropImages(const QStringList& paths, QPointF position);
    void replaceImage(ObjectId id);
    void canvasMenu(QPoint point);
    void arrangeMenu(QMenu* menu);
    void advancedToolMenu(QMenu* menu);
    void updateTool(Tool tool);
    void attachBaseline();
    void freehandSettings();
    void copyObjects();
    void pasteObjects();
    QColor chooseColor(QColor initial, const QString& title);
    void showTextEmoji();
    void convertEmojiToText(ObjectId id);

    Editor editor_;
    Canvas* canvas_ = nullptr;
    QLabel* filename_ = nullptr;
    QLabel* zoom_ = nullptr;
    QLabel* cursor_ = nullptr;
    QLabel* resolution_ = nullptr;
    QLabel* count_ = nullptr;
    QLabel* layersCount_ = nullptr;
    QLabel* toolHint_ = nullptr;
    QScrollArea* inspector_ = nullptr;
    QBoxLayout* inspectorLayout_ = nullptr;
    QWidget* inspectorPanel_ = nullptr;
    QTreeWidget* layers_ = nullptr;
    QToolButton* duplicate_ = nullptr;
    QToolButton* delete_ = nullptr;
    QToolButton* up_ = nullptr;
    QToolButton* down_ = nullptr;
    QToolButton* export_ = nullptr;
    QToolButton* detailButton_ = nullptr;
    EmojiPalette* emojiPalette_ = nullptr;
    QPointer<QPlainTextEdit> emojiTextEditor_;
    QAction* undoAction_ = nullptr;
    QAction* redoAction_ = nullptr;
    QList<QToolButton*> tools_;
    QString path_;
    QString inspectorKey_;
    QStringList layerOrder_;
    QHash<ObjectId, QTreeWidgetItem*> layerRows_;
    QList<QColor> recentColors_;
    std::vector<std::function<void(const Object&)>> refresh_;
    QSize lastDocumentSize_;
    bool textOptionsExpanded_ = false;
    double freehandSmooth_ = .7;
    double freehandSimplify_ = 1.5;
};
}
