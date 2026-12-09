//
// App.xaml.h
// The bounds probe (../README.md): the template's App, one frame, one page.
//

#pragma once

#include "App.g.h"

namespace BoundsProbe
{
	public ref class App sealed
	{
	public:
		App();

	protected:
		virtual void OnLaunched(Windows::ApplicationModel::Activation::LaunchActivatedEventArgs^ args) override;
	};
}
