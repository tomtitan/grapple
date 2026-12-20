// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "statusoverlay.h"

#include <QAbstractScrollArea>
#include <QEvent>
#include <QPainter>
#include <QTimer>

namespace {

constexpr int kSpinnerSize = 16;
constexpr int kSpinnerGap = 8;
constexpr int kMargin = 12;
constexpr int kTopOffset = 24;

} // namespace

StatusOverlay::StatusOverlay(QAbstractScrollArea *area)
    : QWidget(area)
    , m_area(area)
{
    // Child of the scroll area, not of its viewport: scrolling the viewport would move it.
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::NoFocus);
    hide();

    m_spinTimer = new QTimer(this);
    m_spinTimer->setInterval(40);
    connect(m_spinTimer, &QTimer::timeout, this, [this]() {
        m_angle = (m_angle + 24) % 360;
        update();
    });

    m_delayTimer = new QTimer(this);
    m_delayTimer->setSingleShot(true);
    connect(m_delayTimer, &QTimer::timeout, this, [this]() {
        fitToViewport();
        show();
        raise();
        m_spinTimer->start();
    });

    m_area->viewport()->installEventFilter(this);
}

void StatusOverlay::showLoading(const QString &text, int delayMs)
{
    m_text = text;
    if (m_loading && (isVisible() || m_delayTimer->isActive())) {
        update();
        return;
    }
    m_loading = true;
    hide();
    m_delayTimer->start(qMax(0, delayMs));
}

void StatusOverlay::showMessage(const QString &text)
{
    m_delayTimer->stop();
    m_spinTimer->stop();
    m_loading = false;
    m_text = text;
    fitToViewport();
    show();
    raise();
    update();
}

void StatusOverlay::clear()
{
    m_delayTimer->stop();
    m_spinTimer->stop();
    m_loading = false;
    m_text.clear();
    hide();
}

int StatusOverlay::minimumHeightHint() const
{
    return qMax(fontMetrics().height(), kSpinnerSize) + 2 * 6;
}

void StatusOverlay::fitToViewport()
{
    setGeometry(m_area->viewport()->geometry());
}

bool StatusOverlay::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_area->viewport() && (event->type() == QEvent::Resize || event->type() == QEvent::Move))
        fitToViewport();
    return QWidget::eventFilter(watched, event);
}

void StatusOverlay::paintEvent(QPaintEvent *)
{
    if (m_text.isEmpty())
        return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor color = palette().color(QPalette::PlaceholderText);

    const int spinner = m_loading ? kSpinnerSize + kSpinnerGap : 0;
    const int available = qMax(40, width() - 2 * kMargin - spinner);
    const int flags = Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap;
    QRect text = fontMetrics().boundingRect(QRect(0, 0, available, 10000), flags, m_text);
    const int contentHeight = qMax(text.height(), m_loading ? kSpinnerSize : 0);
    const int contentWidth = text.width() + spinner;

    // Near the top like in Explorer; centered if the view is not high enough for that.
    const int top = qMax(2, qMin(kTopOffset, (height() - contentHeight) / 2));
    int left = qMax(kMargin, (width() - contentWidth) / 2);

    if (m_loading) {
        const QRectF circle(left + 1.5, top + (contentHeight - kSpinnerSize) / 2.0 + 1.5,
                            kSpinnerSize - 3.0, kSpinnerSize - 3.0);
        QColor track = color;
        track.setAlphaF(color.alphaF() * 0.25);
        p.setPen(QPen(track, 2.0));
        p.drawEllipse(circle);
        p.setPen(QPen(color, 2.0, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(circle, -m_angle * 16, 100 * 16);
        left += spinner;
    }

    p.setPen(color);
    text = QRect(left, top + (contentHeight - text.height()) / 2, text.width(), text.height());
    p.drawText(text, flags, m_text);
}
