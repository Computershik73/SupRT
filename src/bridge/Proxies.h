#pragma once

// WinRT-side objects that expose QObjects / item models to the XAML binding engine.
// Internal to the bridge: application code uses the functions in QtXaml.h.
//
// Everything here is built around one rule: nothing that XAML calls repeatedly may
// look anything up by name or allocate. Name resolution, overload selection,
// metatype decisions and WinRT TypeName / PropertyChangedEventArgs objects are all
// resolved once and then reused, so a binding read is a metacall plus a box and a
// notification is a single event raise.

#include <QtCore/QAbstractItemModel>
#include <QtCore/QMetaProperty>
#include <QtCore/QPersistentModelIndex>
#include <QtCore/QPointer>
#include <memory>
#include <string>
#include <vector>

namespace qx { namespace detail {

class PropertyWatcher;

enum AccessorKind
{
    PropertyAccessor,   // Q_PROPERTY
    DynamicAccessor,    // QObject::setProperty() dynamic property
    CommandAccessor,    // Q_INVOKABLE / public slot, exposed as ICommand
    RoleAccessor,       // model role of a QModelItem
    RowAccessor         // "row" pseudo-property of a QModelItem
};

// How a Q_PROPERTY value crosses the boundary. Resolved once, when the accessor is
// built, so that reading it is one metacall into a stack slot of the exact C++ type
// plus one WinRT box - no QMetaProperty rebuild, no QVariant, no type name lookup.
// Only types whose C++ representation is unambiguous get a slot; everything else
// (enums, QFlags, QDateTime, lists, narrow integers) keeps the QVariant path.
enum ValueKind
{
    ValueBool,
    ValueInt,
    ValueUInt,
    ValueLongLong,
    ValueULongLong,
    ValueFloat,
    ValueDouble,
    ValueString,
    ValueByteArray,
    ValueObject,        // QObject * / T * with PointerToQObject
    ValueVariant,       // the property is declared as QVariant
    ValueGeneric        // QVariant round trip
};

// FNV-1a over UTF-16 code units. Names arrive from XAML as String^, so hashing the
// raw buffer is what lets every lookup below run without building a std::wstring.
inline unsigned hashName(const wchar_t *data, unsigned length)
{
    unsigned hash = 2166136261u;
    for (unsigned i = 0; i < length; ++i) {
        hash ^= unsigned(data[i]);
        hash *= 16777619u;
    }
    return hash;
}

inline bool sameName(const std::wstring &name, const wchar_t *data, unsigned length)
{
    return name.size() == size_t(length) && wmemcmp(name.data(), data, length) == 0;
}

// One name XAML can ask a class for: a Q_PROPERTY, an invokable, or both.
struct ClassMember
{
    unsigned hash;
    std::wstring name;
    int property;       // Q_PROPERTY index (absolute), or -1
    int noArgs;         // method index of name(), or -1
    int oneArg;         // method index of name(arg), or -1
    int guard;          // property index of can<Name>, or -1
};

// Everything the bridge needs from one QMetaObject, keyed by the UTF-16 names XAML
// uses. Built once per class and cached for the lifetime of the process, because
// resolving a name against a QMetaObject is not cheap: indexOfProperty() is a
// string compare down the whole inheritance chain, and finding an invokable by
// name means building a QMetaMethod and a QByteArray for every candidate method.
struct ClassInfo
{
    std::vector<ClassMember> members;   // sorted by hash

    const ClassMember *find(const wchar_t *data, unsigned length) const;
};

const ClassInfo &classInfo(const QMetaObject *mo);

} }

namespace QtXaml
{
    ref class QCommand;
    ref class QModelProxy;

    // ICommand that invokes a Q_INVOKABLE method or public slot.
    // CanExecute() reads the bool property "can<Method>" when the object has one.
    // Overloads, the argument metatype and the guard are all resolved at construction.
    ref class QCommand sealed : Windows::UI::Xaml::Input::ICommand
    {
    internal:
        QCommand(QObject *object, const QMetaObject *mo, const qx::detail::ClassMember &member);
        int guardIndex() const { return m_guard; }
        void RaiseCanExecuteChanged();

    public:
        virtual event Windows::Foundation::EventHandler<Platform::Object ^> ^CanExecuteChanged;
        virtual bool CanExecute(Platform::Object ^parameter);
        virtual void Execute(Platform::Object ^parameter);

    private:
        QPointer<QObject> m_object;
        int m_noArgs;   // method index of fn(), or -1
        int m_oneArg;   // method index of fn(arg), or -1
        int m_guard;    // property index of bool canFn, or -1
        int m_argType;  // metatype of fn(arg)'s parameter
    };

