#ifndef NBTEXPLORER_ITEM_H_
#define NBTEXPLORER_ITEM_H_

#include <QTreeWidgetItem>

#include "storage.h"

namespace nbt {

enum class Kind { kFolder, kFile, kRegion, kChunk, kTag };

class Item : public QTreeWidgetItem {
 public:
  explicit Item(const QString& path);
  Item(Kind kind, int index);

  Item* Parent() const;
  Item* Child(int row) const;
  Item* Source();
  Tag* Data();
  void Load();
  void Update();
  void MarkDirty();
  void Save();
  void Unload();
  void DeleteChunk(int index);
  bool HasChanges() const;
  std::optional<QPoint> WorldChunk() const;

  Kind kind;
  QString path;
  int index = 0;

 private:
  void LoadFolder();
  void UpdateTitle();
  bool loaded_ = false;
  bool dirty_ = false;
  std::optional<Document> document_;
  std::optional<File> file_;
  QList<int> deleted_;
};

QIcon Icon(const QString& name);
QIcon TagIcon(Type type);
QStringList FilePatterns();

}

#endif
