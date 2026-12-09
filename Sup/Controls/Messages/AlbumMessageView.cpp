//
// AlbumMessageView.cpp
//

#include "pch.h"
#include "Controls\Messages\AlbumMessageView.h"

using namespace Sup::Controls;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;

namespace
{
	// The artifact's mosaic: four tiles, 2 px -> 3.2 between them.
	const double kGap = 3.2;
	const unsigned kTiles = 4;
}

AlbumMessageView::AlbumMessageView()
	: _timed(false), _nearby(false)
{
	DefaultStyleKey = L"Sup.Controls.AlbumMessageView";
}

void AlbumMessageView::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_grid = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_Grid"));
	_shade = dynamic_cast<UIElement^>(GetTemplateChild(L"PART_Shade"));
	_more = dynamic_cast<UIElement^>(GetTemplateChild(L"PART_More"));
	_moreText = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_MoreText"));
	for (unsigned i = 0; i < kTiles; ++i)
	{
		_tiles[i] = safe_cast<Button^>(GetTemplateChild(L"PART_Tile" + i.ToString()));
		_tiles[i]->Tag = i;  // which tile: OnTile
		SwipeWithBubble(_tiles[i]);
		_tiles[i]->Click += ref new RoutedEventHandler(this, &AlbumMessageView::OnTile);
		_loaders[i].reset(new PictureLoader(safe_cast<Image^>(GetTemplateChild(L"PART_Image" + i.ToString()))));
		_buttons[i] = safe_cast<Button^>(GetTemplateChild(L"PART_Button" + i.ToString()));
		_buttons[i]->Tag = i;
		SwipeWithBubble(_buttons[i]);
		_buttons[i]->Click += ref new RoutedEventHandler(this, &AlbumMessageView::OnButton);
		_bars[i] = safe_cast<ProgressBar^>(GetTemplateChild(L"PART_Progress" + i.ToString()));
	}
	Fill();
}

void AlbumMessageView::Show(MessageItem^ item, bool timed)
{
	_item = item;
	_timed = timed;
	Fill();
}

void AlbumMessageView::SetNearby(bool nearby)
{
	if (nearby != _nearby)
	{
		_nearby = nearby;
		Fill();
	}
}

void AlbumMessageView::Fill()
{
	if (_item == nullptr || _grid == nullptr)
	{
		return;
	}
	const double side = TileWidth();
	_grid->Width = side;
	_grid->Height = side;
	const double cell = (side - kGap) / 2;
	const std::vector<MessageItem^> &album = _item->AlbumItems();
	for (unsigned i = 0; i < kTiles; ++i)
	{
		if (i < album.size())
		{
			_tiles[i]->Visibility = Windows::UI::Xaml::Visibility::Visible;
			if (_nearby)
			{
				_loaders[i]->Load(album[i], cell, album[i]->KindOf() == sup::data::MessageKind::Image);
			}
			else
			{
				_loaders[i]->Clear();
			}
		}
		else
		{
			_tiles[i]->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
			_loaders[i]->Clear();
		}
	}
	const size_t more = album.size() > kTiles ? album.size() - kTiles : 0;
	_more->Visibility = more > 0 ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	_moreText->Text = L"+" + static_cast<unsigned>(more).ToString();
	_shade->Visibility = _timed ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	ShowProgress();
}

void AlbumMessageView::ShowProgress()
{
	if (_item == nullptr || _grid == nullptr)
	{
		return;
	}
	const std::vector<MessageItem^> &album = _item->AlbumItems();
	for (unsigned i = 0; i < kTiles; ++i)
	{
		const bool more = i == kTiles - 1 && album.size() > kTiles;  // "+N": no button there
		MessageItem^ member = i < album.size() && !more ? album[i] : nullptr;
		ShowMediaButton(_buttons[i], member);
		const bool moving = member != nullptr && MediaMoving(member);
		_bars[i]->Visibility = moving ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
		if (moving)
		{
			const double p = member->Progress;
			_bars[i]->IsIndeterminate = p <= 0;
			_bars[i]->Value = p > 0 ? p : 0;
		}
	}
}

void AlbumMessageView::OnButton(Object^ sender, RoutedEventArgs^ e)
{
	(void) e;
	if (_item == nullptr)
	{
		return;
	}
	const std::vector<MessageItem^> &album = _item->AlbumItems();
	const unsigned i = safe_cast<unsigned>(safe_cast<Button^>(sender)->Tag);
	if (i < album.size())
	{
		ActMediaButton(album[i], _tiles[i]);
	}
}

void AlbumMessageView::OnTile(Object^ sender, RoutedEventArgs^ e)
{
	(void) e;
	if (_item == nullptr)
	{
		return;
	}
	const std::vector<MessageItem^> &album = _item->AlbumItems();
	const unsigned i = safe_cast<unsigned>(safe_cast<Button^>(sender)->Tag);
	if (i < album.size())
	{
		OpenOrDownload(album[i], safe_cast<FrameworkElement^>(sender));
	}
}
