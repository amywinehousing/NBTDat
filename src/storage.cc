#include "storage.h"

#include <zlib.h>

#include <QDateTime>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QtEndian>
#include <algorithm>
#include <stdexcept>

namespace nbt {
namespace {

using std::runtime_error;

constexpr int kHeaderSize = 8192;
constexpr int kChunks = 1024;

QByteArray Transform(const QByteArray& input, Compression compression,
                     bool encode) {
  if (compression == Compression::kRaw) return input;
  int bits = compression == Compression::kGzip ? 31 : 15;
  z_stream stream{};
  int status = encode ? deflateInit2(&stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED,
                                     bits, 8, Z_DEFAULT_STRATEGY)
                      : inflateInit2(&stream, bits);
  if (status != Z_OK) throw runtime_error("Cannot initialize zlib.");
  stream.next_in =
      reinterpret_cast<Bytef*>(const_cast<char*>(input.constData()));
  stream.avail_in = input.size();
  QByteArray output;
  char buffer[65536];
  do {
    stream.next_out = reinterpret_cast<Bytef*>(buffer);
    stream.avail_out = sizeof(buffer);
    status = encode ? deflate(&stream, Z_FINISH) : inflate(&stream, Z_NO_FLUSH);
    output.append(buffer, sizeof(buffer) - stream.avail_out);
  } while (status == Z_OK && output.size() <= kMaxBytes);
  if (encode)
    deflateEnd(&stream);
  else
    inflateEnd(&stream);
  if (output.size() > kMaxBytes)
    throw runtime_error("NBT data exceeds 128 MiB.");
  if (status != Z_STREAM_END || stream.avail_in)
    throw runtime_error("Invalid or incomplete compressed NBT data.");
  return output;
}

QByteArray ReadAt(QFile& file, qint64 offset, int size) {
  if (!file.isOpen() && !file.open(QIODevice::ReadOnly))
    throw runtime_error(file.errorString().toStdString());
  if (!file.seek(offset)) throw runtime_error("Cannot seek in file.");
  QByteArray data = file.read(size);
  if (data.size() != size) throw runtime_error("File is incomplete.");
  return data;
}

void Write(QSaveFile& file, const QByteArray& data) {
  if (!file.isOpen() && !file.open(QIODevice::WriteOnly))
    throw runtime_error(file.errorString().toStdString());
  if (file.write(data) != data.size())
    throw runtime_error(file.errorString().toStdString());
}

}

QByteArray Compress(const Document& document) {
  return Transform(Encode(document.root), document.compression, true);
}

Document Decompress(const QByteArray& data, Compression compression) {
  return {Decode(Transform(data, compression, false)), compression};
}

std::optional<QPoint> Coordinates(const QString& path) {
  static const QRegularExpression pattern(
      R"(^r(2?)\.(-?\d+)\.(?:(-?\d+)\.)?(-?\d+)\.mc[ar]$)",
      QRegularExpression::CaseInsensitiveOption);
  auto match = pattern.match(QFileInfo(path).fileName());
  if (!match.hasMatch() ||
      match.captured(1).isEmpty() != match.captured(3).isEmpty())
    return {};
  bool x_ok, z_ok;
  int x = match.captured(2).toInt(&x_ok);
  int z = match.captured(4).toInt(&z_ok);
  if (!x_ok || !z_ok || x < -67108864 || x > 67108863 || z < -67108864 ||
      z > 67108863)
    return {};
  return QPoint(x, z);
}

File::File(const QString& path) : path_(path) {
  sector_ = QFileInfo(path).fileName().startsWith("r2.", Qt::CaseInsensitive)
                ? 256
                : 4096;
  UpdateVersion();
}

void File::UpdateVersion() {
  QFileInfo info(path_);
  modified_ = info.lastModified().toMSecsSinceEpoch();
  size_ = info.size();
}

void File::CheckVersion() const {
  QFileInfo info(path_);
  if (!info.exists() || info.lastModified().toMSecsSinceEpoch() != modified_ ||
      info.size() != size_)
    throw runtime_error(
        "File changed on disk. Refresh before editing or saving.");
}

Document File::Read() const {
  CheckVersion();
  if (size_ > kMaxBytes) throw runtime_error("File exceeds 128 MiB.");
  QFile file(path_);
  auto data = ReadAt(file, 0, size_);
  Compression compression = Compression::kRaw;
  if (data.startsWith("\x1f\x8b"))
    compression = Compression::kGzip;
  else if (data.size() >= 2 && (data[0] & 15) == 8 &&
           qFromBigEndian<quint16>(data.constData()) % 31 == 0)
    compression = Compression::kZlib;
  return Decompress(data, compression);
}

void File::Save(const Document& document) {
  QSaveFile file(path_);
  Write(file, Compress(document));
  CheckVersion();
  if (!file.commit()) throw runtime_error(file.errorString().toStdString());
  UpdateVersion();
}

qint64 File::Offset(int index) const {
  return qint64(qFromBigEndian<quint32>(header_.constData() + index * 4) >> 8) *
         sector_;
}

int File::Length(int index) const {
  return quint8(header_[index * 4 + 3]) * sector_;
}

bool File::HasChunk(int index) const {
  return index >= 0 && index < kChunks && !header_.isEmpty() &&
         Length(index) != 0;
}

void File::ReadHeader() {
  CheckVersion();
  QFile file(path_);
  header_ = ReadAt(file, 0, kHeaderSize);
  std::vector<std::pair<qint64, int>> ranges;
  for (int i = 0; i < kChunks; ++i) {
    if (Offset(i) || Length(i)) ranges.emplace_back(Offset(i), Length(i));
  }
  std::sort(ranges.begin(), ranges.end());
  qint64 end = kHeaderSize;
  for (auto [offset, size] : ranges) {
    if (offset < end || size == 0 || offset + size > size_)
      throw runtime_error("Invalid or overlapping chunk locations.");
    end = offset + size;
  }
}

Document File::ReadChunk(int index) const {
  CheckVersion();
  if (!HasChunk(index)) throw runtime_error("Missing chunk.");
  QFile file(path_);
  auto record = ReadAt(file, Offset(index), Length(index));
  int size = qFromBigEndian<qint32>(record.constData());
  if (size <= 0 || size > record.size() - 4)
    throw runtime_error("Invalid chunk length.");
  int id = quint8(record[4]);
  if (id < 1 || id > 3)
    throw runtime_error("Unsupported or external chunk compression.");
  return Decompress(record.mid(5, size - 1), Compression(id));
}

void File::SaveChunks(const QMap<int, const Document*>& changes) {
  CheckVersion();
  for (int index : changes.keys()) {
    if (!HasChunk(index)) throw runtime_error("Unknown chunk location.");
  }
  QFile source(path_);
  QSaveFile output(path_);
  QByteArray header = header_;
  Write(output, header);
  for (int i = 0; i < kChunks; ++i) {
    if (!HasChunk(i)) continue;
    QByteArray record;
    if (!changes.contains(i)) {
      record = ReadAt(source, Offset(i), Length(i));
    } else {
      const Document* chunk = changes.value(i);
      quint32 timestamp = chunk ? QDateTime::currentSecsSinceEpoch() : 0;
      qToBigEndian(timestamp, header.data() + 4096 + i * 4);
      if (chunk) {
        record.resize(5);
        record[4] = char(chunk->compression);
        record.append(Compress(*chunk));
        qToBigEndian(quint32(record.size() - 4), record.data());
        record.append((sector_ - record.size() % sector_) % sector_, '\0');
      }
    }
    int sectors = record.size() / sector_;
    if (sectors > 255)
      throw runtime_error("Edited chunk is too large for this region format.");
    quint32 location = sectors ? (output.pos() / sector_) * 256 + sectors : 0;
    qToBigEndian(location, header.data() + i * 4);
    Write(output, record);
  }
  if (!output.seek(0)) throw runtime_error("Cannot write region header.");
  Write(output, header);
  CheckVersion();
  if (!output.commit()) throw runtime_error(output.errorString().toStdString());
  header_ = header;
  UpdateVersion();
}

}
