//
// ProbePage.xaml.cpp
//

#include "pch.h"
#include "Pages\ProbePage.xaml.h"
#include "Controls\Motion.h"
#include "Controls\Overlay.h"

using namespace Sup::Pages;
using namespace Sup::Controls;

using namespace Platform;
using namespace Platform::Collections;
using namespace Windows::Foundation;
using namespace Windows::Graphics::Display;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Documents;
using namespace Windows::UI::Xaml::Input;
using namespace Windows::UI::Xaml::Media;

namespace
{
	// Ёж, 😀 (2010), 🥰 (2018), 🫠 (2021), 👍🏽 (skin tone), 👨‍👩‍👧 (ZWJ),
	// 🇷🇺 (flag), 1️⃣ (keycap), ❤ (text), ❤️ (emoji), 🏳️‍🌈 (ZWJ + VS16),
	// 🤦‍♂️ (ZWJ with U+2642, which Segoe WP has).
	const wchar_t kSample[] =
		L"\x0401\x0436 \U0001F600 \U0001F970 \U0001FAE0 \U0001F44D\U0001F3FD "
		L"\U0001F468\x200D\U0001F469\x200D\U0001F467 \U0001F1F7\U0001F1FA 1\xFE0F\x20E3 "
		L"\x2764 \x2764\xFE0F \U0001F3F3\xFE0F\x200D\U0001F308 \U0001F926\x200D\x2642\xFE0F";

	// The same sample cut by hand into text and emoji: the emoji runs (odd
	// pieces) get the emoji font alone, so no character of a sequence falls
	// back to Segoe WP (it has U+2642, maybe U+FE0F) and splits the run - the
	// suspected cause of the rainbow flag coming apart.
	const wchar_t *const kPieces[] = {
		L"\x0401\x0436 ", L"\U0001F600", L" ", L"\U0001F970", L" ", L"\U0001FAE0", L" ", L"\U0001F44D\U0001F3FD", L" ",
		L"\U0001F468\x200D\U0001F469\x200D\U0001F467", L" ", L"\U0001F1F7\U0001F1FA", L" ", L"1\xFE0F\x20E3", L" ",
		L"\x2764", L" ", L"\x2764\xFE0F", L" ", L"\U0001F3F3\xFE0F\x200D\U0001F308", L" ",
		L"\U0001F926\x200D\x2642\xFE0F", L" end"
	};

	const wchar_t kSentence[] = L"Lorem ipsum dolor sit amet, consectetur adipiscing elit. ";

	String^ Message(int number)
	{
		std::wstring text = L"#" + std::to_wstring(number) + L" ";
		const int sentences = (number % 6 + 6) % 6 + 1;
		for (int i = 0; i < sentences; ++i)
		{
			text += kSentence;
		}
		return ref new String(text.c_str());
	}

	AppBarButton^ MakeButton(String^ label, IconElement^ icon, std::function<void()> click)
	{
		auto button = ref new AppBarButton();
		button->Label = label;
		button->Icon = icon;
		button->Click += ref new RoutedEventHandler([click](Object^, RoutedEventArgs^)
		{
			click();
		});
		return button;
	}

	IconElement^ MakeSymbol(Windows::UI::Xaml::Controls::Symbol symbol)
	{
		auto icon = ref new SymbolIcon();
		icon->Symbol = symbol;
		return icon;
	}
}

ProbePage::ProbePage()
	: _s1Newest(300), _s1Oldest(-1), _s4Inline(true), _frames(0), _attached(false)
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	FillS1();
	FillS2();
	FillS4();

	WeakReference weak(this);
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (ProbePage^ self = weak.Resolve<ProbePage>())
		{
			self->Attach();
		}
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (ProbePage^ self = weak.Resolve<ProbePage>())
		{
			self->Detach();
		}
	});
	Tabs->SelectionChanged += ref new SelectionChangedEventHandler([weak](Object^, SelectionChangedEventArgs^)
	{
		if (ProbePage^ self = weak.Resolve<ProbePage>())
		{
			self->ShowAppBar();
		}
	});
	S1List->ContainerContentChanging +=
		ref new TypedEventHandler<ListViewBase^, ContainerContentChangingEventArgs^>(this, &ProbePage::OnS1Changing);
	S4List->ContainerContentChanging +=
		ref new TypedEventHandler<ListViewBase^, ContainerContentChangingEventArgs^>(this, &ProbePage::OnS4Changing);
}

