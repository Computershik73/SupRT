//
// TabHeader.cpp
//

#include "pch.h"
#include "Views\TabHeader.h"
#include "Controls\Loc.h"

using namespace Sup::Views;

using namespace Platform;
using namespace Windows::UI;
using namespace Windows::UI::Text;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Input;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Shapes;

namespace
{
	Brush^ Resource(const wchar_t *key)
	{
		return safe_cast<Brush^>(Application::Current->Resources->Lookup(ref new String(key)));
	}
}

TabHeader::TabHeader()
{
	_root = ref new Grid();
	RowDefinition^ labels = ref new RowDefinition();
	labels->Height = GridLength(1, GridUnitType::Star);
	_root->RowDefinitions->Append(labels);
	RowDefinition^ bar = ref new RowDefinition();
	bar->Height = GridLength(1, GridUnitType::Auto);
	_root->RowDefinitions->Append(bar);
	Content = _root;
}

void TabHeader::Attach(Pivot^ pivot, const std::vector<String^> &keys)
{
	_root->ColumnDefinitions->Clear();
	_root->Children->Clear();
	_badges.clear();
	if (Pivot^ old = _pivot.Resolve<Pivot>())
	{
		old->SelectionChanged -= _selectionToken;
	}
	_pivot = WeakReference(pivot);

	for (size_t i = 0; i < keys.size(); ++i)
	{
		if (i > 0)
		{
			ColumnDefinition^ gap = ref new ColumnDefinition();
			gap->Width = GridLength(6.4);  // 8
			_root->ColumnDefinitions->Append(gap);
		}
		ColumnDefinition^ column = ref new ColumnDefinition();
		column->Width = GridLength(1, GridUnitType::Star);
		_root->ColumnDefinitions->Append(column);

		StackPanel^ cell = ref new StackPanel();
		cell->Orientation = Orientation::Horizontal;
		cell->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Bottom;
		cell->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Center;
		Grid::SetColumn(cell, static_cast<int>(i * 2));

		TextBlock^ label = ref new TextBlock();
		label->FontWeight = FontWeights::Light;
		label->FontSize = 25.6;  // 32
		label->Margin = Thickness(0, 6.4, 0, 6.4);  // 0,8,0,8
		label->TextWrapping = TextWrapping::NoWrap;
		label->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Bottom;
		label->Foreground = Resource(L"PhoneForegroundBrush");
		Controls::Loc::SetKey(label, keys[i]);
		cell->Children->Append(label);

		Badge badge;
		badge.grid = ref new Grid();
		badge.grid->Margin = Thickness(6.4, 2.4, 0, 0);  // 8,3,0,0
		badge.grid->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Center;
		badge.grid->MinWidth = 19.2;  // 24
		badge.grid->Height = 19.2;
		badge.grid->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
		badge.circle = ref new Ellipse();
		badge.circle->Width = 19.2;
		badge.circle->Height = 19.2;
		badge.grid->Children->Append(badge.circle);
		badge.count = ref new TextBlock();
		badge.count->Margin = Thickness(3.2, 0, 3.2, 0);  // 4,0,4,0
		badge.count->FontSize = 12.8;  // 16
		badge.count->TextWrapping = TextWrapping::NoWrap;
		badge.count->Foreground = ref new SolidColorBrush(Colors::White);
		badge.count->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Center;
		badge.count->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Center;
		badge.grid->Children->Append(badge.count);
		cell->Children->Append(badge.grid);
		_badges.push_back(badge);
		_root->Children->Append(cell);

		// The whole column takes the tap, not only the letters.
		Rectangle^ hit = ref new Rectangle();
		hit->Fill = ref new SolidColorBrush(Colors::Transparent);
		Grid::SetColumn(hit, static_cast<int>(i * 2));
		const int index = static_cast<int>(i);
		WeakReference weakPivot(pivot);
		hit->Tapped += ref new TappedEventHandler([weakPivot, index](Object^, TappedRoutedEventArgs^)
		{
			if (Pivot^ p = weakPivot.Resolve<Pivot>())
			{
				p->SelectedIndex = index;
			}
		});
		_root->Children->Append(hit);
	}

	_bar = ref new Rectangle();
	_bar->Fill = Resource(L"PhoneForegroundBrush");
	_bar->Height = 2.4;  // 3
	Grid::SetRow(_bar, 1);
	_root->Children->Append(_bar);

	WeakReference weak(this);
	_selectionToken = pivot->SelectionChanged += ref new SelectionChangedEventHandler([weak](Object^ sender, SelectionChangedEventArgs^)
	{
		if (TabHeader^ self = weak.Resolve<TabHeader>())
		{
			self->Select(safe_cast<Pivot^>(sender)->SelectedIndex);
		}
	});
	Select(pivot->SelectedIndex);
}

void TabHeader::SetCount(int index, int count)
{
	if (index < 0 || index >= static_cast<int>(_badges.size()))
	{
		return;
	}
	Badge &badge = _badges[index];
	badge.grid->Visibility = count > 0 ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	badge.count->Text = count > 0 ? count.ToString() : L"";
}

void TabHeader::Select(int index)
{
	if (index < 0)
	{
		index = 0;
	}
	Grid::SetColumn(_bar, index * 2);
	for (size_t i = 0; i < _badges.size(); ++i)
	{
		_badges[i].circle->Fill = static_cast<int>(i) == index ? Resource(L"SupAccentBrush") : Resource(L"PhoneMidBrush");
	}
}
