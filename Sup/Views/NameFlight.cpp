//
// NameFlight.cpp
//

#include "pch.h"
#include "Views\NameFlight.h"

#include <cmath>
#include <functional>
#include <string>

#include "Controls\Motion.h"

using namespace Sup::Views;
using namespace Sup::Controls;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::ViewManagement;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Controls::Primitives;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Media::Animation;

namespace
{
	const double kFly = 0.4;     // the way, seconds
	const double kPageIn = 0.2;  // App::FadeTo's fade in, and a frame more

	struct Flight
	{
		Popup^ popup;
		Canvas^ canvas;
		Storyboard^ board;     // held at its end until the flight is over
		TextBlock^ standing;   // Return's twin of the title, until Land
		FrameworkElement^ standingPicture;  // and of the title's picture; null: none
		String^ returning;     // the chat going back; null on the way to the title
		ULONGLONG started;     // GetTickCount64 when the copies set off
		Point origin;          // the popup's (0, 0) in the frame's coordinates
		int id;
	};
	Flight *g_flight = nullptr;
	int g_id = 0;
	std::wstring g_came;  // the chat Leave opened: Return goes back only from it
	// Where the chat page's title stands in the frame, once a chat page has
	// been measured; before any, ChatPage.xaml's numbers (TopBanner 19.2 in,
	// the title 3.2 down) from where the page on screen starts (TitleSpot).
	// The title stands right of the 35.2 picture (19.2 + 35.2 + 12.8), the
	// banner 4.8 down; the name and the state (20.8 and 14.4, about 47 high)
	// are taller than the picture, so the name is at the top.
	const float kTitleInX = 67.2f, kTitleInY = 4.8f, kTitleOutX = 19.2f;
	// The picture against its name, and its side: in the chat list's row
	// (WhatsApp.xaml: 54.4 + 14.4 left of the name, whose margin is -4.8) and
	// in the chat page's title (ChatPage.xaml: 35.2 + 12.8, centred on the
	// name and the state: (47 - 35.2) / 2 down).
	const float kRowPictureX = -68.8f, kRowPictureY = 4.8f, kRowPicture = 54.4f;
	const float kTitlePictureX = -48.0f, kTitlePictureY = 5.9f, kTitlePicture = 35.2f;
	bool g_titleKnown = false;
	float g_titleX = 0, g_titleY = 0;

	FrameworkElement^ TheFrame()
	{
		return dynamic_cast<FrameworkElement^>(Window::Current->Content);
	}

	// The flight's numbers to the debugger's output ("NameFlight: ..."): where
	// things stand differs between the phones' systems, and only the phone
	// can say how.
	void Note(const wchar_t *what, double x, double y)
	{
		wchar_t line[160];
		swprintf_s(line, L"NameFlight: %s %.2f, %.2f\n", what, x, y);
		OutputDebugStringW(line);
	}

	// Where the window, its visible part, the page on screen and the popup's
	// canvas stand: the first three against the window, the last two in the frame.
	void NoteStage(const wchar_t *when, Canvas^ canvas)
	{
		OutputDebugStringW((ref new String(L"NameFlight: -- ") + ref new String(when) + L"\n")->Data());
		Rect window = Window::Current->Bounds;
		Rect visible = ApplicationView::GetForCurrentView()->VisibleBounds;
		Note(L"window top-left", window.Left, window.Top);
		Note(L"window size", window.Width, window.Height);
		Note(L"visible top-left", visible.Left, visible.Top);
		Note(L"visible size", visible.Width, visible.Height);
		auto frame = dynamic_cast<ContentControl^>(Window::Current->Content);
		if (frame == nullptr)
		{
			return;
		}
		Note(L"frame size", frame->ActualWidth, frame->ActualHeight);
		try
		{
			const Point root = frame->TransformToVisual(nullptr)->TransformPoint(Point(0, 0));
			Note(L"frame in root", root.X, root.Y);
			if (auto page = dynamic_cast<FrameworkElement^>(frame->Content))
			{
				const Point at = page->TransformToVisual(frame)->TransformPoint(Point(0, 0));
				Note(L"page in frame", at.X, at.Y);
				Note(L"page size", page->ActualWidth, page->ActualHeight);
			}
			if (canvas != nullptr)
			{
				const Point at = canvas->TransformToVisual(frame)->TransformPoint(Point(0, 0));
				Note(L"popup in frame", at.X, at.Y);
				const Point popupRoot = canvas->TransformToVisual(nullptr)->TransformPoint(Point(0, 0));
				Note(L"popup in root", popupRoot.X, popupRoot.Y);
			}
		}
		catch (Exception^ e)
		{
			OutputDebugStringW((L"NameFlight: measuring failed: " + e->Message + L"\n")->Data());
		}
	}

