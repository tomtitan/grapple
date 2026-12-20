// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT
#include "icons.h"

#include <QApplication>
#include <QFile>
#include <QHash>
#include <QIconEngine>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QStyle>
#include <QStyleOption>
#include <QSvgRenderer>

namespace {

// Fill color of the monochrome ("regular" and "filled") Fluent icons; replaced by the palette's text color.
constexpr char kMonoFill[] = "#212121";

// Fluent icon styles, as in the file names "ic_fluent_<name>_<size>_<style>.svg".
enum class Style { Regular, Filled, Color };

// Renders one Fluent icon on demand. For each requested size it uses the SVG with the
// nearest design size (Fluent icons are drawn separately for 16, 20, 24 px, ...), so small
// icons stay crisp. Monochrome icons ("regular", "filled") are tinted with the current palette's text color;
// as the color is part of the cache key, a theme change takes effect on the next repaint.
class FluentIconEngine : public QIconEngine
{
public:
    FluentIconEngine(const QString &name, Style style, const QList<int> &designSizes)
        : m_name(name), m_style(style), m_monochrome(style != Style::Color), m_designSizes(designSizes)
    {
    }

    QIconEngine *clone() const override { return new FluentIconEngine(*this); }
    QString key() const override { return QStringLiteral("FluentIconEngine"); }
    bool isNull() override { return m_designSizes.isEmpty(); }

    QSize actualSize(const QSize &size, QIcon::Mode, QIcon::State) override
    {
        const int edge = qMin(size.width(), size.height());
        return QSize(edge, edge);
    }

    QList<QSize> availableSizes(QIcon::Mode, QIcon::State) override
    {
        QList<QSize> sizes;
        for (int s : m_designSizes)
            sizes.append(QSize(s, s));
        return sizes;
    }

    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State state) override
    {
        const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : qApp->devicePixelRatio();
        const QSize size = actualSize(rect.size(), mode, state);
        const QPixmap pm = scaledPixmap(size, mode, state, dpr);
        const QRect target(rect.x() + (rect.width() - size.width()) / 2,
                           rect.y() + (rect.height() - size.height()) / 2, size.width(), size.height());
        painter->drawPixmap(target, pm);
    }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        return scaledPixmap(size, mode, state, 1.0);
    }

    QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State state, qreal scale) override
    {
        const int edge = actualSize(size, mode, state).width();
        const int pixels = qRound(edge * scale);
        if (edge <= 0 || pixels <= 0)
            return QPixmap();

        QColor color;
        if (m_monochrome) {
            const QPalette pal = QGuiApplication::palette();
            color = pal.color(mode == QIcon::Disabled ? QPalette::Disabled : QPalette::Active, QPalette::ButtonText);
        }

        const QString cacheKey = QStringLiteral("%1|%2|%3|%4").arg(pixels).arg(int(mode)).arg(edge).arg(color.rgba());
        auto it = m_cache.constFind(cacheKey);
        if (it != m_cache.cend())
            return *it;

        QPixmap pm(pixels, pixels);
        pm.fill(Qt::transparent);
        {
            QSvgRenderer renderer(svgData(designSizeFor(edge), color));
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing);
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            if (m_monochrome)
                p.setOpacity(color.alphaF());
            renderer.render(&p, QRectF(0, 0, pixels, pixels));
        }

        // Color icons: let the style derive the disabled look (grayed out), as for any other icon.
        if (!m_monochrome && mode != QIcon::Normal) {
            QStyleOption opt;
            opt.palette = QGuiApplication::palette();
            pm = qApp->style()->generatedIconPixmap(mode, pm, &opt);
        }
        pm.setDevicePixelRatio(scale);

        if (m_cache.size() > 64)
            m_cache.clear();
        m_cache.insert(cacheKey, pm);
        return pm;
    }

private:
    // Smallest design size that is at least as large as the requested size, else the largest.
    int designSizeFor(int edge) const
    {
        for (int s : m_designSizes) {
            if (s >= edge)
                return s;
        }
        return m_designSizes.last();
    }

    QLatin1String styleName() const
    {
        switch (m_style) {
        case Style::Regular: return QLatin1String("regular");
        case Style::Filled:  return QLatin1String("filled");
        case Style::Color:   return QLatin1String("color");
        }
        return QLatin1String("regular");
    }

    QByteArray svgData(int designSize, const QColor &color) const
    {
        const QString file = QStringLiteral(":/icons/fluent/ic_fluent_%1_%2_%3.svg")
                                 .arg(m_name)
                                 .arg(designSize)
                                 .arg(styleName());
        QFile f(file);
        if (!f.open(QIODevice::ReadOnly))
            return QByteArray();
        QByteArray data = f.readAll();
        if (m_monochrome)
            data.replace(kMonoFill, color.name(QColor::HexRgb).toLatin1());
        return data;
    }

    QString m_name;
    Style m_style;
    bool m_monochrome;
    QList<int> m_designSizes; // ascending
    QHash<QString, QPixmap> m_cache;
};

