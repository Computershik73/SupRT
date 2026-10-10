#pragma once

// ui3: запасной шрифт смайлов для всего текста приложения на телефоне 8.1
// (Sup main.cpp: Noto Emoji - подстановка для всех семейств интерфейса).
//
// Segoe WP Emoji (цветные смайлы телефона 8.1) знает только смайлы Unicode 6.x (core/text/emoji.h).
// Само решение - в словаре телефона (themes/PhoneTheme.xaml): системные
// семейства Segoe WP заведены там заново со списком запасных «Segoe WP Emoji, Segoe UI Emoji,
// Noto Emoji из пакета». Шаблоны системы и наши начертания берут их из
// словаря, а текст без своего шрифта (TextBlock в странице, в пузыре)
// наследует его от предка - ему шрифт ставит apply(): кадр (App) и пузырь
// (MessageBubble, он в ListViewItem). Разбивки строк по знакам нет: мост не
// привязывает Run.Text, а список запасных делает это сам.
//
// На Windows 10 Segoe UI Emoji свежий: text() - nullptr, apply() ничего не
// делает, словарь стола не меняется.

namespace WhatsApp { namespace EmojiFont {

// PhoneFontFamilyNormal словаря телефона (со списком запасных) или nullptr.
// Только поток окна, после того как словарь оформления подмешан.
Windows::UI::Xaml::Media::FontFamily ^text();

// Шрифт text() - элементу, от которого его унаследует текст внутри.
void apply(Windows::UI::Xaml::Controls::Control ^control);

}} // namespace WhatsApp::EmojiFont
