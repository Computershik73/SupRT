#include "pch_qt.h"
#include "text/markup.h"

#include <QtCore/QRegularExpression>

namespace wa { namespace text {
namespace {

// QRegularExpression потокобезопасен для чтения после построения; строятся
// при загрузке модуля (не статиками функций - MSVC 2013).
//
// \w выписан классом .NET - [\p{L}\p{Mn}\p{Nd}\p{Pc}]: у движка Qt (PCRE в
// 5.6, PCRE2 в 5.9) \w другой - без Mn (диакритика после знака: «_x_» +
// U+0301 у C# не разметка) и с No/Nl (надстрочные цифры, римские числа).
// Проверено tests/qt/tst_markup против C#.
// Литерал одним куском: склейку "a" "b" внутри QStringLiteral VS2013 не
// принимает (L"" "a" "b" - C2308).
const QRegularExpression kMono(QStringLiteral("```([\\s\\S]+?)```"));
const QRegularExpression kMarks(QStringLiteral("(?<![\\p{L}\\p{Mn}\\p{Nd}\\p{Pc}*_~`])([*_~`])(?=\\S)(.+?)(?<=\\S)\\1(?![\\p{L}\\p{Mn}\\p{Nd}\\p{Pc}*_~`])"),
                                QRegularExpression::UseUnicodePropertiesOption);
const QRegularExpression kLinks(QStringLiteral("(https?://[^\\s<>\"]+|www\\.[^\\s<>\"]+\\.[^\\s<>\"]+)"),
                                QRegularExpression::CaseInsensitiveOption
                                | QRegularExpression::UseUnicodePropertiesOption);

enum Style { None = 0, Bold = 1, Italic = 2, Strike = 4, Mono = 8 };

void add(QVector<Span> *out, const QString &text, int style, const QString &link = QString())
{
    if (text.isEmpty())
        return;
    Span s;
    s.text = text;
    s.link = link;
    s.bold = (style & Bold) != 0;
    s.italic = (style & Italic) != 0;
    s.strike = (style & Strike) != 0;
    s.mono = (style & Mono) != 0;
    out->append(s);
}

int styleFor(QChar mark)
{
    switch (mark.unicode()) {
    case '*': return Bold;
    case '_': return Italic;
    case '~': return Strike;
    default: return Mono;
    }
}

// Хвост, который в адрес не входит: «(см. https://ya.ru).»
QString trimUrl(const QString &url)
{
    int end = url.size();
    while (end > 0) {
        const ushort c = url.at(end - 1).unicode();
        if (c == '.' || c == ',' || c == ')' || c == '!' || c == '?' || c == ';' || c == ':')
            --end;
        else
            break;
    }
    return url.left(end);
}

void linked(QVector<Span> *out, const QString &text, int style)
{
    int at = 0;
    QRegularExpressionMatchIterator it = kLinks.globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        if (m.capturedStart() > at)
            add(out, text.mid(at, m.capturedStart() - at), style);
        const QString value = m.captured(0);
        const QString url = trimUrl(value);
        if (!url.isEmpty()) {
            const QString href = url.startsWith(QLatin1String("www."), Qt::CaseInsensitive)
                               ? QStringLiteral("http://") + url : url;
            add(out, url, style, href);
            if (url.size() < value.size())
                add(out, value.mid(url.size()), style);
        } else {
            add(out, value, style);
        }
        at = m.capturedEnd();
    }
    if (at < text.size())
        add(out, text.mid(at), style);
}

void styled(QVector<Span> *out, const QString &text, int style)
{
    int at = 0;
    QRegularExpressionMatchIterator it = kMarks.globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        if (m.capturedStart() > at)
            linked(out, text.mid(at, m.capturedStart() - at), style);
        const int inner = style | styleFor(m.captured(1).at(0));
        if (inner & Mono)
            add(out, m.captured(2), inner);
        else
            styled(out, m.captured(2), inner);
        at = m.capturedEnd();
    }
    if (at < text.size())
        linked(out, text.mid(at), style);
}

} // namespace

QVector<Span> spans(const QString &text)
{
    QVector<Span> out;
    if (text.isEmpty())
        return out;
    int at = 0;
    QRegularExpressionMatchIterator it = kMono.globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        if (m.capturedStart() > at)
            styled(&out, text.mid(at, m.capturedStart() - at), None);
        add(&out, m.captured(1), Mono);
        at = m.capturedEnd();
    }
    if (at < text.size())
        styled(&out, text.mid(at), None);
    return out;
}

QString plain(const QString &text)
{
    if (text.isEmpty())
        return QString();
    QString s = text;
    s.replace(kMono, QStringLiteral("\\1"));
    s.replace(kMarks, QStringLiteral("\\2"));
    return s;
}

}} // namespace wa::text
