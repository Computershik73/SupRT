//
// ImageMessageView.cpp
//

#include "pch.h"
#include "Controls\Messages\ImageMessageView.h"
#include "Controls\Messages\RichParagraph.h"
#include "Data\preview.h"
#include "Data\utf.h"
#include "Services\AppHost.h"

#include <limits>

using namespace Sup::Controls;
using namespace Sup::ViewModels;
using namespace sup::data;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Input;

namespace
{
	Windows::UI::Xaml::Visibility Shown(bool shown)
	{
		return shown ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	}

	String^ Str(const std::string &utf8)
	{
		const std::wstring s = utf16(utf8);
		return ref new String(s.c_str(), static_cast<unsigned>(s.size()));
	}
}

ImageMessageView::ImageMessageView()
	: _footer(0, 0), _footerOnPicture(false), _nearby(false), _icon(nullptr)
{
	DefaultStyleKey = L"Sup.Controls.ImageMessageView";
}

void ImageMessageView::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_picture = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_Picture"));
	_shade = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_Shade"));
	_info = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Info"));
	_button = dynamic_cast<UIElement^>(GetTemplateChild(L"PART_Button"));
	_buttonIcon = dynamic_cast<BitmapIcon^>(GetTemplateChild(L"PART_ButtonIcon"));
	_progress = dynamic_cast<ProgressBar^>(GetTemplateChild(L"PART_Progress"));
	_caption = dynamic_cast<RichTextBlock^>(GetTemplateChild(L"PART_Caption"));
	_loader.reset(new PictureLoader(safe_cast<Image^>(GetTemplateChild(L"PART_Thumb"))));
	SwipeWithBubble(safe_cast<UIElement^>(GetTemplateChild(L"PART_Tap")));
	safe_cast<Windows::UI::Xaml::Controls::Primitives::ButtonBase^>(GetTemplateChild(L"PART_Tap"))->Click +=
		ref new RoutedEventHandler(this, &ImageMessageView::OnClick);
	_icon = nullptr;
	Fill();
}

void ImageMessageView::Show(MessageItem^ item, Size footer)
{
	_item = item;
	_footer = footer;
	Fill();
}

void ImageMessageView::SetNearby(bool nearby)
{
	if (nearby != _nearby)
	{
		_nearby = nearby;
		Fill();
	}
}

void ImageMessageView::Fill()
{
	if (_item == nullptr || _picture == nullptr)
	{
		return;
	}
	const MessageRow &row = _item->Row();
	const bool video = _item->KindOf() == MessageKind::Video;

	// ImageMessageViewModel.GetTargetThumbnailSizeImpl, at the tile's width.
	const double width = TileWidth();
	const double ratio = row.width > 0 && row.height > 0 ? static_cast<double>(row.width) / row.height : 1.0;
	_picture->Width = width;
	_picture->Height = ratio >= 1.0 ? width / (ratio <= 2.4 ? ratio : 2.4) : width;

	if (_nearby)
	{
		_loader->Load(_item, width, !video);
	}
	else
	{
		_loader->Clear();  // far from the screen: no bitmap held
	}
	const bool caption = !_item->Text->IsEmpty();
	// Without a caption the footer lies on the picture (MessageBubble,
	// onPicture), a shade under it; with one the bubble's own zone has it.
	_footerOnPicture = _footer.Height > 0;
	_shade->Visibility = Shown(_footerOnPicture);
	_shade->Height = 22.4 + _footer.Height + 6.4;

	// The button: a photo's while it is not on the phone, a video's always
	// (download, then play); none while it moves.
	const bool here = MediaHere(row);
	const bool moving = MediaMoving(_item);
	const wchar_t *icon = moving || (row.fromMe && row.status == MsgStatus::Pending) ? nullptr
		: !here ? L"ms-appx:///Assets/Wa/download.png"
		: video ? L"ms-appx:///Assets/Wa/play.png" : nullptr;
	_button->Visibility = Shown(icon != nullptr);
	if (icon != nullptr && icon != _icon)
	{
		_buttonIcon->UriSource = ref new Uri(ref new String(icon));
		_icon = icon;
	}

	// FileMessageViewModelBase.MediaInfoStr: a video's size, then its duration.
	const bool info = video && !moving;
	_info->Visibility = Shown(info);
	if (info)
	{
		_info->Text = !here && row.size > 0 ? Sup::Services::AppHost::Current().Format().FileSize(row.size)
			: Str(formatDuration(row.duration));
	}
	ShowProgress();

	_caption->Visibility = Shown(caption);
	_caption->Blocks->Clear();
	if (caption)
	{
		// Under the picture, as wide as it, the whole of it, in the bubble's text colour.
		_caption->MaxWidth = width - 22.4;
		_caption->Foreground = SideText(_item);
		_caption->Blocks->Append(RichParagraph(_item->Rich(), Size(0, 0), _caption->FontSize));
	}
}

void ImageMessageView::ShowProgress()
{
	if (_item == nullptr || _progress == nullptr)
	{
		return;
	}
	const bool moving = MediaMoving(_item);
	_progress->Visibility = Shown(moving);
	if (moving)
	{
		_button->Visibility = Windows::UI::Xaml::Visibility::Collapsed;  // the tap took: no "download" over the bar
		const double p = _item->Progress;
		_progress->IsIndeterminate = p <= 0;
		_progress->Value = p > 0 ? p : 0;
	}
}

void ImageMessageView::OnClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_item != nullptr)
	{
		OpenOrDownload(_item, _picture);
	}
}
