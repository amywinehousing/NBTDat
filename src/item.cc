#include "item.h"

#include <QDir>
#include <QTreeWidget>
#include <stdexcept>

namespace nbt {

QIcon Icon(const QString& name) {
  static QMap<QString, QIcon> icons;
  if (!icons.contains(name))
    icons.insert(name, QIcon(":/icons/" + name + ".png"));
  return icons.value(name);
}

QIcon TagIcon(Type type) {
  static const char* const icons[] = {"",
                                      "document-attribute-b",
                                      "document-attribute-s",
                                      "document-attribute-i",
                                      "document-attribute-l",
                                      "document-attribute-f",
                                      "document-attribute-d",
                                      "edit-code-b",
                                      "edit-small-caps",
                                      "edit-list",
                                      "box",
                                      "edit-code-i",
                                      "edit-code-l",
                                      "edit-code-s"};
  return Icon(icons[int(type)]);
}

QStringList FilePatterns() {
  return {"*.dat",       "*.dat_old", "*.dat_mcr",   "*.nbt",
          "*.schematic", "*.schem",   "*.litematic", "*.bpt",
          "*.rc",        "*.mcr",     "*.mca"};
}

Item::Item(const QString& filename) : path(filename) {
  QFileInfo info(path);
  auto suffix = info.suffix().toLower();
  if (info.isDir())
    kind = Kind::kFolder;
  else if (suffix == "mca" || suffix == "mcr")
    kind = Kind::kRegion;
  else
    kind = Kind::kFile;
  setIcon(0, Icon(kind == Kind::kFolder   ? "folder-open"
                  : kind == Kind::kRegion ? "wooden-box"
                                          : "folder-open-document"));
  setToolTip(0, path.toHtmlEscaped());
  Update();
}

Item::Item(Kind kind, int index) : kind(kind), index(index) {}

Item* Item::Parent() const { return static_cast<Item*>(parent()); }
Item* Item::Child(int row) const { return static_cast<Item*>(child(row)); }

Item* Item::Source() {
  return kind == Kind::kTag || kind == Kind::kChunk ? Parent()->Source() : this;
}

Tag* Item::Data() {
  if (kind == Kind::kTag) return &Parent()->Data()->children.at(index);
  return document_ ? &document_->root : nullptr;
}

std::optional<QPoint> Item::WorldChunk() const {
  auto coords = Coordinates(Parent()->path);
  if (!coords) return {};
  return *coords * 32 + QPoint(index % 32, index / 32);
}

void Item::UpdateTitle() {
  QString label;
  if (kind == Kind::kTag) {
    auto* tag = Data();
    label = Parent()->Data()->type == Type::kList ? QString("[%1]").arg(index)
                                                  : tag->name;
    if (label.isEmpty()) label = "(unnamed)";
  } else if (kind == Kind::kChunk) {
    label = QString("Chunk [%1, %2]").arg(index % 32).arg(index / 32);
  } else {
    label = QFileInfo(path).fileName();
    if (label.isEmpty()) label = path;
  }
  if (document_ && !document_->root.name.isEmpty())
    label += " [" + document_->root.name + "]";
  if (dirty_) label += " *";
  setText(0, label);
}

void Item::Update() {
  UpdateTitle();
  auto* tag = Data();
  QString type, value;
  bool expandable = !loaded_ || childCount() > 0;
  if (tag) {
    if (kind == Kind::kTag) setIcon(0, TagIcon(tag->type));
    type = TypeName(tag->type);
    if (tag->type == Type::kList && tag->element != Type::kEnd)
      type += " of " + TypeName(tag->element);
    expandable = !tag->children.empty();
    if (tag->IsArray()) {
      value = tag->ArraySize() == 1
                  ? "1 element"
                  : QString("%1 elements").arg(tag->ArraySize());
    } else {
      value = tag->Value();
      if (value.size() > 256) value = value.left(256) + "…";
      value.replace('\n', "\\n");
    }
  } else if (kind == Kind::kChunk) {
    setIcon(0, Icon("block"));
    type = "Chunk";
  } else {
    type = kind == Kind::kFolder   ? "Folder"
           : kind == Kind::kRegion ? "Region"
                                   : "NBT";
    if (loaded_)
      value = childCount() == 1 ? "1 entry"
                                : QString("%1 entries").arg(childCount());
  }
  if (kind == Kind::kChunk) {
    if (auto point = WorldChunk())
      value =
          QString("World (%1, %2)  ").arg(point->x()).arg(point->y()) + value;
  }
  setText(1, type);
  setText(2, value);
  setChildIndicatorPolicy(expandable ? ShowIndicator : DontShowIndicator);
}

void Item::LoadFolder() {
  QDir dir(path);
  if (!dir.exists() || !dir.isReadable())
    throw std::runtime_error("Cannot read directory.");
  auto files = dir.entryInfoList(
      FilePatterns(),
      QDir::AllDirs | QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks,
      QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
  for (const auto& file : files) addChild(new Item(file.absoluteFilePath()));
}

void Item::Load() {
  if (loaded_ || (kind == Kind::kTag && !Data()->IsContainer())) return;
  if (kind == Kind::kFolder) {
    LoadFolder();
  } else if (kind == Kind::kRegion) {
    file_.emplace(path);
    file_->ReadHeader();
    for (int i = 0; i < 1024; ++i) {
      if (file_->HasChunk(i)) {
        auto* item = new Item(Kind::kChunk, i);
        addChild(item);
        item->Update();
      }
    }
  } else {
    if (kind == Kind::kFile) {
      file_.emplace(path);
      document_ = file_->Read();
    }
    if (kind == Kind::kChunk) document_ = Parent()->file_->ReadChunk(index);
    int size = Data()->children.size();
    for (int i = 0; i < size; ++i) {
      auto* item = new Item(Kind::kTag, i);
      addChild(item);
      item->Update();
    }
  }
  loaded_ = true;
  Update();
}

void Item::MarkDirty() {
  if (kind == Kind::kTag) {
    Parent()->MarkDirty();
    return;
  }
  dirty_ = true;
  UpdateTitle();
  if (kind == Kind::kChunk) Parent()->MarkDirty();
}

void Item::DeleteChunk(int index) {
  deleted_.append(index);
  MarkDirty();
}

bool Item::HasChanges() const {
  if (kind == Kind::kFolder) {
    for (int i = 0; i < childCount(); ++i) {
      if (Child(i)->HasChanges()) return true;
    }
  }
  return dirty_;
}

void Item::Save() {
  if (kind == Kind::kFolder) {
    for (int i = 0; i < childCount(); ++i) Child(i)->Save();
    return;
  }
  if (!dirty_) return;
  try {
    if (kind == Kind::kRegion) {
      QMap<int, const Document*> changes;
      for (int i : deleted_) changes.insert(i, nullptr);
      for (int i = 0; i < childCount(); ++i) {
        auto* chunk = Child(i);
        if (chunk->dirty_) changes.insert(chunk->index, &*chunk->document_);
      }
      file_->SaveChunks(changes);
      deleted_.clear();
      for (int i = 0; i < childCount(); ++i) {
        Child(i)->dirty_ = false;
        Child(i)->UpdateTitle();
      }
    } else {
      file_->Save(*document_);
    }
  } catch (const std::exception& error) {
    throw std::runtime_error(path.toStdString() + "\n" + error.what());
  }
  dirty_ = false;
  UpdateTitle();
}

void Item::Unload() {
  qDeleteAll(takeChildren());
  document_.reset();
  file_.reset();
  loaded_ = false;
  dirty_ = false;
  deleted_.clear();
  Update();
}

}
