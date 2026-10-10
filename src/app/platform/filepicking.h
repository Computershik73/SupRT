#pragma once

// Выбор файлов: открыть (фото, видео, любой - для отправки) и сохранить
// (журнал). Core/Media/FilePicking.cs C#-приложения - обе его версии: для
// телефона 8.1 и для Windows 10 (src/WhatsApp.Uwp/FilePicking.cs).
//
// На Windows Phone 8.1 выбрать файл и тут же получить его нельзя: система
// показывает свой выбор поверх, приложение уходит с экрана, а выбранное
// возвращается новой активацией (App::OnActivated -> complete()). Здесь это
// ожидание сшито обратно: замыкание ждёт в памяти, пока приложение не
// вернётся. Оно переживает уход с экрана, но не выгрузку: если телефону
// стало тесно и процесс закрыли, система отдаёт выбранное уже новому
// процессу, а ждущего замыкания в нём нет - выбор пропадает, как и в C#.
// Сохранение тогда не пишет ничего: текста в новом процессе нет, и
// выбранный файл остаётся как был (а не становится пустым). Новый выбор,
// пока старый не вернулся, снимает старый (done(nullptr)): двух сразу
// система не отдаст.
//
// Любой файл на 8.1: сначала способ Windows 10 (PickSingleFileAsync -
// Windows 10 Mobile отдаёт файл сразу и показывает настоящий проводник), на
// 8.1 он отказывает сразу и без окон - тогда AndContinue. Ответ
// запоминается: система под ногами не меняется.
//
// На Windows 10 всё прямо: выбор - окно поверх своего, файл приходит в
// ответе, complete() ничего не делает.
//
// Ответы - на потоке окна. Выбранный StorageFile пути, доступного ядру, не
// имеет: для отправки его копируют в папку приложения (это - очередь
// вложений).

#include <functional>
#include <string>
#include <vector>

namespace WhatsApp { namespace FilePicking {

// nullptr - ничего не выбрали (или выбор не открылся).
typedef std::function<void (Windows::Storage::StorageFile ^file)> Picked;
// true - записано.
typedef std::function<void (bool saved)> Saved;

struct OpenRequest
{
    Windows::Storage::Pickers::PickerLocationId start;
    Windows::Storage::Pickers::PickerViewMode view;
    std::vector<std::wstring> extensions;   // ".jpg" ...; "*" - любой
};

// Открыть один файл.
void pick(const OpenRequest &request, const Picked &done);
// Картинки: только то, что умеем и показать, и отправить.
void pickPhoto(const Picked &done);
// Фото или видео - из «Фотографий».
void pickMedia(const Picked &done);
// Любой файл.
void pickFile(const Picked &done);

// Отдать текст наружу - туда, куда укажет человек (.txt). Своей папки
// «Документы» у приложения 8.1 нет, это единственный путь наружу.
void saveText(Platform::String ^suggestedName, Platform::String ^text, const Saved &done);

// ===== ui1: несколько файлов разом, сохранить копию =====
// Пусто - ничего не выбрали. На 8.1 - PickMultipleFilesAndContinue (ответ -
// той же активацией, complete()), на Windows 10 и Windows 10 Mobile -
// PickMultipleFilesAsync (Sup: AttachSheet выбирает сколько угодно).
typedef std::function<void (const std::vector<Windows::Storage::StorageFile ^> &files)> PickedMany;
void pickMediaMany(const PickedMany &done);
void pickFilesMany(const PickedMany &done);
// Копию файла (просмотр: «сохранить») - туда, куда укажет человек; тип -
// по расширению suggestedName. На 8.1 - PickSaveFileAndContinue.
void saveCopy(Platform::String ^sourcePath, Platform::String ^suggestedName, const Saved &done);
// ===== /ui1 =====

// ===== ui2: фото профиля =====
// Только JPEG и PNG (их берёт wa_update_profile: BaileysCPP режет по центру
// до 640×640); один файл, на 8.1 - AndContinue, как pickPhoto.
void pickStill(const Picked &done);
// ===== /ui2 =====

// WP8.1: приложение вернулось из выбора. true - это было продолжение
// выбора (и оно разобрано). На Windows 10 - всегда false.
bool complete(Windows::ApplicationModel::Activation::IActivatedEventArgs ^args);

}} // namespace WhatsApp::FilePicking
