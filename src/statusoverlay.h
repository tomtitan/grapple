// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#pragma once

#include <QWidget>

class QAbstractScrollArea;
class QTimer;

// Hint text on top of an (empty) item view: "Loading…" with a spinning circle while the
// content is being read, or a message such as "This folder is empty." afterwards.
// The overlay never takes mouse or keyboard input.
class StatusOverlay : public QWidget
{
    Q_OBJECT
public:
    explicit StatusOverlay(QAbstractScrollArea *area);

    // Shows the spinner with 'text'. It appears after 'delayMs', so that content which
    // arrives quickly does not make it flash.
    void showLoading(const QString &text, int delayMs = 200);
    void showMessage(const QString &text);
    void clear();

    // Height needed for a single line of text (used by views that size to their content).
    int minimumHeightHint() const;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void fitToViewport();

    QAbstractScrollArea *m_area = nullptr;
    QTimer *m_spinTimer = nullptr;
    QTimer *m_delayTimer = nullptr;
    QString m_text;
    bool m_loading = false;
    int m_angle = 0;
};
