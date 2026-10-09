#pragma once

// Предкомпилированный заголовок обычных Qt-слоёв - src/core и src/client.
// Только Qt и стандартная библиотека, ничего больше.
//
// Эти слои свободны от WinRT и C++/CX, и держит это сборка, а не уговор:
// их файлы компилируются с CompileAsWinRT=false (src/app/sources.props), так
// что `ref class` и `^` там даже не разбираются, а сюда не входит ни одного
// заголовка WinRT. У слоя XAML свой src/app/pch.h.
//
// Следствие, о котором стоит помнить: core/ и client/ не могут позвать мост
// (QtXaml.h - заголовок C++/CX). Регистрация объектов для q:Q.Context и всё,
// что знает только WinRT (папки пакета, LocalSettings), - дело
// src/app/App.xaml.cpp.
//
// Лежит в корне src/, потому что служит двум соседним слоям и не принадлежит
// ни одному из них (как в EchoHelper).

#include <QtCore/QAbstractListModel>
#include <QtCore/QByteArray>
#include <QtCore/QHash>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonValue>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QTimer>
#include <QtCore/QVariant>
#include <QtCore/QVector>

#include <deque>
#include <functional>
#include <memory>
#include <vector>
