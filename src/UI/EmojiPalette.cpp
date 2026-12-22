#include "EmojiPalette.hpp"
#include "Theme.hpp"
#include <QAbstractListModel>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QLineEdit>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QScreen>
#include <QSettings>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QTextBrowser>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtConcurrentRun>

namespace unform {
class EmojiGridModel final : public QAbstractListModel {
public:
    EmojiGridModel(EmojiCatalog& catalog, QObject* parent) : QAbstractListModel(parent), catalog_(catalog) {}
    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : int(ids_.size()); }
    QVariant data(const QModelIndex& index, int role) const override {
        if (!index.isValid() || index.row() < 0 || index.row() >= ids_.size()) return {};
        const auto& id = ids_[index.row()];
        const auto* entry = catalog_.entry(id);
        if (role == Qt::DecorationRole) return QIcon(QPixmap::fromImage(catalog_.thumbnail(style_, id)));
        if (role == Qt::UserRole) return id;
        if (role == Qt::ToolTipRole || role == Qt::AccessibleTextRole || role == Qt::DisplayRole) {
            if (!entry) return id;
            return entry->russian.isEmpty() ? entry->name : entry->name + " · " + entry->russian;
        }
        return {};
    }
    void replace(EmojiStyle style, QStringList ids) {
        beginResetModel();
        style_ = style;
        ids_ = std::move(ids);
        endResetModel();
    }

private:
    EmojiCatalog& catalog_;
    EmojiStyle style_ = EmojiStyle::Noto;
    QStringList ids_;
};

namespace {
constexpr auto apple = EmojiStyle::Apple;

class EmojiDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        painter->save();
        const auto background = option.rect.adjusted(2, 2, -2, -2);
        if (option.state & (QStyle::State_Selected | QStyle::State_MouseOver)) {
            painter->setPen(QColor("#514261"));
            painter->setBrush(QColor((option.state & QStyle::State_Selected) ? "#423354" : "#302937"));
            painter->drawRoundedRect(background, 3, 3);
        }
        const auto artwork = index.data(Qt::DecorationRole).value<QIcon>();
        if (artwork.isNull()) {
            painter->setPen(QColor("#88779a"));
            painter->drawRect(background.adjusted(10, 10, -10, -10));
        } else artwork.paint(painter, background.adjusted(4, 4, -4, -4));
        painter->restore();
    }
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return {47, 48}; }
};

QToolButton* textButton(const QString& label, QWidget* parent) {
    auto* button = new QToolButton(parent);
    button->setText(label);
    button->setObjectName("fieldButton");
    button->setAutoRaise(true);
    return button;
}

QString toneLabel(int tone) {
    const QStringList names{"Default", "Light", "Medium-light", "Medium", "Medium-dark", "Dark"};
    return names.value(tone, "Default");
}
}

