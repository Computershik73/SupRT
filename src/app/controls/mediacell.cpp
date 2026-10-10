#include "pch.h"
#include "controls/mediacell.h"

#include <memory>

#include "media/imageloader.h"

#include "chatmediamodel.h"

using namespace WhatsApp;
using namespace Platform;
using namespace Windows::UI;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Data;
using namespace Windows::UI::Xaml::Interop;
using namespace Windows::UI::Xaml::Media;

namespace
{
    // Segoe UI Symbol: играть, скачать, повторить.
    const ushort kPlayGlyph = 0xE102;
    const ushort kDownloadGlyph = 0xE118;
    const ushort kRetryGlyph = 0xE117;

    bool boxedBool(Object ^value)
    {
        IBox<bool> ^box = dynamic_cast<IBox<bool> ^>(value);
        return box != nullptr && box->Value;
    }

    SolidColorBrush ^dimBrush()
    {
        return ref new SolidColorBrush(ColorHelper::FromArgb(0x99, 0, 0, 0));
    }
}

DependencyProperty ^MediaCell::s_itemProperty = nullptr;
DependencyProperty ^MediaCell::s_versionProperty = nullptr;
DependencyProperty ^MediaCell::s_busyProperty = nullptr;
DependencyProperty ^MediaCell::s_failedProperty = nullptr;

DependencyProperty ^MediaCell::ItemProperty::get()
{
    if (!s_itemProperty) {
        s_itemProperty = DependencyProperty::Register(
            L"Item", TypeName(Object::typeid), TypeName(MediaCell::typeid),
            ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&MediaCell::OnItemChanged)));
    }
    return s_itemProperty;
}

DependencyProperty ^MediaCell::VersionProperty::get()
{
    if (!s_versionProperty) {
        s_versionProperty = DependencyProperty::Register(
            L"Version", TypeName(Object::typeid), TypeName(MediaCell::typeid),
            ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&MediaCell::OnVersionChanged)));
    }
    return s_versionProperty;
}

DependencyProperty ^MediaCell::BusyProperty::get()
{
    if (!s_busyProperty) {
        s_busyProperty = DependencyProperty::Register(
            L"Busy", TypeName(Object::typeid), TypeName(MediaCell::typeid),
            ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&MediaCell::OnStateChanged)));
    }
    return s_busyProperty;
}

DependencyProperty ^MediaCell::FailedProperty::get()
{
    if (!s_failedProperty) {
        s_failedProperty = DependencyProperty::Register(
            L"Failed", TypeName(Object::typeid), TypeName(MediaCell::typeid),
            ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&MediaCell::OnStateChanged)));
    }
    return s_failedProperty;
}

Object ^MediaCell::Item::get() { return GetValue(ItemProperty); }
void MediaCell::Item::set(Object ^value) { SetValue(ItemProperty, value); }
Object ^MediaCell::Version::get() { return GetValue(VersionProperty); }
void MediaCell::Version::set(Object ^value) { SetValue(VersionProperty, value); }
Object ^MediaCell::Busy::get() { return GetValue(BusyProperty); }
void MediaCell::Busy::set(Object ^value) { SetValue(BusyProperty, value); }
Object ^MediaCell::Failed::get() { return GetValue(FailedProperty); }
void MediaCell::Failed::set(Object ^value) { SetValue(FailedProperty, value); }

MediaCell::MediaCell()
    : shownVersion_(0)
    , side_(0)
    , video_(false)
    , downloaded_(false)
{
    // Свойства - до первой привязки на этом элементе (как у пузыря).
    DependencyProperty ^registered = ItemProperty;
    registered = VersionProperty;
    registered = BusyProperty;
    registered = FailedProperty;
    (void)registered;
    HorizontalContentAlignment = Windows::UI::Xaml::HorizontalAlignment::Stretch;
    VerticalContentAlignment = Windows::UI::Xaml::VerticalAlignment::Stretch;
}

void MediaCell::OnItemChanged(DependencyObject ^d, DependencyPropertyChangedEventArgs ^e)
{
    MediaCell ^self = dynamic_cast<MediaCell ^>(d);
    if (self == nullptr)
        return;
    self->model_ = self->modelOf(e->NewValue);
    self->refresh();
}

void MediaCell::OnVersionChanged(DependencyObject ^d, DependencyPropertyChangedEventArgs ^)
{
    if (MediaCell ^self = dynamic_cast<MediaCell ^>(d))
        self->refresh();
}

void MediaCell::OnStateChanged(DependencyObject ^d, DependencyPropertyChangedEventArgs ^)
{
    if (MediaCell ^self = dynamic_cast<MediaCell ^>(d))
        self->showState();
}

wa::ChatMediaModel *MediaCell::modelOf(Object ^item) const
{
    ICustomPropertyProvider ^provider = dynamic_cast<ICustomPropertyProvider ^>(item);
    if (provider == nullptr)
        return nullptr;
    ICustomProperty ^property = provider->GetCustomProperty(L"model");
    if (property == nullptr)
        return nullptr;
    return qx::unwrap<wa::ChatMediaModel>(property->GetValue(item));
}

