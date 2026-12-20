#ifndef NBTEXPLORER_NBT_H_
#define NBTEXPLORER_NBT_H_

#include <QByteArray>
#include <QString>
#include <vector>

namespace nbt {

constexpr int kMaxBytes = 128 * 1024 * 1024;
constexpr int kMaxDepth = 512;

enum class Type {
  kEnd,
  kByte,
  kShort,
  kInt,
  kLong,
  kFloat,
  kDouble,
  kByteArray,
  kString,
  kList,
  kCompound,
  kIntArray,
  kLongArray,
  kShortArray
};

struct Tag {
  Type type = Type::kEnd;
  QString name;
  Type element = Type::kEnd;
  std::vector<Tag> children;
  QString text;
  QByteArray bytes;

  bool IsContainer() const;
  bool IsArray() const;
  int ArraySize() const;
  QString Value(bool hex = false) const;
  void SetValue(const QString& input, bool hex = false);
};

void CheckString(const QString& text);
QString TypeName(Type type);
Tag Decode(const QByteArray& data);
QByteArray Encode(const Tag& tag);

}

#endif