    // One bindable member (property, command or model role).
    ref class QAccessor sealed : Windows::UI::Xaml::Data::ICustomProperty
    {
    internal:
        // Q_PROPERTY
        QAccessor(QObject *object, Platform::String ^name, const QMetaProperty &property, int index);
        // dynamic property
        QAccessor(QObject *object, Platform::String ^name, const QByteArray &rawName);
        // Q_INVOKABLE / public slot
        QAccessor(Platform::String ^name, QCommand ^command);
        // model role, or the "row" pseudo-property
        QAccessor(Platform::String ^name, int kind, int role);

    public:
        virtual Platform::Object ^GetValue(Platform::Object ^target);
        virtual void SetValue(Platform::Object ^target, Platform::Object ^value);
        virtual Platform::Object ^GetIndexedValue(Platform::Object ^target, Platform::Object ^index);
        virtual void SetIndexedValue(Platform::Object ^target, Platform::Object ^value, Platform::Object ^index);
        virtual property bool CanRead { bool get(); }
        virtual property bool CanWrite { bool get(); }
        virtual property Platform::String ^Name { Platform::String ^get(); }
        virtual property Windows::UI::Xaml::Interop::TypeName Type { Windows::UI::Xaml::Interop::TypeName get(); }

    private:
        Platform::Object ^readProperty(QObject *object);

        int m_kind;
        int m_valueKind;
        Platform::String ^m_name;
        QPointer<QObject> m_object;
        QMetaProperty m_property;       // PropertyAccessor: resolved once, for write()
        int m_index;                    // property index, or model role
        QByteArray m_rawName;           // DynamicAccessor only
        QCommand ^m_command;
        Windows::UI::Xaml::Interop::TypeName m_type;
        bool m_writable;
    };

    // Any QObject as a XAML binding source.
    ref class QObjectProxy sealed : Windows::UI::Xaml::Data::ICustomPropertyProvider,
                                    Windows::UI::Xaml::Data::INotifyPropertyChanged
    {
    internal:
        explicit QObjectProxy(QObject *object);
        QObject *target() const { return m_object.data(); }

    public:
        virtual ~QObjectProxy();

        virtual event Windows::UI::Xaml::Data::PropertyChangedEventHandler ^PropertyChanged;

        virtual Windows::UI::Xaml::Data::ICustomProperty ^GetCustomProperty(Platform::String ^name);
        virtual Windows::UI::Xaml::Data::ICustomProperty ^GetIndexedProperty(Platform::String ^name, Windows::UI::Xaml::Interop::TypeName type);
        virtual Platform::String ^GetStringRepresentation();
        virtual property Windows::UI::Xaml::Interop::TypeName Type { Windows::UI::Xaml::Interop::TypeName get(); }

    private:
        qx::detail::PropertyWatcher *watcher();
        void onNotify(int propertyIndex);

        // Name -> accessor, looked up by hash against the raw String^ buffer so a
        // hit costs no allocation. There are only ever a handful of bound members
        // per object, which is why this is a flat vector and not a hash map.
        struct AccessorEntry
        {
            unsigned hash;
            std::wstring name;
            Windows::UI::Xaml::Data::ICustomProperty ^accessor;
        };

        QPointer<QObject> m_object;
        QPointer<qx::detail::PropertyWatcher> m_watcher;
        std::vector<AccessorEntry> m_accessors;
        // By property index, filled lazily. PropertyChangedEventArgs is immutable
        // and XAML only reads PropertyName off it, so one instance per property is
        // reused for every notification.
        std::vector<Windows::UI::Xaml::Data::PropertyChangedEventArgs ^> m_changedArgs;
        std::vector<std::pair<int, QCommand ^> > m_guardedCommands;  // canFn index -> command fn
    };
}

namespace qx { namespace detail {

// State shared by a model proxy and its row items.
struct ModelInfo
{
    // One model role: its XAML name, the hash that finds it, and the notification
    // argument object reused every time the role changes.
    struct Role
    {
        unsigned hash;
        std::wstring name;
        int role;
        Platform::String ^text;
        Windows::UI::Xaml::Data::PropertyChangedEventArgs ^args;
    };

    QPointer<QAbstractItemModel> model;
    std::vector<Role> roles;        // roleNames() order; also the "every role" list

    struct AccessorEntry
    {
        unsigned hash;
        std::wstring name;
        Windows::UI::Xaml::Data::ICustomProperty ^accessor;
    };
    std::vector<AccessorEntry> accessors;

