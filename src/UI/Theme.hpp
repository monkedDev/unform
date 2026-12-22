#pragma once

#include <QApplication>
#include <QIcon>
#include <QPainter>
#include <QPainterPath>

namespace unform {
inline QIcon icon(const QString& name, QColor color = QColor("#c6c3ce")) {
    QPixmap pixmap(36, 36);
    pixmap.setDevicePixelRatio(2);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(color, 1.25, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    using Poly = QPolygonF;
    const auto line = [&](double x, double y, double a, double b) { p.drawLine(QPointF(x,y), QPointF(a,b)); };
    if (name == "select") p.drawPolygon(Poly{{4, 2}, {14, 10}, {9.7, 10.7}, {11.7, 15}, {9.4, 16}, {7.4, 11.6}, {4, 14}});
    else if (name == "pan") {
        p.drawPolyline(Poly{{5, 10}, {4, 7}, {5, 6}, {7, 9}, {7, 3}, {9, 3}, {9, 7}, {10, 4},
                            {11.5, 4}, {11.5, 8}, {13, 6}, {14, 7}, {14, 12}, {12, 16}, {7, 16}, {5, 10}});
    } else if (name == "rect") p.drawRect(QRectF(3, 4, 12, 10));
    else if (name == "ellipse") p.drawEllipse(QRectF(3, 3, 12, 12));
    else if (name == "poly") p.drawPolygon(Poly{{9, 2}, {15, 5.5}, {15, 12.5}, {9, 16}, {3, 12.5}, {3, 5.5}});
    else if (name == "star") p.drawPolygon(Poly{{9, 2}, {11, 6.7}, {16, 7}, {12.2, 10.4},
                                               {13.4, 15.5}, {9, 12.8}, {4.6, 15.5}, {5.8, 10.4}, {2, 7}, {7, 6.7}});
    else if (name == "spiral") {
        QPainterPath path;
        path.moveTo(9,9);
        path.cubicTo(9,6,13,7,12,10);
        path.cubicTo(11,14,4,13,4,8);
        path.cubicTo(4,2,13,1,16,6);
        path.cubicTo(19,12,13,17,7,16);
        p.drawPath(path);
    } else if (name == "text") {
        line(3, 4, 15, 4); line(9, 4, 9, 14); line(6.5, 14, 11.5, 14);
        line(3, 4, 3, 6); line(15, 4, 15, 6);
    } else if (name == "pen") {
        p.drawPolygon(Poly{{3,15},{6,5},{12,2.5},{15.5,6},{13,12},{3,15}});
        line(3,15,9,9); p.drawEllipse(QPointF(9.5,8.5), 1.2, 1.2);
    } else if (name == "node") {
        p.drawPolyline(Poly{{4,14},{9,4},{15,11}});
        for (const auto& a : Poly{{4,14},{9,4},{15,11}}) p.drawRect(QRectF(a - QPointF(1.5,1.5), QSizeF(3,3)));
    } else if (name == "freehand" || name == "arc") {
        QPainterPath path;
        path.moveTo(2.5, 14);
        if (name == "arc") path.quadTo(8, 1, 15.5, 14);
        else path.cubicTo(7, 0, 9, 18, 15.5, 4);
        p.drawPath(path);
    } else if (name == "lineTool") {
        line(3,14,15,4);
        for (const auto& a : Poly{{3,14},{15,4}}) p.drawRect(QRectF(a - QPointF(1,1), QSizeF(2,2)));
    } else if (name == "warp") {
        p.drawPolygon(Poly{{3,4},{14,2.5},{15.5,14},{4,15.5}});
        line(8.5,3.3,9.7,14.7); line(3.5,9.5,14.9,8);
    } else if (name == "gradient") {
        line(3,13,15,5);
        p.drawEllipse(QPointF(3,13), 1.8, 1.8); p.drawEllipse(QPointF(15,5), 1.8, 1.8);
    } else if (name == "group") {
        p.drawRect(QRectF(2.5, 4, 13, 10)); p.drawRect(QRectF(5.5, 6.5, 7, 5));
    } else if (name == "boolean") {
        p.drawEllipse(QRectF(2.5, 4, 9.5, 9.5)); p.drawEllipse(QRectF(6, 4, 9.5, 9.5));
    } else if (name == "emoji") {
        p.drawEllipse(QPointF(9,9), 6.5, 6.5);
        p.drawEllipse(QPointF(6.7,7), .45, .55);
        p.drawEllipse(QPointF(11.3,7), .45, .55);
        QPainterPath smile;
        smile.moveTo(6,10.4); smile.quadTo(9,14,12,10.4);
        p.drawPath(smile);
    } else if (name == "image") {
        p.drawRect(QRectF(2.5, 3.5, 13, 11));
        p.drawEllipse(QPointF(6.5, 7), 1.2, 1.2);
        p.drawPolyline(Poly{{3,13}, {7,10}, {9,12}, {12,8}, {15,11}});
    } else if (name == "new") {
        p.drawPolyline(Poly{{4,2.5}, {11,2.5}, {14,5.5}, {14,15.5}, {4,15.5}, {4,2.5}});
        line(7, 10, 11, 10); line(9, 8, 9, 12);
    } else if (name == "open") {
        p.drawPolygon(Poly{{2,5}, {7,5}, {8.5,7}, {16,7}, {13.8,14}, {2,14}});
    } else if (name == "save") {
        p.drawPolygon(Poly{{3,3}, {12,3}, {15,6}, {15,15}, {3,15}});
        p.drawRect(QRectF(6, 10, 6, 5)); line(6, 3, 6, 7); line(6, 7, 11, 7);
    } else if (name == "undo" || name == "redo") {
        if (name == "redo") { p.translate(18, 0); p.scale(-1, 1); }
        QPainterPath path;
        path.moveTo(4,7); path.lineTo(11,7); path.cubicTo(17,7,17,13,11,13); path.lineTo(7,13);
        p.drawPath(path);
        p.drawPolyline(Poly{{7,4},{4,7},{7,10}});
    } else if (name == "export") {
        p.drawPolyline(Poly{{3,9}, {3,15}, {15,15}, {15,9}});
        line(9, 11, 9, 3); p.drawPolyline(Poly{{6,6}, {9,3}, {12,6}});
    } else if (name == "settings") {
        for (int i = 0; i < 3; ++i) {
            const int y = 4 + 5 * i;
            line(3, y, 15, y); line(i == 1 ? 11 : 7, y - 2, i == 1 ? 11 : 7, y + 2);
        }
    } else if (name == "show" || name == "hide") {
        QPainterPath path;
        path.moveTo(2, 9); path.quadTo(9, 1, 16, 9); path.quadTo(9, 17, 2, 9);
        p.drawPath(path); p.drawEllipse(QPointF(9, 9), 2, 2);
        if (name == "hide") line(3, 15, 15, 3);
    } else if (name == "lock" || name == "unlock") {
        p.drawRect(QRectF(4.5,8,9,7)); line(9,11,9,12.5);
        QPainterPath path;
        const auto open = name == "unlock";
        path.moveTo(6, 8); path.lineTo(6, 5); path.cubicTo(6,1,12,1,12,5); path.lineTo(12, open ? 5 : 8);
        p.drawPath(path);
    } else if (name == "up" || name == "down") {
        if (name == "down") { p.translate(0, 18); p.scale(1, -1); }
        line(9, 14, 9, 4); p.drawPolyline(Poly{{5,8},{9,4},{13,8}});
    } else if (name == "copy") {
        p.drawRect(QRectF(6, 6, 9, 9)); p.drawPolyline(Poly{{3,12},{3,3},{12,3}});
    } else if (name == "delete") {
        line(3.5, 5, 14.5, 5); line(7, 3, 11, 3);
        p.drawPolyline(Poly{{5,5},{6,15},{12,15},{13,5}}); line(8,8,8,12); line(10,8,10,12);
    } else if (name == "plus" || name == "minus") {
        line(4, 9, 14, 9); if (name == "plus") line(9, 4, 9, 14);
    } else if (name == "mark") {
        p.setPen(QPen(QColor("#b09dff"), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolygon(Poly{{9,1.8},{16.2,6},{16.2,12},{9,16.2},{1.8,12},{1.8,6}});
        p.drawPolyline(Poly{{2,6},{9,10},{16,6}});
        line(9,10,9,16);
    }
    return QIcon(pixmap);
}

inline void applyTheme(QApplication& app) {
    QApplication::setStyle("Fusion");
    QFont font("Segoe UI");
    font.setPixelSize(13);
    app.setFont(font);
    QPalette palette;
    palette.setColor(QPalette::Window, QColor("#202025"));
    palette.setColor(QPalette::WindowText, QColor("#e6e3ec"));
    palette.setColor(QPalette::Base, QColor("#1a1a1f"));
    palette.setColor(QPalette::AlternateBase, QColor("#232229"));
    palette.setColor(QPalette::Text, QColor("#e6e3ec"));
    palette.setColor(QPalette::Button, QColor("#26252d"));
    palette.setColor(QPalette::ButtonText, QColor("#e6e3ec"));
    palette.setColor(QPalette::Highlight, QColor("#3b315a"));
    palette.setColor(QPalette::HighlightedText, QColor("#f0e9ff"));
    palette.setColor(QPalette::Disabled, QPalette::Text, QColor("#777382"));
    palette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor("#777382"));
    app.setPalette(palette);
    app.setStyleSheet(R"qss(
        QWidget { outline: 0; }
        QFrame#header, QFrame#rail, QFrame#footer, QFrame#viewBar, QFrame#panel { background: #202025; }
        QFrame#header, QFrame#viewBar, QFrame#section { border-bottom: 1px solid #333139; }
        QFrame#rail { border-right: 1px solid #333139; }
        QFrame#footer { border-top: 1px solid #333139; }
        QFrame#line { background: #3a3742; }
        QLabel#brand { font-size: 23px; font-weight: 700; color: #f0edf5; }
        QLabel#fileName { font-size: 13px; font-weight: 600; }
        QLabel#crumb { color: #8d8999; font-size: 12px; }
        QLabel#sectionName { font-weight: 650; color: #e8e3f0; }
        QLabel#fieldLabel { color: #a9a4b4; font-size: 12px; }
        QLabel#counter, QLabel#statusValue { font-family: Consolas; font-size: 12px; color: #b7b2c4; }
        QLabel#hint { color: #a39caf; font-size: 12px; }
        QToolButton, QPushButton {
            background: transparent; padding: 3px 7px; border: 1px solid transparent; border-radius: 3px;
        }
        QToolButton:hover, QPushButton:hover { background: #302e39; border-color: #3b3745; }
        QToolButton:checked { background: #372d52; color: #e7deff; border-color: #5a4881; }
        QToolButton:pressed, QPushButton:pressed { background: #41365b; }
        QToolButton:disabled, QPushButton:disabled { color: #706b7a; }
        QToolButton#primary, QPushButton#primary {
            background: #c2b1ff; color: #231a37; border-color: #c2b1ff; font-weight: 650; padding: 4px 11px;
        }
        QToolButton#primary:hover, QPushButton#primary:hover { background: #d3c4ff; }
        QToolButton#primary:disabled { background: #352e41; color: #8a809c; border-color: #352e41; }
        QToolButton#fieldButton, QToolButton#add, QPushButton#fieldButton {
            background: #27262e; border-color: #393642;
        }
        QLineEdit, QAbstractSpinBox, QComboBox, QPlainTextEdit {
            background: #1b1b20; border: 1px solid #383641; border-radius: 3px; padding: 3px 5px;
            selection-background-color: #51416f; min-height: 17px;
        }
        QLineEdit:focus, QAbstractSpinBox:focus, QComboBox:focus, QPlainTextEdit:focus { border-color: #8672bb; }
        QLineEdit:disabled, QAbstractSpinBox:disabled, QComboBox:disabled, QPlainTextEdit:disabled { color: #746d81; }
        QTreeWidget { background: #1d1d23; border: 0; }
        QTreeWidget::item { min-height: 26px; border-bottom: 1px solid #2a2931; }
        QToolButton#detailTools::menu-indicator { image: none; width: 0; }
        QTreeWidget::item:hover { background: #2a2833; }
        QTreeWidget::item:selected { background: #39304e; color: #eee8ff; }
        QFrame#modifier { background: #23222a; border: 1px solid #3b3744; border-radius: 3px; }
        QFrame#modifierHeader { background: #292730; }
        QScrollArea { border: 0; }
        QScrollBar:vertical { width: 9px; background: #1c1c21; margin: 0; }
        QScrollBar::handle:vertical { background: #484452; min-height: 24px; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
        QSplitter::handle { background: #35323c; }
        QSplitter::handle:hover { background: #7864ac; }
        QMenu, QToolTip { background: #282632; color: #eee9f5; border: 1px solid #45404f; }
        QMenu::item { padding: 4px 20px; }
        QMenu::item:selected { background: #493c63; }
        QSlider::groove:horizontal { height: 3px; background: #494258; }
        QSlider::handle:horizontal { width: 8px; margin: -4px 0; background: #b6a2f6; border-radius: 3px; }
    )qss");
}
}
