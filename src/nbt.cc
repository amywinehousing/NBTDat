#include "nbt.h"

#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QtEndian>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace nbt {
namespace {

using std::runtime_error;

constexpr int kMaxTags = 1000000;

int Width(Type type) {
  switch (type) {
    case Type::kByte:
    case Type::kByteArray:
      return 1;
    case Type::kShortArray:
    case Type::kShort:
      return 2;
    case Type::kInt:
    case Type::kIntArray:
    case Type::kFloat:
      return 4;
    case Type::kLong:
    case Type::kLongArray:
    case Type::kDouble:
      return 8;
    default:
      throw runtime_error("Invalid numeric tag type.");
  }
}

template <typename T>
void Append(QByteArray& data, T value) {
  const T big = qToBigEndian(value);
  data.append(reinterpret_cast<const char*>(&big), sizeof(big));
}

template <typename T, typename Bits>
QString RealString(const QByteArray& bytes) {
  Bits bits = qFromBigEndian<Bits>(bytes.constData());
  T value;
  std::memcpy(&value, &bits, sizeof(value));
  return QString::number(value, 'g', std::numeric_limits<T>::max_digits10);
}

template <typename T, typename Bits>
void AddReal(QByteArray& bytes, T value, bool ok) {
  if (!ok) throw runtime_error("Enter a valid floating-point number.");
  Bits bits;
  std::memcpy(&bits, &value, sizeof(bits));
  Append(bytes, bits);
}

void AddInteger(QByteArray& bytes, const QString& input, int width, bool hex) {
  bool ok;
  quint64 bits;
  if (hex) {
    bits = input.toULongLong(&ok, 16);
    if (width < 8 && bits >= (quint64{1} << (width * 8))) ok = false;
  } else {
    qint64 number = input.toLongLong(&ok);
    if (width < 8) {
      qint64 limit = qint64{1} << (width * 8 - 1);
      if (number < -limit || number >= limit) ok = false;
    }
    bits = number;
  }
  if (!ok)
    throw runtime_error("Invalid integer or value outside the tag's range.");
  bits = qToBigEndian(bits);
  bytes.append(reinterpret_cast<const char*>(&bits) + 8 - width, width);
}

QByteArray ModifiedUtf8(const QString& text) {
  QByteArray data;
  for (QChar c : text) {
    ushort u = c.unicode();
    if (u > 0 && u < 128) {
      data.append(char(u));
    } else {
      if (u < 2048) {
        data.append(char(0xc0 | (u >> 6)));
      } else {
        data.append(char(0xe0 | (u >> 12)));
        data.append(char(0x80 | ((u >> 6) & 63)));
      }
      data.append(char(0x80 | (u & 63)));
    }
    if (data.size() > 65535)
      throw runtime_error("NBT strings are limited to 65535 encoded bytes.");
  }
  return data;
}

void WriteString(QByteArray& data, const QString& text) {
  QByteArray encoded = ModifiedUtf8(text);
  Append(data, quint16(encoded.size()));
  data.append(encoded);
}

class Reader {
 public:
  explicit Reader(const QByteArray& data) : data_(data) {}

  Tag Read() {
    Type type = ReadType();
    auto name = ReadString();
    auto root = Payload(type, name, 0);
    if (pos_ != data_.size())
      throw runtime_error("Unexpected bytes after the root tag.");
    return root;
  }

 private:
  const char* Take(int count) {
    if (count < 0 || count > data_.size() - pos_)
      throw runtime_error("Unexpected end of NBT data.");
    const char* start = data_.constData() + pos_;
    pos_ += count;
    return start;
  }

  Type ReadType() {
    quint8 id = *Take(1);
    if (id > int(Type::kShortArray)) throw runtime_error("Unknown NBT type.");
    return Type(id);
  }

  int Count() {
    int count = qFromBigEndian<qint32>(Take(4));
    if (count < 0) throw runtime_error("Negative array or list length.");
    return count;
  }

  QString ReadString() {
    int size = qFromBigEndian<quint16>(Take(2));
    const auto* p = reinterpret_cast<const uchar*>(Take(size));
    const auto* end = p + size;
    QString result;
    while (p < end) {
      uint c = *p++;
      if (c < 128) {
        result.append(QChar(ushort(c)));
        continue;
      }
      if (c < 192 || c > 244)
        throw runtime_error("Invalid UTF-8 in NBT string.");
      int extra = c < 224 ? 1 : c < 240 ? 2 : 3;
      c &= 63 >> extra;
      for (int i = 0; i < extra; ++i) {
        if (p == end || (*p & 192) != 128)
          throw runtime_error("Invalid UTF-8 continuation.");
        c = (c << 6) | (*p++ & 63);
      }
      if ((extra == 1 && c != 0 && c < 128) || (extra == 2 && c < 2048) ||
          (extra == 3 && c < 65536) || c > 0x10ffff)
        throw runtime_error("Invalid UTF-8 code point.");
      if (c > 65535) {
        result.append(QChar(QChar::highSurrogate(c)));
        result.append(QChar(QChar::lowSurrogate(c)));
      } else {
        result.append(QChar(ushort(c)));
      }
    }
    return result;
  }

