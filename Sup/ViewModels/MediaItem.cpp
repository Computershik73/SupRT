//
// MediaItem.cpp
//

#include "pch.h"
#include "ViewModels\MediaItem.h"

using namespace Sup::ViewModels;

using namespace Platform;
using namespace Windows::UI::Xaml::Data;

MediaItem::MediaItem()
	: _footer(L""), _progress(-1), _thumbAsked(false)
{
}

void MediaItem::Fill(const sup::data::MediaRow &row, String^ footer)
{
	_row = row;
	_footer = footer;
	if (row.state != sup::data::MediaState::Loading)
	{
		_progress = -1;  // done or failed: no bar
	}
	Raise(L"");
}

void MediaItem::SetThumb(const std::string &jpeg)
{
	_thumb = jpeg;
	Raise(L"Thumb");
}

void MediaItem::SetProgress(double progress)
{
	if (progress == _progress)
	{
		return;
	}
	_progress = progress;
	Raise(L"Progress");
}

void MediaItem::Raise(String^ name)
{
	PropertyChanged(this, ref new PropertyChangedEventArgs(name));
}
