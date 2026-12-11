// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#pragma once

#include <QDir>
#include <QString>

// Path conventions inside Grapple:
//  * Internal paths use '/' separators and QDir::cleanPath() form ("C:/Users/x", root "C:/").
//  * The empty string denotes the virtual location "Dieser PC".
//  * Paths shown to the user or passed to the Win32 API use native separators.
namespace PathUtil {

inline Qt::CaseSensitivity caseSensitivity()
{
#ifdef Q_OS_WIN
    return Qt::CaseInsensitive;
#else
    return Qt::CaseSensitive;
#endif
}

inline QString normalize(const QString &path)
{
    if (path.trimmed().isEmpty())
        return QString();
    QString p = QDir::fromNativeSeparators(path.trimmed());
    // "C:" means the drive root for our purposes.
    if (p.size() == 2 && p.at(1) == QLatin1Char(':'))
        p += QLatin1Char('/');
    p = QDir::cleanPath(p);
    if (p.size() == 2 && p.at(1) == QLatin1Char(':'))
        p += QLatin1Char('/');
    if (p.size() >= 1 && p.at(0).isLetter() && p.size() >= 2 && p.at(1) == QLatin1Char(':'))
        p[0] = p.at(0).toUpper();
    return p;
}

inline bool equals(const QString &a, const QString &b)
{
    return QString::compare(a, b, caseSensitivity()) == 0;
}

inline bool isRoot(const QString &path)
{
    if (path.isEmpty())
        return false;
    return QDir(path).isRoot();
}

inline QString join(const QString &dir, const QString &name)
{
    if (dir.endsWith(QLatin1Char('/')))
        return dir + name;
    return dir + QLatin1Char('/') + name;
}

// Parent folder; for a drive root the parent is "Dieser PC" (empty string).
inline QString parentOf(const QString &path)
{
    if (path.isEmpty() || isRoot(path))
        return QString();
    const int idx = path.lastIndexOf(QLatin1Char('/'));
    if (idx < 0)
        return QString();
    QString parent = path.left(idx);
    if (parent.isEmpty())
        return QStringLiteral("/");
    if (parent.size() == 2 && parent.at(1) == QLatin1Char(':'))
        parent += QLatin1Char('/');
    if (parent == QLatin1String("/") && path.startsWith(QLatin1String("//")))
        return QString();
    return parent;
}

inline QString fileName(const QString &path)
{
    if (isRoot(path))
        return path;
    const int idx = path.lastIndexOf(QLatin1Char('/'));
    return idx < 0 ? path : path.mid(idx + 1);
}

inline QString toNative(const QString &path)
{
    return QDir::toNativeSeparators(path);
}

// True if 'path' lies inside (or equals) 'ancestor'.
inline bool isInside(const QString &path, const QString &ancestor)
{
    if (equals(path, ancestor))
        return true;
    QString a = ancestor;
    if (!a.endsWith(QLatin1Char('/')))
        a += QLatin1Char('/');
    return path.startsWith(a, caseSensitivity());
}

} // namespace PathUtil
