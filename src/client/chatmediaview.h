#pragma once

// Медиа, документы, ссылки и аудио чата - DataContext ChatMediaPage, свой
// на каждое открытие (WaSession::createChatMediaView; страница отпускает
// deleteLater). Перенос раздела медиа ChatInfoPage Sup (чипы Photos /
// Videos / Files / Audio / Links) в вид официального клиента WP: пивот
// «медиа | документы | ссылки | аудио».
//
// У каждой вкладки своя модель (ChatMediaModel); читается она, когда
// вкладку впервые показали (activate), - открытая страница не ждёт четырёх
// запросов. Нажатие (Sup ChatInfoPage.openMedia): фото и видео - просмотр
// (сигналы для страницы, она переходит), документ и аудио - скачать и
// открыть системой (documentReady), ссылка - браузер (linkRequested).
// Голосовое Opus системе отдаётся WAV ядра (wa_voice_wav): Ogg/Opus
// системный проигрыватель не играет.
// Скачивание - в очереди вложений, о которых попросил человек, с кольцом
// на строке; неудача - строка «не скачалось» и диалог.

#include <QtCore/QObject>
#include <QtCore/QString>

#include "chatmediamodel.h"

namespace wa {

class WaSession;

class ChatMediaView : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString title READ title CONSTANT)
    Q_PROPERTY(ChatMediaModel *media READ media CONSTANT)
    Q_PROPERTY(ChatMediaModel *files READ files CONSTANT)
    Q_PROPERTY(ChatMediaModel *links READ links CONSTANT)
    Q_PROPERTY(ChatMediaModel *audio READ audio CONSTANT)

public:
    enum Tab { MediaTab = 0, FilesTab = 1, LinksTab = 2, AudioTab = 3 };

    ChatMediaView(WaSession *session, const QString &chat, QObject *parent = nullptr);

    QString chat() const { return chat_; }
    QString title() const { return title_; }
    ChatMediaModel *media() const { return media_; }
    ChatMediaModel *files() const { return files_; }
    ChatMediaModel *links() const { return links_; }
    ChatMediaModel *audio() const { return audio_; }
    ChatMediaModel *model(int tab) const;

    // Вкладку показали: прочитать её первую страницу.
    void activate(int tab);
    // Нажали строку id вкладки tab.
    void open(int tab, const QString &id);

Q_SIGNALS:
    void photoRequested(const QString &id);
    void videoRequested(const QString &id);
    void documentReady(const QString &path);
    void linkRequested(const QString &url);
    void failed(const QString &title, const QString &text);

private:
    // wav - голосовое Opus: WAV ядра (wa_voice_wav), а не сам файл.
    void download(ChatMediaModel *model, const QString &id, bool wav);

    WaSession *session_;
    QString chat_;
    QString title_;
    ChatMediaModel *media_;
    ChatMediaModel *files_;
    ChatMediaModel *links_;
    ChatMediaModel *audio_;
};

} // namespace wa