EmojiPalette::EmojiPalette(QWidget* parent) : QDialog(parent, Qt::Tool) {
    setObjectName("emojiPalette");
    setWindowTitle("Apple Emoji");
    setMinimumSize(346, 425);
    resize(375, 515);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 9, 10, 9);
    layout->setSpacing(7);
    auto* bar = new QHBoxLayout;
    import_ = textButton("Import Apple PNGs…", this);
    import_->setObjectName("emojiImport");
    import_->setToolTip("Install original PNG files from your local collection");
    bar->addWidget(import_);
    bar->addStretch();
    auto* credits = textButton("Credits", this);
    bar->addWidget(credits);
    layout->addLayout(bar);
    search_ = new QLineEdit(this);
    search_->setObjectName("emojiSearch");
    search_->setClearButtonEnabled(true);
    search_->setPlaceholderText(QStringLiteral("Search emoji · Поиск эмодзи"));
    layout->addWidget(search_);
    auto* tabs = new QHBoxLayout;
    tabs->setSpacing(4);
    auto* pages = new QButtonGroup(this);
    const QStringList labels{"Catalog", "Recent", "Favorites"};
    for (int i = 0; i < labels.size(); ++i) {
        auto* button = textButton(labels[i], this);
        button->setCheckable(true);
        button->setChecked(i == page_);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        pages->addButton(button, i);
        tabs->addWidget(button, 1);
    }
    layout->addLayout(tabs);
    auto* filters = new QHBoxLayout;
    category_ = new QComboBox(this);
    category_->setObjectName("emojiCategory");
    category_->setMinimumContentsLength(12);
    category_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    tone_ = new QComboBox(this);
    tone_->setObjectName("emojiTone");
    tone_->setToolTip("Prefer this skin tone when artwork is available. Right-click a tile for all variants.");
    const QList<QColor> swatches{QColor("#f8c54b"), QColor("#f6d8bc"), QColor("#e6bc9a"),
        QColor("#c88e68"), QColor("#9c6249"), QColor("#684632")};
    for (int i = 0; i < swatches.size(); ++i) {
        QPixmap swatch(14, 14);
        swatch.fill(Qt::transparent);
        QPainter painter(&swatch);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(swatches[i]);
        painter.drawEllipse(QRectF(1,1,12,12));
        painter.end();
        tone_->addItem(QIcon(swatch), toneLabel(i));
    }
    filters->addWidget(category_, 1);
    filters->addWidget(tone_);
    layout->addLayout(filters);
    grid_ = new QListView(this);
    grid_->setObjectName("emojiGrid");
    grid_->setMouseTracking(true);
    grid_->setViewMode(QListView::IconMode);
    grid_->setMovement(QListView::Static);
    grid_->setResizeMode(QListView::Adjust);
    grid_->setLayoutMode(QListView::Batched);
    grid_->setBatchSize(96);
    grid_->setGridSize({47, 48});
    grid_->setUniformItemSizes(true);
    grid_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    grid_->setContextMenuPolicy(Qt::CustomContextMenu);
    grid_->setItemDelegate(new EmojiDelegate(grid_));
    model_ = new EmojiGridModel(catalog_, grid_);
    grid_->setModel(model_);
    layout->addWidget(grid_, 1);
    message_ = new QLabel(this);
    message_->setObjectName("hint");
    message_->setWordWrap(true);
    layout->addWidget(message_);
    auto* previewRow = new QHBoxLayout;
    previewImage_ = new QLabel(this);
    previewImage_->setFixedSize(45, 45);
    previewImage_->setAlignment(Qt::AlignCenter);
    previewRow->addWidget(previewImage_);
    previewText_ = new QLabel(this);
    previewText_->setObjectName("hint");
    previewText_->setWordWrap(true);
    previewRow->addWidget(previewText_, 1);
    favorite_ = textButton(QStringLiteral("☆"), this);
    favorite_->setObjectName("emojiFavorite");
    favorite_->setAccessibleName("Toggle favorite");
    favorite_->setToolTip("Add or remove from Favorites");
    previewRow->addWidget(favorite_);
    layout->addLayout(previewRow);

    QSettings settings;
    recent_ = settings.value("emoji/recent").toStringList();
    favorites_ = settings.value("emoji/favorites").toStringList();
    tone_->setCurrentIndex(std::clamp(settings.value("emoji/tone", 0).toInt(), 0, 5));
    connect(search_, &QLineEdit::textChanged, this, &EmojiPalette::refresh);
    connect(category_, &QComboBox::currentIndexChanged, this, &EmojiPalette::refresh);
    connect(tone_, &QComboBox::currentIndexChanged, this, [this](int tone) {
        QSettings().setValue("emoji/tone", tone);
        refresh();
    });
    connect(pages, &QButtonGroup::idClicked, this, [this](int page) { page_ = page; refresh(); });
    connect(grid_, &QListView::entered, this, [this](const QModelIndex& index) { preview(index.data(Qt::UserRole).toString()); });
    connect(grid_->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& index) {
        if (index.isValid()) preview(index.data(Qt::UserRole).toString());
    });
    connect(grid_, &QListView::clicked, this, [this](const QModelIndex& index) { choose(index.data(Qt::UserRole).toString()); });
    auto* insert = new QAction(grid_);
    insert->setShortcut(QKeySequence(Qt::Key_Return));
    insert->setShortcutContext(Qt::WidgetShortcut);
    grid_->addAction(insert);
    connect(insert, &QAction::triggered, this, [this] { choose(grid_->currentIndex().data(Qt::UserRole).toString()); });
    connect(search_, &QLineEdit::returnPressed, this, [this] {
        if (model_->rowCount()) choose(model_->index(0,0).data(Qt::UserRole).toString());
    });
    connect(grid_, &QListView::customContextMenuRequested, this, &EmojiPalette::gridMenu);
    connect(favorite_, &QToolButton::clicked, this, [this] { toggleFavorite(current_); });
    connect(import_, &QToolButton::clicked, this, &EmojiPalette::importPng);
    connect(credits, &QToolButton::clicked, this, &EmojiPalette::showCredits);
}

