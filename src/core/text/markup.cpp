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

} // namespace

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
