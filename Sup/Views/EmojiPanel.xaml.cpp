//
// EmojiPanel.xaml.cpp
//

#include "pch.h"
#include "Views\EmojiPanel.xaml.h"
#include "Data\emoji.h"
#include "Services\AppHost.h"
#include "Services\StickerCache.h"
#include "Controls\Messages\MessageMedia.h"
#include "Controls\Motion.h"
#include "Data\queries.h"

#include <algorithm>
#include <memory>

using namespace Sup::Views;

using namespace concurrency;
using namespace Platform;
using namespace Platform::Collections;
using namespace Windows::Data::Json;
using namespace Windows::Foundation;
using namespace Windows::Storage;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media;

namespace
{
	typedef std::vector<std::vector<std::wstring> > Categories;

	// WhatsApp's list, read once; UI thread only, like the panels.
	std::shared_ptr<Categories> g_categories;
	bool g_loading = false;
	std::vector<std::function<void()> > g_waiting;

	const size_t kRecent = 32;
	const wchar_t *const kIcons[] = {
		L"emoji-recent.png", L"emoji-people.png", L"emoji-nature.png", L"emoji-activity.png", L"emoji-food.png",
		L"emoji-travel.png", L"emoji-objects.png", L"emoji-symbols.png", L"emoji-flags.png", L"inline-sticker.png"
	};
	const int kCategories = sizeof(kIcons) / sizeof(kIcons[0]);  // recent, WhatsApp's eight, stickers
	const int kStickers = kCategories - 1;
	const int kStickerCount = 60;
	const double kCell = 48;       // an emoji's square
	const double kTabWidth = 54.4; // a category's button, 51.2 high (EmojiPanel.xaml)

	void Load(std::function<void()> done)
	{
		if (g_categories != nullptr)
		{
			done();
			return;
		}
		g_waiting.push_back(done);
		if (g_loading)
		{
			return;
		}
		g_loading = true;
		auto ui = task_continuation_context::use_current();
		create_task(StorageFile::GetFileFromApplicationUriAsync(ref new Uri(L"ms-appx:///Assets/Wa/emoji_picker_model.json")))
			.then([](StorageFile^ file)
		{
			return FileIO::ReadTextAsync(file);
		}).then([](String^ text)
		{
			auto categories = std::make_shared<Categories>();
			JsonArray^ list = JsonArray::Parse(text);
			for (unsigned i = 0; i < list->Size; ++i)
			{
				JsonArray^ values = list->GetObjectAt(i)->GetNamedArray(L"values");
				std::vector<std::wstring> emoji;
				emoji.reserve(values->Size);
				for (unsigned k = 0; k < values->Size; ++k)
				{
					String^ e = values->GetStringAt(k);
					emoji.push_back(std::wstring(e->Data(), e->Length()));
				}
				categories->push_back(emoji);
			}
			return categories;
		}, task_continuation_context::use_arbitrary()).then([](task<std::shared_ptr<Categories> > t)
		{
			try
			{
				g_categories = t.get();
			}
			catch (...)
			{
				OutputDebugStringW(L"EmojiPanel: emoji_picker_model.json not read\n");
				g_categories = std::make_shared<Categories>();
			}
			g_loading = false;
			std::vector<std::function<void()> > waiting;
			waiting.swap(g_waiting);
			for (size_t i = 0; i < waiting.size(); ++i)
			{
				waiting[i]();
			}
		}, ui);
	}

	std::vector<std::wstring> Recent()
	{
		String^ lines = Sup::Services::AppHost::Current().Settings().RecentEmoji();
		std::vector<std::wstring> out;
		std::wstring all(lines->Data(), lines->Length());
		for (size_t start = 0; start < all.size();)
		{
			size_t end = all.find(L'\n', start);
			if (end == std::wstring::npos)
			{
				end = all.size();
			}
			if (end > start)
			{
				out.push_back(all.substr(start, end - start));
			}
			start = end + 1;
		}
		return out;
	}

	Brush^ Resource(const wchar_t *key)
	{
		return safe_cast<Brush^>(Application::Current->Resources->Lookup(ref new String(key)));
	}
}

