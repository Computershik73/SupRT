//
// Overlay.cpp
//

#include "pch.h"
#include "Controls\Overlay.h"
#include "Controls\BarRoom.h"

#include <vector>

using namespace Sup::Controls;

using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
	struct Layer
	{
		Page^ page;
		std::function<void()> gone;
		std::function<void(bool)> away;
	};

	WeakReference g_frame;
	std::vector<Layer> *g_layers = nullptr;  // bottom first; never freed: lives as the app
	WeakReference g_barPage;  // the page under whose app bar the layers hid
	bool g_covered = false;   // Cover's last word while layers are up
	bool g_parked = false;    // the layers are put away: the frame shows another page
	int g_parkDepth = 0;      // the page under's back stack depth

	Frame^ TheFrame()
	{
		return g_frame.Resolve<Frame>();
	}

	// The template's Grid: the pages' ContentPresenter, then the layers
	// (SupFrameStyle). Taken by place, not by name: a search by name walks the
	// whole page first.
	Panel^ Root()
	{
		Frame^ frame = TheFrame();
		if (frame == nullptr)
		{
			return nullptr;
		}
		frame->ApplyTemplate();
		if (Windows::UI::Xaml::Media::VisualTreeHelper::GetChildrenCount(frame) == 0)
		{
			return nullptr;
		}
		auto border = dynamic_cast<Border^>(Windows::UI::Xaml::Media::VisualTreeHelper::GetChild(frame, 0));
		auto root = border != nullptr ? dynamic_cast<Panel^>(border->Child) : nullptr;
		return root != nullptr && root->Children->Size == 2 ? root : nullptr;
	}

	Panel^ Layers()
	{
		Panel^ root = Root();
		return root != nullptr ? dynamic_cast<Panel^>(root->Children->GetAt(1)) : nullptr;
	}

	CommandBar^ BarOf(Page^ page)
	{
		return page != nullptr ? dynamic_cast<CommandBar^>(page->BottomAppBar) : nullptr;
	}

	Page^ Under()
	{
		Frame^ frame = TheFrame();
		return frame != nullptr ? dynamic_cast<Page^>(frame->Content) : nullptr;
	}

	// The page under while layers are over it: no hits, no app bar, not drawn if covered.
	void CoverUnder()
	{
		Page^ under = Under();
		CommandBar^ bar = BarOf(under);
		if (bar != nullptr && bar->Visibility == Visibility::Visible)
		{
			bar->Visibility = Visibility::Collapsed;
			g_barPage = WeakReference(under);
		}
		if (FrameworkElement^ pages = Overlay::Pages())
		{
			pages->IsHitTestVisible = false;
			pages->Opacity = g_covered ? 0 : 1;
		}
	}

	// The page under as it was before the first layer.
	void Uncover()
	{
		if (FrameworkElement^ pages = Overlay::Pages())
		{
			pages->Opacity = 1;
			pages->IsHitTestVisible = true;
		}
		Page^ under = Under();
		if (Page^ hid = g_barPage.Resolve<Page>())
		{
			if (hid == under && BarOf(hid) != nullptr)
			{
				BarOf(hid)->Visibility = Visibility::Visible;
			}
		}
		g_barPage = WeakReference();
		BarRoom::Track(under);
	}
}

namespace
{
	void SetAway(bool away)
	{
		std::vector<Layer> layers(*g_layers);  // a callback may change the stack
		for (auto &layer : layers)
		{
			if (layer.away)
			{
				layer.away(away);
			}
		}
	}

	void Park(int depth)
	{
		g_parked = true;
		g_parkDepth = depth;
		if (Panel^ layers = Layers())
		{
			layers->Visibility = Visibility::Collapsed;
		}
		Uncover();
		SetAway(true);
	}

	void Unpark()
	{
		g_parked = false;
		if (Panel^ layers = Layers())
		{
			layers->Visibility = Visibility::Visible;
		}
		CoverUnder();
		BarRoom::Track(g_layers->back().page);
		SetAway(false);
	}