	// Not from the frame's corner, nor from the page's: the frame and the page
	// both span the whole window (measured on a phone: page in frame 0, 0),
	// and the page's content starts under the status bar - at the visible
	// bounds' top, which is where the title was then measured (25.77 + 3.2,
	// on whole pixels: 28.85). From the corner, the first name of a run flew
	// under the status bar.
	Point TitleSpot()
	{
		if (g_titleKnown)
		{
			return Point(g_titleX, g_titleY);
		}
		Rect visible = ApplicationView::GetForCurrentView()->VisibleBounds;
		Rect window = Window::Current->Bounds;
		double x = visible.Left - window.Left + kTitleInX, y = visible.Top - window.Top + kTitleInY;
		try
		{
			const Point frame = TheFrame()->TransformToVisual(nullptr)->TransformPoint(Point(0, 0));
			x -= frame.X;  // a frame that itself starts under the bar
			y -= frame.Y;
		}
		catch (Exception^)
		{
		}
		// Layout stands on whole pixels.
		const double scale = Windows::Graphics::Display::DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel;
		return Point(float(floor(x * scale + 0.5) / scale), float(floor(y * scale + 0.5) / scale));
	}

	void SetTitleSpot(TextBlock^ title)
	{
		const Point at = title->TransformToVisual(TheFrame())->TransformPoint(Point(0, 0));
		g_titleX = at.X;
		g_titleY = at.Y;
		g_titleKnown = true;
	}

	void End()
	{
		if (g_flight != nullptr)
		{
			g_flight->popup->IsOpen = false;
			delete g_flight;
			g_flight = nullptr;
		}
	}

	// fn after seconds, if the flight id is still the one on; then it is over.
	void EndAfter(double seconds, int id, std::function<void()> fn)
	{
		auto timer = ref new DispatcherTimer();
		timer->Interval = Motion::Seconds(seconds);
		timer->Tick += ref new EventHandler<Object^>([id, fn](Object^ sender, Object^)
		{
			safe_cast<DispatcherTimer^>(sender)->Stop();
			if (g_flight != nullptr && g_flight->id == id)
			{
				if (fn)
				{
					fn();
				}
				End();
			}
		});
		timer->Start();
	}

	Flight *Open()
	{
		Flight *f = new Flight();
		f->canvas = ref new Canvas();
		f->canvas->IsHitTestVisible = false;
		f->popup = ref new Popup();
		f->popup->Child = f->canvas;
		f->popup->IsOpen = true;
		// Where the popup stands against the frame is asked, not assumed: both
		// start at the window's corner (measured on a phone), and a popup
		// shifted down by the status bar's height, as it first was, flew and
		// landed every copy that much too low.
		f->origin = Point(0, 0);
		try
		{
			f->canvas->UpdateLayout();
			f->origin = f->canvas->TransformToVisual(TheFrame())->TransformPoint(Point(0, 0));
		}
		catch (Exception^)
		{
		}
		f->started = GetTickCount64();
		f->id = ++g_id;
		g_flight = f;
		// Should its page never come, the copies must not stay on the glass
		// (5 s: a first chat on a slow phone takes its time).
		EndAfter(5, f->id, nullptr);
		return f;
	}

	void Place(Flight *f, TextBlock^ block, Point at)
	{
		block->RenderTransform = ref new CompositeTransform();
		Canvas::SetLeft(block, at.X - f->origin.X);
		Canvas::SetTop(block, at.Y - f->origin.Y);
		f->canvas->Children->Append(block);
	}

	// A text block's twin: the same letters in the same type, cut at the same width.
	TextBlock^ Twin(TextBlock^ of)
	{
		auto twin = ref new TextBlock();
		twin->Text = of->Text;
		twin->FontFamily = of->FontFamily;
		twin->FontSize = of->FontSize;
		twin->FontWeight = of->FontWeight;
		twin->Foreground = of->Foreground;
		twin->TextWrapping = TextWrapping::NoWrap;
		twin->TextTrimming = TextTrimming::CharacterEllipsis;
		twin->Width = of->ActualWidth;
		return twin;
	}

	// The chat page's title before there is one to copy: as ChatTitle in
	// ChatPage.xaml, to the letter.
	TextBlock^ TitleTwin(String^ text)
	{
		FrameworkElement^ frame = TheFrame();
		auto twin = ref new TextBlock();
		twin->Text = text;
		twin->FontFamily = safe_cast<FontFamily^>(Application::Current->Resources->Lookup(L"WaSemiboldTextFontFamily"));
		twin->FontSize = 20.8;  // ChatTitle's
		twin->TextWrapping = TextWrapping::NoWrap;
		twin->TextTrimming = TextTrimming::CharacterEllipsis;
		if (frame != nullptr && frame->ActualWidth > kTitleInX + kTitleOutX)
		{
			twin->Width = frame->ActualWidth - kTitleInX - kTitleOutX;  // the picture and TopBanner's margins
		}
		return twin;
	}

