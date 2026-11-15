//
// ChatInfoPage.xaml.cpp
//

#include "pch.h"
#include "Pages\ChatInfoPage.xaml.h"
#include "Pages\ChatMediaPage.xaml.h"
#include "Pages\MediaListPage.xaml.h"
#include "App.xaml.h"
#include "Controls\BarRoom.h"
#include "Controls\InfoField.h"
#include "Controls\Motion.h"
#include "Controls\Messages\MessageMedia.h"

#include <algorithm>
#include <limits>
#include "Pages\ChatPage.xaml.h"
#include "Pages\RecipientPickerPage.xaml.h"
#include "Data\calllog.h"
#include "Data\phonematch.h"
#include "Data\queries.h"
#include "Data\utf.h"
#include "Services\AppHost.h"
#include "Services\BookFooter.h"
#include "Services\CardSharing.h"
#include "Services\MediaActions.h"
#include "ViewModels\CallLogModel.h"
#include "ViewModels\ContactItem.h"
#include "Views\ChatListPanel.xaml.h"

using namespace Sup::Pages;
using namespace Sup::Services;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Platform::Collections;
using namespace Windows::Foundation;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
	String^ Str(const std::string &s)
	{
		const std::wstring w = sup::data::utf16(s);
		return ref new String(w.c_str(), static_cast<unsigned>(w.size()));
	}

	Windows::UI::Xaml::Visibility Shown(bool shown)
	{
		return shown ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	}

	const int kCallLogRows = 10;   // a person's last calls under their info
	const unsigned kCallsShown = 3;  // of them at once; the rest unrolled by the head's ring
	const double kRing = 44.8;       // an action's ring (ChatInfoPage.xaml)
	const double kHeroName = 40;     // the mock-up's .hero .big, 25px
	const double kHeroShape = 0.704; // its .hero: 176 high on a 250 wide phone - with no picture of their own
	const double kCompactName = 28.8;
	// The picture stays behind at this share of the scroll (spec §6.4, probe D1:
	// from ViewChanging); 0 - none, should it tremble on an 8.1 phone.
	const double kParallax = 0.5;
}

namespace
{
	// ChatPage's header, where the picture and the name fly from (Morph);
	// UI thread only.
	struct MorphFrom
	{
		bool armed;
		Rect picture, title;
		Size page;                   // the chat page's, which its picture (the backdrop) shows
		Platform::String^ name;      // the title's text: the hero's name is laid out before the model's
		double nameSize;             // the title's font size, which the hero's name shrinks to
		Windows::UI::Xaml::Media::ImageSource^ image;
		Platform::String^ subtitle;  // who is online, as the chat's header said
	};
	MorphFrom g_morph = { false };

	// The page the frame keeps while a page opened from it shows (OnNavigatingFrom).
	WeakReference g_kept;

	// WhatsApp's default picture (ShowHero's, the chat header's): from the package.
	bool IsDefaultPicture(Windows::UI::Xaml::Media::ImageSource^ source)
	{
		auto bitmap = dynamic_cast<Windows::UI::Xaml::Media::Imaging::BitmapImage^>(source);
		return bitmap != nullptr && bitmap->UriSource != nullptr && bitmap->UriSource->SchemeName == L"ms-appx";
	}

	Rect InWindow(FrameworkElement^ e)
	{
		return e->TransformToVisual(nullptr)->TransformBounds(Rect(0, 0, static_cast<float>(e->ActualWidth),
			static_cast<float>(e->ActualHeight)));
	}

	Windows::UI::Xaml::Media::Animation::DoubleAnimation^ To(DependencyObject^ target, String^ property, double from,
		double to, int delayMs, int ms, double exponent = 5)
	{
		auto a = ref new Windows::UI::Xaml::Media::Animation::DoubleAnimation();
		a->From = from;
		a->To = to;
		TimeSpan d, b;
		d.Duration = ms * 10000LL;
		b.Duration = delayMs * 10000LL;
		a->Duration = Duration(d);
		a->BeginTime = b;
		auto ease = ref new Windows::UI::Xaml::Media::Animation::ExponentialEase();
		ease->EasingMode = Windows::UI::Xaml::Media::Animation::EasingMode::EaseOut;
		ease->Exponent = exponent;
		a->EasingFunction = ease;
		Windows::UI::Xaml::Media::Animation::Storyboard::SetTarget(a, target);
		Windows::UI::Xaml::Media::Animation::Storyboard::SetTargetProperty(a, property);
		return a;
	}
}

void ChatInfoPage::Morph(FrameworkElement^ picture, FrameworkElement^ title, Windows::UI::Xaml::Media::ImageSource^ image,
	String^ subtitle)
{
	g_morph.armed = true;
	g_morph.subtitle = subtitle;
	g_morph.picture = InWindow(picture);
	g_morph.title = InWindow(title);
	g_morph.image = image;
	auto text = dynamic_cast<TextBlock^>(title);
	g_morph.name = text != nullptr ? text->Text : nullptr;
	g_morph.nameSize = text != nullptr ? text->FontSize : kCompactName;
	auto frame = dynamic_cast<Windows::UI::Xaml::Controls::Frame^>(Window::Current->Content);
	auto page = frame != nullptr ? dynamic_cast<FrameworkElement^>(frame->Content) : nullptr;
	g_morph.page = page != nullptr ? Size(static_cast<float>(page->ActualWidth), static_cast<float>(page->ActualHeight))
		: Size(0, 0);
}

void ChatInfoPage::Forget()
{
	if (ChatInfoPage^ kept = g_kept.Resolve<ChatInfoPage>())
	{
		kept->NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;  // out of the frame's cache
	}
	g_kept = WeakReference();
}

