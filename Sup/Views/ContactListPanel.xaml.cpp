//
// ContactListPanel.xaml.cpp
//

#include "pch.h"
#include "Views\ContactListPanel.xaml.h"
#include "Services\AppHost.h"

using namespace Sup::Views;
using namespace Sup::Services;

using namespace Platform;
using namespace Windows::UI::Xaml;

ContactListPanel::ContactListPanel()
	: _subscription(0)
{
	InitializeComponent();
	List->ItemsSource = AppHost::Current().Contacts().Items();
	WeakReference weak(this);
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		ContactListPanel^ self = weak.Resolve<ContactListPanel>();
		if (self == nullptr || self->_subscription != 0)
		{
			return;
		}
		self->_subscription = AppHost::Current().Contacts().Subscribe([weak]()
		{
			if (ContactListPanel^ panel = weak.Resolve<ContactListPanel>())
			{
				panel->ShowEmpty();
			}
		});
		self->ShowEmpty();
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (ContactListPanel^ self = weak.Resolve<ContactListPanel>())
		{
			AppHost::Current().Contacts().Unsubscribe(self->_subscription);
			self->_subscription = 0;
		}
	});
}

void ContactListPanel::ShowEmpty()
{
	ViewModels::ContactListModel &contacts = AppHost::Current().Contacts();
	Empty->Visibility = contacts.IsLoaded() && contacts.Items()->Size == 0 ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
}
