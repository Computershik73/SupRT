//
// App.xaml.cpp
//

#include "pch.h"
#include "MainPage.xaml.h"

using namespace BoundsProbe;

using namespace Platform;
using namespace Windows::ApplicationModel::Activation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;

App::App()
{
	InitializeComponent();
}

void App::OnLaunched(LaunchActivatedEventArgs^ args)
{
	auto rootFrame = dynamic_cast<Frame^>(Window::Current->Content);
	if (rootFrame == nullptr)
	{
		rootFrame = ref new Frame();
		rootFrame->Navigate(MainPage::typeid, args->Arguments);
		Window::Current->Content = rootFrame;
	}
	Window::Current->Activate();
}
