// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#pragma once

#include <QStringList>
#include <functional>

class QLocalServer;
class QObject;

// Files handed from a later launch to the window already open, over a local socket named per user
namespace InstanceChannel
{
QString name(const QString& purpose);

// false when no window listens under the name
bool send(const QString& purpose, const QStringList& files);

// nullptr when another launch listens already
QLocalServer* listen(const QString& purpose, QObject* parent, const std::function<void(const QStringList&)>& received);
}
