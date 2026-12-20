// Windows' "Text size" (Settings > Accessibility > Text size, 100-225%):
// Qt follows the display scale but not this one. The app's font is the
// system's times that factor, read from the registry at start and again
// whenever it changes there; everything sized from the app font (Kirigami,
// the chat text, the chat list) grows with it.
#pragma once

#include <QFont>
#include <QObject>

class QWinEventNotifier;

class WinTextScale : public QObject
{
    Q_OBJECT
public:
    explicit WinTextScale(QObject *parent = nullptr);
    ~WinTextScale() override;

private:
    void apply();
    void watch();

    QFont m_base;
    int m_factor = 100;
    void *m_key = nullptr;   // HKEY
    void *m_event = nullptr; // HANDLE
    QWinEventNotifier *m_notifier = nullptr;
};
