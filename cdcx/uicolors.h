
/* ===
; Copyright (c) 1995-present, Dwyco, Inc.
;
; This Source Code Form is subject to the terms of the Mozilla Public
; License, v. 2.0. If a copy of the MPL was not distributed with this file,
; You can obtain one at https://mozilla.org/MPL/2.0/.
*/
#ifndef UICOLORS_H
#define UICOLORS_H

#include <QApplication>
#include <QColor>
#include <QGuiApplication>
#include <QPalette>
#include <QString>
#include <QStyleHints>

inline bool
ui_is_dark_bg(QPalette::ColorRole role = QPalette::Base)
{
    if(!qApp)
        return false;
    const Qt::ColorScheme scheme = QGuiApplication::styleHints()->colorScheme();
    if(scheme == Qt::ColorScheme::Dark)
        return true;
    if(scheme == Qt::ColorScheme::Light)
        return false;
    return qApp->palette().color(role).lightnessF() < 0.5;
}

inline QColor
ui_orange(QPalette::ColorRole role = QPalette::Base)
{
    return ui_is_dark_bg(role) ? QColor("#ffb347") : QColor("#b34700");
}

inline QColor
ui_red(QPalette::ColorRole role = QPalette::Base)
{
    return ui_is_dark_bg(role) ? QColor("#ff6b6b") : QColor("#c62828");
}

inline QColor
ui_green(QPalette::ColorRole role = QPalette::Base)
{
    return ui_is_dark_bg(role) ? QColor("#66bb6a") : QColor("#1b7a1b");
}

inline QColor
ui_blue(QPalette::ColorRole role = QPalette::Base)
{
    return ui_is_dark_bg(role) ? QColor("#64b5f6") : QColor("#1565c0");
}

inline QColor
ui_magenta(QPalette::ColorRole role = QPalette::Base)
{
    return ui_is_dark_bg(role) ? QColor("#ff80f2") : QColor("#9c1999");
}

inline QString
ui_colored_html(const QString& text, const QColor& color)
{
    return QString("<font color=\"%1\">%2</font>").arg(color.name(), text);
}

inline QString
ui_recolor_html(const QString& html, QPalette::ColorRole role = QPalette::Base)
{
    QString out = html;
    out.replace("#ffb347", ui_orange(role).name(), Qt::CaseInsensitive);
    out.replace("#b34700", ui_orange(role).name(), Qt::CaseInsensitive);
    out.replace("#ff6b6b", ui_red(role).name(), Qt::CaseInsensitive);
    out.replace("#c62828", ui_red(role).name(), Qt::CaseInsensitive);
    out.replace("#66bb6a", ui_green(role).name(), Qt::CaseInsensitive);
    out.replace("#1b7a1b", ui_green(role).name(), Qt::CaseInsensitive);
    out.replace("#64b5f6", ui_blue(role).name(), Qt::CaseInsensitive);
    out.replace("#1565c0", ui_blue(role).name(), Qt::CaseInsensitive);
    out.replace("#ff80f2", ui_magenta(role).name(), Qt::CaseInsensitive);
    out.replace("#9c1999", ui_magenta(role).name(), Qt::CaseInsensitive);
    return out;
}

#endif
