#include "nbt.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtEndian>
#include <iostream>
#include <stdexcept>

#include "storage.h"

namespace {

using namespace nbt;

void Check(bool valid, const char* message) {
  if (!valid) throw std::runtime_error(message);
}

template <typename F>
void ExpectError(F operation) {
  try {
    operation();
  } catch (const std::runtime_error&) {
    return;
  }
  throw std::runtime_error("Invalid input accepted");
}

void WriteFile(const QString& path, const QByteArray& data) {
  QFile out(path);
  Check(out.open(QIODevice::WriteOnly) && out.write(data) == data.size(),
        "Fixture write");
}

QByteArray ReadFile(const QString& path) {
  QFile in(path);
  Check(in.open(QIODevice::ReadOnly), "Fixture read");
  return in.readAll();
}

const QByteArray kFixture = QByteArray::fromHex(
    "0a000152"
    "0100016180"
    "020001627fff"
    "0300016380000000"
    "040001648000000000000000"
    "050001653fc00000"
    "06000166c004000000000000"
    "07000167000000030080ff"
    "080001680008c080eda0bdedb880"
    "09000169030000000200000001ffffffff"
    "0a00016a00"
    "0b00016b00000002ffffffff7fffffff"
    "0c00016c000000017fffffffffffffff"
    "0d00016d0000000280007fff"
    "00");

void Codec() {
  auto root = Decode(kFixture);
  Check(root.children.size() == 13 && root.name == "R", "Root");
  Check(Encode(root) == kFixture, "Binary round trip");
  const QStringList values = {
      "-128",          "32767",
      "-2147483648",   "-9223372036854775808",
      "1.5",           "-2.5",
      "0 -128 -1",     QString(QChar(0)) + QString::fromUtf8("😀"),
      "2 entries",     "0 entries",
      "-1 2147483647", "9223372036854775807",
      "-32768 32767"};
  for (int i = 0; i < values.size(); ++i) {
    auto& tag = root.children.at(i);
    Check(tag.Value() == values[i], "Tag value");
    if (!tag.IsContainer()) tag.SetValue(values[i]);
    if (tag.IsArray()) tag.SetValue(tag.Value(true), true);
  }
  Check(Encode(root) == kFixture, "Value conversion");
  ExpectError([&] { root.children[0].SetValue("128"); });
  ExpectError([&] { root.children[1].SetValue("-32769"); });
  ExpectError([&] { root.children[3].SetValue("9223372036854775808"); });
  ExpectError([&] { root.children[5].SetValue("no"); });
  ExpectError([&] { root.children[6].SetValue("100", true); });
  ExpectError([&] { root.children[7].SetValue(QString(65536, 'x')); });
  Check(Encode(root) == kFixture, "Failed edit changed data");
  root.children[8].element = Type::kByte;
  ExpectError([&] { Encode(root); });
  for (int i = 0; i < kFixture.size(); ++i)
    ExpectError([i] { Decode(kFixture.left(i)); });
  for (auto* data :
       {"ff0000", "0900000000000001", "070000ffffffff", "0b00007fffffff",
        "0800000002f080", "0a0000010000000100000000", "0100000000"}) {
    ExpectError([data] { Decode(QByteArray::fromHex(data)); });
  }
  QByteArray nested;
  for (int i = 0; i < kMaxDepth + 2; ++i)
    nested.append(QByteArray::fromHex("0a0000"));
  nested.append(kMaxDepth + 2, '\0');
  ExpectError([&] { Decode(nested); });
}

void Standalone(const QString& path, Compression compression) {
  auto data = Compress({Decode(kFixture), compression});
  WriteFile(path, data);
  File file(path);
  auto doc = file.Read();
  Check(doc.compression == compression && Encode(doc.root) == kFixture,
        "Detect compression");
  doc.root.children[2].SetValue("800");
  file.Save(doc);
  auto saved = File(path).Read();
  Check(saved.compression == compression &&
            saved.root.children[2].Value() == "800",
        "Save edit");
  WriteFile(path, "external change");
  ExpectError([&] { file.Save(doc); });
  Check(ReadFile(path) == "external change", "External modification lost");
  WriteFile(path, data.left(data.size() - 1));
  ExpectError([&] { File(path).Read(); });
}

void Region(const QString& path, int sector) {
  Check(Coordinates(path) == QPoint(-1, 2), "Coordinates");
  QByteArray data(8192 + 2 * sector, '\0');
  for (int index : {0, 1023}) {
    int offset = index ? 8192 : 8192 + sector;
    auto compression = index ? Compression::kZlib : Compression::kRaw;
    auto bytes = Compress({Decode(kFixture), compression});
    qToBigEndian(quint32((offset / sector) * 256 + 1), data.data() + 4 * index);
    qToBigEndian(quint32(42), data.data() + 4096 + 4 * index);
    qToBigEndian(quint32(bytes.size() + 1), data.data() + offset);
    data[offset + 4] = char(compression);
    data.replace(offset + 5, bytes.size(), bytes);
  }
  WriteFile(path, data);
  File file(path);
  file.ReadHeader();
  Check(file.HasChunk(0) && file.HasChunk(1023) && !file.HasChunk(1),
        "Location table");
  auto doc = file.ReadChunk(0);
  Check(Encode(doc.root) == kFixture, "Read chunk");
  doc.root.children[7].SetValue(QString(5000, 'a'));
  file.SaveChunks({{0, &doc}});
  Check(file.ReadChunk(0).root.children[7].text.size() == 5000,
        "Growing chunk");
  Check(ReadFile(path).right(sector) == data.mid(8192, sector),
        "Untouched chunk changed");
  Check(file.ReadChunk(1023).compression == Compression::kZlib,
        "Chunk compression");
  auto previous = ReadFile(path);
  doc.root.children[6].bytes = QByteArray(sector * 255, 'a');
  ExpectError([&] { file.SaveChunks({{0, &doc}}); });
  Check(ReadFile(path) == previous, "Failed save changed region");
  file.SaveChunks({{0, nullptr}});
  File reopened(path);
  reopened.ReadHeader();
  Check(!reopened.HasChunk(0) &&
            Encode(reopened.ReadChunk(1023).root) == kFixture,
        "Delete chunk");
  data.replace(0, 4, data.mid(4092, 4));
  WriteFile(path, data);
  ExpectError([&] { File(path).ReadHeader(); });
}

}

int main() {
  try {
    QTemporaryDir dir;
    Check(dir.isValid(), "Temporary directory");
    Codec();
    for (auto type :
         {Compression::kRaw, Compression::kGzip, Compression::kZlib})
      Standalone(dir.filePath("level.dat"), type);
    Region(dir.filePath("r.-1.2.mca"), 4096);
    Region(dir.filePath("r.-1.2.mcr"), 4096);
    Region(dir.filePath("r2.-1.0.2.mca"), 256);
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