void EmojiPalette::openNear(QWidget* anchor) {
    catalog_.reload(apple);
    refresh();
    const auto bounds = anchor->screen()->availableGeometry();
    auto pos = anchor->mapToGlobal(QPoint(-width() - 8, 0));
    pos.setX(std::clamp(pos.x(), bounds.left(), std::max(bounds.left(), bounds.right() - width())));
    pos.setY(std::clamp(pos.y(), bounds.top(), std::max(bounds.top(), bounds.bottom() - height())));
    move(pos);
    show();
    raise();
    activateWindow();
    search_->setFocus(Qt::ShortcutFocusReason);
}

void EmojiPalette::refresh() {
    const auto known = catalog_.installed(apple);
    const auto categories = catalog_.categories();
    if (category_->count() != categories.size() + 1) {
        const auto selected = category_->currentData().toString();
        const QSignalBlocker block(category_);
        category_->clear();
        category_->addItem("All categories", QString());
        for (const auto& category : categories) category_->addItem(category, category);
        category_->setCurrentIndex(std::max(0, category_->findData(selected)));
    }
    category_->setEnabled(page_ == 0);
    import_->setEnabled(!importer_.isRunning());
    const auto& subset = page_ == 1 ? recent_ : favorites_;
    const auto results = page_ == 0 || !subset.isEmpty()
        ? catalog_.find(apple, search_->text().trimmed(), page_ == 0 ? category_->currentData().toString() : QString{},
                        page_ == 0 ? QStringList{} : subset, tone_->currentIndex()) : QList<QString>{};
    model_->replace(apple, results);
    grid_->setVisible(known && !results.empty());
    if (!known) message_->setText("Import your Apple emoji PNGs to browse and insert them into the text.");
    else if (results.isEmpty()) message_->setText(page_ == 1 && recent_.isEmpty() ? "Recently inserted emoji appear here."
        : page_ == 2 && favorites_.isEmpty() ? "Use the star or right-click a tile to add a favorite."
        : "No matching emoji in this collection.");
    else message_->clear();
    message_->setVisible(!message_->text().isEmpty());
    if (!current_.isEmpty() && catalog_.contains(apple, current_)) preview(current_);
    else if (!results.isEmpty()) preview(results.front());
    else preview({});
}

