#include "nuxstellarthumbnail.h"

#include "thumbnail.h"

#include <KPluginFactory>

#include <QFile>
#include <QImage>

#include <algorithm>

K_PLUGIN_CLASS_WITH_JSON(NuxStellarThumbnailCreator, "nuxstellarthumbnail.json")

KIO::ThumbnailResult NuxStellarThumbnailCreator::create(const KIO::ThumbnailRequest& request) {
    const QByteArray path = QFile::encodeName(request.url().toLocalFile());
    const QSize target = request.targetSize();   // device pixel ratio already applied
    const auto bmp = nuxstellar::render_thumbnail(path.toStdString(),
                                                  std::max(target.width(), target.height()));
    if (bmp.width <= 0 || bmp.height <= 0) return KIO::ThumbnailResult::fail();

    // B, G, R, 0xFF in memory. copy() because the QImage only borrows the buffer.
    static_assert(Q_BYTE_ORDER == Q_LITTLE_ENDIAN, "Format_RGB32 is BGRA only on little endian");
    const QImage view(bmp.bgra.data(), bmp.width, bmp.height, bmp.stride_bytes, QImage::Format_RGB32);
    return KIO::ThumbnailResult::pass(view.copy());
}

#include "nuxstellarthumbnail.moc"
