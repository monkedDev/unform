#include "MainWindow.hpp"
#include "EmojiPalette.hpp"
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QToolButton>

namespace unform {
MainWindow::~MainWindow() {
    disconnect(&editor_.history(), nullptr, this, nullptr);
    disconnect(&editor_, nullptr, this, nullptr);
    if (emojiPalette_) {
        emojiPalette_->disconnect(this);
        delete emojiPalette_;
    }
    delete takeCentralWidget();
}

void MainWindow::showTextEmoji() {
    auto* panel = inspector_->widget();
    auto* text = panel ? panel->findChild<QPlainTextEdit*>("textContent") : nullptr;
    auto* button = panel ? panel->findChild<QToolButton*>("insertTextEmoji") : nullptr;
    if (!text || !button || !text->isEnabled()) return;
    if (!emojiPalette_) {
        emojiPalette_ = new EmojiPalette(this);
        connect(emojiPalette_, &EmojiPalette::emojiChosen, this, [this](const QString& sequence) {
            if (emojiTextEditor_ && inspector_->widget() && inspector_->widget()->isAncestorOf(emojiTextEditor_)
                && emojiTextEditor_->isEnabled())
                emojiTextEditor_->insertPlainText(sequence);
            else emojiPalette_->close();
        });
        connect(emojiPalette_, &EmojiPalette::collectionChanged, this, [this] {
            auto next = editor_.state();
            bool changed = false;
            for (auto& object : next.document.scene.objects)
                if (object.source.shape == Shape::Text) changed |= bindAppleArtwork(object.source);
            if (changed) editor_.change("Attach Apple emoji artwork", [&](EditorState& state) { state = std::move(next); });
            else canvas_->update();
        });
    }
    emojiTextEditor_ = text;
    emojiPalette_->openNear(button);
}

void MainWindow::convertEmojiToText(ObjectId id) {
    const auto& scene = editor_.document().scene;
    const auto* object = scene.find(id);
    if (!object || object->source.shape != Shape::Emoji || scene.isLocked(*object)) return;
    editor_.changeObject(id, "Convert emoji to text", [](Object& next) {
        const auto size = next.source.size;
        const auto graphic = next.source.emoji;
        next.source.shape = Shape::Text;
        next.source.text = emojiUnicode(graphic.sequence);
        next.source.font = QFont("Segoe UI");
        next.source.font.setPixelSize(std::clamp(qRound(size.height()), 1, 4096));
        if (graphic.style == EmojiStyle::Apple)
            next.source.typography.appleArtwork.insert(emojiLookup(graphic.sequence), graphic);
        next.source.emoji = {};
        updateGlyphs(next.source);
        next.transform.scale.setX(std::clamp(next.transform.scale.x() * size.width() / next.source.size.width(), -1e4, 1e4));
        next.transform.scale.setY(std::clamp(next.transform.scale.y() * size.height() / next.source.size.height(), -1e4, 1e4));
    });
}
}