	// A picture's copy, side across, on its grey as in its square; placed at
	// the name's place shifted by (dx, dy). Null without a picture.
	FrameworkElement^ PictureTwin(Flight *f, Image^ of, double side, Point name, double dx, double dy)
	{
		if (of == nullptr)
		{
			return nullptr;
		}
		auto image = ref new Image();
		image->Source = of->Source;
		image->Stretch = Stretch::UniformToFill;
		auto box = ref new Border();
		box->Width = side;
		box->Height = side;
		box->Background = safe_cast<Brush^>(Application::Current->Resources->Lookup(L"WaChromeBrush"));
		box->Child = image;
		box->RenderTransform = ref new CompositeTransform();
		Canvas::SetLeft(box, name.X + dx - f->origin.X);
		Canvas::SetTop(box, name.Y + dy - f->origin.Y);
		f->canvas->Children->Append(box);
		return box;
	}

	// from (placed at a) and to (placed at b) on one path from a to b: from
	// shrinks or grows to to's size as it goes, to starts drawn at from's. The
	// new type comes in first, then the old one goes: never both half there.
	// picture (placed by a; null: none) goes by (pdx, pdy) and grows by pscale.
	void Fly(Flight *f, TextBlock^ from, Point a, TextBlock^ to, Point b, FrameworkElement^ picture, double pdx,
		double pdy, double pscale)
	{
		const double scale = to->FontSize / from->FontSize;
		const double dx = b.X - a.X, dy = b.Y - a.Y;
		Storyboard^ board = f->board = ref new Storyboard();
		Motion::AddSlide(board, from->RenderTransform, L"TranslateX", 0, dx, 0, kFly);
		Motion::AddSlide(board, from->RenderTransform, L"TranslateY", 0, dy, 0, kFly);
		Motion::AddSlide(board, from->RenderTransform, L"ScaleX", 1, scale, 0, kFly);
		Motion::AddSlide(board, from->RenderTransform, L"ScaleY", 1, scale, 0, kFly);
		Motion::AddSlide(board, to->RenderTransform, L"TranslateX", -dx, 0, 0, kFly);
		Motion::AddSlide(board, to->RenderTransform, L"TranslateY", -dy, 0, 0, kFly);
		Motion::AddSlide(board, to->RenderTransform, L"ScaleX", 1 / scale, 1, 0, kFly);
		Motion::AddSlide(board, to->RenderTransform, L"ScaleY", 1 / scale, 1, 0, kFly);
		Motion::AddFade(board, to, 0, 1, 0, kFly * 0.25);
		Motion::AddFade(board, from, 1, 0, kFly * 0.1, kFly * 0.3);
		if (picture != nullptr)
		{
			Motion::AddSlide(board, picture->RenderTransform, L"TranslateX", 0, pdx, 0, kFly);
			Motion::AddSlide(board, picture->RenderTransform, L"TranslateY", 0, pdy, 0, kFly);
			Motion::AddSlide(board, picture->RenderTransform, L"ScaleX", 1, pscale, 0, kFly);
			Motion::AddSlide(board, picture->RenderTransform, L"ScaleY", 1, pscale, 0, kFly);
		}
		f->started = GetTickCount64();
		board->Begin();
	}
}

Point NameFlight::RestSpot(TextBlock^ name, ListViewItem^ container)
{
	FrameworkElement^ frame = TheFrame();
	FrameworkElement^ tilt = Motion::TemplatePart(container, L"TiltContainer");
	UIElement^ parent = tilt != nullptr ? dynamic_cast<UIElement^>(VisualTreeHelper::GetParent(tilt)) : nullptr;
	if (parent == nullptr)
	{
		return name->TransformToVisual(frame)->TransformPoint(Point(0, 0));  // another template: no tilt known
	}
	const Point inside = name->TransformToVisual(tilt)->TransformPoint(Point(0, 0));
	Rect slot = LayoutInformation::GetLayoutSlot(tilt);
	return parent->TransformToVisual(frame)->TransformPoint(Point(slot.X + inside.X, slot.Y + inside.Y));
}

UIElement^ NameFlight::BoxOf(Image^ picture)
{
	auto box = picture != nullptr ? dynamic_cast<UIElement^>(VisualTreeHelper::GetParent(picture)) : nullptr;
	return box != nullptr ? box : picture;
}

