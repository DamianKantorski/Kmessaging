// What the app says (Qt's messages, its own and QML's) kept in a file, for a
// problem report (report/, bugreport.h): <state folder>/kmessaging/<exe>.log,
// about 2 MB and as much of what came before (.1). It still goes where it
// went too (the terminal, the journal).
#pragma once

#include <QString>
#include <QStringList>

namespace applog
{
// before the QApplication, so that nothing is missed
void start();
// the file now written, and the one before; those that are there
QStringList files();
QString path();
}
