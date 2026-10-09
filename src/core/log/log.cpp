#include "pch_qt.h"
#include "log/log.h"

#include <QtCore/QDateTime>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QMutex>
#include <QtCore/QStringList>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace wa {
namespace {

const qint64 kMaxFileBytes = 512 * 1024;
const int kRecentLimit = 400;

// Состояние журнала - на уровне пространства имён, не в функции: такие
// объекты строятся при загрузке модуля, до первого потока (статические
// переменные функций в MSVC 2013 не потокобезопасны).
//
// Блокировка рекурсивная: предупреждение Qt изнутри записи (QFile) вернулось
// бы сюда же через captureQtMessages() на том же потоке. Такая строка
// отбрасывается (inWrite).
QMutex g_mutex(QMutex::Recursive);
QString g_path;
QString g_oldPath;
QString g_version;
QFile *g_file = nullptr;
QStringList g_waiting;      // до open()
std::deque<QString> g_recent;
QElapsedTimer g_clock;
QDateTime g_started;
bool g_begun = false;
bool g_detailed = false;
bool g_inWrite = false;
bool g_capturing = false;
QtMessageHandler g_previousHandler = nullptr;

bool everything()
{
#if defined(_DEBUG)
    return true;            // отладочная сборка: пишется всё
#else
    return g_detailed;
#endif
}

void ensureClock()
{
    if (!g_clock.isValid()) {
        g_clock.start();
        g_started = QDateTime::currentDateTime();
    }
}

QString two(qint64 v) { return QString::number(v).rightJustified(2, QLatin1Char('0')); }

// «чч:мм:сс.ммм» от начала работы - как TimeSpan "hh\:mm\:ss\.fff" в C#
// (часы - без суток).
QString since()
{
    const qint64 ms = g_clock.elapsed();
    return two((ms / 3600000) % 24) + QLatin1Char(':') + two((ms / 60000) % 60) + QLatin1Char(':')
         + two((ms / 1000) % 60) + QLatin1Char('.')
         + QString::number(ms % 1000).rightJustified(3, QLatin1Char('0'));
}

bool openFile()
{
    if (g_file)
        return true;
    if (g_path.isEmpty())
        return false;
    QFile *file = new QFile(g_path);
    if (!file->open(QIODevice::WriteOnly | QIODevice::Append)) {
        delete file;
        return false;
    }
    g_file = file;
    return true;
}

void closeFile()
{
    if (!g_file)
        return;
    g_file->close();
    delete g_file;
    g_file = nullptr;
}

// Разросшийся файл уезжает в .old, на его место встаёт пустой. Двух
// поколений хватает: беда обычно видна в последних минутах.
void rotateIfNeeded()
{
    if (!g_file || g_file->size() < kMaxFileBytes)
        return;
    closeFile();
    QFile::remove(g_oldPath);
    QFile::rename(g_path, g_oldPath);
    openFile();
}

void append(const QStringList &lines)
{
    if (lines.isEmpty() || !openFile())
        return;
    rotateIfNeeded();
    if (!g_file)
        return;
    QByteArray bytes;
    for (int i = 0; i < lines.size(); ++i) {
        bytes += lines[i].toUtf8();
        bytes += "\r\n";        // FileIO.AppendLinesAsync в C#
    }
    // Диск занят или кончился - записанное в памяти всё равно видно.
    if (g_file->write(bytes) < 0)
        closeFile();
    else
        g_file->flush();
}

void put(const QString &area, const QString &message)
{
    ensureClock();
    const QString line = since() + QStringLiteral(" [") + (area.isEmpty() ? QStringLiteral("?") : area)
                       + QStringLiteral("] ") + message;
    g_recent.push_back(line);
    while (int(g_recent.size()) > kRecentLimit)
        g_recent.pop_front();
    if (g_path.isEmpty())
        g_waiting.append(line);
    else
        append(QStringList(line));
}

// Заголовок запуска - первым делом, один раз.
void begin()
{
    if (g_begun)
        return;
    g_begun = true;
    ensureClock();
    put(QStringLiteral("app"), QStringLiteral("──── запуск ")
        + g_started.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
        + QStringLiteral(", сборка ") + g_version + QStringLiteral(" ────"));
}

void qtMessage(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    const char *kind = "debug";
    switch (type) {
    case QtWarningMsg: kind = "warning"; break;
    case QtCriticalMsg: kind = "critical"; break;
    case QtFatalMsg: kind = "fatal"; break;
    default: break;
    }
    Log::write(QStringLiteral("qt"), QLatin1String(kind) + QLatin1Char(' ') + message);
    // Обработчик по умолчанию у Qt не вызвать по имени (qInstallMessageHandler
    // вернул 0) - в отладчик пишем сами, как он.
    if (g_previousHandler) {
        g_previousHandler(type, context, message);
    } else {
        const QString line = message + QLatin1Char('\n');
        OutputDebugStringW(reinterpret_cast<const wchar_t *>(line.utf16()));
    }
}

} // namespace

