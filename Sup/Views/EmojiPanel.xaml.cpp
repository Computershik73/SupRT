//
// EmojiPanel.xaml.cpp
//

#include "pch.h"
#include "Views\EmojiPanel.xaml.h"
#include "Data\emoji.h"
#include "Services\AppHost.h"
#include "Services\StickerCache.h"
#include "Controls\Messages\MessageMedia.h"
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
	: _category(-1)
{
	InitializeComponent();
	WeakReference weak(this);
	// The categories' icons and delete, in equal columns.
	for (int i = 0; i <= kCategories; ++i)
	{
		auto column = ref new ColumnDefinition();
		column->Width = GridLength(1, GridUnitType::Star);
		Tabs->ColumnDefinitions->Append(column);
		auto icon = ref new BitmapIcon();
		icon->UriSource = ref new Uri(ref new String(L"ms-appx:///Assets/Wa/") +
			ref new String(i < kCategories ? kIcons[i] : L"emoji-delete.png"));
		icon->Width = 28.8;
		icon->Height = 28.8;
		auto button = ref new Button();
		button->Style = safe_cast<Windows::UI::Xaml::Style^>(Application::Current->Resources->Lookup(L"WaBareButtonStyle"));
		button->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Stretch;
		button->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Stretch;
		button->Content = icon;
		Grid::SetColumn(button, i);
		const int index = i;
		button->Click += ref new RoutedEventHandler([weak, index](Object^, RoutedEventArgs^)
		{
			EmojiPanel^ self = weak.Resolve<EmojiPanel>();
			if (self == nullptr)
			{
				return;
			}
			if (index == kCategories)
			{
				if (self->Deleted)
				{
					self->Deleted();
				}
				return;
			}
			self->ShowCategory(index);
		});
		Tabs->Children->Append(button);
		if (i < kCategories)
		{
			_icons.push_back(icon);
		}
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
	if (index == kStickers)
	{
		ShowStickers();
		return;
	}
	_shown = index == 0 ? Recent()
		: static_cast<size_t>(index - 1) < g_categories->size() ? (*g_categories)[index - 1] : std::vector<std::wstring>();
	auto cells = ref new Vector<String^>();
	for (size_t i = 0; i < _shown.size(); ++i)
	{
		cells->Append(ref new String(sup::data::emojiFontText(_shown[i]).c_str()));
	}
	Emoji->ItemsSource = cells;
	for (size_t i = 0; i < _icons.size(); ++i)
	{
		_icons[i]->Foreground = Resource(static_cast<int>(i) == index ? L"PhoneAccentBrush" : L"PhoneForegroundBrush");
	}
}

void EmojiPanel::OnEmojiClick(Object^ sender, ItemClickEventArgs^ e)
{
	(void) sender;
	auto cells = dynamic_cast<Windows::Foundation::Collections::IVector<String^>^>(Emoji->ItemsSource);
	String^ cell = dynamic_cast<String^>(e->ClickedItem);
	unsigned index = 0;
	if (cells == nullptr || cell == nullptr || !cells->IndexOf(cell, &index) || index >= _shown.size())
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