ChatInfoPage::ChatInfoPage()
	: _subscription(0), _languageSubscription(0), _chatsSubscription(0), _callsRolling(false), _barMember(false), _morphing(false), _morphed(false), _folded(false), _compact(false),
	_flies(false), _marqueeRoom(0), _nameScale(kCompactName / kHeroName), _arrived(false), _visited(false)
{
	InitializeComponent();
	// Kept by the frame while a page opened from it shows, dropped on the way
	// back and before another info page (OnNavigatingFrom, Forget).
	NavigationCacheMode = Navigation::NavigationCacheMode::Required;
	if (g_morph.armed)
	{
		// The page comes by the header's flight, not by the frame's slide.
		_morphing = true;
		_morphed = true;
		_from = g_morph.picture;
		_fromTitle = g_morph.title;
		_nameScale = g_morph.nameSize / kHeroName;
		Transitions = nullptr;
		HeroPhoto->Source = g_morph.image;
		_presence = g_morph.subtitle;
		g_morph.subtitle = nullptr;
		Body->Opacity = 0;
		HeroShade->Opacity = 0;
		HeroSub->Opacity = 0;
		HeroBack->Background = nullptr;
		// The first frame is the chat page again: its picture, at its size (this
		// page is taller by the chat's bar's room), and - once laid out, at Loaded -
		// the hero's picture and name standing where the header's stood. The
		// name and a line under it are there for that layout; the model's come later.
		g_morph.armed = false;
		g_morph.image = nullptr;
		HeroName->Text = g_morph.name;
		FitName();
		HeroSub->Text = L" ";
		Hero->Opacity = 0;  // until it stands at the header's places (Loaded)
		Windows::UI::Xaml::Media::ImageSource^ under = App::TakeBackdrop();
		if (under != nullptr && g_morph.page.Width > 0)
		{
			Backdrop->Source = under;
			Backdrop->Width = g_morph.page.Width;
			Under->Visibility = Windows::UI::Xaml::Visibility::Visible;
		}
		WeakReference weak(this);
		Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
		{
			ChatInfoPage^ self = weak.Resolve<ChatInfoPage>();
			if (self != nullptr && !self->_arrived)  // once: a kept page is loaded again as it comes back
			{
				self->_arrived = true;
				self->UpdateLayout();
				// The patches, in the picture's own coordinates: a page's picture is
				// its content's, which starts under the status bar as Root does -
				// not at the window's top, where _from is measured from (placed by
				// the window they stood a status bar too low, off the two).
				const Rect root = InWindow(self->Root);
				const Rect spots[] = { self->_from, self->_fromTitle };
				Windows::UI::Xaml::Shapes::Rectangle^ patch[] = { self->PatchPicture, self->PatchTitle };
				for (int i = 0; i < 2; ++i)
				{
					// 2 wider all round: on whole pixels an edge of the picture stayed out.
					Canvas::SetLeft(patch[i], spots[i].X - root.X - 2);
					Canvas::SetTop(patch[i], spots[i].Y - root.Y - 2);
					patch[i]->Width = spots[i].Width + 4;
					patch[i]->Height = spots[i].Height + 4;
				}
				self->MeasureFlight();
				self->Pose(true);
				self->Hero->Opacity = 1;
				// The flight itself once the page's arrival is off the UI thread:
				// begun with it, its first frames - the fastest - were lost.
				self->Dispatcher->RunAsync(Windows::UI::Core::CoreDispatcherPriority::Low,
					ref new Windows::UI::Core::DispatchedHandler([weak]()
				{
					if (ChatInfoPage^ page = weak.Resolve<ChatInfoPage>())
					{
						page->PlayMorph(false);
					}
				}));
			}
		});
	}
}

// The header's picture flies to the hero's middle, growing into it on the
// way, its name to the hero's name (the title's size to 40) - patched out of the chat's
// picture, which fades under them; the rest fades in.
// The place leads and the size follows (the eases differ), so it reads as a
// flight, not as growing out of the corner the header's picture stands in.
// back: the same the other way, then the frame goes back with no turnstile.
// The header's end of the flight as the transforms' values: the whole hero
// shrunk to the header's width around its middle, which stands on the
// header's square's middle; the name at the title's place. Measured with the
// transforms at rest.
void ChatInfoPage::MeasureFlight()
{
	const Rect photo = InWindow(Hero), name = InWindow(HeroName);
	_flies = photo.Width > 0 && _from.Width > 0;
	if (_flies)
	{
		_photoScale = _from.Width / photo.Width;
		_photoX = _from.X + _from.Width / 2 - photo.X - photo.Width / 2;
		_photoY = _from.Y + _from.Height / 2 - photo.Y - photo.Height / 2;
		_nameX = _fromTitle.X - name.X;
		_nameY = _fromTitle.Y - name.Y;
	}
}

// The picture and the name stand at the header's end, or at rest in the hero.
void ChatInfoPage::Pose(bool header)
{
	header = header && _flies;
	HeroPhotoMove->ScaleX = header ? _photoScale : 1;
	HeroPhotoMove->ScaleY = HeroPhotoMove->ScaleX;
	HeroPhotoMove->TranslateX = header ? _photoX : 0;
	HeroPhotoMove->TranslateY = header ? _photoY : 0;
	HeroNameMove->ScaleX = header ? _nameScale : 1;
	HeroNameMove->ScaleY = HeroNameMove->ScaleX;
	HeroNameMove->TranslateX = header ? _nameX : 0;
	HeroNameMove->TranslateY = header ? _nameY : 0;
}

void ChatInfoPage::PlayMorph(bool back)
{
	StopMarquee();  // the flight moves the name by the same transform
	_morphing = true;
	if (back)
	{
		// No bar in flight: the chat's comes back with its page (bars resize no
		// page now - Controls/BarRoom - so nothing waits for it).
		Bar->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
		Sup::Controls::BarRoom::Refit(this);  // the page whole again, as the chat's picture under it is
		HeroBack->Background = nullptr;
		Members->ItemsSource = nullptr;  // the participants go at once; the rest fades
		Under->Visibility = Backdrop->Source != nullptr ? Windows::UI::Xaml::Visibility::Visible
			: Windows::UI::Xaml::Visibility::Collapsed;
		// The picture flies out of the hero: unclipped, the parallax let go.
		HeroBack->Clip = nullptr;
		HeroParallaxMove->Y = 0;
		HeroDim->Opacity = 0;
		MeasureFlight();  // the page may have scrolled a little since
	}
	const int fly = back ? 350 : 450;
	const double place = back ? 2.5 : 5, size = back ? 5 : 2.5;  // the eases' exponents
	auto board = ref new Windows::UI::Xaml::Media::Animation::Storyboard();
	// a: the header's end, b: the hero's; the animation runs from one to the other.
	auto add = [board, back](DependencyObject^ target, String^ property, double header, double hero, int delay, int ms,
		double exponent)
	{
		board->Children->Append(To(target, property, back ? hero : header, back ? header : hero, delay, ms, exponent));
	};
	if (_flies)
	{
		add(HeroPhotoMove, L"ScaleX", _photoScale, 1, 0, fly, size);
		add(HeroPhotoMove, L"ScaleY", _photoScale, 1, 0, fly, size);
		add(HeroPhotoMove, L"TranslateX", _photoX, 0, 0, fly, place);
		add(HeroPhotoMove, L"TranslateY", _photoY, 0, 0, fly, place);
		add(HeroNameMove, L"ScaleX", _nameScale, 1, 0, fly, size);
		add(HeroNameMove, L"ScaleY", _nameScale, 1, 0, fly, size);
		add(HeroNameMove, L"TranslateX", _nameX, 0, 0, fly, place);
		add(HeroNameMove, L"TranslateY", _nameY, 0, 0, fly, place);
	}
	add(UnderCover, L"Opacity", 0, 1, back ? 0 : 60, back ? 220 : 320, 5);
	add(HeroShade, L"Opacity", 0, 1, back ? 0 : 200, back ? 150 : 250, 5);
	add(HeroSub, L"Opacity", 0, 1, back ? 0 : 250, back ? 150 : 250, 5);
	add(Body, L"Opacity", 0, 1, back ? 0 : 250, back ? 150 : 300, 5);
	WeakReference weak(this);
	board->Completed += ref new EventHandler<Object^>([weak, board, back](Object^, Object^)
	{
		ChatInfoPage^ self = weak.Resolve<ChatInfoPage>();
		if (back)
		{
			if (self != nullptr)
			{
				App::GoBackQuietly();  // the chat page as the picture showed it: no step to the eye
			}
			return;
		}
		if (self != nullptr)
		{
			self->Pose(false);
		}
		board->Stop();
		if (self != nullptr)
		{
			self->_morphing = false;
			self->Body->Opacity = 1;
			self->ClipHero();
			if (self->_heldItems != nullptr)
			{
				self->Members->ItemsSource = self->_heldItems;  // held while the hero flew
				self->_heldItems = nullptr;
			}
			self->HeroShade->Opacity = 1;
			self->HeroSub->Opacity = 1;
			self->Under->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
			self->UnderCover->Opacity = 1;  // where the way back starts, while it waits for the bar
			self->ShowBar();  // the page's own, if it has one, once the flight is over
			self->HeroBack->Background = safe_cast<Windows::UI::Xaml::Media::Brush^>(
				Application::Current->Resources->Lookup(L"WaChromeBrush"));
			self->ShowHero();  // the full picture, if it came meanwhile
			self->StartMarquee();
		}
	});
	board->Begin();
}

