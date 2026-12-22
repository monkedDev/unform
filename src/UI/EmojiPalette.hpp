#pragma once

#include "Emoji/Catalog.hpp"
#include <QDialog>
#include <QFutureWatcher>

class QComboBox;
class QLineEdit;
class QLabel;
class QListView;
class QToolButton;

namespace unform {
class EmojiGridModel;

class EmojiPalette : public QDialog {
    Q_OBJECT
public:
    explicit EmojiPalette(QWidget* parent);
    void openNear(QWidget* anchor);

signals:
    void emojiChosen(const QString& sequence);
    void collectionChanged();
private:
    void refresh();
    void preview(const QString& id);
    void choose(const QString& id);
    void toggleFavorite(const QString& id);
    void gridMenu(QPoint position);
    void importPng();
    void showCredits();

    EmojiCatalog catalog_;
    EmojiGridModel* model_ = nullptr;
    QListView* grid_ = nullptr;
    QLineEdit* search_ = nullptr;
    QComboBox* category_ = nullptr;
    QComboBox* tone_ = nullptr;
    QLabel* previewImage_ = nullptr;
    QLabel* previewText_ = nullptr;
    QLabel* message_ = nullptr;
    QToolButton* favorite_ = nullptr;
    QToolButton* import_ = nullptr;
    QString current_;
    QStringList recent_, favorites_;
    int page_ = 0;
    QFutureWatcher<EmojiImport> importer_;
};
}
