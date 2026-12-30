#include "Checksums.h"

#include <QCryptographicHash>

namespace core {

void keepChecksumsQuick()
{
    // One checksum object that is never destroyed, on purpose: as long as it lives, the provider stays loaded.
    static const auto* kept = new QCryptographicHash(QCryptographicHash::Sha256);
    Q_UNUSED(kept);
}

}  // namespace core