void ChatInfoPage::OnListSizeChanged(Object^ sender, SizeChangedEventArgs^ e)
{
	(void) sender;
	(void) e;
	FitHero();       // the picture's shape at this width; the picture decoded for it (ShowHero)
	StartMarquee();  // the page's width is known now
	ShowHero();
}

// The hero as the picture is shaped (the user's, 2026-11-15: a square picture
// in the mock-up's 0.704 band was cut to a strip of itself): a square one a
// square across the page, a wide one as wide - never higher than the page is
// wide, nor lower than half of that; WhatsApp's default keeps the mock-up's
// band. The header's picture the page flies in with has the full one's shape,
// so the hero does not change when that comes.
void ChatInfoPage::FitHero()
{
	double shape = kHeroShape;
	auto bitmap = dynamic_cast<Windows::UI::Xaml::Media::Imaging::BitmapSource^>(HeroPhoto->Source);
	if (bitmap != nullptr && !IsDefaultPicture(bitmap) && bitmap->PixelWidth > 0 && bitmap->PixelHeight > 0)
	{
		shape = (std::min)(1.0, (std::max)(0.5, static_cast<double>(bitmap->PixelHeight) / bitmap->PixelWidth));
	}
	const double height = Members->ActualWidth * shape;
	if (height > 0)
	{
		Hero->Height = height;
		ClipHero();
	}
}

void ChatInfoPage::ClipHero()
{
	if (_morphing)
	{
		return;  // the flight takes the picture out of the hero and back
	}
	auto clip = ref new Windows::UI::Xaml::Media::RectangleGeometry();
	clip->Rect = Rect(0, 0, static_cast<float>(Members->ActualWidth), static_cast<float>(Hero->Height));
	HeroBack->Clip = clip;
}

namespace
{
	ScrollViewer^ ScrollerIn(DependencyObject^ parent)
	{
		const int n = Windows::UI::Xaml::Media::VisualTreeHelper::GetChildrenCount(parent);
		for (int i = 0; i < n; ++i)
		{
			DependencyObject^ child = Windows::UI::Xaml::Media::VisualTreeHelper::GetChild(parent, i);
			if (auto found = dynamic_cast<ScrollViewer^>(child))
			{
				return found;
			}
			if (ScrollViewer^ deeper = ScrollerIn(child))
			{
				return deeper;
			}
		}
		return nullptr;
	}
}

// The list's own scroller, once it has one: ViewChanging gives the view the
// scroll is heading to, a frame ahead of ViewChanged (probe D1 - the picture
// followed a little better).
void ChatInfoPage::OnListLoaded(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_scroller != nullptr)
	{
		return;
	}
	_scroller = ScrollerIn(Members);
	if (_scroller == nullptr)
	{
		return;
	}
	WeakReference weak(this);
	_changingToken = _scroller->ViewChanging += ref new EventHandler<ScrollViewerViewChangingEventArgs^>(
		[weak](Object^, ScrollViewerViewChangingEventArgs^ args)
	{
		if (ChatInfoPage^ self = weak.Resolve<ChatInfoPage>())
		{
			self->MoveHero(args->NextView->VerticalOffset);
		}
	});
}

// The picture stays behind at kParallax of the scroll and darkens to 0.6 as
// the rows come over it (the mock-up: "the info slides over it as a sheet
// over a sheet"); past the hero less the compact bar, that bar stands in.
void ChatInfoPage::MoveHero(double offset)
{
	if (_morphing)
	{
		return;
	}
	const double height = Hero->Height;
	const double at = offset < 0 ? 0 : (offset > height ? height : offset);
	HeroParallaxMove->Y = at * kParallax;
	HeroDim->Opacity = height > 0 ? 0.6 * at / height : 0;
	_folded = height > 0 && offset >= height - CompactBar->Height;
	ShowCompact();
}
// The chat page's header in small once the hero has scrolled under it: the
// picture, the name, who is online. It comes out of the hero - the flight in
// small: its name shrinks into place from where the hero's big one stands,
// its picture grows up - and goes back into it as the hero unfolds.
void ChatInfoPage::ShowCompact()
{
	const bool shown = !_morphing && _folded;
	CompactName->Text = HeroName->Text;
	CompactSub->Text = _presence != nullptr && !_presence->IsEmpty() ? _presence : HeroSub->Text;
	CompactAvatar->Source = HeroPhoto->Source;
	if (shown == _compact)
	{
		return;
	}
	_compact = shown;
	if (_compactBoard != nullptr)
	{
		_compactBoard->Stop();  // back to the values at rest, which the new one starts from
	}
	CompactBar->IsHitTestVisible = shown;
	CompactBar->Opacity = shown ? 1 : 0;  // where the board leaves it; the transforms rest at none
	const Rect big = InWindow(NameRail), text = InWindow(CompactText);  // the name's place, not where it ran to
	const int ms = shown ? 320 : 200;
	auto board = ref new Windows::UI::Xaml::Media::Animation::Storyboard();
	auto add = [board, shown, ms](DependencyObject^ target, String^ property, double hero, double bar)
	{
		board->Children->Append(To(target, property, shown ? hero : bar, shown ? bar : hero, 0, ms));
	};
	add(CompactBar, L"Opacity", 0, 1);
	add(CompactNameMove, L"ScaleX", kHeroName / kCompactName, 1);
	add(CompactNameMove, L"ScaleY", kHeroName / kCompactName, 1);
	add(CompactNameMove, L"TranslateX", big.X - text.X, 0);
	add(CompactNameMove, L"TranslateY", big.Y - text.Y, 0);
	add(CompactAvatarMove, L"ScaleX", 0.3, 1);
	add(CompactAvatarMove, L"ScaleY", 0.3, 1);
	_compactBoard = board;
	WeakReference weak(this);
	board->Completed += ref new EventHandler<Object^>([weak, board](Object^, Object^)
	{
		ChatInfoPage^ self = weak.Resolve<ChatInfoPage>();
		if (self != nullptr && self->_compactBoard == board)
		{
			board->Stop();
			self->_compactBoard = nullptr;
		}
	});
	board->Begin();
}