EmojiPanel::EmojiPanel()
	: _category(-1), _columns(1)
{
	InitializeComponent();
	WeakReference weak(this);
	_rowHandler = ref new TypedEventHandler<ListViewBase^, ContainerContentChangingEventArgs^>(this, &EmojiPanel::OnRowChanging);
	Emoji->ContainerContentChanging += _rowHandler;
	// The categories' icons, in a strip that scrolls sideways.
	for (int i = 0; i < kCategories; ++i)
	{
		auto icon = ref new BitmapIcon();
		icon->UriSource = ref new Uri(ref new String(L"ms-appx:///Assets/Wa/") + ref new String(kIcons[i]));
		icon->Width = 32;
		icon->Height = 32;
		auto button = ref new Button();
		button->Style = safe_cast<Windows::UI::Xaml::Style^>(Application::Current->Resources->Lookup(L"WaBareButtonStyle"));
		button->Width = kTabWidth;
		button->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Stretch;
		button->IsTabStop = false;  // the keyboard's focus is the page's
		button->Content = icon;
		const int index = i;
		button->Click += ref new RoutedEventHandler([weak, index](Object^, RoutedEventArgs^)
		{
			if (EmojiPanel^ self = weak.Resolve<EmojiPanel>())
			{
				self->ShowCategory(index);
			}
		});
		Tabs->Children->Append(button);
		_icons.push_back(icon);
	}
	Load([weak]()
	{
		if (EmojiPanel^ self = weak.Resolve<EmojiPanel>())
		{
			// 2.16 opened on recent when there were any, else on people.
			self->ShowCategory(Recent().empty() ? 1 : 0);
		}
	});
}

void EmojiPanel::OnDelete(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (Deleted)
	{
		Deleted();
	}
}

void EmojiPanel::ShowCategory(int index)
{
	if (g_categories == nullptr || index < 0 || index >= kCategories)
	{
		return;
	}
	_category = index;
	Emoji->Visibility = index == kStickers ? Windows::UI::Xaml::Visibility::Collapsed : Windows::UI::Xaml::Visibility::Visible;
	Stickers->Visibility = index == kStickers ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	for (size_t i = 0; i < _icons.size(); ++i)
	{
		_icons[i]->Foreground = Resource(static_cast<int>(i) == index ? L"PhoneAccentBrush" : L"PhoneForegroundBrush");
	}
	// The line slides to the tab (the end value first, then the board: probes D3, D4).
	const double from = UnderlineMove->X, to = index * kTabWidth;
	UnderlineMove->X = to;
	if (from != to)
	{
		auto board = ref new Windows::UI::Xaml::Media::Animation::Storyboard();
		Sup::Controls::Motion::AddSlide(board, UnderlineMove, L"X", from, to, 0, 0.25);
		Sup::Controls::Motion::Begin(board);
	}
	if (index == kStickers)
	{
		ShowStickers();
		return;
	}
	_shown = index == 0 ? Recent()
		: static_cast<size_t>(index - 1) < g_categories->size() ? (*g_categories)[index - 1] : std::vector<std::wstring>();
	// As many cells as the page's width takes, the rows in its middle. The
	// panel is as wide as the page (its own width is none before its first layout).
	const double width = ActualWidth > 0 ? ActualWidth : Window::Current->Bounds.Width;
	_columns = (std::max)(1, static_cast<int>(width / kCell));
	Emoji->Padding = Thickness((width - _columns * kCell) / 2, 4.8, 0, 0);
	// One item a row; what it shows is told by its index (OnRowChanging).
	auto rows = ref new Vector<Object^>();
	for (size_t i = 0; i < _shown.size(); i += _columns)
	{
		rows->Append(static_cast<int>(i / _columns));
	}
	Emoji->ItemsSource = rows;
}

// A row comes into sight (or its container is used again): its cells are made
// once and emptied now; their emoji are set in the next phase - a colour glyph
// is the cost here, and rows that only fly past in a flick never draw theirs.
void EmojiPanel::OnRowChanging(ListViewBase^ sender, ContainerContentChangingEventArgs^ args)
{
	(void) sender;
	auto row = dynamic_cast<StackPanel^>(args->ItemContainer->ContentTemplateRoot);
	if (row == nullptr || args->InRecycleQueue)
	{
		return;
	}
	const unsigned first = static_cast<unsigned>(args->ItemIndex) * _columns;
	if (args->Phase == 0)
	{
		while (row->Children->Size < static_cast<unsigned>(_columns))
		{
			auto cell = ref new TextBlock();
			cell->FontFamily = safe_cast<Windows::UI::Xaml::Media::FontFamily^>(Application::Current->Resources->Lookup(L"WaEmojiFontFamily"));
			cell->FontSize = 28.8;
			cell->Width = kCell;
			cell->Height = kCell;
			cell->TextAlignment = TextAlignment::Center;
			cell->Padding = Thickness(0, 6.4, 0, 0);
			cell->IsHitTestVisible = false;  // the row takes the tap
			row->Children->Append(cell);
		}
		for (unsigned i = 0; i < row->Children->Size; ++i)
		{
			safe_cast<TextBlock^>(row->Children->GetAt(i))->Text = L"";
		}
		row->Tag = args->ItemIndex;  // which row: OnRowTapped
		args->Handled = true;
		args->RegisterUpdateCallback(_rowHandler);
		return;
	}
	for (unsigned i = 0; i < row->Children->Size && first + i < _shown.size(); ++i)
	{
		safe_cast<TextBlock^>(row->Children->GetAt(i))->Text = ref new String(sup::data::emojiFontText(_shown[first + i]).c_str());
	}
}

