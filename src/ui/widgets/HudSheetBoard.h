// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#pragma once

#include "ui/HudIcon.h"

#include <QWidget>

#include <vector>

// A 640hud sheet as parts to drag about: the parts of the sheet opened and the new weapons' cells and kill icons.
class HudSheetBoard : public QWidget
{
    Q_OBJECT
public:
    explicit HudSheetBoard(QWidget* parent = nullptr);

    void setSheet(const QImage& opened, QSize size, std::vector<hudicon::HudPiece> pieces);
    void setPieces(std::vector<hudicon::HudPiece> pieces, QSize size);
    const std::vector<hudicon::HudPiece>& pieces() const { return m_pieces; }
    const QImage& opened() const { return m_opened; }
    QSize sheetSize() const { return m_size; }
    QImage sheet() const { return m_composed; }
    int nextId() const;
    // the weapon being made, drawn brighter
    void setLive(int added);
    int selected() const { return m_selected; }

    QSize sizeHint() const override;

signals:
    // before a change by hand, for undo
    void changing();
    void changed();
    void editRequested(int added);
    void removeRequested(int id);
    void undoRequested();
    void message(const QString& text);
    // the point under the mouse and the part there, in sheet pixels
    void pointed(const QString& text);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    bool event(QEvent* event) override;

private:
    void compose();
    double scale() const;
    QPointF corner() const;
    QPoint toSheet(QPointF widget) const;
    // the part under a point of the sheet, 0 when none
    int pieceAt(QPoint at) const;
    hudicon::HudPiece* byId(int id);
    // inside the sheet and clear of the other parts, but for one more
    bool fits(int id, const QRect& rect, int besides = 0) const;
    // a part the dragged one can trade places with at this point, 0 when none
    int swapWith(QPoint at) const;
    void showPointed(QPoint at);
    // near edges of the sheet and of the other parts taken
    QPoint snapped(int id, QRect rect) const;
    QString describe(const hudicon::HudPiece& piece) const;

    QImage m_opened;
    QSize m_size;
    std::vector<hudicon::HudPiece> m_pieces;
    QImage m_composed;
    int m_live = -1;
    int m_selected = 0;
    int m_dragging = 0;
    QPoint m_grab;
    QRect m_dragRect;
    bool m_dragFits = true;
    QPoint m_dragFrom;
    int m_swap = 0;
};
