#pragma once

#include <QCoreApplication>
#include <QStandardPaths>

// a helper program (ffmpeg, ffprobe): beside the app first (the Windows
// build and the AppImage carry their own), else on the PATH
inline QString findTool(const QString &name)
{
    const QString here = QStandardPaths::findExecutable(name, {QCoreApplication::applicationDirPath()});
    return here.isEmpty() ? QStandardPaths::findExecutable(name) : here;
}