// The full picture once the core has it (Profile.photo: WhatsApp's own size),
// decoded at the hero's width; the 64x64 one meanwhile; else the default.
void ChatInfoPage::ShowHero()
{
	if (_model == nullptr || _morphing || Hero->ActualWidth <= 0)
	{
		return;
	}
	const bool group = _model->IsGroup();
	const std::string &photo = _model->Profile().photo;
	const std::string &avatar = group ? _model->Group().avatarPath : _model->Contact().avatarPath;
	const std::string path = !photo.empty() ? photo : avatar;
	if (path == _heroPath && HeroPhoto->Source != nullptr)
	{
		return;
	}
	_heroPath = path;
	String^ uri = !path.empty() ? Sup::Controls::LocalUri(path) : nullptr;
	if (uri == nullptr)
	{
		auto fallback = ref new Windows::UI::Xaml::Media::Imaging::BitmapImage();
		fallback->UriSource = ref new Uri(group ? L"ms-appx:///Assets/Wa/default-group-icon.png"
			: L"ms-appx:///Assets/Wa/default-contact-icon.png");
		HeroPhoto->Source = fallback;
		FitHero();
		return;
	}
	const double scale = Windows::Graphics::Display::DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel;
	WeakReference weak(this);
	Sup::Controls::DecodePicture(uri, static_cast<int>((std::max)(Hero->ActualWidth, Hero->ActualHeight) * scale + 0.5),
		[weak, path](Windows::UI::Xaml::Media::ImageSource^ image)
	{
		ChatInfoPage^ self = weak.Resolve<ChatInfoPage>();
		if (self != nullptr && image != nullptr && self->_heroPath == path)
		{
			self->HeroPhoto->Source = image;
			self->FitHero();
		}
	});
}

// Leaving for a page opened from this one (the viewer, all the media, the
// picker) the frame keeps this very page, and Back finds it as it was left -
// scrolled where it was, which is also what the viewer's way back was
// pictured over. Made anew on Back (not cached) it stood at its top, in
// another state than the first time, and opening the viewer from it a second
// time crashed (the phone, 2026-11-15). Not kept on the way back, nor for
// another info page (a group's member): the frame caches by type and would
// hand this page out for that one.
void ChatInfoPage::OnNavigatingFrom(NavigatingCancelEventArgs^ e)
{
	Page::OnNavigatingFrom(e);
	if (e->NavigationMode == NavigationMode::Back || e->SourcePageType.Name == ChatInfoPage::typeid->FullName)
	{
		NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	}
	else
	{
		g_kept = WeakReference(this);  // for Forget, should Back never come (App::ShowChat cuts the stack)
	}
}

void ChatInfoPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	Page::OnNavigatedTo(e);
	if (_visited && e->NavigationMode == NavigationMode::New)
	{
		// A kept page handed out for another chat after all: no flight to redo.
		_morphed = false;
		g_morph.armed = false;
	}
	_visited = true;
	String^ jid = dynamic_cast<String^>(e->Parameter);
	_jid = jid != nullptr ? sup::data::utf8(jid->Data(), jid->Length()) : std::string();
	AppHost &host = AppHost::Current();
	_model.reset(new InfoModel(host.Client(), host.Reader()));
	WeakReference weak(this);
	_subscription = _model->Subscribe([weak]()
	{
		if (ChatInfoPage^ self = weak.Resolve<ChatInfoPage>())
		{
			self->Show();
		}
	});
	_chatsSubscription = host.Chats().Subscribe([weak]()
	{
		if (ChatInfoPage^ self = weak.Resolve<ChatInfoPage>())
		{
			self->ShowMute();
		}
	});
	_languageSubscription = host.Localizer().Subscribe([weak]()
	{
		if (ChatInfoPage^ self = weak.Resolve<ChatInfoPage>())
		{
			self->ShowTexts();
			self->Show();
		}
	});
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		ChatInfoPage^ self = weak.Resolve<ChatInfoPage>();
		if (self == nullptr)
		{
			return;
		}
		if (self->Frame != nullptr && self->Frame->CanGoBack)
		{
			args->Handled = true;
			if (self->_morphed && !self->_morphing && !self->_folded)
			{
				self->PlayMorph(true);  // flies back into the chat's header
			}
			else if (self->_morphed && !self->_morphing)
			{
				// Folded: no hero to fly, and the compact bar is the chat's header already; a fade, no door.
				auto frame = self->Frame;
				App::FadeTo([frame]() { frame->GoBack(); });
			}
			else if (!self->_morphing)
			{
				self->Frame->GoBack();
			}
		}
	});
	_model->Open(_jid);
	String^ chat = Str(_jid);
	Strip->Opened = [chat](MediaItem^ item, FrameworkElement^ cell)
	{
		ChatMediaPage::Morph(cell);
		ChatMediaPage::Show(chat, item->Id());
	};
	Strip->Changed = [weak]()
	{
		if (ChatInfoPage^ self = weak.Resolve<ChatInfoPage>())
		{
			self->ShowMediaLabel();
		}
	};
	Strip->Open(chat);
	if (_jid.find("@g.us") == std::string::npos)
	{
		BookFooter::Fill(Book, _jid);
		ShowCallLog();
	}
	ShowTexts();
	Show();
}

void ChatInfoPage::OnNavigatedFrom(NavigationEventArgs^ e)
{
	Page::OnNavigatedFrom(e);
	AppHost &host = AppHost::Current();
	if (_model != nullptr)
	{
		_model->Unsubscribe(_subscription);
		_model->Close();
	}
	host.Localizer().Unsubscribe(_languageSubscription);
	host.Chats().Unsubscribe(_chatsSubscription);
	_chatsSubscription = 0;
	HardwareButtons::BackPressed -= _backToken;
	_subscription = _languageSubscription = 0;
	StopMarquee();
	Strip->Close();
	// The scroller's ViewChanging stays: a kept page comes back (it holds us weakly).
}

void ChatInfoPage::ShowTexts()
{
	Localizer &loc = AppHost::Current().Localizer();
	MessageText->Text = loc.Get(L"SupInfoMessage");
	CallText->Text = loc.Get(L"SupInfoCall");
	VideoText->Text = loc.Get(L"SupInfoVideo");
	ReadOnlyText->Text = loc.Get(L"ReadOnlyGroupInfoHelpText");
	AddMember->Content = loc.GetLower(L"GroupAddParticipantAppBarButton");
	MediaLabel->Text = loc.Lower(loc.Get(L"Media"));
	CallsLabel->Text = loc.Lower(loc.Get(L"SupInfoCalls"));
	MembersLabel->Text = loc.Lower(loc.Get(L"GroupInfoParticipants"));
	Bar->PrimaryCommands->Clear();  // ShowBar makes it again, in this language
}