void ProbePage::Attach()
{
	if (_attached)
	{
		return;
	}
	_attached = true;
	WeakReference weak(this);
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		if (Sup::Controls::Overlay::Any())
		{
			return;  // a layer is up (Controls/Overlay): its Back
		}
		ProbePage^ self = weak.Resolve<ProbePage>();
		if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
		{
			args->Handled = true;
			self->Frame->GoBack();
		}
	});
	_renderToken = CompositionTarget::Rendering += ref new EventHandler<Object^>([weak](Object^, Object^)
	{
		if (ProbePage^ self = weak.Resolve<ProbePage>())
		{
			++self->_frames;
		}
	});
	_fpsTimer = ref new DispatcherTimer();
	TimeSpan second;
	second.Duration = 10000000;
	_fpsTimer->Interval = second;
	_fpsTimer->Tick += ref new EventHandler<Object^>([weak](Object^, Object^)
	{
		if (ProbePage^ self = weak.Resolve<ProbePage>())
		{
			self->FpsText->Text = L"frames/s: " + self->_frames.ToString();
			self->_frames = 0;
		}
	});
	_fpsTimer->Start();

	// The list's ScrollViewer exists once its template is applied.
	_s1Scroller = dynamic_cast<ScrollViewer^>(Motion::TemplatePart(S1List, L"ScrollViewer"));
	if (_s1Scroller != nullptr)
	{
		_s1ViewToken = _s1Scroller->ViewChanged += ref new EventHandler<ScrollViewerViewChangedEventArgs^>(
			[weak](Object^, ScrollViewerViewChangedEventArgs^)
		{
			if (ProbePage^ self = weak.Resolve<ProbePage>())
			{
				self->OnS1ViewChanged();
			}
		});
	}
	ShowS1Info();
	ShowS3();
	ShowAppBar();
}

void ProbePage::Detach()
{
	if (!_attached)
	{
		return;
	}
	_attached = false;
	HardwareButtons::BackPressed -= _backToken;
	CompositionTarget::Rendering -= _renderToken;
	_fpsTimer->Stop();
	_fpsTimer = nullptr;
	if (_s1Scroller != nullptr)
	{
		_s1Scroller->ViewChanged -= _s1ViewToken;
		_s1Scroller = nullptr;
	}
}

void ProbePage::ShowAppBar()
{
	// One bar for good, its commands changed: a Page.BottomAppBar replaced
	// while the page comes on screen hides the app bar (MainPage.xaml.h).
	auto bar = dynamic_cast<CommandBar^>(BottomAppBar);
	if (bar == nullptr)
	{
		bar = ref new CommandBar();
		BottomAppBar = bar;
	}
	bar->PrimaryCommands->Clear();
	bar->ClosedDisplayMode = AppBarClosedDisplayMode::Compact;
	WeakReference weak(this);
	switch (Tabs->SelectedIndex)
	{
	case 0:
		bar->PrimaryCommands->Append(MakeButton(L"new", MakeSymbol(Windows::UI::Xaml::Controls::Symbol::Add), [weak]()
		{
			if (ProbePage^ self = weak.Resolve<ProbePage>())
			{
				self->_s1Items->InsertAt(0, Message(self->_s1Newest++));
			}
		}));
		bar->PrimaryCommands->Append(MakeButton(L"older x20", MakeSymbol(Windows::UI::Xaml::Controls::Symbol::Upload), [weak]()
		{
			if (ProbePage^ self = weak.Resolve<ProbePage>())
			{
				for (int i = 0; i < 20; ++i)
				{
					self->_s1Items->Append(Message(self->_s1Oldest--));
				}
			}
		}));
		bar->PrimaryCommands->Append(MakeButton(L"select", MakeSymbol(Windows::UI::Xaml::Controls::Symbol::List), [weak]()
		{
			if (ProbePage^ self = weak.Resolve<ProbePage>())
			{
				self->S1List->SelectionMode = self->S1List->SelectionMode == ListViewSelectionMode::Multiple
					? ListViewSelectionMode::None : ListViewSelectionMode::Multiple;
			}
		}));
		break;
	case 2:
	{
		auto bitmap = ref new BitmapIcon();
		bitmap->UriSource = ref new Uri(L"ms-appx:///Assets/Wa/search.png");
		bar->PrimaryCommands->Append(MakeButton(L"bitmap", bitmap, []() {}));
		bar->PrimaryCommands->Append(MakeButton(L"symbol", MakeSymbol(Windows::UI::Xaml::Controls::Symbol::Find), []() {}));
		break;
	}
	case 3:
		bar->PrimaryCommands->Append(MakeButton(L"mode", MakeSymbol(Windows::UI::Xaml::Controls::Symbol::Switch), [weak]()
		{
			if (ProbePage^ self = weak.Resolve<ProbePage>())
			{
				self->_s4Inline = !self->_s4Inline;
				self->FillS4();
			}
		}));
		break;
	default:
		bar->ClosedDisplayMode = AppBarClosedDisplayMode::Minimal;  // nothing to offer
		break;
	}
}

