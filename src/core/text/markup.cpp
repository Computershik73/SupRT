#include "pch_qt.h"
#include "text/markup.h"

#include <QtCore/QRegularExpression>

namespace wa { namespace text {
namespace {

// QRegularExpression потокобезопасен для чтения после построения; строятся
// при загрузке модуля (не статиками функций - MSVC 2013).
const QRegularExpression kMono(QStringLiteral("```([\\s\\S]+?)```"));
const QRegularExpression kMarks(QStringLiteral("(?<![\\w*_~`])([*_~`])(?=\\S)(.+?)(?<=\\S)\\1(?![\\w*_~`])"),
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