QIcon createIcon(Icons::Id id)
{
    const QList<int> s16to24 = {16, 20, 24};
    const QList<int> s20to24 = {20, 24};
    auto make = [](const char *name, Style style, const QList<int> &sizes) {
        return QIcon(new FluentIconEngine(QLatin1String(name), style, sizes));
    };

    switch (id) {
    case Icons::Id::Back:        return make("arrow_left", Style::Regular, s16to24);
    case Icons::Id::Forward:     return make("arrow_right", Style::Regular, s16to24);
    case Icons::Id::Up:          return make("arrow_up", Style::Regular, s16to24);
    case Icons::Id::Refresh:     return make("arrow_clockwise", Style::Regular, s16to24);
    case Icons::Id::NewFolder:   return make("folder_add", Style::Regular, s16to24);
    case Icons::Id::Delete:      return make("delete", Style::Regular, s16to24);
    case Icons::Id::ThisPC:      return make("laptop", Style::Color, s16to24);
    case Icons::Id::QuickAccess: return make("star", Style::Color, s16to24);
    // View switches: monochrome and filled, so they read as compact symbols next to each other
    case Icons::Id::ViewList:    return make("apps_list", Style::Filled, s20to24);
    case Icons::Id::ViewDetails: return make("apps_list_detail", Style::Filled, s20to24);
    case Icons::Id::ViewIcons:   return make("grid", Style::Filled, s16to24);
    // Menu entries: monochrome like the Windows 11 context menus
    case Icons::Id::NewWindow:         return make("window_new", Style::Regular, s16to24);
    case Icons::Id::Open:              return make("open", Style::Regular, s16to24);
    case Icons::Id::Properties:        return make("wrench", Style::Regular, s16to24);
    case Icons::Id::DeletePermanently: return make("delete_dismiss", Style::Regular, s20to24);
    case Icons::Id::Rename:            return make("rename", Style::Regular, s16to24);
    case Icons::Id::Close:             return make("dismiss", Style::Regular, s16to24);
    case Icons::Id::Cut:               return make("cut", Style::Regular, s16to24);
    case Icons::Id::Copy:              return make("copy", Style::Regular, s16to24);
    case Icons::Id::Paste:             return make("clipboard_paste", Style::Regular, s16to24);
    case Icons::Id::SelectAll:         return make("select_all_on", Style::Regular, s16to24);
    case Icons::Id::SortBy:            return make("arrow_sort", Style::Regular, s16to24);
    case Icons::Id::SortAscending:     return make("text_sort_ascending", Style::Regular, s16to24);
    case Icons::Id::SortDescending:    return make("text_sort_descending", Style::Regular, s16to24);
    case Icons::Id::FoldersFirst:      return make("folder_arrow_up", Style::Regular, s16to24);
    case Icons::Id::GroupBy:           return make("group_list", Style::Regular, s20to24);
    case Icons::Id::HiddenItems:       return make("eye", Style::Regular, s16to24);
    case Icons::Id::SystemFiles:       return make("shield_lock", Style::Regular, s16to24);
    case Icons::Id::NavigationPane:    return make("panel_left", Style::Regular, s16to24);
    case Icons::Id::Language:          return make("local_language", Style::Regular, s16to24);
    case Icons::Id::PinToTaskbar:      return make("pin", Style::Regular, s16to24);
    case Icons::Id::UnpinFromTaskbar:  return make("pin_off", Style::Regular, s16to24);
    case Icons::Id::AddToStartMenu:    return make("apps_add_in", Style::Regular, s16to24);
    case Icons::Id::RemoveFromStartMenu: return make("apps_add_in_off", Style::Regular, s16to24);
    case Icons::Id::KeyboardShortcuts: return make("keyboard", Style::Regular, s16to24);
    case Icons::Id::About:             return make("info", Style::Regular, s16to24);
    // The Qt logo (trademark of The Qt Company) as shown by QMessageBox::aboutQt(). It is a
    // resource inside Qt6Widgets.dll, not part of Grapple; the path is internal to Qt, so the
    // icon is simply empty if a future Qt version moves it.
    case Icons::Id::AboutQt:           return QIcon(QStringLiteral(":/qt-project.org/qmessagebox/images/qtlogo-64.png"));
    case Icons::Id::Licenses:          return make("certificate", Style::Regular, s16to24);
    }
    return QIcon();
}

} // namespace

QIcon Icons::icon(Id id)
{
    // Shared per id, so all users of an icon share the engine's pixmap cache (GUI thread only).
    static QHash<int, QIcon> icons;
    auto it = icons.find(int(id));
    if (it == icons.end())
        it = icons.insert(int(id), createIcon(id));
    return *it;
}
