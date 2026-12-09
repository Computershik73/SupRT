//
// StatusGrid.xaml.cpp
//

#include "pch.h"
#include "Views\StatusGrid.xaml.h"
#include "Pages\ChatMediaPage.xaml.h"
#include "Services\PickerContinuation.h"
#include "Controls\Messages\MessageMedia.h"
#include "Data\queries.h"
#include "Data\utf.h"
#include "Services\AppHost.h"
#include "Services\Format.h"
#include "Services\MediaActions.h"

#include <algorithm>
#include <cmath>

using namespace Sup::Views;
using namespace Sup::Services;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Shapes;

namespace
{
	String^ Str(const std::string &s)
	{
		const std::wstring w = sup::data::utf16(s);
		return ref new String(w.c_str(), static_cast<unsigned>(w.size()));
	}

	Brush^ Resource(const wchar_t *key)
	{
		return safe_cast<Brush^>(Application::Current->Resources->Lookup(ref new String(key)));
	}

	FontFamily^ Font(const wchar_t *key)
	{
		return safe_cast<FontFamily^>(Application::Current->Resources->Lookup(ref new String(key)));
	}

	bool Ours(const sup::data::StatusRow &r)
	{
		return r.senderJid.empty();
	}

	// What a tile shows: Changed comes for every message anywhere, and the
	// tiles are made anew only when one of theirs changed.
	bool SameTiles(const std::vector<sup::data::StatusRow> &a, const std::vector<sup::data::StatusRow> &b)
	{
		if (a.size() != b.size())
		{
			return false;
		}
		for (size_t i = 0; i < a.size(); ++i)
		{
			if (a[i].msgId != b[i].msgId || a[i].mediaState != b[i].mediaState || a[i].mediaPath != b[i].mediaPath
				|| a[i].senderName != b[i].senderName)
			{
				return false;
			}
		}
		return true;
	}

	const int64_t kDayMs = 24LL * 60 * 60 * 1000;
	const double kGap = 4.8;   // between the tiles
	const double kSide = 19.2; // the page's margin
}

StatusGrid::StatusGrid()
	: _job(sup::data::newJobToken()), _changedSubscription(0), _side(0), _loaded(false)
{
	InitializeComponent();
	WeakReference weak(this);
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		StatusGrid^ self = weak.Resolve<StatusGrid>();
		if (self == nullptr || self->_changedSubscription != 0)
		{
			return;
		}
		self->_changedSubscription = AppHost::Current().Client().SubscribeChanged([weak](int64_t, const std::vector<int64_t> &)
		{
			if (StatusGrid^ grid = weak.Resolve<StatusGrid>())
			{
				grid->Load();
			}
		});
		self->Load();
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		StatusGrid^ self = weak.Resolve<StatusGrid>();
		if (self != nullptr && self->_changedSubscription != 0)
		{
			AppHost::Current().Client().UnsubscribeChanged(self->_changedSubscription);
			self->_changedSubscription = 0;
			sup::data::cancelJob(self->_job);
		}
	});
}

void StatusGrid::Load()
{
	sup::data::cancelJob(_job);
	_job = sup::data::newJobToken();
	const int64_t since = Format::NowMs() - kDayMs;
	WeakReference weak(this);
	AppHost::Current().Reader().run(_job, [weak, since](sqlite3 *db) -> std::function<void()>
	{
		std::vector<sup::data::StatusRow> rows;
		std::string error;
		if (!sup::data::readStatuses(db, since, &rows, &error))
		{
			OutputDebugStringA(("StatusGrid: " + error + "\n").c_str());
			return std::function<void()>();
		}
		// Ours first, each part newest first as read.
		std::stable_partition(rows.begin(), rows.end(), &Ours);
		return [weak, rows]()
		{
			StatusGrid^ self = weak.Resolve<StatusGrid>();
			if (self != nullptr && (!self->_loaded || !SameTiles(self->_rows, rows)))
			{
				self->_loaded = true;
				self->_rows = rows;
				self->Show();
			}
		};
	}, []() {});
}

void StatusGrid::MarkSeen()
{
	int64_t newest = AppHost::Current().Settings().StatusesSeenMs();
	for (size_t i = 0; i < _rows.size(); ++i)
	{
		newest = (std::max)(newest, _rows[i].ts);
	}
	AppHost::Current().Settings().SetStatusesSeenMs(newest);
	Show();  // the stripes go
}

