#include "pch.h"
#include "platform/dialogs.h"

using namespace Platform;
using namespace concurrency;
using namespace Windows::Foundation;
using namespace Windows::UI::Popups;

namespace WhatsApp { namespace Dialogs {

void show(const QString &title, const QString &text)
{
    try {
        MessageDialog ^dialog = title.isEmpty() ? ref new MessageDialog(qx::str(text))
                                                : ref new MessageDialog(qx::str(text), qx::str(title));
        dialog->ShowAsync();
    } catch (Exception ^) {
        // Уже открыт другой диалог.
    }
}

void confirm(const QString &question, const QString &yes, const std::function<void ()> &accepted)
{
    MessageDialog ^ask = ref new MessageDialog(qx::str(question));
    ask->Commands->Append(ref new UICommand(qx::str(yes), nullptr, PropertyValue::CreateInt32(1)));
    ask->Commands->Append(ref new UICommand(L"отмена", nullptr, PropertyValue::CreateInt32(0)));
    ask->DefaultCommandIndex = 1;
    ask->CancelCommandIndex = 1;
    try {
        create_task(ask->ShowAsync()).then([accepted](task<IUICommand ^> shown) {
            try {
                IUICommand ^answer = shown.get();
                IBox<int> ^id = answer != nullptr ? dynamic_cast<IBox<int> ^>(answer->Id) : nullptr;
                if (id != nullptr && id->Value == 1 && accepted)
                    accepted();
            } catch (Exception ^) {
            }
        });
    } catch (Exception ^) {
        // Уже открыт другой диалог.
    }
}

}} // namespace WhatsApp::Dialogs
