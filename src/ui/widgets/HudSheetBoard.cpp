// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#include "ui/widgets/HudSheetBoard.h"

#include <QContextMenuEvent>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>

#include <algorithm>
#include <cmath>

namespace
{
// how near an edge a dragged part is pulled to it, in sheet pixels
constexpr int kSnap = 3;
}

HudSheetBoard::HudSheetBoard(QWidget* parent)
    : QWidget(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setMinimumSize(hudicon::kSheetSize, hudicon::kSheetSize);
    setToolTip(QString());
}

QSize HudSheetBoard::sizeHint() const
{
    return QSize(hudicon::kSheetSize * 2, hudicon::kSheetSize * 2);
}

void HudSheetBoard::setSheet(const QImage& opened, QSize size, std::vector<hudicon::HudPiece> pieces)
{
    m_opened = opened.isNull() ? QImage() : opened.convertToFormat(QImage::Format_RGB32);
    m_selected = 0;
    m_dragging = 0;
    setPieces(std::move(pieces), size);
}

void HudSheetBoard::setPieces(std::vector<hudicon::HudPiece> pieces, QSize size)
{
    m_pieces = std::move(pieces);
    m_size = size;
    if (!byId(m_selected)) m_selected = 0;
    compose();
}

int HudSheetBoard::nextId() const
{
    int id = 0;
    for (const hudicon::HudPiece& piece : m_pieces) id = std::max(id, piece.id);
    return id + 1;
}

void HudSheetBoard::setLive(int added)
{
    m_live = added;
    update();
}

void HudSheetBoard::compose()
{
    m_composed = hudicon::ComposeSheet(m_opened, m_size, m_pieces);
    update();
}

double HudSheetBoard::scale() const
{
    if (m_size.isEmpty()) return 1.0;
    const double fit = std::min(double(width() - 2) / m_size.width(), double(height() - 2) / m_size.height());
    // whole pixels when it is larger
    return fit >= 1.0 ? std::floor(fit) : std::max(0.1, fit);
}

QPointF HudSheetBoard::corner() const
{
    const double s = scale();
    return QPointF((width() - m_size.width() * s) / 2.0, (height() - m_size.height() * s) / 2.0);
}

QPoint HudSheetBoard::toSheet(QPointF widget) const
{
    const QPointF at = (widget - corner()) / scale();
    return QPoint(static_cast<int>(std::floor(at.x())), static_cast<int>(std::floor(at.y())));
}

int HudSheetBoard::pieceAt(QPoint at) const
{
    // new ones over named ones over drawn ones
    int found = 0, rank = -1;
    for (const hudicon::HudPiece& piece : m_pieces)
    {
        if (piece.removed || !piece.rect.contains(at)) continue;
        const int r = piece.added >= 0 ? 2 : piece.entries.empty() ? 0 : 1;
        if (r >= rank)
        {
            rank = r;
            found = piece.id;
        }
    }
    return found;
}

hudicon::HudPiece* HudSheetBoard::byId(int id)
{
    for (hudicon::HudPiece& piece : m_pieces)
        if (piece.id == id && id != 0) return &piece;
    return nullptr;
}

bool HudSheetBoard::fits(int id, const QRect& rect, int besides) const
{
    if (!QRect(QPoint(0, 0), m_size).contains(rect)) return false;
    for (const hudicon::HudPiece& piece : m_pieces)
    {
        if (piece.removed || (besides != 0 && piece.id == besides)) continue;
        if (piece.id == id)
        {
            // where it already is is fine, even over an old neighbour
            if (piece.rect == rect) return true;
            continue;
        }
        if (piece.rect.intersects(rect)) return false;
    }
    return true;
}

