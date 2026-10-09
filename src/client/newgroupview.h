#pragma once

// Новая группа (Pages/NewGroupPage.xaml.cs C#): DataContext NewGroupPage,
// свой на каждое открытие (WaSession::createNewGroupView).
//
// Название и участники из контактов; создаёт группу сервер
// (wa_create_group), в ответ - её чат, и страница сразу открывает
// переписку, убирая себя из истории: «назад» из новой группы ведёт в
// список, а не к пустой форме.
//
// Контакты - своя модель, не вкладка главной: там список может быть
// отфильтрован поиском, а здесь нужен весь. Читается один раз при открытии.
//
// Отмеченные - набор jid, который страница пересчитывает по SelectedItems
// при каждом SelectionChanged (qx::rowOf + jidAt): SelectedItem(s) TwoWay
// через мост не работает, а номер строки сам по себе ненадёжен. Список
// после загрузки не меняется, так что jid по строке здесь устойчив.

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include "contactlistmodel.h"

namespace wa {

class WaSession;

class NewGroupView : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString subject READ subject WRITE setSubject NOTIFY subjectChanged)
    Q_PROPERTY(QString hint READ hint NOTIFY hintChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool canCreate READ canCreate NOTIFY canCreateChanged)
    Q_PROPERTY(ContactListModel *people READ people CONSTANT)

public:
    explicit NewGroupView(WaSession *session, QObject *parent = nullptr);

    QString subject() const { return subject_; }
    void setSubject(const QString &value);
    QString hint() const { return hint_; }
    bool busy() const { return loading_ || creating_; }
    bool canCreate() const;
    ContactListModel *people() const { return people_; }

    // Отмеченные участники - целиком, после каждого SelectionChanged.
    void setSelected(const QStringList &jids);

    Q_INVOKABLE void create();

Q_SIGNALS:
    void subjectChanged();
    void hintChanged();
    void busyChanged();
    void canCreateChanged();
    // Для страницы: показать сообщение (MessageDialog).
    void alert(const QString &title, const QString &text);
    // Группа создана: открыть её переписку.
    void created(const QString &jid);

private:
    void setBusy(bool loading, bool creating);
    void updateCanCreate();

    WaSession *session_;
    ContactListModel *people_;
    QString subject_;
    QString hint_;
    QStringList selected_;
    bool loading_;
    bool creating_;
    bool lastCanCreate_;
};

} // namespace wa