// The cell under the finger tinted: the panel's one mark moved under it.
void EmojiPanel::OnRowPressed(Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e)
{
	auto row = safe_cast<StackPanel^>(sender);
	const int column = static_cast<int>(e->GetCurrentPoint(row)->Position.X / kCell);
	auto number = dynamic_cast<Platform::IBox<int>^>(row->Tag);
	if (number == nullptr || column < 0 || column >= _columns
		|| static_cast<size_t>(number->Value) * _columns + column >= _shown.size())
	{
		return;  // past the category's last emoji
	}
	const Point at = row->TransformToVisual(safe_cast<UIElement^>(PressMark->Parent))->TransformPoint(Point(
		static_cast<float>(column * kCell), 0));
	auto shift = safe_cast<TranslateTransform^>(PressMark->RenderTransform);
	shift->X = at.X;
	shift->Y = at.Y;
	PressMark->Visibility = Windows::UI::Xaml::Visibility::Visible;
}

// Lifted, gone out of the row, or taken by the list for a scroll.
void EmojiPanel::OnRowLifted(Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	PressMark->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
}

void EmojiPanel::OnRowTapped(Object^ sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e)
{
	auto row = safe_cast<StackPanel^>(sender);
	auto number = dynamic_cast<Platform::IBox<int>^>(row->Tag);
	const int column = static_cast<int>(e->GetPosition(row).X / kCell);
	if (number == nullptr || column < 0 || column >= _columns)
	{
		return;
	}
	const size_t index = static_cast<size_t>(number->Value) * _columns + column;
	if (index >= _shown.size() || static_cast<unsigned>(column) >= row->Children->Size)
	{
		return;
	}
	const std::wstring emoji = _shown[index];
	RememberRecent(emoji);
	if (Picked)
	{
		Picked(ref new String(emoji.c_str()));
	}
}

void EmojiPanel::RememberRecent(const std::wstring &emoji)
{
	std::vector<std::wstring> recent = Recent();
	recent.erase(std::remove(recent.begin(), recent.end(), emoji), recent.end());
	recent.insert(recent.begin(), emoji);
	if (recent.size() > kRecent)
	{
		recent.resize(kRecent);
	}
	std::wstring lines;
	for (size_t i = 0; i < recent.size(); ++i)
	{
		lines += (i ? L"\n" : L"") + recent[i];
	}
	Sup::Services::AppHost::Current().Settings().SetRecentEmoji(ref new String(lines.c_str()));
}

void EmojiPanel::ShowStickers()
{
	WeakReference weak(this);
	Sup::Services::AppHost::Current().Reader().run(sup::data::newJobToken(), [weak](sqlite3 *db) -> std::function<void()>
	{
		std::vector<std::string> paths;
		std::string error;
		if (!sup::data::readStickers(db, kStickerCount, &paths, &error))
		{
			OutputDebugStringA(("EmojiPanel: " + error + "\n").c_str());
			return std::function<void()>();
		}
		return [weak, paths]()
		{
			EmojiPanel^ self = weak.Resolve<EmojiPanel>();
			if (self == nullptr || (self->Stickers->Items->Size > 0 && self->_stickers == paths))
			{
				return;
			}
			self->_stickers = paths;
			self->Stickers->Items->Clear();
			auto plus = ref new TextBlock();  // the first tile: a sticker of one's own (StickerNew)
			plus->Text = L"+";
			plus->FontSize = 44.8;
			plus->Width = 76.8;
			plus->Height = 76.8;
			plus->TextAlignment = TextAlignment::Center;
			plus->Margin = Thickness(0, 0, 4.8, 4.8);
			self->Stickers->Items->Append(plus);
			const double scale = Windows::Graphics::Display::DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel;
			for (size_t i = 0; i < paths.size(); ++i)
			{
				auto image = ref new Image();
				image->Width = 76.8;
				image->Height = 76.8;
				image->Margin = Thickness(0, 0, 4.8, 4.8);
				self->Stickers->Items->Append(image);
				Sup::Services::StickerCache::Png(paths[i], [image, scale](const std::string &png)
				{
					String^ uri = !png.empty() ? Sup::Controls::LocalUri(png) : nullptr;
					if (uri != nullptr)
					{
						Sup::Controls::DecodePicture(uri, static_cast<int>(76.8 * scale + 0.5),
							[image](Windows::UI::Xaml::Media::ImageSource^ source) { image->Source = source; });
					}
				});
			}
		};
	}, []() {});
}

void EmojiPanel::OnStickerClick(Object^ sender, ItemClickEventArgs^ e)
{
	(void) sender;
	unsigned index = 0;
	if (!Stickers->Items->IndexOf(e->ClickedItem, &index) || index > _stickers.size())
	{
		return;
	}
	if (index == 0)  // "+"
	{
		if (StickerNew)
		{
			StickerNew();
		}
	}
	else if (StickerPicked)
	{
		StickerPicked(_stickers[index - 1]);
	}
}