void EmojiPalette::preview(const QString& id) {
    if (id.isEmpty()) {
        current_.clear();
        previewImage_->clear();
        previewText_->clear();
        favorite_->setEnabled(false);
        return;
    }
    current_ = id;
    const auto art = catalog_.thumbnail(apple, id);
    if (art.isNull()) previewImage_->clear();
    else previewImage_->setPixmap(QPixmap::fromImage(art.scaled(45, 45, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    const auto* row = catalog_.entry(id);
    previewText_->setText(row ? (row->russian.isEmpty() ? row->name : row->name + "\n" + row->russian) : id);
    favorite_->setEnabled(true);
    favorite_->setText(favorites_.contains(id) ? QStringLiteral("★") : QStringLiteral("☆"));
}

void EmojiPalette::choose(const QString& id) {
    if (id.isEmpty()) return;
    const auto graphic = catalog_.graphic(apple, id);
    if (!graphic) {
        message_->setText("The original artwork for this emoji could not be loaded.");
        message_->show();
        return;
    }
    recent_.removeAll(graphic->sequence);
    recent_.prepend(graphic->sequence);
    while (recent_.size() > 72) recent_.removeLast();
    QSettings().setValue("emoji/recent", recent_);
    emit emojiChosen(emojiUnicode(graphic->sequence));
    preview(id);
    if (page_ == 1) refresh();
}

void EmojiPalette::toggleFavorite(const QString& id) {
    if (id.isEmpty()) return;
    if (!favorites_.removeAll(id)) favorites_.prepend(id);
    QSettings().setValue("emoji/favorites", favorites_);
    if (page_ == 2) refresh();
    else preview(id);
}

void EmojiPalette::gridMenu(QPoint position) {
    const auto id = grid_->indexAt(position).data(Qt::UserRole).toString();
    if (id.isEmpty()) return;
    QMenu menu(this);
    menu.addAction(favorites_.contains(id) ? "Remove from Favorites" : "Add to Favorites", this, [=, this] { toggleFavorite(id); });
    const auto variants = catalog_.variants(apple, id);
    if (variants.size() > 1) {
        auto* tones = menu.addMenu("Skin Tone");
        for (const auto& variant : variants) {
            const auto* row = catalog_.entry(variant);
            QStringList labels;
            if (row) for (const auto tone : row->tones) labels.append(toneLabel(tone));
            labels.removeDuplicates();
            auto* action = tones->addAction(QIcon(QPixmap::fromImage(catalog_.thumbnail(apple, variant))),
                labels.isEmpty() ? "Default" : labels.join(" + "), this, [=, this] { choose(variant); });
            action->setToolTip(row ? row->name : variant);
        }
    }
    menu.exec(grid_->viewport()->mapToGlobal(position));
}

void EmojiPalette::importPng() {
    if (importer_.isRunning()) return;
    QDialog options(this);
    options.setWindowTitle("Import Apple Emoji");
    QVBoxLayout layout(&options);
    QLabel help("Choose a folder of PNG artwork you are licensed to use. Name each PNG by its Unicode sequence, for example 1f600.png or 1f469-200d-1f4bb.png.");
    help.setWordWrap(true);
    help.setMinimumWidth(370);
    layout.addWidget(&help);
    QCheckBox embed("Embed artwork in projects (I have permission to redistribute it)");
    layout.addWidget(&embed);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(&buttons, &QDialogButtonBox::accepted, &options, &QDialog::accept);
    connect(&buttons, &QDialogButtonBox::rejected, &options, &QDialog::reject);
    layout.addWidget(&buttons);
    if (options.exec() != QDialog::Accepted) return;
    const auto folder = QFileDialog::getExistingDirectory(this, "Locate Emoji PNG Collection");
    if (folder.isEmpty()) return;
    const auto root = emojiUserRoot();
    const bool permitEmbed = embed.isChecked();
    import_->setEnabled(false);
    message_->setText("Importing original PNG files…");
    message_->show();
    importer_.disconnect(this);
    connect(&importer_, &QFutureWatcher<EmojiImport>::finished, this, [=, this] {
        const auto result = importer_.result();
        if (result.error.isEmpty()) {
            catalog_.reload(apple);
            emit collectionChanged();
            refresh();
            message_->setText(QString("Installed %1 emoji.").arg(result.count)
                + (result.skipped ? QString(" Skipped %1 unrelated or repeated PNGs.").arg(result.skipped) : ""));
        } else {
            refresh();
            message_->setText(result.error);
        }
        message_->show();
    });
    importer_.setFuture(QtConcurrent::run([=] { return EmojiCatalog::importPng(apple, folder, root, permitEmbed); }));
}

void EmojiPalette::showCredits() {
    QDialog dialog(this);
    dialog.setWindowTitle("Emoji Artwork Credits");
    dialog.resize(510, 365);
    QVBoxLayout box(&dialog);
    QTextBrowser text;
    text.setOpenExternalLinks(true);
    text.setMarkdown(
        "**Unicode and CLDR** · © Unicode, Inc. · [Unicode License v3](https://www.unicode.org/license.txt).\n\n"
        "Apple artwork is supplied by the user. Enable embedding when you have redistribution rights for the PNG files.");
    box.addWidget(&text);
    QDialogButtonBox close(QDialogButtonBox::Close);
    connect(&close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    box.addWidget(&close);
    dialog.exec();
}
}