int HudSheetBoard::swapWith(QPoint at) const
{
    if (!m_dragging) return 0;
    const int other = pieceAt(at);
    const auto* self = const_cast<HudSheetBoard*>(this)->byId(m_dragging);
    const auto* target = const_cast<HudSheetBoard*>(this)->byId(other);
    if (!self || !target || other == m_dragging || target->locked) return 0;
    // each in the other's place, clear of the rest
    const QRect selfThere(target->rect.topLeft(), self->rect.size()), targetHere(self->rect.topLeft(), target->rect.size());
    if (!fits(m_dragging, selfThere, other) || !fits(other, targetHere, m_dragging) || selfThere.intersects(targetHere)) return 0;
    return other;
}

void HudSheetBoard::showPointed(QPoint at)
{
    if (!QRect(QPoint(0, 0), m_size).contains(at))
    {
        emit pointed(QString());
        return;
    }
    QString text = tr("Mouse: %1, %2").arg(at.x()).arg(at.y());
    if (m_dragging)
    {
        text += tr("   Dragged to: %1, %2").arg(m_dragRect.x()).arg(m_dragRect.y());
        if (const auto* target = byId(m_swap)) text += tr("   Trades places with the part at %1, %2").arg(target->rect.x()).arg(target->rect.y());
    }
    else if (const auto* piece = byId(pieceAt(at)))
    {
        const QString name = !piece->label.isEmpty() ? piece->label : !piece->entries.empty() ? piece->entries.front().file + QStringLiteral(": ") + piece->entries.front().name
                                                                                              : tr("drawn, unnamed");
        text += tr("   %1 at %2, %3, %4 x %5").arg(name).arg(piece->rect.x()).arg(piece->rect.y()).arg(piece->rect.width()).arg(piece->rect.height());
    }
    emit pointed(text);
}

void HudSheetBoard::leaveEvent(QEvent* event)
{
    emit pointed(QString());
    QWidget::leaveEvent(event);
}

QPoint HudSheetBoard::snapped(int id, QRect rect) const
{
    std::vector<int> xs{ 0, m_size.width() }, ys{ 0, m_size.height() };
    for (const hudicon::HudPiece& piece : m_pieces)
    {
        if (piece.removed || piece.id == id) continue;
        xs.push_back(piece.rect.left());
        xs.push_back(piece.rect.left() + piece.rect.width());
        ys.push_back(piece.rect.top());
        ys.push_back(piece.rect.top() + piece.rect.height());
    }
    auto pull = [](int start, int length, const std::vector<int>& edges) {
        int best = start, distance = kSnap + 1;
        for (const int edge : edges)
        {
            if (std::abs(edge - start) < distance) distance = std::abs(edge - start), best = edge;
            if (std::abs(edge - (start + length)) < distance) distance = std::abs(edge - (start + length)), best = edge - length;
        }
        return best;
    };
    return QPoint(pull(rect.x(), rect.width(), xs), pull(rect.y(), rect.height(), ys));
}

QString HudSheetBoard::describe(const hudicon::HudPiece& piece) const
{
    QStringList lines;
    if (!piece.label.isEmpty()) lines << piece.label;
    for (const hudicon::HudEntry& entry : piece.entries) lines << QStringLiteral("%1.txt: %2").arg(entry.file, entry.name);
    if (piece.added < 0 && piece.entries.empty()) lines << tr("Drawn, but no .txt here names it: it stays where it is unless you unlock it");
    if (piece.locked && !piece.entries.empty()) lines << tr("Locked");
    lines << QStringLiteral("%1, %2  %3 x %4").arg(piece.rect.x()).arg(piece.rect.y()).arg(piece.rect.width()).arg(piece.rect.height());
    return lines.join(QLatin1Char('\n'));
}

