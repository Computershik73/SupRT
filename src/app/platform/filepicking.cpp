#include "pch.h"
#include "platform/filepicking.h"

#include "log/log.h"

using namespace Platform;
using namespace concurrency;
using namespace Windows::ApplicationModel::Activation;
using namespace Windows::Foundation::Collections;
using namespace Windows::Storage;
using namespace Windows::Storage::Pickers;

namespace WhatsApp { namespace FilePicking {
namespace {

QString describe(Exception ^e)
{
    return QStringLiteral("0x") + QString::number(quint32(e->HResult), 16) + QLatin1Char(' ')
         + qx::str(e->Message).simplified();
}

OpenRequest request(PickerLocationId start, PickerViewMode view, const wchar_t *const *extensions, int count)
{
    OpenRequest r;
    r.start = start;
    r.view = view;
    for (int i = 0; i < count; ++i)
        r.extensions.push_back(extensions[i]);
    return r;
}

const wchar_t *const kPhotoExtensions[] = { L".jpg", L".jpeg", L".png", L".gif" };
// ui2: фото профиля - без GIF.
const wchar_t *const kStillExtensions[] = { L".jpg", L".jpeg", L".png" };
const wchar_t *const kMediaExtensions[] = {
    L".jpg", L".jpeg", L".png", L".gif", L".mp4", L".mov", L".3gp", L".avi", L".wmv"
};
const wchar_t *const kAnyExtension[] = { L"*" };

FileOpenPicker ^openPicker(const OpenRequest &r)
{
    FileOpenPicker ^picker = ref new FileOpenPicker();
    picker->ViewMode = r.view;
    picker->SuggestedStartLocation = r.start;
    for (size_t i = 0; i < r.extensions.size(); ++i)
        picker->FileTypeFilter->Append(ref new String(r.extensions[i].c_str()));
    return picker;
}

FileSavePicker ^savePicker(String ^suggestedName)
{
    FileSavePicker ^picker = ref new FileSavePicker();
    picker->SuggestedStartLocation = PickerLocationId::DocumentsLibrary;
    picker->SuggestedFileName = suggestedName;
    Platform::Collections::Vector<String ^> ^text = ref new Platform::Collections::Vector<String ^>();
    text->Append(L".txt");
    picker->FileTypeChoices->Insert(L"Текст", text);
    return picker;
}

// ui1: «сохранить» в просмотре - выбор, куда; тип - по расширению имени.
FileSavePicker ^copyPicker(String ^suggestedName)
{
    const QString name = qx::str(suggestedName);
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    const QString ext = dot >= 0 ? name.mid(dot).toLower() : QStringLiteral(".jpg");
    FileSavePicker ^picker = ref new FileSavePicker();
    picker->SuggestedStartLocation = PickerLocationId::PicturesLibrary;
    picker->SuggestedFileName = qx::str(dot >= 0 ? name.left(dot) : name);
    Platform::Collections::Vector<String ^> ^types = ref new Platform::Collections::Vector<String ^>();
    types->Append(qx::str(ext));
    picker->FileTypeChoices->Insert(ext == QLatin1String(".mp4") ? L"Видео" : L"Фото", types);
    return picker;
}

// ui1: копия файла source в выбранный target.
void copyInto(StorageFile ^target, String ^source, const Saved &done)
{
    try {
        create_task(StorageFile::GetFileFromPathAsync(source)).then([target](StorageFile ^from) {
            return from->CopyAndReplaceAsync(target);
        }).then([done](task<void> copied) {
            bool ok = true;
            try {
                copied.get();
            } catch (Exception ^e) {
                ok = false;
                wa::Log::write(QStringLiteral("app"), QStringLiteral("не сохранить копию: ") + describe(e));
            }
            if (done)
                done(ok);
        });
    } catch (Exception ^e) {
        wa::Log::write(QStringLiteral("app"), QStringLiteral("не сохранить копию: ") + describe(e));
        if (done)
            done(false);
    }
}

std::vector<StorageFile ^> listOf(IVectorView<StorageFile ^> ^files)
{
    std::vector<StorageFile ^> list;
    if (files != nullptr) {
        for (unsigned i = 0; i < files->Size; ++i)
            list.push_back(files->GetAt(i));
    }
    return list;
}

void writeText(StorageFile ^file, String ^text, const Saved &done)
{
    try {
        create_task(FileIO::WriteTextAsync(file, text != nullptr ? text : L"")).then([done](task<void> written) {
            bool ok = true;
            try {
                written.get();
            } catch (Exception ^e) {
                ok = false;
                wa::Log::write(QStringLiteral("app"), QStringLiteral("не записать выбранное: ") + describe(e));
            }
            if (done)
                done(ok);
        });
    } catch (Exception ^e) {
        wa::Log::write(QStringLiteral("app"), QStringLiteral("не записать выбранное: ") + describe(e));
        if (done)
            done(false);
    }
}

#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP

// Только поток окна. В куче и не освобождаются: на WP8.1 статические
// деструкторы при выходе не выполняются.
Picked *g_picked = new Picked();
Saved *g_saved = new Saved();
std::wstring *g_savingText = new std::wstring();
// Сохранение начато в этом процессе (saveText) и ещё не кончилось.
bool g_savePending = false;
// Работает ли PickSingleFileAsync: 1 - да (Windows 10 Mobile), 0 - нет
// (8.1), -1 - ещё не знаем.
int g_modern = -1;
// ui1: выбор нескольких ждёт ответа; сохранение копии - что копировать
// (пусто - сохраняется текст saveText).
PickedMany *g_pickedMany = new PickedMany();
std::wstring *g_saveSource = new std::wstring();

void finishOpen(StorageFile ^file)
{
    Picked done = *g_picked;
    *g_picked = Picked();
    if (done)
        done(file);
}

void finishOpenMany(IVectorView<StorageFile ^> ^files)
{
    PickedMany done = *g_pickedMany;
    *g_pickedMany = PickedMany();
    if (done)
        done(listOf(files));
}

void finishSave(StorageFile ^file)
{
    // Система убила приложение, пока был открыт выбор, и выбранное пришло в
    // новый процесс: текста в нём нет. Писать нечего - иначе выбранный файл
    // стал бы пустым (Complete(FileSavePickerContinuationEventArgs) C#
    // так же выходит без ожидающего сохранения).
    if (!g_savePending) {
        if (file != nullptr)
            wa::Log::write(QStringLiteral("app"), QStringLiteral("сохранение: выбор пришёл без начатого сохранения, файл не тронут"));
        return;
    }
    g_savePending = false;
    Saved done = *g_saved;
    *g_saved = Saved();
    String ^text = ref new String(g_savingText->c_str(), unsigned(g_savingText->size()));
    g_savingText->clear();
    // ui1: сохранялась копия файла, а не текст.
    String ^source = g_saveSource->empty() ? nullptr
                   : ref new String(g_saveSource->c_str(), unsigned(g_saveSource->size()));
    g_saveSource->clear();
    if (file == nullptr) {
        if (done)
            done(false);
        return;
    }
    if (source != nullptr) {
        copyInto(file, source, done);
        return;
    }
    writeText(file, text, done);
}

void pickAndContinue(const OpenRequest &r, const Picked &done)
{
    // Незавершённый прошлый выбор снимается: брошенное ожидание висело бы
    // вечно.
    finishOpen(nullptr);
    finishOpenMany(nullptr);    // ui1
    *g_picked = done;
    try {
        openPicker(r)->PickSingleFileAndContinue();
    } catch (Exception ^e) {
        wa::Log::write(QStringLiteral("app"), QStringLiteral("выбор файла не открылся: ") + describe(e));
        finishOpen(nullptr);
    }
}

// ui1: несколько файлов - так же, ответ приходит активацией продолжения.
void pickManyAndContinue(const OpenRequest &r, const PickedMany &done)
{
    finishOpen(nullptr);
    finishOpenMany(nullptr);
    *g_pickedMany = done;
    try {
        openPicker(r)->PickMultipleFilesAndContinue();
    } catch (Exception ^e) {
        wa::Log::write(QStringLiteral("app"), QStringLiteral("выбор файлов не открылся: ") + describe(e));
        finishOpenMany(nullptr);
    }
}

#endif

} // namespace

void pick(const OpenRequest &r, const Picked &done)
{
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
    pickAndContinue(r, done);
#else
    try {
        create_task(openPicker(r)->PickSingleFileAsync()).then([done](task<StorageFile ^> picked) {
            StorageFile ^file = nullptr;
            try {
                file = picked.get();
            } catch (Exception ^e) {
                wa::Log::write(QStringLiteral("app"), QStringLiteral("выбор файла не открылся: ") + describe(e));
            }
            if (done)
                done(file);
        });
    } catch (Exception ^e) {
        wa::Log::write(QStringLiteral("app"), QStringLiteral("выбор файла не открылся: ") + describe(e));
        if (done)
            done(nullptr);
    }
#endif
}

void pickPhoto(const Picked &done)
{
    pick(request(PickerLocationId::PicturesLibrary, PickerViewMode::Thumbnail, kPhotoExtensions,
                 int(sizeof(kPhotoExtensions) / sizeof(kPhotoExtensions[0]))), done);
}

void pickStill(const Picked &done)
{
    pick(request(PickerLocationId::PicturesLibrary, PickerViewMode::Thumbnail, kStillExtensions,
                 int(sizeof(kStillExtensions) / sizeof(kStillExtensions[0]))), done);
}

void pickMedia(const Picked &done)
{
    pick(request(PickerLocationId::PicturesLibrary, PickerViewMode::Thumbnail, kMediaExtensions,
                 int(sizeof(kMediaExtensions) / sizeof(kMediaExtensions[0]))), done);
}

// В наборе 8.1 PickSingleFileAsync помечен «не для телефона» (C4973): на
// 8.1 он и правда отказывает, но на Windows 10 Mobile работает - ради этого
// его и зовут первым.
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
#pragma warning(push)
#pragma warning(disable: 4973)
#endif
void pickFile(const Picked &done)
{
    const OpenRequest any = request(PickerLocationId::DocumentsLibrary, PickerViewMode::List, kAnyExtension, 1);
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
    if (g_modern == 0) {
        pickAndContinue(any, done);
        return;
    }
    // Способ Windows 10 Mobile; на 8.1 отказывает сразу и без окон.
    try {
        create_task(openPicker(any)->PickSingleFileAsync()).then([any, done](task<StorageFile ^> picked) {
            try {
                StorageFile ^file = picked.get();
                if (g_modern < 0)
                    wa::Log::write(QStringLiteral("app"), QStringLiteral("выбор файла: способ «десятки» работает"));
                g_modern = 1;
                // Пусто при работающем способе - человек просто ничего не выбрал.
                if (done)
                    done(file);
            } catch (Exception ^e) {
                wa::Log::write(QStringLiteral("app"), QStringLiteral("выбор файла по-новому не вышел, остаётся AndContinue: ")
                                                      + describe(e));
                g_modern = 0;
                pickAndContinue(any, done);
            }
        });
    } catch (Exception ^e) {
        wa::Log::write(QStringLiteral("app"), QStringLiteral("выбор файла по-новому не вышел, остаётся AndContinue: ")
                                              + describe(e));
        g_modern = 0;
        pickAndContinue(any, done);
    }
#else
    pick(any, done);
#endif
}
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
#pragma warning(pop)
#endif

void saveText(String ^suggestedName, String ^text, const Saved &done)
{
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
    finishSave(nullptr);
    *g_saved = done;
    *g_savingText = text != nullptr ? std::wstring(text->Data(), text->Length()) : std::wstring();
    g_saveSource->clear();      // ui1: сохраняется текст, а не копия файла
    g_savePending = true;
    try {
        savePicker(suggestedName)->PickSaveFileAndContinue();
    } catch (Exception ^e) {
        wa::Log::write(QStringLiteral("app"), QStringLiteral("сохранение не открылось: ") + describe(e));
        finishSave(nullptr);
    }
#else
    try {
        create_task(savePicker(suggestedName)->PickSaveFileAsync()).then([text, done](task<StorageFile ^> picked) {
            StorageFile ^file = nullptr;
            try {
                file = picked.get();
            } catch (Exception ^e) {
                wa::Log::write(QStringLiteral("app"), QStringLiteral("сохранение не открылось: ") + describe(e));
            }
            if (file == nullptr) {
                if (done)
                    done(false);
                return;
            }
            writeText(file, text, done);
        });
    } catch (Exception ^e) {
        wa::Log::write(QStringLiteral("app"), QStringLiteral("сохранение не открылось: ") + describe(e));
        if (done)
            done(false);
    }
#endif
}

bool complete(IActivatedEventArgs ^args)
{
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
    if (FileOpenPickerContinuationEventArgs ^opened = dynamic_cast<FileOpenPickerContinuationEventArgs ^>(args)) {
        IVectorView<StorageFile ^> ^files = opened->Files;
        // ui1: ждали несколько - все.
        if (*g_pickedMany) {
            finishOpenMany(files);
            return true;
        }
        finishOpen(files != nullptr && files->Size > 0 ? files->GetAt(0) : nullptr);
        return true;
    }
    if (FileSavePickerContinuationEventArgs ^saved = dynamic_cast<FileSavePickerContinuationEventArgs ^>(args)) {
        finishSave(saved->File);
        return true;
    }
    return false;
#else
    (void)args;
    return false;
#endif
}

// ===== ui1: несколько файлов разом, сохранить копию =====

namespace {

// Windows 10 (и Windows 10 Mobile) - ответ сразу. В наборе 8.1
// PickMultipleFilesAsync помечен «не для телефона» (C4973), как и
// PickSingleFileAsync в pickFile: на 8.1 отказывает сразу и без окон.
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
#pragma warning(push)
#pragma warning(disable: 4973)
#endif
void pickManyModern(const OpenRequest &r, const PickedMany &done, const std::function<void ()> &refused)
{
    try {
        create_task(openPicker(r)->PickMultipleFilesAsync()).then([done, refused](task<IVectorView<StorageFile ^> ^> picked) {
            try {
                IVectorView<StorageFile ^> ^files = picked.get();
                if (done)
                    done(listOf(files));
            } catch (Exception ^e) {
                wa::Log::write(QStringLiteral("app"), QStringLiteral("выбор файлов по-новому не вышел: ") + describe(e));
                if (refused)
                    refused();
                else if (done)
                    done(std::vector<StorageFile ^>());
            }
        });
    } catch (Exception ^e) {
        wa::Log::write(QStringLiteral("app"), QStringLiteral("выбор файлов по-новому не вышел: ") + describe(e));
        if (refused)
            refused();
        else if (done)
            done(std::vector<StorageFile ^>());
    }
}
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
#pragma warning(pop)
#endif

void pickMany(const OpenRequest &r, const PickedMany &done)
{
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
    // Как pickFile: сначала способ Windows 10 Mobile, на 8.1 он отказывает
    // сразу и без окон - тогда AndContinue (ответ запоминается).
    if (g_modern == 0) {
        pickManyAndContinue(r, done);
        return;
    }
    pickManyModern(r, [done](const std::vector<StorageFile ^> &files) {
        g_modern = 1;
        if (done)
            done(files);
    }, [r, done]() {
        g_modern = 0;
        pickManyAndContinue(r, done);
    });
#else
    pickManyModern(r, done, std::function<void ()>());
#endif
}

} // namespace

void pickMediaMany(const PickedMany &done)
{
    pickMany(request(PickerLocationId::PicturesLibrary, PickerViewMode::Thumbnail, kMediaExtensions,
                     int(sizeof(kMediaExtensions) / sizeof(kMediaExtensions[0]))), done);
}

void pickFilesMany(const PickedMany &done)
{
    pickMany(request(PickerLocationId::DocumentsLibrary, PickerViewMode::List, kAnyExtension, 1), done);
}

void saveCopy(String ^sourcePath, String ^suggestedName, const Saved &done)
{
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
    finishSave(nullptr);
    *g_saved = done;
    g_savingText->clear();
    *g_saveSource = sourcePath != nullptr ? std::wstring(sourcePath->Data(), sourcePath->Length()) : std::wstring();
    g_savePending = true;
    try {
        copyPicker(suggestedName)->PickSaveFileAndContinue();
    } catch (Exception ^e) {
        wa::Log::write(QStringLiteral("app"), QStringLiteral("сохранение не открылось: ") + describe(e));
        finishSave(nullptr);
    }
#else
    try {
        create_task(copyPicker(suggestedName)->PickSaveFileAsync()).then([sourcePath, done](task<StorageFile ^> picked) {
            StorageFile ^file = nullptr;
            try {
                file = picked.get();
            } catch (Exception ^e) {
                wa::Log::write(QStringLiteral("app"), QStringLiteral("сохранение не открылось: ") + describe(e));
            }
            if (file == nullptr) {
                if (done)
                    done(false);
                return;
            }
            copyInto(file, sourcePath, done);
        });
    } catch (Exception ^e) {
        wa::Log::write(QStringLiteral("app"), QStringLiteral("сохранение не открылось: ") + describe(e));
        if (done)
            done(false);
    }
#endif
}

// ===== /ui1 =====

}} // namespace WhatsApp::FilePicking