void ChatInfoPage::Show()
{
	if (_model == nullptr)
	{
		return;
	}
	AppHost &host = AppHost::Current();
	Localizer &loc = host.Localizer();
	const sup::wire::Profile &profile = _model->Profile();
	const bool group = _model->IsGroup();
	Loading->Visibility = Shown(!_model->Loaded());
	// A group has no calls: its two, spaced as the four are.
	CallAction->Visibility = Shown(!group);
	VideoAction->Visibility = Shown(!group);
	LayActions();
	ShowMute();

	// The fields: a person's number and about, a group's description.
	using Sup::Controls::InfoField;
	Fields->Children->Clear();
	if (!group)
	{
		Fields->Children->Append(InfoField::Make(loc.Get(L"SupInfoPhone"), Str(sup::data::phoneTitle(_jid)), nullptr));
	}
	if (!profile.about.empty())
	{
		Fields->Children->Append(InfoField::Make(loc.Get(L"SupInfoAbout"), Str(profile.about), nullptr));
	}
	ShowMediaLabel();

	// 2.16's "groups in common": their names; a tap, them as a menu - one opens its chat.
	CommonPart->Children->Clear();
	const std::vector<sup::data::ChatRow> &common = _model->CommonGroups();
	if (!group && !common.empty())
	{
		std::string names;
		for (size_t i = 0; i < common.size(); ++i)
		{
			names += (i > 0 ? ", " : "") + common[i].title;
		}
		WeakReference weak(this);
		CommonPart->Children->Append(InfoField::Make(loc.Get(L"GroupsInCommon"), Str(names), [weak]()
		{
			ChatInfoPage^ self = weak.Resolve<ChatInfoPage>();
			if (self == nullptr || self->_model == nullptr)
			{
				return;
			}
			auto menu = ref new MenuFlyout();
			const std::vector<sup::data::ChatRow> &groups = self->_model->CommonGroups();
			for (size_t i = 0; i < groups.size(); ++i)
			{
				auto item = ref new MenuFlyoutItem();
				item->Text = Str(groups[i].title);
				String^ jid = Str(groups[i].jid);
				item->Click += ref new RoutedEventHandler([jid](Object^, RoutedEventArgs^) { App::ShowChat(jid); });
				menu->Items->Append(item);
			}
			if (menu->Items->Size > 0)
			{
				menu->ShowAt(self->CommonPart);
			}
		}, static_cast<unsigned>(common.size()).ToString()));
	}

	// Encryption, always on in Sup: a tap explains it (2.16's EncryptionPanel_Tap).
	EncryptionPart->Children->Clear();
	EncryptionPart->Children->Append(InfoField::Make(loc.Get(L"Encryption"),
		loc.Get(group ? L"EncryptedGroup" : L"EncryptedIndividual"), [group]() { ExplainEncryption(group); }));
	MembersHead->Visibility = Shown(group);
	std::string title;
	if (group)
	{
		const sup::data::GroupInfo &g = _model->Group();
		title = !g.subject.empty() ? g.subject : sup::data::phoneTitle(_jid);
		HeroSub->Text = loc.GetPlural(L"NumParticipantsPlural", static_cast<int64_t>(g.members.size()));
		MembersCount->Text = static_cast<unsigned>(g.members.size()).ToString();
		auto items = ref new Vector<Object^>();
		for (size_t i = 0; i < g.members.size(); ++i)
		{
			const sup::data::MemberRow &m = g.members[i];
			// 2.16: the address book's name, else the number with "~push name" in the corner.
			String^ name = m.me ? loc.Get(L"You") : Str(!m.bookName.empty() ? m.bookName : sup::data::phoneTitle(m.jid));
			String^ lower = !m.me && m.bookName.empty() && !m.notify.empty() ? Str("~" + m.notify) : L"";
			items->Append(ref new ContactItem(Str(m.jid), name, m.role > 0 ? loc.Get(L"GroupAdmin") : L"", lower,
				Sup::Controls::LocalUri(m.avatarPath), m.avatarKnown));
		}
		if (_morphing)
		{
			_heldItems = items;  // after the flight (PlayMorph)
		}
		else
		{
			SetMembers(items);
		}
		Created->Text = profile.since > 0 ? loc.Format(L"TimeCreated", host.Format().LastSeen(profile.since)) : L"";
		ReadOnlyBar->Visibility = Shown(g.chatId != 0 && !g.member);
	}
	else
	{
		const sup::data::ContactInfo &c = _model->Contact();
		title = !c.name.empty() ? c.name : !c.notify.empty() ? c.notify : sup::data::phoneTitle(_jid);
		// Who is online, as the chat's header said (the mock-up); the number is a field.
		HeroSub->Text = _presence != nullptr && !_presence->IsEmpty() ? _presence : Str(sup::data::phoneTitle(_jid));
		Members->ItemsSource = nullptr;
		Created->Text = L"";
		ReadOnlyBar->Visibility = Shown(false);
	}
	HeroName->Text = Str(title);
	FitName();
	StartMarquee();
	ShowHero();
	ShowBar();
}

// One gap everywhere - between the rings and from the page's edges to the
// first and the last - for as many actions as show (a person's four, a
// group's two): gap, ring, gap ... gap, the gaps stars. The words under the
// rings take no room of their own (WaCircleLabelStyle).
void ChatInfoPage::LayActions()
{
	FrameworkElement^ actions[] = { MessageAction, CallAction, VideoAction, MuteAction };
	unsigned shown = 0;
	for (int i = 0; i < 4; ++i)
	{
		const bool on = actions[i]->Visibility == Windows::UI::Xaml::Visibility::Visible;
		Grid::SetColumn(actions[i], on ? 2 * shown + 1 : 0);
		shown += on ? 1 : 0;
	}
	if (Actions->ColumnDefinitions->Size == 2 * shown + 1)
	{
		return;
	}
	Actions->ColumnDefinitions->Clear();
	for (unsigned i = 0; i < 2 * shown + 1; ++i)
	{
		auto column = ref new ColumnDefinition();
		column->Width = i % 2 == 1 ? GridLengthHelper::FromPixels(kRing) : GridLengthHelper::FromValueAndType(1, GridUnitType::Star);
		Actions->ColumnDefinitions->Append(column);
	}
}

// The participants. The same people again (every Changed of sup.db reads them
// anew): each row that differs is put in its place, the list stays where it
// is read - a new list every time sent it back to its top, and with the
// pictures coming one by one it would do so for every one of them.
void ChatInfoPage::SetMembers(Windows::Foundation::Collections::IVector<Object^>^ items)
{
	auto now = dynamic_cast<Windows::Foundation::Collections::IVector<Object^>^>(Members->ItemsSource);
	if (now == nullptr || now->Size != items->Size)
	{
		Members->ItemsSource = items;
		return;
	}
	for (unsigned i = 0; i < items->Size; ++i)
	{
		if (!safe_cast<ContactItem^>(now->GetAt(i))->Same(safe_cast<ContactItem^>(items->GetAt(i))))
		{
			now->SetAt(i, items->GetAt(i));
		}
	}
}

// "media 12" over the strip; none, no field.
void ChatInfoPage::ShowMediaLabel()
{
	const int count = Strip->Count();
	MediaPart->Visibility = Shown(count > 0);
	// shortcut: the count stops at MediaModel::kLimit (150), as the viewer does; a COUNT(*) read when it matters.
	MediaCount->Text = count.ToString();
}

void ChatInfoPage::OnMediaClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	MediaListPage::Show(Str(_jid), HeroName->Text);
}