void ProbePage::FillS1()
{
	_s1Items = ref new Vector<String^>();
	for (int i = _s1Newest - 1; i >= 0; --i)
	{
		_s1Items->Append(Message(i));  // newest first: index 0 is the bottom
	}
	S1List->ItemsSource = _s1Items;
}

void ProbePage::OnS1Changing(ListViewBase^ sender, ContainerContentChangingEventArgs^ args)
{
	(void) sender;
	Primitives::SelectorItem^ container = args->ItemContainer;
	if (container->RenderTransform == nullptr || dynamic_cast<ScaleTransform^>(container->RenderTransform) == nullptr)
	{
		auto flip = ref new ScaleTransform();
		flip->ScaleY = -1;
		container->RenderTransform = flip;
	}
	if (args->InRecycleQueue)
	{
		return;
	}
	// Even numbers on the left, odd on the right, as two people talking.
	String^ text = dynamic_cast<String^>(args->Item);
	const int number = text != nullptr && text->Length() > 1 ? _wtoi(text->Data() + 1) : 0;
	container->HorizontalContentAlignment = number % 2 == 0
		? Windows::UI::Xaml::HorizontalAlignment::Left : Windows::UI::Xaml::HorizontalAlignment::Right;
}

void ProbePage::OnS1Holding(Object^ sender, HoldingRoutedEventArgs^ e)
{
	// Each Holding state on screen: whether the event reaches a bubble at all
	// under the list's and the container's flips.
	S1Info->Text = L"holding " + static_cast<int>(e->HoldingState).ToString() + L" / " + S1Info->Text;
	if (e->HoldingState != Windows::UI::Input::HoldingState::Started)
	{
		return;
	}
	auto menu = ref new MenuFlyout();
	const wchar_t *labels[] = { L"copy", L"forward", L"delete" };
	for (int i = 0; i < 3; ++i)
	{
		auto item = ref new MenuFlyoutItem();
		item->Text = ref new String(labels[i]);
		menu->Items->Append(item);
	}
	menu->ShowAt(safe_cast<FrameworkElement^>(sender));
	e->Handled = true;
}

void ProbePage::OnS1RightTapped(Object^ sender, RightTappedRoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	S1Info->Text = L"righttapped / " + S1Info->Text;
}

void ProbePage::OnS1Pressed(Object^ sender, PointerRoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	S1Info->Text = L"pressed / " + S1Info->Text;
}

void ProbePage::OnS1ViewChanged()
{
	// At the bottom (offset 0 of the inverted list) the newest stays in view;
	// away from it what is read stays put (spec UI §6.1).
	auto panel = dynamic_cast<ItemsStackPanel^>(S1List->ItemsPanelRoot);
	if (panel != nullptr && _s1Scroller != nullptr)
	{
		panel->ItemsUpdatingScrollMode = _s1Scroller->VerticalOffset <= 1
			? ItemsUpdatingScrollMode::KeepScrollOffset : ItemsUpdatingScrollMode::KeepItemsInView;
	}
	ShowS1Info();
}

