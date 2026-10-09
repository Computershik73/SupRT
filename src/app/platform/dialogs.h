#pragma once

// Сообщения и вопросы - MessageDialog (как MessageDialog.ShowAsync в
// C#-страницах), без await: ответ - замыканием на потоке окна.
//
// Открыть второй диалог, пока виден первый, система не даёт (ShowAsync
// отвечает AccessDenied) - второй тогда просто не показывается: человек
// уже смотрит на один, а очередь из окон хуже потерянного.
//
// Вопрос перед необратимым (выйти, очистить, удалить): две кнопки - «да» и
// «отмена»; Enter и «назад» - отмена, чтобы случайное нажатие ничего не
// стёрло.

#include <functional>

#include <QtCore/QString>

namespace WhatsApp { namespace Dialogs {

// title может быть пуст - тогда только текст.
void show(const QString &title, const QString &text);

// yes - подпись кнопки согласия («выйти», «удалить»); accepted - только если
// согласились.
void confirm(const QString &question, const QString &yes, const std::function<void ()> &accepted);

}} // namespace WhatsApp::Dialogs
