//
// Dialogs.cpp
//

#include "pch.h"
#include "Services\Dialogs.h"
#include "Services\AppHost.h"

using namespace Sup::Services;

using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;

TextBlock^ Dialogs::Body(String^ text)
{
	auto block = ref new TextBlock();
	block->Text = text;
	block->TextWrapping = TextWrapping::Wrap;
	block->FontSize = 19.2;  // the phone's MessageDialog text (PhoneFontSizeMedium x 0.8)
	return block;
}

void Dialogs::Show(ContentDialog^ dialog, std::function<void(ContentDialogResult)> done)
{
	try
	{
		concurrency::create_task(dialog->ShowAsync()).then([done](concurrency::task<ContentDialogResult> t)
		{
			ContentDialogResult answer;
			try
			{
				answer = t.get();
			}
			catch (Exception^)
			{
				return;  // another dialog is up
			}
			if (done)
			{
				done(answer);
			}
		}, concurrency::task_continuation_context::use_current());
	}
	catch (Exception^)
	{
		// Another dialog is up.
	}
}

void Dialogs::Tell(String^ text, String^ title)
{
	Localizer &loc = AppHost::Current().Localizer();
	auto dialog = ref new ContentDialog();
	if (title != nullptr && !title->IsEmpty())
	{
		dialog->Title = loc.Lower(title);
	}
	dialog->Content = Body(text);
	dialog->PrimaryButtonText = loc.Get(L"OkLower");
	Show(dialog, nullptr);
}

void Dialogs::Ask(String^ title, String^ text, String^ yes, String^ no, std::function<void(bool)> done)
{
	auto dialog = ref new ContentDialog();
	if (title != nullptr && !title->IsEmpty())
	{
		dialog->Title = AppHost::Current().Localizer().Lower(title);
	}
	dialog->Content = Body(text);
	dialog->PrimaryButtonText = yes;
	dialog->SecondaryButtonText = no;
	Show(dialog, [done](ContentDialogResult answer)
	{
		if (done)
		{
			done(answer == ContentDialogResult::Primary);
		}
	});
}