  Tag Payload(Type type, const QString& name, int depth) {
    if (depth > kMaxDepth || ++tags_ > kMaxTags)
      throw runtime_error("NBT tree is too large or deeply nested.");
    Tag tag;
    tag.name = name;
    tag.type = type;
    if (type == Type::kString) {
      tag.text = ReadString();
    } else if (type == Type::kCompound) {
      QSet<QString> names;
      for (;;) {
        Type child = ReadType();
        if (child == Type::kEnd) break;
        auto key = ReadString();
        if (names.contains(key))
          throw runtime_error("Duplicate tag name in compound.");
        names.insert(key);
        tag.children.push_back(Payload(child, key, depth + 1));
      }
    } else if (type == Type::kList) {
      tag.element = ReadType();
      int count = Count();
      if ((count && tag.element == Type::kEnd) || count > kMaxTags - tags_ ||
          count > data_.size() - pos_)
        throw runtime_error("Invalid list length or type.");
      for (int i = 0; i < count; ++i)
        tag.children.push_back(Payload(tag.element, {}, depth + 1));
    } else {
      int width = Width(type);
      int count = tag.IsArray() ? Count() : 1;
      if (count > kMaxBytes / width) throw runtime_error("Array is too large.");
      tag.bytes = QByteArray(Take(count * width), count * width);
    }
    return tag;
  }

  const QByteArray& data_;
  int pos_ = 0;
  int tags_ = 0;
};

void Write(const Tag& tag, QByteArray& data, int& tags, int depth, bool named) {
  if (depth > kMaxDepth || ++tags > kMaxTags)
    throw runtime_error("NBT tree is too large or deeply nested.");
  if (named) {
    data.append(char(tag.type));
    WriteString(data, tag.name);
  }
  if (tag.type == Type::kCompound) {
    QSet<QString> names;
    for (const Tag& child : tag.children) {
      if (names.contains(child.name))
        throw runtime_error("Duplicate tag name in compound.");
      names.insert(child.name);
      Write(child, data, tags, depth + 1, true);
    }
    data.append('\0');
  } else if (tag.type == Type::kList) {
    data.append(char(tag.element));
    Append(data, qint32(tag.children.size()));
    for (const Tag& child : tag.children) {
      if (child.type != tag.element)
        throw runtime_error("All list elements must have the same type.");
      Write(child, data, tags, depth + 1, false);
    }
  } else if (tag.type == Type::kString) {
    WriteString(data, tag.text);
  } else {
    int width = Width(tag.type);
    if (tag.bytes.size() % width ||
        (!tag.IsArray() && tag.bytes.size() != width))
      throw runtime_error("Invalid numeric tag length.");
    if (tag.IsArray()) Append(data, qint32(tag.bytes.size() / width));
    data.append(tag.bytes);
  }
  if (data.size() > kMaxBytes) throw runtime_error("NBT data exceeds 128 MiB.");
}

}

QString TypeName(Type type) {
  static const char* const names[] = {
      "End",      "Byte",      "Short",      "Int",        "Long",
      "Float",    "Double",    "Byte Array", "String",     "List",
      "Compound", "Int Array", "Long Array", "Short Array"};
  return names[int(type)];
}

bool Tag::IsContainer() const {
  return type == Type::kCompound || type == Type::kList;
}

bool Tag::IsArray() const {
  return type == Type::kByteArray || type == Type::kIntArray ||
         type == Type::kLongArray || type == Type::kShortArray;
}

int Tag::ArraySize() const { return bytes.size() / Width(type); }

QString Tag::Value(bool hex) const {
  if (IsContainer())
    return children.size() == 1 ? "1 entry"
                                : QString("%1 entries").arg(children.size());
  if (type == Type::kString) return text;
  if (type == Type::kFloat) return RealString<float, quint32>(bytes);
  if (type == Type::kDouble) return RealString<double, quint64>(bytes);
  int width = Width(type);
  QString result;
  for (int i = 0; i < bytes.size(); i += width) {
    if (i) result += (i % 16 == 0 ? "\n" : " ");
    const char* p = bytes.constData() + i;
    if (hex)
      result += QByteArray(p, width).toHex().toUpper();
    else if (width == 1)
      result += QString::number(qint8(*p));
    else if (width == 2)
      result += QString::number(qFromBigEndian<qint16>(p));
    else if (width == 4)
      result += QString::number(qFromBigEndian<qint32>(p));
    else
      result += QString::number(qFromBigEndian<qint64>(p));
  }
  return result;
}

void CheckString(const QString& text) { ModifiedUtf8(text); }

void Tag::SetValue(const QString& input, bool hex) {
  if (type == Type::kString) {
    CheckString(input);
    text = input;
    return;
  }
  QByteArray result;
  bool ok;
  if (type == Type::kFloat) {
    float value = input.toFloat(&ok);
    AddReal<float, quint32>(result, value, ok);
  } else if (type == Type::kDouble) {
    double value = input.toDouble(&ok);
    AddReal<double, quint64>(result, value, ok);
  } else if (IsArray()) {
    static const QRegularExpression separator("[,\\s]+");
    for (const QString& token : input.split(separator, Qt::SkipEmptyParts))
      AddInteger(result, token, Width(type), hex);
  } else {
    AddInteger(result, input, Width(type), false);
  }
  bytes = result;
}

Tag Decode(const QByteArray& data) {
  if (data.size() > kMaxBytes) throw runtime_error("NBT data exceeds 128 MiB.");
  return Reader(data).Read();
}

QByteArray Encode(const Tag& tag) {
  QByteArray data;
  int tags = 0;
  Write(tag, data, tags, 0, true);
  return data;
}

}
