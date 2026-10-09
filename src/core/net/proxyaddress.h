#pragma once

// Адрес прокси, как его ввели на странице настроек (ProxyAddress и
// OnSaveNetwork из Pages/SettingsPage.xaml.cs C#-приложения).
//
// Прокси в России - это то, без чего WhatsApp не работает вовсе, а адрес
// люди не набирают по полям, а вставляют целиком из того места, где его
// дали: «socks5://user:pass@1.2.3.4:1080», «[2001:db8::1]:1080»,
// «proxy.example:3128». Поэтому поле узла понимает адрес целиком: схема,
// логин с паролем, узел, порт. Найденное в адресе важнее полей рядом -
// человек вставил то, что ему дали, а в полях могло остаться старое.
//
// Правила - те же, что в C#, до мелочей (их проверяет тест на столе):
//   * схема до «://»: всё, что начинается с socks, - SOCKS5 (имена разрешает
//     прокси), https - CONNECT по TLS до прокси, остальное - HTTP CONNECT;
//   * путь после первого «/» отбрасывается;
//   * логин - до последнего «@», пароль - после первого «:» в нём, оба
//     раскодируются из %XX (как Uri.UnescapeDataString: «+» остаётся «+»);
//   * «[v6]:порт» - узел без скобок; голый IPv6 (несколько «:») - узел
//     целиком, без порта; одно «:» - узел и порт;
//   * порт, не разобравшийся числом, - «порта не было» (0).
//
// Проверка - отдельно (resolve): порт 1..65535 нужен, только если узел не
// пуст; пустой узел - «напрямую», и порт тогда не хранится.
//
// Обычный Qt без WinRT: разбор - чистая функция, её проверяет тест на
// настольном Qt.

#include <QtCore/QString>

namespace wa { namespace net {

struct ProxyAddress
{
    QString type;       // "http" | "https" | "socks5"; пусто - схемы не было
    bool hasUser;       // в адресе был логин («user[:pass]@»)
    QString user;
    QString password;
    QString host;       // без скобок у IPv6; пусто - напрямую
    int port;           // 0 - порта не было

    ProxyAddress() : hasUser(false), port(0) {}

    static ProxyAddress parse(const QString &text);
};

// Что сохранить, собранное из полей страницы. error не пуст - сохранять
// нельзя, это текст для человека.
struct ProxyChoice
{
    QString type;       // "http" | "https" | "socks5"
    QString host;
    int port;           // 0, если узел пуст
    QString user;
    QString password;
    QString error;

    ProxyChoice() : port(0) {}
};

// Поля как введены: type - выбранный вид, portText - текст поля порта.
ProxyChoice resolve(const QString &type, const QString &hostField, const QString &portText,
                    const QString &user, const QString &password);

}} // namespace wa::net
