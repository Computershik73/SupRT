//
// DocumentMessageView.cpp
//

#include "pch.h"
#include "Controls\Messages\DocumentMessageView.h"
#include "Controls\Messages\MessageMedia.h"
#include "Services\AppHost.h"

#include <cwctype>
#include <string>

using namespace Sup::Controls;
using namespace Sup::ViewModels;
using namespace sup::data;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Input;
using namespace Windows::UI::Xaml::Media::Imaging;

namespace
{
	Windows::UI::Xaml::Visibility Shown(bool shown)
	{
		return shown ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	}

	// The name's extension, upper case ("PDF"); "" without one.
	std::wstring Extension(String^ name)
	{
		const std::wstring s(name->Data(), name->Length());
		const size_t dot = s.rfind(L'.');
		if (dot == std::wstring::npos || dot + 1 >= s.size() || s.size() - dot > 6)
		{
			return std::wstring();
		}
		std::wstring ext = s.substr(dot + 1);
		for (size_t i = 0; i < ext.size(); ++i)
		{
			ext[i] = static_cast<wchar_t>(std::towupper(ext[i]));
		}
		return ext;
	}

	// DocumentMessageViewModel.GetDocumentTypeIcon.
	const wchar_t *TypeIcon(const std::wstring &ext)
	{
		if (ext == L"PDF")
		{
			return L"ms-appx:///Assets/Wa/doc-pdf.png";
		}
		if (ext == L"DOC" || ext == L"DOCX" || ext == L"RTF" || ext == L"TXT")
		{
			return L"ms-appx:///Assets/Wa/doc-doc.png";
		}
		if (ext == L"PPT" || ext == L"PPTX")
		{
			return L"ms-appx:///Assets/Wa/doc-ppt.png";
		}
		if (ext == L"XLS" || ext == L"XLSX" || ext == L"CSV")
		{
			return L"ms-appx:///Assets/Wa/doc-xls.png";
		}
		return L"ms-appx:///Assets/Wa/doc-file.png";
	}
}

DocumentMessageView::DocumentMessageView()
	: _iconUri(nullptr)
{
	DefaultStyleKey = L"Sup.Controls.DocumentMessageView";
}

void DocumentMessageView::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_band = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_Band"));
	_icon = dynamic_cast<Image^>(GetTemplateChild(L"PART_Icon"));
	_name = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Name"));
	_button = dynamic_cast<Button^>(GetTemplateChild(L"PART_Button"));
	SwipeWithBubble(_button);
	_button->Click += ref new RoutedEventHandler(this, &DocumentMessageView::OnButton);
	_tap = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_Tap"));
	_progress = dynamic_cast<ProgressBar^>(GetTemplateChild(L"PART_Progress"));
	_info = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Info"));
	_square = dynamic_cast<Windows::UI::Xaml::Shapes::Shape^>(GetTemplateChild(L"PART_Square"));
	SwipeWithBubble(safe_cast<UIElement^>(GetTemplateChild(L"PART_Tap")));
	safe_cast<Windows::UI::Xaml::Controls::Primitives::ButtonBase^>(GetTemplateChild(L"PART_Tap"))->Click +=
		ref new RoutedEventHandler(this, &DocumentMessageView::OnClick);
	_iconUri = nullptr;
	Fill();
}

void DocumentMessageView::Show(MessageItem^ item)
{
	_item = item;
	Fill();
}

void DocumentMessageView::Fill()
{
	if (_item == nullptr || _band == nullptr)
	{
		return;
	}
	const MessageRow &row = _item->Row();
	_band->Width = TileWidth();
	_name->Text = _item->Text;
	Windows::UI::Xaml::Media::Brush^ side = SideText(_item);
	_name->Foreground = side;
	_info->Foreground = side;
	_button->Foreground = side;  // its ring and icon; pressed, white (WaMediaButtonStyle)
	_square->Fill = SquareFill(_item);
	const std::wstring ext = Extension(_item->Text);
	const wchar_t *icon = TypeIcon(ext);
	if (icon != _iconUri)
	{
		_icon->Source = ref new BitmapImage(ref new Uri(ref new String(icon)));
		_iconUri = icon;
	}

	// FooterInfoStr: pages, TYPE and size joined by bullets, without what is unknown.
	String^ size = Sup::Services::AppHost::Current().Format().FileSize(row.size);
	String^ info = ref new String(ext.c_str());
	if (!size->IsEmpty())
	{
		const wchar_t bullet[] = { L' ', 0x2022, L' ', 0 };  // " • ", spelled out: the source is not UTF-8 to MSVC
		info = info->IsEmpty() ? size : info + ref new String(bullet) + size;
	}
	_info->Text = info;
	ShowProgress();
}

void DocumentMessageView::ShowButton()
{
	const bool shown = ShowMediaButton(_button, _item) != sup::data::MediaButton::None;
	Grid::SetColumnSpan(_tap, shown ? 2 : 3);  // no button: the band takes its room
}

void DocumentMessageView::ShowProgress()
{
	if (_item == nullptr || _progress == nullptr)
	{
		return;
	}
	const bool moving = MediaMoving(_item);
	ShowButton();  // "cancel" while it moves
	_progress->Visibility = Shown(moving);
	if (moving)
	{
		const double p = _item->Progress;
		_progress->IsIndeterminate = p <= 0;
		_progress->Value = p > 0 ? p : 0;
	}
}

void DocumentMessageView::OnClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_item != nullptr)
	{
		OpenOrDownload(_item);
	}
}

void DocumentMessageView::OnButton(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	ActMediaButton(_item, nullptr);
}