// 2.16's EncryptionPanel_Tap: the details and "learn more" (WhatsApp's FAQ in the browser).
void ChatInfoPage::ExplainEncryption(bool group)
{
	Localizer &loc = AppHost::Current().Localizer();
	auto dialog = ref new Windows::UI::Popups::MessageDialog(loc.Get(group ? L"EncryptedGroupDetails" : L"EncryptedIndividual"));
	Windows::UI::Popups::IUICommand^ more = ref new Windows::UI::Popups::UICommand(loc.Get(L"LearnMoreButton"));
	dialog->Commands->Append(ref new Windows::UI::Popups::UICommand(loc.Get(L"OkLower")));
	dialog->Commands->Append(more);
	dialog->DefaultCommandIndex = 0;
	dialog->CancelCommandIndex = 0;
	try
	{
		concurrency::create_task(dialog->ShowAsync()).then([more](concurrency::task<Windows::UI::Popups::IUICommand^> t)
		{
			Windows::UI::Popups::IUICommand^ answer;
			try
			{
				answer = t.get();
			}
			catch (Exception^)
			{
				return;
			}
			if (answer == more)
			{
				concurrency::create_task(Windows::System::Launcher::LaunchUriAsync(
					ref new Uri(L"https://www.whatsapp.com/faq/general/28030015/"))).then([](concurrency::task<bool> launched)
				{
					try
					{
						launched.get();
					}
					catch (Exception^)
					{
					}
				});
			}
		});
	}
	catch (Exception^)
	{
		// Another dialog is up: nothing to do.
	}
}

void ChatInfoPage::ShowCallLog()
{
	// Read once, as the page comes: a call made from here leaves the page anyway.
	const std::string jid = _jid;
	WeakReference weak(this);
	AppHost::Current().Reader().run(sup::data::newJobToken(), [weak, jid](sqlite3 *db) -> std::function<void()>
	{
		sup::data::CallsResult calls;
		std::string error;
		if (!sup::data::readCalls(db, jid, -1, -1, kCallLogRows, &calls, &error))
		{
			OutputDebugStringA(("ChatInfoPage: " + error + "\n").c_str());
			return std::function<void()>();
		}
		return [weak, calls]()
		{
			ChatInfoPage^ self = weak.Resolve<ChatInfoPage>();
			if (self == nullptr)
			{
				return;
			}
			AppHost &host = AppHost::Current();
			// The calls tab's rows (CallLogModel::Detail): the newest three, the
			// rest unrolled under them by the head's ring.
			auto top = ref new Vector<Object^>(), rest = ref new Vector<Object^>();
			for (size_t i = 0; i < calls.rows.size(); ++i)
			{
				(i < kCallsShown ? top : rest)->Append(CallLogModel::Detail(calls.rows[i], host.Localizer(), host.Format()));
			}
			self->CallTop->ItemsSource = top;
			self->CallRows->ItemsSource = rest;
			self->CallLog->Visibility = Shown(top->Size > 0);
			self->CallsMore->Visibility = Shown(rest->Size > 0);
		};
	}, []() {});
}

// The rest of the calls unrolled in place, or rolled up (spec §6.4, the call
// log's group in M2).
void ChatInfoPage::OnCallsClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (CallRows->Items->Size == 0 || _callsRolling)
	{
		return;
	}
	_callsRolling = true;
	const bool open = CallRows->Visibility == Windows::UI::Xaml::Visibility::Collapsed;
	CallsMoreTurn->ScaleY = open ? -1 : 1;  // the chevron up while they show
	WeakReference weak(this);
	if (open)
	{
		CallRows->Visibility = Windows::UI::Xaml::Visibility::Visible;
		CallRows->UpdateLayout();  // its height, which the clip unrolls
	}
	Sup::Controls::Motion::Roll(CallRows, open, [weak, open]()
	{
		if (ChatInfoPage^ self = weak.Resolve<ChatInfoPage>())
		{
			self->_callsRolling = false;
			if (!open)
			{
				self->CallRows->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
			}
		}
	});
}
bool ChatInfoPage::WeAreAdmin() const
{
	const std::vector<sup::data::MemberRow> &members = _model->Group().members;
	for (size_t i = 0; i < members.size(); ++i)
	{
		if (members[i].me)
		{
			return members[i].role > 0;
		}
	}
	return false;
}

namespace
{
	void Tell(String^ text)
	{
		auto dialog = ref new Windows::UI::Popups::MessageDialog(text);
		concurrency::create_task(dialog->ShowAsync()).then([](concurrency::task<Windows::UI::Popups::IUICommand^> t)
		{
			try
			{
				t.get();
			}
			catch (Exception^)
			{
			}
		});
	}
}

void ChatInfoPage::Act(int action, const std::string &value, const std::string &member, String^ failKey, String^ name)
{
	std::vector<std::string> members;
	if (!member.empty())
	{
		members.push_back(member);
	}
	AppHost::Current().Client().GroupAction(_jid, action, value, members, [failKey, name](const sup::wire::Reply &reply)
	{
		if (!reply.ok())
		{
			Localizer &loc = AppHost::Current().Localizer();
			Tell(failKey != nullptr ? loc.Format(failKey, name != nullptr ? name : L"") : Str(reply.error));
		}
	});
}

namespace
{
	AppBarButton^ BarButton(String^ label, IconElement^ icon, std::function<void()> click)
	{
		auto button = ref new AppBarButton();
		button->Label = label;
		button->Icon = icon;
		button->Click += ref new RoutedEventHandler([click](Object^, RoutedEventArgs^) { click(); });
		return button;
	}

	SymbolIcon^ Glyph(Symbol symbol)
	{
		auto icon = ref new SymbolIcon();
		icon->Symbol = symbol;
		return icon;
	}

	// A TextBox for a dialog, under its header.
	TextBox^ DialogBox(String^ header, String^ text)
	{
		auto box = ref new TextBox();
		box->Header = header;
		box->Text = text;
		box->MaxLength = 100;
		return box;
	}
}

