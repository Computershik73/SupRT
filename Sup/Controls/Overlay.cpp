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
	};

	WeakReference g_frame;
	std::vector<Layer> *g_layers = nullptr;  // bottom first; never freed: lives as the app
	WeakReference g_barPage;  // the page under whose app bar the layers hid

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

void Overlay::Watch(Frame^ frame)
{
	g_frame = WeakReference(frame);
	// Another page: the layers go at once, the frame's transition brings it.
	frame->Navigating += ref new NavigatingCancelEventHandler([](Object^, NavigatingCancelEventArgs^)
	{
		while (Any())
		{
			Remove(Top());
		}
	});
}

void Overlay::Push(Page^ layer, std::function<void()> gone)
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
	if (g_layers->empty())
	{
		Page^ under = Under();
		CommandBar^ bar = BarOf(under);
		if (bar != nullptr && bar->Visibility == Visibility::Visible)
		{
			bar->Visibility = Visibility::Collapsed;
			g_barPage = WeakReference(under);
		}
		if (FrameworkElement^ pages = Pages())
		{
			pages->IsHitTestVisible = false;
		}
	}
	Layer entry;
	entry.page = layer;
	entry.gone = gone;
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
	return g_layers != nullptr && !g_layers->empty();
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
	if (FrameworkElement^ pages = Pages())
	{
		pages->Opacity = covered && Any() ? 0 : 1;
	}
}

Panel^ Overlay::Host()
{
	return Layers();
}
