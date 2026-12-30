#pragma once

#include <KIO/ThumbnailCreator>

// Dolphin thumbnails and Information Panel preview. KIO loads this in its
// thumbnail worker process, not in Dolphin, and drops a request that takes too
// long (2 s in KDE Frameworks 6.24, 5 s since 6.26).
class NuxStellarThumbnailCreator : public KIO::ThumbnailCreator {
    Q_OBJECT
public:
    using KIO::ThumbnailCreator::ThumbnailCreator;
    KIO::ThumbnailResult create(const KIO::ThumbnailRequest& request) override;
};