// The mock-up's bar (.ab): edit, share, search. A person: edit is their name
// in our WhatsApp (protocol 22 - the phone's address book is not Sup's to
// change), share their card. A group we are in: edit its subject, and leave it
// in the bar's menu; one we left: search only.
void ChatInfoPage::ShowBar()
{
	if (_morphing || _model == nullptr)
	{
		return;  // no bar in flight; this comes again when it is over
	}
	const bool group = _model->IsGroup();
	const bool member = group && _model->Group().chatId != 0 && _model->Group().member;
	AddMember->Visibility = Shown(member);
	Bar->Visibility = Windows::UI::Xaml::Visibility::Visible;
	Sup::Controls::BarRoom::Refit(this);  // the bar's room now: the list ends over it, not under
	if (Bar->PrimaryCommands->Size > 0 && _barMember == member)
	{
		return;
	}
	_barMember = member;
	Bar->PrimaryCommands->Clear();
	Bar->SecondaryCommands->Clear();
	Localizer &loc = AppHost::Current().Localizer();
	WeakReference weak(this);
	if (!group || member)
	{
		Bar->PrimaryCommands->Append(BarButton(loc.GetLower(L"Edit"), Glyph(Symbol::Edit), [weak, group]()
		{
			if (ChatInfoPage^ self = weak.Resolve<ChatInfoPage>())
			{
				if (group)
				{
					self->EditSubject();
				}
				else
				{
					self->EditName();
				}
			}
		}));
	}
	if (!group)
	{
		Bar->PrimaryCommands->Append(BarButton(loc.GetLower(L"ShareContact"), Glyph(Symbol::ReShare), [weak]()
		{
			if (ChatInfoPage^ self = weak.Resolve<ChatInfoPage>())
			{
				CardSharing::ShareContact(Str(self->_jid));
			}
		}));
	}
	auto search = ref new BitmapIcon();
	search->UriSource = ref new Uri(L"ms-appx:///Assets/Wa/search.png");
	Bar->PrimaryCommands->Append(BarButton(loc.GetLower(L"Search"), search, [weak]()
	{
		if (ChatInfoPage^ self = weak.Resolve<ChatInfoPage>())
		{
			ChatPage::OpenOnSearch();
			App::ShowChat(Str(self->_jid));
		}
	}));
	if (member)
	{
		auto leave = ref new AppBarButton();
		leave->Label = loc.GetLower(L"LeaveGroup");
		leave->Click += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
		{
			if (ChatInfoPage^ self = weak.Resolve<ChatInfoPage>())
			{
				self->ConfirmLeave();
			}
		});
		Bar->SecondaryCommands->Append(leave);
	}
}

// The group's first row: the recipient picker, then GroupAction Add.
void ChatInfoPage::OnAddMemberClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	WeakReference weak(this);
	RecipientPickerPage::Start(L"GroupAddParticipant", false, [weak](String^ jid, String^ title)
	{
		ChatInfoPage^ self = weak.Resolve<ChatInfoPage>();
		auto frame = dynamic_cast<Windows::UI::Xaml::Controls::Frame^>(Window::Current->Content);
		if (frame != nullptr && frame->CanGoBack)
		{
			frame->GoBack();  // the picker goes; the info page shows the new member by Changed
		}
		if (self != nullptr)
		{
			self->Act(sup::wire::GroupAction::Add, std::string(), sup::data::utf8(jid->Data(), jid->Length()),
				L"GroupAddParticipantFailGeneric", title);
		}
	});
}

void ChatInfoPage::EditSubject()
{
	Localizer &loc = AppHost::Current().Localizer();
	auto box = DialogBox(nullptr, HeroName->Text);
	auto dialog = ref new ContentDialog();
	dialog->Title = loc.Get(L"GroupInfoSubjectFull");
	dialog->Content = box;
	dialog->PrimaryButtonText = loc.Get(L"Done");
	dialog->SecondaryButtonText = loc.Get(L"Cancel");
	WeakReference weak(this);
	concurrency::create_task(dialog->ShowAsync()).then([weak, box](concurrency::task<ContentDialogResult> t)
	{
		try
		{
			ChatInfoPage^ self = weak.Resolve<ChatInfoPage>();
			if (t.get() == ContentDialogResult::Primary && self != nullptr && !box->Text->IsEmpty())
			{
				self->Act(sup::wire::GroupAction::Subject, sup::data::utf8(box->Text->Data(), box->Text->Length()),
					std::string(), nullptr, nullptr);
			}
		}
		catch (Exception^)
		{
		}
	}, concurrency::task_continuation_context::use_current());
}

// A person's name in our WhatsApp: first and last, as WhatsApp Web asks them.
void ChatInfoPage::EditName()
{
	Localizer &loc = AppHost::Current().Localizer();
	// The name now, split at its first space.
	std::wstring name = HeroName->Text->Data();
	const size_t space = name.find(L' ');
	auto first = DialogBox(loc.Get(L"SupInfoFirstName"), ref new String(name.substr(0, space).c_str()));
	auto last = DialogBox(loc.Get(L"SupInfoLastName"),
		space != std::wstring::npos ? ref new String(name.substr(space + 1).c_str()) : L"");
	last->Margin = Thickness(0, 9.6, 0, 0);
	auto boxes = ref new StackPanel();
	boxes->Children->Append(first);
	boxes->Children->Append(last);
	auto dialog = ref new ContentDialog();
	dialog->Title = loc.Get(L"Edit");
	dialog->Content = boxes;
	dialog->PrimaryButtonText = loc.Get(L"Done");
	dialog->SecondaryButtonText = loc.Get(L"Cancel");
	WeakReference weak(this);
	concurrency::create_task(dialog->ShowAsync()).then([weak, first, last](concurrency::task<ContentDialogResult> t)
	{
		try
		{
			ChatInfoPage^ self = weak.Resolve<ChatInfoPage>();
			if (t.get() != ContentDialogResult::Primary || self == nullptr || first->Text->IsEmpty())
			{
				return;
			}
			const std::string firstName = sup::data::utf8(first->Text->Data(), first->Text->Length());
			const std::string lastName = sup::data::utf8(last->Text->Data(), last->Text->Length());
			AppHost::Current().Client().EditContact(self->_jid, firstName,
				lastName.empty() ? firstName : firstName + " " + lastName, [](const sup::wire::Reply &reply)
			{
				if (!reply.ok())
				{
					Tell(AppHost::Current().Localizer().Get(L"SupChatActionFailed"));
				}
			});
		}
		catch (Exception^)
		{
		}
	}, concurrency::task_continuation_context::use_current());
}

void ChatInfoPage::ConfirmLeave()
{
	Localizer &loc = AppHost::Current().Localizer();
	auto dialog = ref new ContentDialog();
	auto body = ref new TextBlock();
	body->Text = loc.Format(L"ConfirmLeaveGroup", HeroName->Text);
	body->TextWrapping = TextWrapping::Wrap;
	dialog->Content = body;
	dialog->PrimaryButtonText = loc.GetLower(L"LeaveGroup");
	dialog->SecondaryButtonText = loc.Get(L"Cancel");
	WeakReference weak(this);
	concurrency::create_task(dialog->ShowAsync()).then([weak](concurrency::task<ContentDialogResult> t)
	{
		try
		{
			ChatInfoPage^ self = weak.Resolve<ChatInfoPage>();
			if (t.get() == ContentDialogResult::Primary && self != nullptr)
			{
				self->Act(sup::wire::GroupAction::Leave, std::string(), std::string(), nullptr, nullptr);
			}
		}
		catch (Exception^)
		{
		}
	}, concurrency::task_continuation_context::use_current());
}

void ChatInfoPage::OnMessageClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	App::ShowChat(Str(_jid));
}

void ChatInfoPage::OnCallClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	AppHost::Current().Calls().Place(_jid);
}

void ChatInfoPage::OnVideoClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	AppHost::Current().Calls().Place(_jid, true);
}

// The chat's mute as the chat list knows it (its row, ChatListModel).
bool ChatInfoPage::Muted() const
{
	ChatItem^ row = AppHost::Current().Chats().Find(Str(_jid));
	return row != nullptr && row->Muted;
}

