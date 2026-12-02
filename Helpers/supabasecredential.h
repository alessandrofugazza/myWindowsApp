#ifndef SUPABASECREDENTIAL_H
#define SUPABASECREDENTIAL_H

#include <QByteArray>
#include <QString>

enum class CredentialReadResult { Found, Missing, Error };

CredentialReadResult readSupabaseRefreshToken(const QString &target, QByteArray &token, unsigned long &error);
bool writeSupabaseRefreshToken(const QString &target, const QByteArray &token, unsigned long &error);

#endif // SUPABASECREDENTIAL_H