void StatusGrid::Show()
{
	Empty->Text = AppHost::Current().Localizer().Get(L"SupStatusesEmpty");
	Empty->Visibility = _rows.empty() ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	Tiles->Items->Clear();
	if (_side <= 0)
	{
		return;  // OnSizeChanged shows them
	}
	const int64_t seen = AppHost::Current().Settings().StatusesSeenMs();
	for (size_t i = 0; i < _rows.size(); ++i)
	{
		Tiles->Items->Append(MakeTile(i, seen));
	}
}

UIElement^ StatusGrid::MakeTile(size_t index, int64_t seenMs)
{
	const sup::data::StatusRow &r = _rows[index];
	AppHost &host = AppHost::Current();
	const bool here = r.mediaState == sup::data::MediaState::Done && !r.mediaPath.empty();
	auto tile = ref new Grid();
	tile->Width = _side;
	tile->Height = _side;
	tile->Margin = Thickness(0, 0, kGap, kGap);
	tile->Tag = static_cast<int>(index);
	// The tab's slide-in, as the chat rows' (plan 2026-12-08 D4): the pivot's own.
	Pivot::SetSlideInAnimationGroup(tile, PivotSlideInAnimationGroup::GroupOne);
	tile->Background = Resource(r.type == sup::data::MsgType::Text ? L"SupAccentBrush" : L"WaChromeBrush");
	if (r.type == sup::data::MsgType::Image && here)
	{
		auto image = ref new Image();
		image->Stretch = Stretch::UniformToFill;
		tile->Children->Append(image);
		String^ uri = Sup::Controls::LocalUri(r.mediaPath);
		const double scale = Windows::Graphics::Display::DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel;
		if (uri != nullptr)
		{
			Sup::Controls::DecodePicture(uri, static_cast<int>(std::ceil(_side * scale)),
				[image](ImageSource^ source) { image->Source = source; });
		}
	}
	else if (r.type == sup::data::MsgType::Text)
	{
		auto text = ref new TextBlock();
		text->Text = Str(r.text);
		text->TextWrapping = TextWrapping::Wrap;
		text->MaxLines = 4;
		text->TextTrimming = TextTrimming::CharacterEllipsis;
		text->Foreground = ref new SolidColorBrush(Windows::UI::Colors::White);
		text->FontFamily = Font(L"WaTextFontFamily");
		text->FontSize = 16;
		text->Margin = Thickness(7.2);
		tile->Children->Append(text);
	}
	else
	{
		// A video, or a photo not here yet: its sign in the middle - play, or fetch.
		auto sign = ref new TextBlock();
		sign->Text = r.type == sup::data::MsgType::Video && here ? L"\xE102" : L"\xE118";
		sign->FontFamily = ref new Windows::UI::Xaml::Media::FontFamily(L"Segoe UI Symbol");
		sign->FontSize = 28;
		sign->Foreground = Resource(L"WaSubtleBrush");
		sign->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Center;
		sign->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Center;
		tile->Children->Append(sign);
	}
	// Who and when over a darkening at the bottom.
	auto shade = ref new Rectangle();
	shade->Height = 36;
	shade->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Bottom;
	auto gradient = ref new LinearGradientBrush();
	gradient->StartPoint = Point(0, 0);
	gradient->EndPoint = Point(0, 1);
	auto top = ref new GradientStop();
	top->Color = Windows::UI::ColorHelper::FromArgb(0, 0, 0, 0);
	top->Offset = 0;
	auto bottom = ref new GradientStop();
	bottom->Color = Windows::UI::ColorHelper::FromArgb(0x99, 0, 0, 0);
	bottom->Offset = 1;
	gradient->GradientStops->Append(top);
	gradient->GradientStops->Append(bottom);
	shade->Fill = gradient;
	tile->Children->Append(shade);
	auto who = ref new TextBlock();
	who->Text = (Ours(r) ? host.Localizer().Get(L"You") : Str(r.senderName)) + L" \x00B7 " + host.Format().ChatTime(r.ts);
	who->Foreground = ref new SolidColorBrush(Windows::UI::Colors::White);
	who->FontFamily = Font(L"WaTextFontFamily");
	who->FontSize = 12.8;
	who->TextTrimming = TextTrimming::CharacterEllipsis;
	who->TextWrapping = TextWrapping::NoWrap;
	who->Margin = Thickness(4.8, 0, 4.8, 3.2);
	who->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Bottom;
	tile->Children->Append(who);
	// Not seen yet: the accent's stripe on top.
	if (r.ts > seenMs && !Ours(r))
	{
		auto stripe = ref new Rectangle();
		stripe->Height = 2.4;
		stripe->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Top;
		stripe->Fill = Resource(r.type == sup::data::MsgType::Text ? L"PhoneForegroundBrush" : L"SupAccentBrush");
		tile->Children->Append(stripe);
	}
	return tile;
}

