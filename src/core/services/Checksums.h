// Keeps checksums (QCryptographicHash) and new HTTPS connections quick for as long as the app runs.
//
// Qt built with OpenSSL's checksums (MSYS2's, which the Windows exe is made with) loads OpenSSL's provider for every
// checksum and unloads it afterwards. When nothing else holds the provider, OpenSSL 4.1 then registers its methods anew
// each time and never drops the old entries: every checksum leaves some 10 KB behind and makes the next one slower. Over
// Windows' own TLS (Schannel) Qt computes thousands of them for each new connection, so after ten or eleven syncs one
// connection took longer than the 20 seconds a sync waits, with a processor core busy all the while (found in the owner's
// running app, 2026-12-29).
#pragma once

namespace core {

// Holds the provider from now on: once, first thing in main().
void keepChecksumsQuick();

}  // namespace core
