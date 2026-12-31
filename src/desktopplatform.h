#pragma once

#include "platform.h"

#include <memory>

// Linux and Windows on a computer
class DesktopPlatform : public Platform
{
public:
    DesktopPlatform();
    ~DesktopPlatform() override;

    SecretStore *secrets() override { return m_secrets.get(); }
    bool hasWebLogin() const override;
    WebLogin *openWebLogin(const QByteArray &request, QObject *parent) override;
    bool autostartOnlyAsked() const override;
    bool autostart() const override;
    bool setAutostart(bool on) override;
    QString autostartPlace() const override;
    QStringList bridgeLibraries() const override;
    void beforeBridge() override;
    void bridgeStarted(const void *function) override;
    QString crashFile() const override;

private:
    std::unique_ptr<SecretStore> m_secrets;
};