    Windows::UI::Xaml::Data::ICustomProperty ^accessor(Platform::String ^name);
    Windows::UI::Xaml::Data::PropertyChangedEventArgs ^argsForRole(int role) const;
};

} }

namespace QtXaml
{
    // One row of a QAbstractItemModel: roleNames() are its bindable properties, plus "row".
    ref class QModelItem sealed : Windows::UI::Xaml::Data::ICustomPropertyProvider,
                                  Windows::UI::Xaml::Data::INotifyPropertyChanged
    {
    internal:
        QModelItem(const std::shared_ptr<qx::detail::ModelInfo> &info, const QPersistentModelIndex &index);
        QVariant data(int role) const;
        bool setData(int role, const QVariant &value);
        int row() const;
        void RaiseChanged(Windows::UI::Xaml::Data::PropertyChangedEventArgs ^args);

    public:
        virtual event Windows::UI::Xaml::Data::PropertyChangedEventHandler ^PropertyChanged;

        virtual Windows::UI::Xaml::Data::ICustomProperty ^GetCustomProperty(Platform::String ^name);
        virtual Windows::UI::Xaml::Data::ICustomProperty ^GetIndexedProperty(Platform::String ^name, Windows::UI::Xaml::Interop::TypeName type);
        virtual Platform::String ^GetStringRepresentation();
        virtual property Windows::UI::Xaml::Interop::TypeName Type { Windows::UI::Xaml::Interop::TypeName get(); }

    private:
        std::shared_ptr<qx::detail::ModelInfo> m_info;
        QPersistentModelIndex m_index;
    };

    // A flat QAbstractItemModel (column 0, root parent) as an observable XAML collection.
    // The model's own Q_PROPERTYs and invokables stay bindable too: {Binding todos.count}.
    ref class QModelProxy sealed : Windows::UI::Xaml::Interop::IBindableObservableVector,
                                   Windows::UI::Xaml::Data::ICustomPropertyProvider,
                                   Windows::UI::Xaml::Data::INotifyPropertyChanged
    {
    internal:
        explicit QModelProxy(QAbstractItemModel *model);
        QAbstractItemModel *target() const { return m_info->model.data(); }

    public:
        virtual ~QModelProxy();

        // IBindableIterable / IBindableVector
        virtual Windows::UI::Xaml::Interop::IBindableIterator ^First();
        virtual Platform::Object ^GetAt(unsigned int index);
        virtual property unsigned int Size { unsigned int get(); }
        virtual Windows::UI::Xaml::Interop::IBindableVectorView ^GetView();
        virtual bool IndexOf(Platform::Object ^value, unsigned int *index);
        virtual void SetAt(unsigned int index, Platform::Object ^value);
        virtual void InsertAt(unsigned int index, Platform::Object ^value);
        virtual void RemoveAt(unsigned int index);
        virtual void Append(Platform::Object ^value);
        virtual void RemoveAtEnd();
        virtual void Clear();
        virtual event Windows::UI::Xaml::Interop::BindableVectorChangedEventHandler ^VectorChanged;

        // ICustomPropertyProvider / INotifyPropertyChanged (forwarded to the model QObject)
        virtual event Windows::UI::Xaml::Data::PropertyChangedEventHandler ^PropertyChanged;
        virtual Windows::UI::Xaml::Data::ICustomProperty ^GetCustomProperty(Platform::String ^name);
        virtual Windows::UI::Xaml::Data::ICustomProperty ^GetIndexedProperty(Platform::String ^name, Windows::UI::Xaml::Interop::TypeName type);
        virtual Platform::String ^GetStringRepresentation();
        virtual property Windows::UI::Xaml::Interop::TypeName Type { Windows::UI::Xaml::Interop::TypeName get(); }

    private:
        void forwardPropertyChanged(Windows::UI::Xaml::Data::PropertyChangedEventArgs ^e);
        void onRowsInserted(int first, int last);
        void onRowsRemoved(int first, int last);
        void onDataChanged(int firstRow, int lastRow, const QVector<int> &roles);
        void reset();
        void raise(Windows::Foundation::Collections::CollectionChange change, unsigned int index);

        std::shared_ptr<qx::detail::ModelInfo> m_info;
        std::vector<QModelItem ^> m_items;
        QObjectProxy ^m_self;
        QPointer<QObject> m_hook;
        Windows::Foundation::Collections::IVectorChangedEventArgs ^m_resetArgs;
    };
}