	void DropParked()
	{
		g_parked = false;
		if (Panel^ layers = Layers())
		{
			layers->Visibility = Visibility::Visible;
		}
		while (Overlay::Any())
		{
			Overlay::Remove(Overlay::Top());
		}
	}
}

void Overlay::Watch(Frame^ frame)
{
	g_frame = WeakReference(frame);
	// Another page: the layers are put away, the frame's transition brings it;
	// Back to the page under brings them back (Overlay.h).
	frame->Navigating += ref new NavigatingCancelEventHandler([](Object^, NavigatingCancelEventArgs^ e)
	{
		if (g_parked)
		{
			if (e->NavigationMode != NavigationMode::Back)
			{
				DropParked();  // on, not back: the page under is left for good
			}
		}
		else if (Any())
		{
			// Only layers that can be put away are (away given): the call's Gone
			// must run, or its recede stays on the next page and shrinks it.
			bool parkable = true;
			for (auto &layer : *g_layers)
			{
				parkable = parkable && static_cast<bool>(layer.away);
			}
			Frame^ frame = TheFrame();
			if (parkable && frame != nullptr)
			{
				Park(frame->BackStackDepth);
			}
			else
			{
				while (Any())
				{
					Remove(Top());
				}
			}
		}
	});
	frame->Navigated += ref new NavigatedEventHandler([](Object^, NavigationEventArgs^ e)
	{
		Frame^ frame = TheFrame();
		if (!g_parked || frame == nullptr || e->NavigationMode != NavigationMode::Back)
		{
			return;
		}
		if (frame->BackStackDepth == g_parkDepth)
		{
			Unpark();  // after BarRoom's own Navigated (watched first): the layer's room
		}
		else if (frame->BackStackDepth < g_parkDepth)
		{
			DropParked();
		}
	});
}

void Overlay::Push(Page^ layer, std::function<void()> gone, std::function<void(bool)> away)
{
	Panel^ layers = Layers();
	if (layer == nullptr || layers == nullptr)
	{
		return;
	}
	if (g_layers == nullptr)
	{
		g_layers = new std::vector<Layer>();
	}
	if (g_parked)
	{
		DropParked();  // put away under a page that is no longer on screen
	}
	if (g_layers->empty())
	{
		g_covered = false;
		CoverUnder();
	}
	Layer entry;
	entry.page = layer;
	entry.gone = gone;
	entry.away = away;
	g_layers->push_back(entry);
	layers->Children->Append(layer);
	BarRoom::Track(layer);
}

void Overlay::Remove(Page^ layer)
{
	if (g_layers == nullptr || layer == nullptr)
	{
		return;
	}
	for (auto it = g_layers->begin(); it != g_layers->end(); ++it)
	{
		if (it->page == layer)
		{
			std::function<void()> gone = it->gone;
			g_layers->erase(it);
			if (Panel^ layers = Layers())
			{
				unsigned index = 0;
				if (layers->Children->IndexOf(layer, &index))
				{
					layers->Children->RemoveAt(index);
				}
			}
			if (g_layers->empty())
			{
				if (g_parked)
				{
					g_parked = false;  // nothing left to bring back
					if (Panel^ panel = Layers())
					{
						panel->Visibility = Visibility::Visible;
					}
				}
				Uncover();
			}
			else
			{
				BarRoom::Track(g_layers->back().page);
			}
			if (gone)
			{
				gone();
			}
			return;
		}
	}
}

bool Overlay::Any()
{
	return g_layers != nullptr && !g_layers->empty() && !g_parked;
}

Page^ Overlay::Top()
{
	return Any() ? g_layers->back().page : nullptr;
}

FrameworkElement^ Overlay::Pages()
{
	Panel^ root = Root();
	return root != nullptr ? dynamic_cast<FrameworkElement^>(root->Children->GetAt(0)) : nullptr;
}

void Overlay::Cover(bool covered)
{
	g_covered = covered && Any();
	if (FrameworkElement^ pages = Pages())
	{
		pages->Opacity = g_covered ? 0 : 1;
	}
}
