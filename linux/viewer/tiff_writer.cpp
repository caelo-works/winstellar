#include "tiff_writer.h"

#include <QCoreApplication>
#include <QIODevice>
#include <QtEndian>

#include <zlib.h>

#include <algorithm>
#include <cstring>
#include <thread>
#include <vector>

namespace nux {
namespace {

constexpr int kRowsPerStrip = 64;
constexpr int kDeflateLevel = 5;
constexpr qint64 kMaxFileSize = 0xffffffffLL;   // classic TIFF offsets are 32-bit

QString text(const char* s) { return QCoreApplication::translate("nux::TiffWriter", s); }

QByteArray pack_strip(const TiffImage& img, int y, int rows) {
    const size_t per_row = static_cast<size_t>(img.width) * static_cast<size_t>(img.channels);
    std::vector<std::uint16_t> px(per_row * static_cast<size_t>(rows));
    img.fill(y, rows, px.data());
    // Neighbouring pixels are alike: storing differences compresses better.
    const auto step = static_cast<size_t>(img.channels);
    for (int r = 0; r < rows; ++r) {
        std::uint16_t* row = px.data() + per_row * static_cast<size_t>(r);
        for (size_t i = per_row; i-- > step;) row[i] = static_cast<std::uint16_t>(row[i] - row[i - step]);
    }
    if constexpr (Q_BYTE_ORDER == Q_BIG_ENDIAN)
        for (auto& v : px) v = qToLittleEndian(v);

    const uLong raw = static_cast<uLong>(px.size() * 2);
    uLongf size = compressBound(raw);
    QByteArray z(static_cast<qsizetype>(size), Qt::Uninitialized);
    if (compress2(reinterpret_cast<Bytef*>(z.data()), &size, reinterpret_cast<const Bytef*>(px.data()), raw,
                  kDeflateLevel) != Z_OK)
        return {};
    z.resize(static_cast<qsizetype>(size));
    return z;
}

template <typename T>
void put(QByteArray& b, T v) {
    char c[sizeof(T)];
    qToLittleEndian(v, c);
    b.append(c, sizeof(T));
}

// Image file directory: entries sorted by tag, long values stored after it.
class Directory {
public:
    void shorts(quint16 tag, const std::vector<quint16>& v) {
        QByteArray d;
        for (quint16 x : v) put(d, x);
        entries_.push_back({tag, 3, static_cast<quint32>(v.size()), d});
    }
    void longs(quint16 tag, const std::vector<quint32>& v) {
        QByteArray d;
        for (quint32 x : v) put(d, x);
        entries_.push_back({tag, 4, static_cast<quint32>(v.size()), d});
    }
    void ascii(quint16 tag, const QByteArray& s) {
        if (s.isEmpty()) return;
        entries_.push_back({tag, 2, static_cast<quint32>(s.size() + 1), s + '\0'});
    }
    void resolution(quint16 tag, quint32 dpi) {
        QByteArray d;
        put(d, dpi);
        put(d, quint32{1});
        entries_.push_back({tag, 5, 1, d});
    }

    [[nodiscard]] QByteArray bytes(quint32 offset) const {
        QByteArray dir, extra;
        const auto extra_at = offset + 2 + 12 * static_cast<quint32>(entries_.size()) + 4;
        put(dir, static_cast<quint16>(entries_.size()));
        for (const auto& e : entries_) {
            put(dir, e.tag);
            put(dir, e.type);
            put(dir, e.count);
            if (e.data.size() <= 4) {
                dir += e.data.leftJustified(4, '\0');
            } else {
                put(dir, extra_at + static_cast<quint32>(extra.size()));
                extra += e.data;
                if (extra.size() % 2) extra += '\0';
            }
        }
        put(dir, quint32{0});   // no other image
        return dir + extra;
    }

private:
    struct Entry {
        quint16 tag, type;
        quint32 count;
        QByteArray data;
    };
    std::vector<Entry> entries_;
};

}  // namespace

bool write_tiff16(QIODevice& out, const TiffImage& img, const std::function<bool()>& is_cancelled,
                  QString& error) {
    const QString write_failed = text("Writing the image data failed. The disk may be full.");
    if (out.write("II*\0\0\0\0\0", 8) != 8) {   // directory offset filled in at the end
        error = write_failed;
        return false;
    }

    const int strips = (img.height + kRowsPerStrip - 1) / kRowsPerStrip;
    std::vector<quint32> offsets, sizes;
    qint64 at = 8;

    // Compressing is what takes the time: one batch of strips per round, spread
    // over the cores, written in order.
    const int threads = static_cast<int>(std::clamp(std::thread::hardware_concurrency(), 1u, 16u));
    for (int first = 0; first < strips; first += threads) {
        if (is_cancelled && is_cancelled()) return false;
        const int n = std::min(threads, strips - first);
        std::vector<QByteArray> packed(static_cast<size_t>(n));
        std::vector<std::thread> pool;
        for (int i = 0; i < n; ++i)
            pool.emplace_back([&, i]() noexcept {
                const int y = (first + i) * kRowsPerStrip;
                try {
                    packed[static_cast<size_t>(i)] = pack_strip(img, y, std::min(kRowsPerStrip, img.height - y));
                } catch (...) {
                    // Left empty, reported below.
                }
            });
        for (auto& t : pool) t.join();
        for (const QByteArray& z : packed) {
            if (z.isEmpty()) {
                error = text("The image could not be compressed.");
                return false;
            }
            if (at + z.size() + (1 << 20) > kMaxFileSize) {
                error = text("The image is too large for a TIFF file (4 GB at most).");
                return false;
            }
            if (out.write(z) != z.size()) {
                error = write_failed;
                return false;
            }
            offsets.push_back(static_cast<quint32>(at));
            sizes.push_back(static_cast<quint32>(z.size()));
            at += z.size();
        }
    }
    if (at % 2) {
        out.write("\0", 1);
        ++at;
    }

    const auto samples = static_cast<size_t>(img.channels);
    Directory d;
    d.longs(256, {static_cast<quint32>(img.width)});
    d.longs(257, {static_cast<quint32>(img.height)});
    d.shorts(258, std::vector<quint16>(samples, 16));          // bits per sample
    d.shorts(259, {8});                                        // deflate
    d.shorts(262, {static_cast<quint16>(samples == 3 ? 2 : 1)});   // RGB / black is zero
    d.ascii(270, img.description);
    d.longs(273, offsets);
    d.shorts(274, {1});                                        // top-left
    d.shorts(277, {static_cast<quint16>(samples)});
    d.longs(278, {static_cast<quint32>(kRowsPerStrip)});
    d.longs(279, sizes);
    d.resolution(282, 96);
    d.resolution(283, 96);
    d.shorts(284, {1});                                        // interleaved
    d.shorts(296, {2});                                        // per inch
    d.ascii(305, img.software);
    d.shorts(317, {2});                                        // horizontal predictor
    d.shorts(339, std::vector<quint16>(samples, 1));           // unsigned integers

    const QByteArray dir = d.bytes(static_cast<quint32>(at));
    QByteArray where;
    put(where, static_cast<quint32>(at));
    if (out.write(dir) != dir.size() || !out.seek(4) || out.write(where) != where.size()) {
        error = write_failed;
        return false;
    }
    return true;
}

}  // namespace nux
