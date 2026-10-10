#pragma once

// Плитка фото или видео в медиа чата (ChatMediaPage) - квадрат с картинкой
// (Sup ChatInfoPage: сетка по три в ряд, превью под файлом, ▶ и длина у
// видео, ⤓ у не скачанного, кольцо, пока качается).
//
// Строится в коде по строке client/chatmediamodel целиком, как пузырь
// сообщения (app/controls/messagebubble): превью из сообщения - байтами
// (ImageLoader::fromBytes), а байты через привязку не передать. В шаблоне:
//
//   <app:MediaCell Item="{Binding}" Version="{Binding version}"
//                  Busy="{Binding busy}" Failed="{Binding failed}" />
//
// Item - строка моста (номер - qx::rowOf, модель - её роль model), Version
// сменился - перестроить, Busy и Failed - кольцо и значок на месте. Нажатия
// плитка не ловит: это ItemClick списка (страница).

#include <memory>

namespace wa {
class ChatMediaModel;
struct MediaItem;
}

namespace WhatsApp
{
    [Windows::Foundation::Metadata::WebHostHidden]
    public ref class MediaCell sealed : Windows::UI::Xaml::Controls::ContentControl
    {
    public:
        MediaCell();

        static property Windows::UI::Xaml::DependencyProperty ^ItemProperty
        {
            Windows::UI::Xaml::DependencyProperty ^get();
        }
        static property Windows::UI::Xaml::DependencyProperty ^VersionProperty
        {
            Windows::UI::Xaml::DependencyProperty ^get();
        }
        static property Windows::UI::Xaml::DependencyProperty ^BusyProperty
        {
            Windows::UI::Xaml::DependencyProperty ^get();
        }
        static property Windows::UI::Xaml::DependencyProperty ^FailedProperty
        {
            Windows::UI::Xaml::DependencyProperty ^get();
        }

        property Platform::Object ^Item
        {
            Platform::Object ^get();
            void set(Platform::Object ^value);
        }
        property Platform::Object ^Version
        {
            Platform::Object ^get();
            void set(Platform::Object ^value);
        }
        property Platform::Object ^Busy
        {
            Platform::Object ^get();
            void set(Platform::Object ^value);
        }
        property Platform::Object ^Failed
        {
            Platform::Object ^get();
            void set(Platform::Object ^value);
        }
        // Сторона квадрата (точки); 0 - по ширине места.
        property double Side
        {
            double get() { return side_; }
            void set(double value) { side_ = value; }
        }

    private:
        static void OnItemChanged(Windows::UI::Xaml::DependencyObject ^d,
                                  Windows::UI::Xaml::DependencyPropertyChangedEventArgs ^e);
        static void OnVersionChanged(Windows::UI::Xaml::DependencyObject ^d,
                                     Windows::UI::Xaml::DependencyPropertyChangedEventArgs ^e);
        static void OnStateChanged(Windows::UI::Xaml::DependencyObject ^d,
                                   Windows::UI::Xaml::DependencyPropertyChangedEventArgs ^e);

        void refresh();
        void build(const wa::MediaItem &m);
        void showState();
        bool stillShows(const QString &id, int version) const;
        wa::ChatMediaModel *modelOf(Platform::Object ^item) const;

        static Windows::UI::Xaml::DependencyProperty ^s_itemProperty;
        static Windows::UI::Xaml::DependencyProperty ^s_versionProperty;
        static Windows::UI::Xaml::DependencyProperty ^s_busyProperty;
        static Windows::UI::Xaml::DependencyProperty ^s_failedProperty;

        QPointer<wa::ChatMediaModel> model_;
        QString shownId_;
        int shownVersion_;
        double side_;
        bool video_;
        bool downloaded_;
        Windows::UI::Xaml::Controls::ProgressRing ^ring_;
        Windows::UI::Xaml::Controls::TextBlock ^glyph_;
        Windows::UI::Xaml::FrameworkElement ^plate_;
    };
}
