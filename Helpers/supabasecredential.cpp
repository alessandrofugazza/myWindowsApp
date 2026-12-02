#include "supabasecredential.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincred.h>

CredentialReadResult readSupabaseRefreshToken(const QString &target, QByteArray &token, unsigned long &error)
{
    PCREDENTIALW credential = nullptr;
    if (!CredReadW(reinterpret_cast<LPCWSTR>(target.utf16()), CRED_TYPE_GENERIC, 0, &credential))
    {
        error = GetLastError();
        return error == ERROR_NOT_FOUND ? CredentialReadResult::Missing : CredentialReadResult::Error;
    }
    token = QByteArray(reinterpret_cast<const char *>(credential->CredentialBlob),
                       static_cast<qsizetype>(credential->CredentialBlobSize));
    CredFree(credential);
    if (token.isEmpty())
    {
        error = ERROR_INVALID_DATA;
        return CredentialReadResult::Error;
    }
    error = ERROR_SUCCESS;
    return CredentialReadResult::Found;
}

bool writeSupabaseRefreshToken(const QString &target, const QByteArray &token, unsigned long &error)
{
    if (token.isEmpty() || token.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE)
    {
        error = ERROR_INVALID_DATA;
        return false;
    }
    CREDENTIALW credential{};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = const_cast<LPWSTR>(reinterpret_cast<LPCWSTR>(target.utf16()));
    credential.CredentialBlobSize = static_cast<DWORD>(token.size());
    credential.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char *>(token.constData()));
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    if (!CredWriteW(&credential, 0))
    {
        error = GetLastError();
        return false;
    }
    error = ERROR_SUCCESS;
    return true;
}
