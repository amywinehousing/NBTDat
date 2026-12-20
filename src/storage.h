#ifndef NBTEXPLORER_STORAGE_H_
#define NBTEXPLORER_STORAGE_H_

#include <QMap>
#include <QPoint>
#include <optional>

#include "nbt.h"

namespace nbt {

enum class Compression { kGzip = 1, kZlib, kRaw };

struct Document {
  Tag root;
  Compression compression = Compression::kRaw;
};

QByteArray Compress(const Document& document);
Document Decompress(const QByteArray& data, Compression compression);
std::optional<QPoint> Coordinates(const QString& path);

class File {
 public:
  explicit File(const QString& path);
  Document Read() const;
  void Save(const Document& document);
  void ReadHeader();
  bool HasChunk(int index) const;
  Document ReadChunk(int index) const;
  void SaveChunks(const QMap<int, const Document*>& changes);

 private:
  void CheckVersion() const;
  void UpdateVersion();
  qint64 Offset(int index) const;
  int Length(int index) const;

  QString path_;
  qint64 modified_;
  qint64 size_;
  int sector_;
  QByteArray header_;
};

}

#endif