void ChatInfoPage::ShowMute()
{
	const bool muted = Muted();
	MuteText->Text = AppHost::Current().Localizer().GetLower(muted ? L"Unmute" : L"MuteTitle");
	auto resources = Application::Current->Resources;
	MuteButton->Background = muted ? safe_cast<Windows::UI::Xaml::Media::Brush^>(resources->Lookup(L"PhoneForegroundBrush"))
		: ref new Windows::UI::Xaml::Media::SolidColorBrush(Windows::UI::Colors::Transparent);  // still hit by a touch
	if (muted)
	{
		MuteIcon->Foreground = safe_cast<Windows::UI::Xaml::Media::Brush^>(resources->Lookup(L"PhoneBackgroundBrush"));
	}
	else
	{
		MuteIcon->ClearValue(IconElement::ForegroundProperty);
	}
}

// Muted: unmute at once; else the chat list's menu of how long (protocol 20).
void ChatInfoPage::OnMuteClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) e;
	if (!Muted())
	{
		Views::ChatListPanel::ShowMuteMenu(Str(_jid), safe_cast<FrameworkElement^>(sender));
		return;
	}
	AppHost::Current().Client().ChatAction(_jid, sup::wire::ChatAction::Mute, 0, [](const sup::wire::Reply &reply)
	{
		if (!reply.ok())
		{
			Tell(AppHost::Current().Localizer().Get(L"SupChatActionFailed"));
		}
	});
}

// 2.16's GroupParticipantViewModel menu, the parts Sup can do: message them,
// their info. Ours has none.
void ChatInfoPage::OnMemberClick(Object^ sender, ItemClickEventArgs^ e)
{
	(void) sender;
	ContactItem^ item = dynamic_cast<ContactItem^>(e->ClickedItem);
	if (item == nullptr || item->Jid == Str(sup::data::bareJid(AppHost::Current().Client().CurrentState().me)))
	{
		return;
	}
	Localizer &loc = AppHost::Current().Localizer();
	String^ jid = item->Jid;
	auto menu = ref new MenuFlyout();
	auto message = ref new MenuFlyoutItem();
	message->Text = loc.Format(L"OpenSender", item->Name);
	message->Click += ref new RoutedEventHandler([jid](Object^, RoutedEventArgs^) { App::ShowChat(jid); });
	menu->Items->Append(message);
	auto info = ref new MenuFlyoutItem();
	info->Text = loc.Get(L"ViewContactDetails");
	WeakReference weak(this);
	info->Click += ref new RoutedEventHandler([weak, jid](Object^, RoutedEventArgs^)
	{
		ChatInfoPage^ self = weak.Resolve<ChatInfoPage>();
		if (self != nullptr && self->Frame != nullptr)
		{
			Forget();
			self->Frame->Navigate(ChatInfoPage::typeid, jid);
		}
	});
	menu->Items->Append(info);
	// An admin's: 2.16's make / dismiss admin and remove.
	if (_model != nullptr && _model->IsGroup() && _model->Group().member && WeAreAdmin())
	{
		const std::string member = sup::data::utf8(jid->Data(), jid->Length());
		String^ name = item->Name;
		const bool admin = !item->UpperRight->IsEmpty();
		auto role = ref new MenuFlyoutItem();
		role->Text = loc.Get(admin ? L"DismissGroupAdmin" : L"MakeGroupAdmin");
		role->Click += ref new RoutedEventHandler([weak, member, name, admin](Object^, RoutedEventArgs^)
		{
			if (ChatInfoPage^ self = weak.Resolve<ChatInfoPage>())
			{
				self->Act(admin ? sup::wire::GroupAction::Demote : sup::wire::GroupAction::Promote, std::string(), member,
					admin ? L"GroupDismissParticipantFail" : L"GroupPromoteParticipantFailGeneric", name);
			}
		});
		menu->Items->Append(role);
		auto remove = ref new MenuFlyoutItem();
		remove->Text = loc.Format(L"RemoveFromGroup", name);
		remove->Click += ref new RoutedEventHandler([weak, member, name](Object^, RoutedEventArgs^)
		{
			if (ChatInfoPage^ self = weak.Resolve<ChatInfoPage>())
			{
				self->Act(sup::wire::GroupAction::Remove, std::string(), member, L"GroupRemoveParticipantFailGeneric", name);
			}
		});
		menu->Items->Append(remove);
	}
	auto container = dynamic_cast<FrameworkElement^>(Members->ContainerFromItem(item));
	menu->ShowAt(container != nullptr ? container : static_cast<FrameworkElement^>(Members));
}

void ChatInfoPage::FitName()
{
	const float inf = std::numeric_limits<float>::infinity();
	HeroName->Measure(Size(inf, inf));
	NameRail->Height = HeroName->DesiredSize.Height;
}

// Held 1.5 s at each end, between them at 48 DIP a second, for as long as the
// page shows; the rail clips it to the page's width meanwhile.
void ChatInfoPage::StartMarquee()
{
	if (_morphing)
	{
		return;
	}
	const double room = Hero->ActualWidth - 2 * 19.2;
	if (room <= 0 || (_marquee != nullptr && room == _marqueeRoom && String::CompareOrdinal(HeroName->Text, _marqueeText) == 0))
	{
		return;
	}
	StopMarquee();
	const float inf = std::numeric_limits<float>::infinity();
	HeroName->Measure(Size(inf, inf));
	const double over = HeroName->DesiredSize.Width - room;
	if (over <= 0)
	{
		return;
	}
	_marqueeText = HeroName->Text;
	_marqueeRoom = room;
	auto clip = ref new Windows::UI::Xaml::Media::RectangleGeometry();
	clip->Rect = Rect(0, -48, float(room), float(NameRail->Height + 96));  // the line's accents and tails stay
	NameRail->Clip = clip;
	const double hold = 1.5, run = over / 48;
	auto a = ref new Windows::UI::Xaml::Media::Animation::DoubleAnimationUsingKeyFrames();
	const double keys[][2] = { { 0, 0 }, { hold, 0 }, { hold + run, -over }, { 2 * hold + run, -over }, { 2 * hold + 2 * run, 0 } };
	for (size_t i = 0; i < sizeof keys / sizeof keys[0]; ++i)
	{
		auto key = ref new Windows::UI::Xaml::Media::Animation::LinearDoubleKeyFrame();
		TimeSpan t;
		t.Duration = static_cast<long long>(keys[i][0] * 10000000);
		key->KeyTime = Windows::UI::Xaml::Media::Animation::KeyTimeHelper::FromTimeSpan(t);
		key->Value = keys[i][1];
		a->KeyFrames->Append(key);
	}
	_marquee = ref new Windows::UI::Xaml::Media::Animation::Storyboard();
	_marquee->RepeatBehavior = Windows::UI::Xaml::Media::Animation::RepeatBehaviorHelper::Forever;
	Windows::UI::Xaml::Media::Animation::Storyboard::SetTarget(a, HeroNameMove);
	Windows::UI::Xaml::Media::Animation::Storyboard::SetTargetProperty(a, L"TranslateX");
	_marquee->Children->Append(a);
	_marquee->Begin();
}

void ChatInfoPage::StopMarquee()
{
	if (_marquee != nullptr)
	{
		_marquee->Stop();
		_marquee = nullptr;
	}
	_marqueeText = nullptr;
	NameRail->Clip = nullptr;
}
