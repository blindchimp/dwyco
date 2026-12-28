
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
#include <QRegularExpression>
#include <QString>
#include <QStyleHints>
#include <algorithm>
#include <cmath>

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

inline double
ui_relative_luminance(const QColor& c)
{
    auto lin = [](double v) {
        return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
}

inline double
ui_contrast_ratio(const QColor& c1, const QColor& c2)
{
    const double l1 = ui_relative_luminance(c1);
    const double l2 = ui_relative_luminance(c2);
    return (std::max(l1, l2) + 0.05) / (std::min(l1, l2) + 0.05);
}

inline QColor
ui_parse_html_color(const QString& raw)
{
    const QString s = raw.trimmed();
    QColor c = QColor::fromString(s);
    if(c.isValid())
        return c;
    static const QRegularExpression rgb_re(
        QStringLiteral("^rgb\\(\\s*(\\d+)\\s*,\\s*(\\d+)\\s*,\\s*(\\d+)\\s*\\)$"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = rgb_re.match(s);
    if(m.hasMatch())
    {
        return QColor(std::clamp(m.captured(1).toInt(), 0, 255),
                      std::clamp(m.captured(2).toInt(), 0, 255),
                      std::clamp(m.captured(3).toInt(), 0, 255));
    }
    return QColor();
}

inline QColor
ui_ensure_contrast(const QColor& fg, const QColor& bg, double min_ratio = 5.5)
{
    if(!fg.isValid() || !bg.isValid())
        return fg;
    if(ui_contrast_ratio(fg, bg) >= min_ratio)
        return fg;

    float h = 0.0f, s = 0.0f, l = 0.0f, a = 1.0f;
    fg.getHslF(&h, &s, &l, &a);
    if(h < 0.0f)
        h = 0.0f;
    if(s < 0.0f)
        s = 0.0f;

    const bool dark_bg = ui_relative_luminance(bg) < 0.5;
    const float step = dark_bg ? 0.02f : -0.02f;
    for(int i = 0; i < 60; ++i)
    {
        l = std::clamp(l + step, 0.0f, 1.0f);
        const QColor cand = QColor::fromHslF(h, s, l, a);
        if(ui_contrast_ratio(cand, bg) >= min_ratio)
            return cand;
        if((dark_bg && l >= 1.0f) || (!dark_bg && l <= 0.0f))
            break;
    }
    return dark_bg ? QColor(Qt::white) : QColor(Qt::black);
}

inline QString
ui_fix_html_contrast(const QString& html, QPalette::ColorRole role = QPalette::Base)
{
    const bool dark = ui_is_dark_bg(role);
    QColor bg = qApp ? qApp->palette().color(role) : (dark ? QColor("#1e1e1e") : QColor(Qt::white));
    if(dark && ui_relative_luminance(bg) >= 0.5)
        bg = QColor("#1e1e1e");
    else if(!dark && ui_relative_luminance(bg) < 0.5)
        bg = QColor(Qt::white);

    // Fix <font ... color="..."> attributes
    static const QRegularExpression font_tag_re(
        QStringLiteral("<font\\b[^>]*>"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression font_color_re(
        QStringLiteral("(\\bcolor\\s*=\\s*)(?:\"([^\"]*)\"|'([^']*)'|([^\\s>]+))"),
        QRegularExpression::CaseInsensitiveOption);

    // Fix inline CSS style="...color: ...;" (avoiding background-color / border-color)
    static const QRegularExpression style_attr_re(
        QStringLiteral("(\\bstyle\\s*=\\s*)(\"([^\"]*)\"|'([^']*)')"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression css_color_re(
        QStringLiteral("(^|;|\\s)(color\\s*:\\s*)([^;]+)"),
        QRegularExpression::CaseInsensitiveOption);

    auto replace_all = [](const QString& src, const QRegularExpression& re, auto fn) {
        QString out;
        out.reserve(src.size());
        qsizetype last = 0;
        QRegularExpressionMatchIterator it = re.globalMatch(src);
        while(it.hasNext())
        {
            const QRegularExpressionMatch m = it.next();
            out.append(QStringView(src).mid(last, m.capturedStart() - last));
            out.append(fn(m));
            last = m.capturedEnd();
        }
        out.append(QStringView(src).mid(last));
        return out;
    };

    QString out = replace_all(html, font_tag_re, [&](const QRegularExpressionMatch& tm) {
        return replace_all(tm.captured(0), font_color_re, [&](const QRegularExpressionMatch& cm) {
            const QString raw = !cm.captured(2).isNull() ? cm.captured(2)
                              : !cm.captured(3).isNull() ? cm.captured(3)
                              : cm.captured(4);
            const QColor orig = ui_parse_html_color(raw);
            if(!orig.isValid())
                return cm.captured(0);
            const QColor fixed = ui_ensure_contrast(orig, bg);
            if(fixed == orig)
                return cm.captured(0);
            return cm.captured(1) + QStringLiteral("\"") + fixed.name() + QStringLiteral("\"");
        });
    });

    out = replace_all(out, style_attr_re, [&](const QRegularExpressionMatch& sm) {
        const bool dquote = !sm.captured(3).isNull();
        const QString quote = dquote ? QStringLiteral("\"") : QStringLiteral("'");
        const QString inner = dquote ? sm.captured(3) : sm.captured(4);
        const QString fixed_inner = replace_all(inner, css_color_re, [&](const QRegularExpressionMatch& cm) {
            const QColor orig = ui_parse_html_color(cm.captured(3));
            if(!orig.isValid())
                return cm.captured(0);
            const QColor fixed = ui_ensure_contrast(orig, bg);
            if(fixed == orig)
                return cm.captured(0);
            return cm.captured(1) + cm.captured(2) + fixed.name();
        });
        return sm.captured(1) + quote + fixed_inner + quote;
    });

    return out;
}

#endif
