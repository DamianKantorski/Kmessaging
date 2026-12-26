// A report only its reader can open: CMS (AES-256-GCM, its key for the RSA key
// of a certificate) in PEM, as "openssl cms -decrypt" takes it. For attaching where
// everyone sees it (an issue on GitHub).
#pragma once

#include <QByteArray>

class QString;

// empty, with the reason, when it can't be done
QByteArray seal(const QByteArray &data, const QByteArray &certificatePem, QString *error);
