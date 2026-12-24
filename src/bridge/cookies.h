// The cookies in what the user pasted from a browser, for the bridges' login.
#pragma once

#include <QString>
#include <QVariantMap>

// name -> value from a JSON object, a cURL command, a Cookie header or
// name=value; pairs
QVariantMap cookiesFrom(const QString &pasted);