void NameFlight::Leave(TextBlock^ rowName, Point spot, String^ jid, Image^ rowPicture)
{
	if (g_flight != nullptr)
	{
		return;
	}
	Flight *f = Open();
	TextBlock^ from = Twin(rowName);
	TextBlock^ to = TitleTwin(rowName->Text);
	const Point title = TitleSpot();
	NoteStage(L"Leave (the tap)", f->canvas);
	Note(g_titleKnown ? L"title, measured before" : L"title, assumed", title.X, title.Y);
	Note(L"row name at rest", spot.X, spot.Y);
	Note(L"popup origin used", f->origin.X, f->origin.Y);
	Place(f, to, title);
	Place(f, from, spot);
	FrameworkElement^ picture = PictureTwin(f, rowPicture, kRowPicture, spot, kRowPictureX, kRowPictureY);
	Fly(f, from, spot, to, title, picture, title.X + kTitlePictureX - spot.X - kRowPictureX,
		title.Y + kTitlePictureY - spot.Y - kRowPictureY, kTitlePicture / kRowPicture);
	rowName->Opacity = 0;  // its twin stands for it: two texts a hair apart read as bold
	if (picture != nullptr)
	{
		BoxOf(rowPicture)->Opacity = 0;  // shown again with the name (ChatPage::OpenFrom)
	}
	g_came = jid->Data();
}

bool NameFlight::Flying()
{
	return g_flight != nullptr && g_flight->returning == nullptr;
}

void NameFlight::Arrive(TextBlock^ title, UIElement^ pictureBox)
{
	SetTitleSpot(title);  // as it stands: the next name flies exactly there
	NoteStage(L"Arrive (the chat page loaded)", g_flight != nullptr ? g_flight->canvas : nullptr);
	Note(L"title, measured now", g_titleX, g_titleY);
	if (!Flying())
	{
		title->Opacity = 1;  // no flight, or its guard ended it: the title as it is
		pictureBox->Opacity = 1;
		return;
	}
	// Under a page still half clear the title would dim as they swap: not
	// before the page's own fade in is over.
	const double flown = (GetTickCount64() - g_flight->started) / 1000.0;
	EndAfter(kFly - flown > kPageIn ? kFly - flown : kPageIn, g_flight->id, [title, pictureBox]()
	{
		title->Opacity = 1;
		pictureBox->Opacity = 1;
	});
}

bool NameFlight::Return(TextBlock^ title, String^ jid, Image^ picture)
{
	FrameworkElement^ frame = TheFrame();
	if (g_flight != nullptr || frame == nullptr || g_came.empty() || g_came != jid->Data())
	{
		return false;
	}
	g_came.clear();
	SetTitleSpot(title);
	const Point at = TitleSpot();
	NoteStage(L"Return (Back)", nullptr);
	Note(L"title, measured now", at.X, at.Y);
	Flight *f = Open();
	f->standing = Twin(title);
	f->returning = jid;
	Place(f, f->standing, at);
	title->Opacity = 0;  // shown again by the page when it next opens (ChatPage::OnNavigatedTo)
	f->standingPicture = PictureTwin(f, picture, kTitlePicture, at, kTitlePictureX, kTitlePictureY);
	if (f->standingPicture != nullptr)
	{
		BoxOf(picture)->Opacity = 0;  // as the title
	}
	return true;
}

String^ NameFlight::Returning()
{
	return g_flight != nullptr ? g_flight->returning : nullptr;
}

void NameFlight::Land(TextBlock^ rowName, Point spot, Image^ rowPicture)
{
	if (g_flight == nullptr || g_flight->standing == nullptr)
	{
		return;
	}
	Flight *f = g_flight;
	f->returning = nullptr;
	TextBlock^ to = Twin(rowName);
	Place(f, to, spot);
	NoteStage(L"Land (the main page is back)", f->canvas);
	Note(L"row name at rest", spot.X, spot.Y);
	Note(L"popup origin used", f->origin.X, f->origin.Y);
	const Point title = TitleSpot();
	// No row picture to land in: the copy goes with the flight's end, where it stood.
	FrameworkElement^ picture = rowPicture != nullptr ? f->standingPicture : nullptr;
	Fly(f, f->standing, title, to, spot, picture, spot.X + kRowPictureX - title.X - kTitlePictureX,
		spot.Y + kRowPictureY - title.Y - kTitlePictureY, kRowPicture / kTitlePicture);
	rowName->Opacity = 0;
	UIElement^ box = picture != nullptr ? BoxOf(rowPicture) : nullptr;
	if (box != nullptr)
	{
		box->Opacity = 0;
	}
	EndAfter(kFly > kPageIn ? kFly : kPageIn, f->id, [rowName, box]()
	{
		rowName->Opacity = 1;
		if (box != nullptr)
		{
			box->Opacity = 1;
		}
	});
}

void NameFlight::Cancel()
{
	End();
}
