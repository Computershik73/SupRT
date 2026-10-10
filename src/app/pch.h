#pragma once

// Предкомпилированный заголовок слоя XAML (src/app, src/bridge): C++/CX и мост.
// src/pch_qt.h - вторая половина того же разделения: он для core/ и client/,
// которые собраны без расширений WinRT и не должны видеть ничего отсюда.
//
// Сгенерированный XamlTypeInfo.g.cpp включает только этот заголовок и .xaml.h
// страниц, поэтому здесь должен быть виден каждый тип, который называет
// XAML: q:Q (мост), преобразователи, присоединённые свойства app:Pic и
// app:QrPicture, пузырь сообщения app:MessageBubble.

#include <collection.h>
#include <ppltasks.h>

#include <QtCore/QAbstractItemModel>
#include <QtCore/QCoreApplication>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QVariant>

#include <functional>

#include "QtXaml.h"
#include "Q.h"

#include "converters.h"
#include "controls/mediacell.h"
#include "controls/messagebubble.h"
#include "controls/pic.h"
#include "controls/qrpicture.h"

#include "App.xaml.h"
