#pragma once

// Кнопка «назад»: на телефоне 8.1 - аппаратная (HardwareButtons.BackPressed),
// на Windows 10 - SystemNavigationManager.BackRequested (стрелка в заголовке
// окна на столе; аппаратная кнопка Windows 10 Mobile приходит этим же
// событием).
//
// Сама кнопка ничего не листает: без обработчика на телефоне она закрывает
// приложение прямо из открытого чата. Порядок - как в App.OnBackPressed C#:
// сначала своё у страницы (закрыть поиск, ответ, выбор реакции - IHandlesBack),
// потом Frame.GoBack, а если некуда - отдать системе.
//
// Стрелка Windows 10, в отличие от телефонной кнопки, сама не показывается:
// ею распоряжается приложение, поэтому она зажигается ровно тогда, когда есть
// куда возвращаться (Shims\PhoneButtons.cs C#-сборки для Windows 10).

#include <functional>

namespace WhatsApp { namespace Back {

// Один раз, когда у окна уже есть Frame.
void attach(Windows::UI::Xaml::Controls::Frame ^frame);

// Своё «назад» открытой страницы: true - разобралась сама. Страница ставит
// его в OnNavigatedTo и снимает в OnNavigatedFrom.
void setPageHandler(const std::function<bool ()> &handler);
void clearPageHandler();

// Стрелка Windows 10 - заново по Frame.CanGoBack. После правки BackStack
// (переход на вход или в список с очисткой истории): Navigated уже прошёл,
// когда назад ещё было куда.
void update();

}} // namespace WhatsApp::Back
