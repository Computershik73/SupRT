#include "pch.h"
#include "platform/emojifont.h"

#include "log/log.h"

using namespace Platform;

namespace WhatsApp { namespace EmojiFont {
namespace {

#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
// Только поток окна. В куче и навсегда, как общее пузырей: статические
// деструкторы на WP8.1 не выполняются.
struct State {
    bool looked;
    Windows::UI::Xaml::Media::FontFamily ^font;
    State() : looked(false) {}
};

State *g_state = new State();
#endif

} // namespace

Windows::UI::Xaml::Media::FontFamily ^text()
{
#if WINAPI_FAMILY == WINAPI_FAMILY_PHONE_APP
    State &s = *g_state;
    if (!s.looked) {
        s.looked = true;
        // Ключ - в словаре оформления, подмешанном App (MergedDictionaries):
        // спрашиваем сами словари, последний подмешанный главнее. Не нашёлся
        // (словарь не загрузился) - текст остаётся системным шрифтом.
        try {
            using Windows::UI::Xaml::ResourceDictionary;
            auto merged = Windows::UI::Xaml::Application::Current->Resources->MergedDictionaries;
            for (unsigned i = merged->Size; i > 0 && s.font == nullptr; --i) {
                ResourceDictionary ^d = merged->GetAt(i - 1);
                if (d->HasKey(L"PhoneFontFamilyNormal"))
                    s.font = dynamic_cast<Windows::UI::Xaml::Media::FontFamily ^>(d->Lookup(L"PhoneFontFamilyNormal"));
            }
        } catch (Exception ^e) {
            wa::Log::write(QStringLiteral("app"), QStringLiteral("шрифт со смайлами: ") + qx::str(e->Message));
        }
        if (s.font == nullptr)
            wa::Log::write(QStringLiteral("app"), QStringLiteral("шрифт со смайлами: нет в словаре оформления"));
    }
    return s.font;
#else
    return nullptr;
#endif
}

void apply(Windows::UI::Xaml::Controls::Control ^control)
{
    if (control == nullptr)
        return;
    if (Windows::UI::Xaml::Media::FontFamily ^font = text())
        control->FontFamily = font;
}

}} // namespace WhatsApp::EmojiFont