void HudSheetBoard::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), QColor(32, 32, 32));
    if (m_size.isEmpty()) return;
    const double s = scale();
    const QPointF c = corner();
    const QRectF sheetArea(c, QSizeF(m_size) * s);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, s < 1.0);
    painter.drawImage(sheetArea, m_composed);
    auto shown = [&](const QRect& r) { return QRectF(c + QPointF(r.topLeft()) * s, QSizeF(r.size()) * s).adjusted(0.5, 0.5, -0.5, -0.5); };
    for (const hudicon::HudPiece& piece : m_pieces)
    {
        if (piece.removed || piece.id == m_dragging) continue;
        QPen pen;
        if (piece.added >= 0)
            pen = QPen(piece.added == m_live ? QColor(80, 230, 255) : QColor(60, 220, 60), piece.added == m_live ? 2 : 1);
        else if (piece.entries.empty())
            pen = QPen(QColor(170, 60, 60), 1, Qt::DotLine);
        else
            pen = QPen(piece.locked ? QColor(220, 120, 40) : QColor(150, 120, 30), 1);
        if (piece.id == m_selected) pen = QPen(Qt::white, 2);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(shown(piece.rect));
    }
    if (const auto* target = const_cast<HudSheetBoard*>(this)->byId(m_swap); target && m_dragging)
        if (const auto* piece = const_cast<HudSheetBoard*>(this)->byId(m_dragging))
        {
            // the trade: each drawn in the other's place
            painter.setOpacity(0.85);
            painter.drawImage(shown(QRect(target->rect.topLeft(), piece->rect.size())), piece->image);
            painter.drawImage(shown(QRect(piece->rect.topLeft(), target->rect.size())), target->image);
            painter.setOpacity(1.0);
            painter.setPen(QPen(QColor(255, 210, 40), 2));
            painter.drawRect(shown(QRect(target->rect.topLeft(), piece->rect.size())));
            painter.drawRect(shown(QRect(piece->rect.topLeft(), target->rect.size())));
        }
    if (m_dragging && !m_swap)
        if (const auto* piece = const_cast<HudSheetBoard*>(this)->byId(m_dragging))
        {
            painter.setOpacity(0.85);
            painter.drawImage(shown(m_dragRect), piece->image);
            painter.setOpacity(1.0);
            painter.setPen(QPen(m_dragFits ? QColor(60, 220, 60) : QColor(240, 50, 50), 2));
            painter.drawRect(shown(m_dragRect));
        }
    painter.setPen(QColor(90, 90, 90));
    painter.drawRect(sheetArea.adjusted(-0.5, -0.5, 0.5, 0.5));
}

void HudSheetBoard::mousePressEvent(QMouseEvent* event)
{
    setFocus();
    const QPoint at = toSheet(event->position());
    m_selected = pieceAt(at);
    update();
    if (event->button() != Qt::LeftButton) return;
    hudicon::HudPiece* piece = byId(m_selected);
    if (!piece) return;
    if (piece->locked)
    {
        emit message(tr("This part is locked; right-click it to unlock it."));
        return;
    }
    m_dragging = piece->id;
    m_grab = at - piece->rect.topLeft();
    m_dragRect = piece->rect;
    m_dragFits = true;
    m_dragFrom = at;
    m_swap = 0;
}

void HudSheetBoard::mouseMoveEvent(QMouseEvent* event)
{
    const QPoint at = toSheet(event->position());
    if (!m_dragging)
    {
        showPointed(at);
        return;
    }
    QRect rect = m_dragRect;
    rect.moveTopLeft(toSheet(event->position()) - m_grab);
    rect.moveTopLeft(QPoint(std::clamp(rect.x(), 0, std::max(0, m_size.width() - rect.width())),
                            std::clamp(rect.y(), 0, std::max(0, m_size.height() - rect.height()))));
    rect.moveTopLeft(snapped(m_dragging, rect));
    m_dragRect = rect;
    m_dragFits = fits(m_dragging, rect);
    // over another part: they trade places
    m_swap = m_dragFits ? 0 : swapWith(at);
    showPointed(at);
    update();
}