bool MediaCell::stillShows(const QString &id, int version) const
{
    return shownId_ == id && shownVersion_ == version;
}

void MediaCell::refresh()
{
    wa::ChatMediaModel *model = model_.data();
    const int row = qx::rowOf(Item);
    if (model == nullptr || row < 0 || row >= model->count()) {
        if (!shownId_.isEmpty()) {
            shownId_.clear();
            shownVersion_ = 0;
            ring_ = nullptr;
            glyph_ = nullptr;
            plate_ = nullptr;
            Content = nullptr;
        }
        return;
    }
    const wa::MediaItem &m = model->at(row);
    if (m.id == shownId_ && m.version == shownVersion_)
        return;
    build(m);
}

void MediaCell::build(const wa::MediaItem &m)
{
    shownId_ = m.id;
    shownVersion_ = m.version;
    video_ = m.isVideo();
    downloaded_ = !m.path.isEmpty();

    Grid ^grid = ref new Grid();
    grid->Margin = Thickness(2);
    grid->Background = ref new SolidColorBrush(ColorHelper::FromArgb(0x40, 0x80, 0x80, 0x80));
    if (side_ > 0) {
        grid->Width = side_;
        grid->Height = side_;
    }
    Image ^image = ref new Image();
    image->Stretch = Stretch::UniformToFill;
    grid->Children->Append(image);

    // Превью, затем (у фото) - сам файл; поздний ответ - только этой плитке.
    WeakReference weakSelf(this);
    WeakReference weakImage(image);
    const QString id = m.id;
    const int version = m.version;
    std::shared_ptr<bool> full = std::make_shared<bool>(false);
    const int side = side_ > 0 ? int(side_ * 1.5) : 240;
    if (!m.thumb.isEmpty()) {
        ImageLoader::fromBytes(m.thumb, side, [weakSelf, weakImage, id, version, full](ImageSource ^source) {
            MediaCell ^self = weakSelf.Resolve<MediaCell>();
            Image ^img = weakImage.Resolve<Image>();
            if (self != nullptr && img != nullptr && source != nullptr && !*full && self->stillShows(id, version))
                img->Source = source;
        });
    }
    if (!video_ && downloaded_) {
        ImageLoader::load(qx::str(m.path), side, [weakSelf, weakImage, id, version, full](ImageSource ^source) {
            MediaCell ^self = weakSelf.Resolve<MediaCell>();
            Image ^img = weakImage.Resolve<Image>();
            if (self == nullptr || img == nullptr || source == nullptr || !self->stillShows(id, version))
                return;
            *full = true;
            img->Source = source;
        });
    }

    // Значок посередине: ▶ у видео, ⤓ / ⟳ у не скачанного фото.
    TextBlock ^glyph = ref new TextBlock();
    glyph->FontFamily = ref new Windows::UI::Xaml::Media::FontFamily(L"Segoe UI Symbol");
    glyph->FontSize = 18;
    glyph->Foreground = ref new SolidColorBrush(Colors::White);
    glyph->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Center;
    glyph->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Center;
    Border ^plate = ref new Border();
    plate->Width = 40;
    plate->Height = 40;
    plate->CornerRadius = Windows::UI::Xaml::CornerRadius(20);
    plate->Background = dimBrush();
    plate->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Center;
    plate->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Center;
    plate->Child = glyph;
    grid->Children->Append(plate);
    glyph_ = glyph;
    plate_ = plate;

    // Длина видео (или «GIF») - внизу слева.
    QString length;
    if (m.kind == QLatin1String("gif"))
        length = QStringLiteral("GIF");
    else if (video_ && m.seconds > 0)
        length = QString::number(m.seconds / 60) + QLatin1Char(':')
               + QString::number(m.seconds % 60).rightJustified(2, QLatin1Char('0'));
    if (!length.isEmpty()) {
        TextBlock ^t = ref new TextBlock();
        t->Text = qx::str(length);
        t->FontSize = 12;
        t->Foreground = ref new SolidColorBrush(Colors::White);
        t->Margin = Thickness(6, 0, 0, 4);
        t->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Left;
        t->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Bottom;
        grid->Children->Append(t);
    }

    ProgressRing ^ring = ref new ProgressRing();
    ring->Width = 32;
    ring->Height = 32;
    ring->Foreground = ref new SolidColorBrush(Colors::White);
    grid->Children->Append(ring);
    ring_ = ring;

    Content = grid;
    showState();
}

void MediaCell::showState()
{
    if (ring_ == nullptr || glyph_ == nullptr || plate_ == nullptr)
        return;
    const bool busy = boxedBool(Busy);
    const bool failed = boxedBool(Failed);
    ring_->IsActive = busy;
    ring_->Visibility = busy ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
    const bool plate = !busy && (video_ || !downloaded_);
    plate_->Visibility = plate ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
    const ushort code = video_ ? kPlayGlyph : failed ? kRetryGlyph : kDownloadGlyph;
    glyph_->Text = qx::str(QString(QChar(code)));
}
