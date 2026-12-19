// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#include "localization.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QSettings>
#include <QTranslator>

#include <algorithm>

namespace Localization {

namespace {

const char *const kSettingsKey = "ui/language";
const char *const kSourceLanguage = "en";

QList<QTranslator *> g_translators;
QString g_current;

// Catalogs compiled into the executable.
QString embeddedDir()
{
    return QStringLiteral(":/i18n");
}

// Optional catalogs next to the executable: add a language or override an embedded one
// without rebuilding.
QString externalDir()
{
    return QCoreApplication::applicationDirPath() + QStringLiteral("/translations");
}

QString catalogName(const QString &code)
{
    return QStringLiteral("grapple_%1.qm").arg(code);
}

QStringList availableCodes()
{
    QStringList codes{QLatin1String(kSourceLanguage)};
    for (const QString &dir : {embeddedDir(), externalDir()}) {
        const QStringList files = QDir(dir).entryList({QStringLiteral("grapple_*.qm")}, QDir::Files);
        for (const QString &file : files) {
            const QString code = file.mid(8, file.size() - 8 - 3); // "grapple_" ... ".qm"
            if (!code.isEmpty() && !codes.contains(code, Qt::CaseInsensitive))
                codes << code;
        }
    }
    return codes;
}

// Installs the catalog 'dir/grapple_<code>.qm' if it exists. Translators installed later
// take precedence.
void installCatalog(const QString &dir, const QString &code)
{
    if (!QFileInfo::exists(dir + QLatin1Char('/') + catalogName(code)))
        return;
    auto *translator = new QTranslator(QCoreApplication::instance());
    if (translator->load(catalogName(code), dir)) {
        QCoreApplication::installTranslator(translator);
        g_translators << translator;
    } else {
        delete translator;
    }
}

// Maps a locale name ("de-AT", "pt_BR", "fr") to an available code: exact match first,
// then the language alone. Returns an empty string if nothing matches.
QString matchCode(const QString &localeName, const QStringList &codes)
{
    const QString name = QString(localeName).replace(QLatin1Char('-'), QLatin1Char('_'));
    for (const QString &candidate : {name, name.section(QLatin1Char('_'), 0, 0)}) {
        for (const QString &code : codes) {
            if (code.compare(candidate, Qt::CaseInsensitive) == 0)
                return code;
        }
    }
    return QString();
}

} // namespace

QList<Language> availableLanguages()
{
    QList<Language> list;
    for (const QString &code : availableCodes())
        list.append({code, nativeName(code)});
    std::sort(list.begin(), list.end(), [](const Language &a, const Language &b) {
        return QString::localeAwareCompare(a.name, b.name) < 0;
    });
    return list;
}

QString nativeName(const QString &code)
{
    // QLocale("en") is American English; the plain language name fits a menu better.
    if (code == QLatin1String(kSourceLanguage))
        return QStringLiteral("English");
    QString name = QLocale(code).nativeLanguageName();
    if (name.isEmpty())
        return code;
    name[0] = name.at(0).toUpper(); // "français" -> "Français"
    return name;
}

QString configuredLanguage()
{
    return QSettings().value(QLatin1String(kSettingsKey)).toString();
}

void setConfiguredLanguage(const QString &code)
{
    QSettings s;
    if (code.isEmpty())
        s.remove(QLatin1String(kSettingsKey));
    else
        s.setValue(QLatin1String(kSettingsKey), code);
}

QString systemLanguage()
{
    const QStringList codes = availableCodes();
    for (const QString &ui : QLocale::system().uiLanguages()) {
        const QString code = matchCode(ui, codes);
        if (!code.isEmpty())
            return code;
    }
    return QLatin1String(kSourceLanguage);
}

QString currentLanguage()
{
    return g_current.isEmpty() ? QLatin1String(kSourceLanguage) : g_current;
}

void apply()
{
    // A configured language that is no longer shipped falls back to automatic mode.
    QString code = matchCode(configuredLanguage(), availableCodes());
    if (code.isEmpty())
        code = systemLanguage();

    for (QTranslator *t : std::as_const(g_translators)) {
        QCoreApplication::removeTranslator(t);
        delete t;
    }
    g_translators.clear();

    // Embedded catalog first, an external one on top: the external catalog wins for every text
    // it contains, texts missing there (e.g. those of Qt) still come from the embedded catalog.
    // The English catalog only holds plural forms ("1 item" / "2 items"), so it is loaded too.
    installCatalog(embeddedDir(), code);
    installCatalog(externalDir(), code);
    g_current = code;
}

} // namespace Localization
