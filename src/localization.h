// SPDX-FileCopyrightText: 2026 Thomas Pinske
// SPDX-License-Identifier: MIT

#pragma once

#include <QList>
#include <QString>

// User interface language. English is the source language; every other language is an
// embedded catalog ":/i18n/grapple_<code>.qm" that also contains the translations of Qt
// (merged at build time). Adding a .ts file in CMakeLists.txt adds the language here.
// Optionally "<exe dir>/translations/grapple_<code>.qm" adds a language without rebuilding
// or overrides texts of an embedded one.
namespace Localization {

struct Language
{
    QString code; // e.g. "de" or "pt_BR"
    QString name; // native name, e.g. "Deutsch"
};

// All available languages, sorted by native name.
QList<Language> availableLanguages();

// Native name of a language code, e.g. "Français" for "fr".
QString nativeName(const QString &code);

// Language chosen by the user; empty = automatic (system language).
QString configuredLanguage();
void setConfiguredLanguage(const QString &code);

// Best available language for the system's UI languages, English if none matches.
QString systemLanguage();

// Language in use since the last apply().
QString currentLanguage();

// Installs the translators for the configured language (automatic: system language).
// May be called again after setConfiguredLanguage(); windows created afterwards use
// the new language.
void apply();

} // namespace Localization