void ProbePage::ShowS1Info()
{
	auto panel = dynamic_cast<ItemsStackPanel^>(S1List->ItemsPanelRoot);
	String^ mode = panel == nullptr ? L"?"
		: panel->ItemsUpdatingScrollMode == ItemsUpdatingScrollMode::KeepScrollOffset ? L"KeepScrollOffset"
		: panel->ItemsUpdatingScrollMode == ItemsUpdatingScrollMode::KeepItemsInView ? L"KeepItemsInView" : L"other";
	const double offset = _s1Scroller != nullptr ? _s1Scroller->VerticalOffset : -1;
	S1Info->Text = mode + L" " + static_cast<int>(offset).ToString();
}

void ProbePage::FillS2()
{
	String^ sample = ref new String(kSample);
	S2Block->Text = sample;
	auto run = ref new Run();
	run->Text = sample;
	auto paragraph = ref new Paragraph();
	paragraph->Inlines->Append(run);
	S2Rich->Blocks->Append(paragraph);
	auto pieces = ref new Paragraph();
	auto emojiFont = safe_cast<Windows::UI::Xaml::Media::FontFamily^>(Resources->Lookup(L"ProbeEmojiOnlyFont"));
	for (size_t i = 0; i < _countof(kPieces); ++i)
	{
		auto piece = ref new Run();
		piece->Text = ref new String(kPieces[i]);
		if (i % 2 == 1)
		{
			piece->FontFamily = emojiFont;
		}
		pieces->Inlines->Append(piece);
	}
	S2Runs->Blocks->Append(pieces);
	S2Box->Text = sample;
	S2System->Text = sample;
	S2Large->Text = sample;
	auto rows = ref new Vector<String^>();
	for (int i = 0; i < 500; ++i)
	{
		rows->Append(i.ToString() + L" " + sample);
	}
	S2List->ItemsSource = rows;
}

void ProbePage::OnS2LargeTapped(Object^ sender, TappedRoutedEventArgs^ e)
{
	// The large line fills a WVGA screen: tapped away, the 500 rows below get room to scroll.
	(void) sender;
	(void) e;
	S2Large->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
}

void ProbePage::ShowS3()
{
	// MRT's own Scale qualifier, not DisplayInformation::ResolutionScale: the
	// SDK marks that one "not supported on Windows Phone" (C4973).
	DisplayInformation^ display = DisplayInformation::GetForCurrentView();
	String^ scale = Windows::ApplicationModel::Resources::Core::ResourceContext::GetForCurrentView()
		->QualifierValues->Lookup(L"Scale");
	S3Info->Text = L"RawPixelsPerViewPixel " + display->RawPixelsPerViewPixel.ToString()
		+ L"\nMRT Scale " + scale
		+ L"\nLogicalDpi " + display->LogicalDpi.ToString()
		+ L"\nwidth " + Window::Current->Bounds.Width.ToString();
}

void ProbePage::FillS4()
{
	auto rows = ref new Vector<String^>();
	for (int i = 0; i < 500; ++i)
	{
		rows->Append(Message(i));
	}
	S4List->ItemsSource = rows;
	S4Info->Text = _s4Inline ? L"InlineUIContainer" : L"spaces";
}

void ProbePage::OnS4Changing(ListViewBase^ sender, ContainerContentChangingEventArgs^ args)
{
	(void) sender;
	if (args->InRecycleQueue)
	{
		return;
	}
	auto border = dynamic_cast<Border^>(args->ItemContainer->ContentTemplateRoot);
	auto text = border != nullptr ? dynamic_cast<RichTextBlock^>(border->Child) : nullptr;
	if (text == nullptr)
	{
		return;
	}
	auto run = ref new Run();
	run->Text = safe_cast<String^>(args->Item);
	auto paragraph = ref new Paragraph();
	paragraph->Inlines->Append(run);
	if (_s4Inline)
	{
		auto room = ref new Border();
		room->Width = 60;
		room->Height = 1;
		auto container = ref new InlineUIContainer();
		container->Child = room;
		paragraph->Inlines->Append(container);
	}
	else
	{
		auto spaces = ref new Run();
		spaces->Text = L"            ";
		paragraph->Inlines->Append(spaces);
	}
	text->Blocks->Clear();
	text->Blocks->Append(paragraph);
	args->Handled = true;
}
