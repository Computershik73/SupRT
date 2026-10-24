//
// StickerMessageView.cpp
//

#include "pch.h"
#include "Controls\Messages\StickerMessageView.h"
#include "Services\AppHost.h"

using namespace Sup::Controls;
using namespace Sup::ViewModels;

using namespace Windows::UI::Xaml::Controls;

StickerMessageView::StickerMessageView()
{
	DefaultStyleKey = L"Sup.Controls.StickerMessageView";
}

void StickerMessageView::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_word = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Word"));
	Fill();
}

void StickerMessageView::Show(MessageItem^ item)
{
	_item = item;
	Fill();
}

void StickerMessageView::Fill()
{
	if (_item == nullptr || _word == nullptr)
	{
		return;
	}
	// The language may have changed since: the word again each time.
	_word->Text = Sup::Services::AppHost::Current().Localizer().Get(L"MediaSticker");
}