void Log::open(const QString &folder, const QString &version)
{
    QMutexLocker lock(&g_mutex);
    ensureClock();
    QString base = folder;
    if (!base.isEmpty() && !base.endsWith(QLatin1Char('\\')) && !base.endsWith(QLatin1Char('/')))
        base += QLatin1Char('\\');
    g_path = base + QStringLiteral("whatsapp.log");
    g_oldPath = base + QStringLiteral("whatsapp.old.log");
    g_version = version;
    const QStringList waiting = g_waiting;
    g_waiting.clear();
    append(waiting);
}

void Log::setDetailed(bool on)
{
    QMutexLocker lock(&g_mutex);
    g_detailed = on;
}

bool Log::writesEverything()
{
    QMutexLocker lock(&g_mutex);
    return everything();
}

void Log::write(const QString &area, const QString &message)
{
    QMutexLocker lock(&g_mutex);
    if (g_inWrite)
        return;
    // В выпускной сборке - только падения; отбор здесь, на входе.
    if (!everything() && area != QLatin1String("crash"))
        return;
    g_inWrite = true;
    begin();
    put(area, message);
    g_inWrite = false;
}

void Log::fail(const QString &area, const QString &message, const QString &error)
{
    write(area, QStringLiteral("ОШИБКА ") + message
                + (error.isEmpty() ? QString() : QStringLiteral(" — ") + error));
}

void Log::flush()
{
    QMutexLocker lock(&g_mutex);
    if (g_file)
        g_file->flush();
    // Закрыть: приостановленное приложение система может завершить, не
    // спросив, а открытый на запись файл - лишний риск.
    closeFile();
}

QString Log::recent()
{
    QMutexLocker lock(&g_mutex);
    if (g_recent.empty())
        return QStringLiteral("Пока пусто.");
    QStringList lines;
    for (size_t i = 0; i < g_recent.size(); ++i)
        lines.append(g_recent[i]);
    return lines.join(QStringLiteral("\r\n"));
}

QString Log::read()
{
    QMutexLocker lock(&g_mutex);
    if (g_file)
        g_file->flush();
    const QString paths[2] = { g_path, g_oldPath };
    for (int i = 0; i < 2; ++i) {
        QFile file(paths[i]);
        if (!paths[i].isEmpty() && file.open(QIODevice::ReadOnly)) {
            const QString text = QString::fromUtf8(file.readAll());
            if (!text.isEmpty())
                return text;
        }
    }
    lock.unlock();
    return recent();
}

void Log::clear()
{
    QMutexLocker lock(&g_mutex);
    g_waiting.clear();
    g_recent.clear();
    g_clock.start();
    g_started = QDateTime::currentDateTime();
    closeFile();
    if (!g_path.isEmpty()) {
        QFile file(g_path);
        file.open(QIODevice::WriteOnly | QIODevice::Truncate);
    }
}

void Log::captureQtMessages()
{
    QMutexLocker lock(&g_mutex);
    if (g_capturing)
        return;
    g_capturing = true;
    g_previousHandler = qInstallMessageHandler(qtMessage);
}

} // namespace wa