void StatusGrid::OnTileClick(Object^ sender, ItemClickEventArgs^ e)
{
	(void) sender;
	auto tile = dynamic_cast<FrameworkElement^>(e->ClickedItem);
	if (tile == nullptr || tile->Tag == nullptr)
	{
		return;
	}
	const size_t index = static_cast<size_t>(safe_cast<int>(tile->Tag));
	if (index >= _rows.size())
	{
		return;
	}
	const sup::data::StatusRow &r = _rows[index];
	const bool here = r.mediaState == sup::data::MediaState::Done && !r.mediaPath.empty();
	if (r.type == sup::data::MsgType::Image && here)
	{
		Sup::Pages::ChatMediaPage::Morph(tile);
		Sup::Pages::ChatMediaPage::Show(L"status@broadcast", r.msgId);
	}
	else if (r.type == sup::data::MsgType::Video && here)
	{
		sup::data::MediaRow media;
		media.id = r.msgId;
		media.path = r.mediaPath;
		media.type = sup::data::MsgType::Video;
		media.state = sup::data::MediaState::Done;
		MediaActions::Open(media);
	}
	else if (r.type == sup::data::MsgType::Image || r.type == sup::data::MsgType::Video)
	{
		AppHost::Current().Client().DownloadMedia(r.msgId);
	}
}

void StatusGrid::OnSizeChanged(Object^ sender, SizeChangedEventArgs^ e)
{
	(void) sender;
	auto panel = dynamic_cast<ItemsWrapGrid^>(Tiles->ItemsPanelRoot);
	if (e->NewSize.Width <= 0)
	{
		return;
	}
	// Three squares across: the page's margin at the sides, the gap between.
	const double side = std::floor((e->NewSize.Width - 2 * kSide - 2 * kGap) / 3);
	if (side == _side)
	{
		return;
	}
	_side = side;
	if (panel != nullptr)
	{
		panel->ItemWidth = side + kGap;
		panel->ItemHeight = side + kGap;
	}
	Show();
}

void StatusGrid::PostPhoto()
{
	PickerContinuation::Pick(L"status@broadcast", PickerContinuation::Picture);
}

void StatusGrid::PostText()
{
	Localizer &loc = AppHost::Current().Localizer();
	auto box = ref new TextBox();
	box->PlaceholderText = loc.Get(L"TypeAStatusTooltip");
	box->TextWrapping = TextWrapping::Wrap;
	box->AcceptsReturn = true;
	box->MaxLength = 700;
	auto dialog = ref new ContentDialog();
	dialog->Title = loc.Get(L"MyStatusV3Title");
	dialog->Content = box;
	dialog->PrimaryButtonText = loc.Get(L"Send");
	dialog->SecondaryButtonText = loc.Get(L"Cancel");
	concurrency::create_task(dialog->ShowAsync()).then([box](concurrency::task<ContentDialogResult> t)
	{
		try
		{
			if (t.get() != ContentDialogResult::Primary || box->Text->IsEmpty())
			{
				return;
			}
		}
		catch (Exception^)
		{
			return;
		}
		AppHost::Current().Client().PostStatus(sup::data::utf8(box->Text->Data(), box->Text->Length()),
			[](const sup::wire::Reply &reply)
		{
			if (!reply.ok())
			{
				auto failed = ref new Windows::UI::Popups::MessageDialog(Str(reply.error));
				concurrency::create_task(failed->ShowAsync()).then([](concurrency::task<Windows::UI::Popups::IUICommand^> shown)
				{
					try
					{
						shown.get();
					}
					catch (Exception^)
					{
					}
				});
			}
		});
	}, concurrency::task_continuation_context::use_current());
}