void HudSheetBoard::mouseReleaseEvent(QMouseEvent*)
{
    if (!m_dragging) return;
    const int id = m_dragging, other = m_swap;
    m_dragging = 0;
    m_swap = 0;
    hudicon::HudPiece* piece = byId(id);
    if (piece && byId(other))
    {
        emit changing();
        hudicon::HudPiece* self = byId(id);
        hudicon::HudPiece* target = byId(other);
        const QPoint here = self->rect.topLeft();
        self->rect.moveTopLeft(target->rect.topLeft());
        target->rect.moveTopLeft(here);
        compose();
        emit changed();
        emit message(tr("Traded places: %1, %2 and %3, %4.").arg(self->rect.x()).arg(self->rect.y()).arg(target->rect.x()).arg(target->rect.y()));
        return;
    }
    if (piece && m_dragRect != piece->rect)
    {
        if (m_dragFits)
        {
            emit changing();
            byId(id)->rect = m_dragRect;
            compose();
            emit changed();
            return;
        }
        emit message(tr("It would cover another part, so it went back. Drop it onto a part to trade places with it."));
    }
    update();
}

void HudSheetBoard::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (const hudicon::HudPiece* piece = byId(pieceAt(toSheet(event->position()))); piece && piece->added >= 0) emit editRequested(piece->added);
}

void HudSheetBoard::keyPressEvent(QKeyEvent* event)
{
    if (event->matches(QKeySequence::Undo))
    {
        emit undoRequested();
        return;
    }
    hudicon::HudPiece* piece = byId(m_selected);
    if (piece && (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace))
    {
        emit removeRequested(piece->id);
        return;
    }
    const int step = event->modifiers() & Qt::ShiftModifier ? 8 : 1;
    QPoint by;
    switch (event->key())
    {
    case Qt::Key_Left: by = QPoint(-step, 0); break;
    case Qt::Key_Right: by = QPoint(step, 0); break;
    case Qt::Key_Up: by = QPoint(0, -step); break;
    case Qt::Key_Down: by = QPoint(0, step); break;
    default: QWidget::keyPressEvent(event); return;
    }
    if (!piece || piece->locked) return;
    const QRect moved = piece->rect.translated(by);
    if (!fits(piece->id, moved))
    {
        emit message(tr("There is no room there."));
        return;
    }
    emit changing();
    byId(m_selected)->rect = moved;
    compose();
    emit changed();
}

void HudSheetBoard::contextMenuEvent(QContextMenuEvent* event)
{
    const int id = pieceAt(toSheet(event->pos()));
    hudicon::HudPiece* piece = byId(id);
    if (!piece) return;
    m_selected = id;
    update();
    QMenu menu(this);
    QAction* lock = menu.addAction(piece->locked ? tr("Unlock") : tr("Lock in place"));
    QAction* edit = nullptr;
    QAction* remove = nullptr;
    if (piece->added >= 0)
    {
        edit = menu.addAction(tr("Edit this weapon"));
        remove = menu.addAction(tr("Remove this weapon"));
    }
    else if (!piece->entries.empty())
        remove = menu.addAction(tr("Clear its place (its .txt lines then show nothing)"));
    const QAction* chosen = menu.exec(event->globalPos());
    if (!chosen) return;
    if (chosen == lock)
    {
        emit changing();
        byId(id)->locked = !byId(id)->locked;
        update();
        emit changed();
    }
    else if (chosen == edit)
        emit editRequested(byId(id)->added);
    else if (chosen == remove)
        emit removeRequested(id);
}

bool HudSheetBoard::event(QEvent* event)
{
    if (event->type() == QEvent::ToolTip)
    {
        auto* help = static_cast<QHelpEvent*>(event);
        const QPoint at = toSheet(help->pos());
        if (const hudicon::HudPiece* piece = byId(pieceAt(at)))
            QToolTip::showText(help->globalPos(), describe(*piece), this);
        else if (QRect(QPoint(0, 0), m_size).contains(at))
            QToolTip::showText(help->globalPos(), tr("Free (%1, %2)").arg(at.x()).arg(at.y()), this);
        else
            QToolTip::hideText();
        return true;
    }
    return QWidget::event(event);
}
