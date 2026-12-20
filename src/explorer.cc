#include "explorer.h"

#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QProgressDialog>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QStackedWidget>
#include <QStatusBar>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace nbt {
namespace {

constexpr char kClipboard[] = "application/x-nbtexplorer-tag";

void Warn(QWidget* parent, const std::exception& error) {
  QMessageBox box(QMessageBox::Warning, "NBTExplorer", "", QMessageBox::Ok,
                  parent);
  box.setTextFormat(Qt::PlainText);
  box.setText(QString::fromUtf8(error.what()));
  box.exec();
}

QString SavesPath() { return QDir::home().filePath(".minecraft/saves"); }

bool FitsDepth(const Tag& tag, int depth) {
  if (depth > kMaxDepth) return false;
  for (const auto& child : tag.children) {
    if (!FitsDepth(child, depth + 1)) return false;
  }
  return true;
}

bool Accepts(const Tag& parent, Type type) {
  return parent.type == Type::kCompound ||
         (parent.type == Type::kList &&
          (parent.children.empty() || parent.element == type));
}

}

Explorer::Explorer() {
  setWindowTitle("NBTExplorer[*]");
  setAcceptDrops(true);
  resize(900, 620);
  restoreGeometry(QSettings().value("geometry").toByteArray());
  pages_ = new QStackedWidget;
  setCentralWidget(pages_);
  auto* welcome = new QWidget;
  auto* layout = new QVBoxLayout(welcome);
  layout->setAlignment(Qt::AlignCenter);
  auto* logo = new QLabel;
  logo->setPixmap(Icon("Dead_Bush_256").pixmap(88));
  layout->addWidget(logo, 0, Qt::AlignCenter);
  layout->addWidget(new QLabel("<h2>NBTExplorer</h2>"), 0, Qt::AlignCenter);
  layout->addWidget(new QLabel("Drop files or a Minecraft world here"), 0,
                    Qt::AlignCenter);
  layout->addSpacing(12);
  auto* open = new QPushButton(Icon("folder-open-document"), "Open files…");
  auto* folder = new QPushButton(Icon("folder-open"), "Open folder…");
  layout->addWidget(open);
  layout->addWidget(folder);
  connect(open, &QPushButton::clicked, this, &Explorer::ChooseFiles);
  connect(folder, &QPushButton::clicked, this, &Explorer::ChooseFolder);
  pages_->addWidget(welcome);
  tree_ = new QTreeWidget;
  pages_->addWidget(tree_);
  tree_->setHeaderLabels({"Name", "Type", "Value"});
  tree_->setColumnWidth(0, 380);
  tree_->setColumnWidth(1, 160);
  tree_->setAlternatingRowColors(true);
  tree_->setUniformRowHeights(true);
  tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
  tree_->setContextMenuPolicy(Qt::CustomContextMenu);
  tree_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  BuildMenus();
  connect(tree_, &QTreeWidget::itemSelectionChanged, this,
          &Explorer::UpdateActions);
  connect(tree_, &QTreeWidget::itemExpanded, this,
          [this](QTreeWidgetItem* item) { Expand(static_cast<Item*>(item)); });
  connect(tree_, &QTreeWidget::itemActivated, this, [this] {
    if (edit_->isEnabled()) Edit();
  });
  connect(tree_, &QTreeWidget::customContextMenuRequested, this,
          [this](QPoint point) {
            if (tree_->itemAt(point))
              edit_menu_->exec(tree_->viewport()->mapToGlobal(point));
          });
  connect(QApplication::clipboard(), &QClipboard::dataChanged, this,
          &Explorer::UpdateActions);
  UpdateActions();
}

void Explorer::BuildMenus() {
  auto* file = menuBar()->addMenu("&File");
  edit_menu_ = menuBar()->addMenu("&Edit");
  auto* search = menuBar()->addMenu("&Search");
  auto* help = menuBar()->addMenu("&Help");
  auto* bar = addToolBar("Tools");
  bar->setMovable(false);
  bar->setIconSize(QSize(16, 16));
  auto action = [this](QMenu* menu, const QString& icon, const QString& label,
                       const QString& shortcut, auto handler) {
    auto* item = menu->addAction(Icon(icon), label);
    item->setShortcut(QKeySequence(shortcut));
    connect(item, &QAction::triggered, this, [this, handler] {
      try {
        handler();
      } catch (const std::exception& error) {
        Warn(this, error);
      }
      UpdateActions();
    });
    return item;
  };
  bar->addAction(action(file, "folder-open-document", "&Open files…", "Ctrl+O",
                        [this] { ChooseFiles(); }));
  bar->addAction(action(file, "folder-open", "Open &folder…", "Ctrl+Shift+O",
                        [this] { ChooseFolder(); }));
  action(file, "wooden-box", "Open Minecraft saves", "",
         [this] { Open({SavesPath()}); });
  recent_ = file->addMenu("Open recent");
  UpdateRecent();
  reveal_ = action(file, "folder-open", "Show in file manager", "Ctrl+Shift+E",
                   [this] {
                     auto* source = Current()->Source();
                     auto path = source->kind == Kind::kFolder
                                     ? source->path
                                     : QFileInfo(source->path).absolutePath();
                     QDesktopServices::openUrl(QUrl::fromLocalFile(path));
                   });
  file->addSeparator();
  save_ = action(file, "disk", "&Save all", "Ctrl+S", [this] { Save(); });
  refresh_ = action(file, "arrow-circle-double-135", "Refresh from disk", "F5",
                    [this] { Refresh(); });
  bar->addActions({save_, refresh_});
  file->addSeparator();
  action(file, "door", "E&xit", "Ctrl+Q", [this] { close(); });

  cut_ = action(edit_menu_, "scissors", "Cu&t", "Ctrl+X",
                [this] { Remove(true); });
  copy_ = action(edit_menu_, "document-copy", "&Copy", "Ctrl+C",
                 [this] { Copy(); });
  paste_ = action(edit_menu_, "clipboard-paste", "&Paste into selection",
                  "Ctrl+V", [this] { Paste(); });
  bar->addSeparator();
  bar->addActions({cut_, copy_, paste_});
  edit_menu_->addSeparator();
  rename_ = action(edit_menu_, "selection-input", "&Rename", "Ctrl+R",
                   [this] { Rename(); });
  rename_->setShortcuts({QKeySequence("Ctrl+R"), QKeySequence(Qt::Key_F2)});
  edit_ = action(edit_menu_, "pencil", "&Edit value…", "Ctrl+E",
                 [this] { Edit(); });
  remove_ = action(edit_menu_, "cross", "&Delete", "Delete",
                   [this] { Remove(false); });
  up_ = action(edit_menu_, "arrow-090", "Move up", "Ctrl+Up",
               [this] { Move(-1); });
  down_ = action(edit_menu_, "arrow-270", "Move down", "Ctrl+Down",
                 [this] { Move(1); });
  bar->addSeparator();
  bar->addActions({rename_, edit_, remove_, up_, down_});
  add_menu_ = edit_menu_->addMenu(Icon("box"), "Add tag");
  for (int i = 1; i <= int(Type::kShortArray); ++i) {
    auto* add = action(add_menu_, "box", TypeName(Type(i)), "",
                       [this, i] { Add(Type(i)); });
    add->setIcon(TagIcon(Type(i)));
  }
  auto* button = new QToolButton;
  button->setDefaultAction(add_menu_->menuAction());
  button->setPopupMode(QToolButton::InstantPopup);
  button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  bar->addWidget(button);

  find_ =
      action(search, "binocular", "&Find…", "Ctrl+F", [this] { Find(false); });
  next_ = action(search, "binocular--arrow", "Find next", "F3",
                 [this] { FindNext(); });
  replace_ = action(search, "edit-replace", "Find and &replace…", "Ctrl+H",
                    [this] { Find(true); });
  chunk_ = action(search, "block", "Chunk finder…", "Ctrl+G",
                  [this] { FindChunk(); });
  bar->addSeparator();
  bar->addActions({find_, next_, chunk_});
  action(help, "information-frame", "&About NBTExplorer", "F1", [this] {
    QMessageBox::about(this, "About NBTExplorer",
                       "<h3>NBTExplorer for Linux</h3>Native C++ and Qt "
                       "port.<p>Based on NBTExplorer © 2011–2017 Justin "
                       "Aquadro.</p>Fugue icons by Yusuke Kamiyamane.");
  });
}

Item* Explorer::Root(int index) const {
  return static_cast<Item*>(tree_->topLevelItem(index));
}

Item* Explorer::Current() const {
  return static_cast<Item*>(tree_->currentItem());
}

void Explorer::UpdateActions() {
  auto selection = tree_->selectedItems();
  auto* item = Current();
  bool active = item && selection.contains(item);
  bool single = active && selection.size() == 1;
  bool siblings =
      active &&
      std::all_of(selection.begin(), selection.end(), [item](auto* other) {
        return other->parent() == item->parent();
      });
  bool tag = siblings && item->kind == Kind::kTag;
  bool list = tag && item->Parent()->Data()->type == Type::kList;
  Tag* data = single ? item->Data() : nullptr;
  edit_->setEnabled(data && !data->IsContainer());
  rename_->setEnabled(data && !list);
  copy_->setEnabled(tag || (single && data));
  cut_->setEnabled(tag);
  remove_->setEnabled(tag || (siblings && item->kind == Kind::kChunk));
  up_->setEnabled(list && single && item->index > 0);
  down_->setEnabled(list && single &&
                    item->index + 1 < item->Parent()->childCount());
  bool container = data && data->IsContainer();
  add_menu_->setEnabled(container);
  int i = 1;
  for (auto* action : add_menu_->actions()) {
    action->setEnabled(container && Accepts(*data, Type(i)));
    ++i;
  }
  auto* mime = QApplication::clipboard()->mimeData();
  paste_->setEnabled(container && mime && mime->hasFormat(kClipboard));
  bool dirty = false;
  for (int j = 0; j < tree_->topLevelItemCount(); ++j)
    dirty |= Root(j)->HasChanges();
  save_->setEnabled(dirty);
  setWindowModified(dirty);
  for (auto* action : {refresh_, reveal_, find_, replace_})
    action->setEnabled(single);
  next_->setEnabled(scope_ != nullptr);
  chunk_->setEnabled(single && item->Source()->kind != Kind::kFile);
  if (single)
    statusBar()->showMessage(item->Source()->path);
  else if (active)
    statusBar()->showMessage(
        QString("%1 items selected").arg(selection.size()));
  else
    statusBar()->clearMessage();
}

void Explorer::UpdateRecent() {
  recent_->clear();
  for (const auto& path : QSettings().value("recent").toStringList()) {
    auto* action = recent_->addAction(path);
    connect(
        action, &QAction::triggered, this, [this, path] { Open({path}); },
        Qt::QueuedConnection);
  }
  recent_->setEnabled(!recent_->isEmpty());
}

void Explorer::ChooseFiles() {
  Open(QFileDialog::getOpenFileNames(
      this, "Open NBT files", {},
      "Minecraft files (" + FilePatterns().join(' ') + ");;All files (*)"));
}

void Explorer::ChooseFolder() {
  auto path = QFileDialog::getExistingDirectory(this, "Open folder");
  if (!path.isEmpty()) Open({path});
}

void Explorer::Select(Item* item) {
  tree_->setCurrentItem(item, 0, QItemSelectionModel::ClearAndSelect);
  tree_->scrollToItem(item);
  tree_->setFocus();
  UpdateActions();
}

void Explorer::Expand(Item* item) {
  try {
    item->Load();
  } catch (const std::exception& error) {
    item->setExpanded(false);
    Warn(this, error);
  }
  UpdateActions();
}

void Explorer::Open(QStringList paths) {
  if (paths.isEmpty()) return;
  for (auto& path : paths) {
    QFileInfo info(path);
    if (!info.isReadable() || (!info.isFile() && !info.isDir())) {
      QMessageBox::warning(this, "Cannot open",
                           "Missing or unreadable path\n" + path);
      return;
    }
    path = info.canonicalFilePath();
  }
  paths.removeDuplicates();
  if (!Confirm(isWindowModified())) return;
  scope_ = last_ = nullptr;
  tree_->clear();
  pages_->setCurrentWidget(tree_);
  auto recent = QSettings().value("recent").toStringList();
  for (const auto& path : paths) {
    tree_->addTopLevelItem(new Item(path));
    recent.removeAll(path);
    recent.prepend(path);
  }
  QSettings().setValue("recent", QStringList(recent.mid(0, 10)));
  UpdateRecent();
  Select(Root(0));
  if (paths.size() == 1) Root(0)->setExpanded(true);
}

bool Explorer::Save() {
  try {
    for (int i = 0; i < tree_->topLevelItemCount(); ++i) Root(i)->Save();
    UpdateActions();
    return true;
  } catch (const std::exception& error) {
    Warn(this, error);
    UpdateActions();
    return false;
  }
}

bool Explorer::Confirm(bool modified) {
  if (!modified) return true;
  auto response = QMessageBox::question(
      this, "Unsaved changes", "Save changes before continuing?",
      QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
      QMessageBox::Save);
  return response == QMessageBox::Discard ||
         (response == QMessageBox::Save && Save());
}

void Explorer::Refresh() {
  auto* source = Current()->Source();
  if (!Confirm(source->HasChanges())) return;
  scope_ = last_ = nullptr;
  Select(source);
  source->setExpanded(false);
  source->Unload();
  source->setExpanded(true);
}

void Explorer::closeEvent(QCloseEvent* event) {
  if (!Confirm(isWindowModified()))
    event->ignore();
  else
    QSettings().setValue("geometry", saveGeometry());
}

void Explorer::dragEnterEvent(QDragEnterEvent* event) {
  if (event->mimeData()->hasUrls()) event->acceptProposedAction();
}

void Explorer::dropEvent(QDropEvent* event) {
  QStringList paths;
  for (const auto& url : event->mimeData()->urls()) {
    if (url.isLocalFile()) paths.append(url.toLocalFile());
  }
  Open(paths);
  event->acceptProposedAction();
}

void Explorer::Edit() {
  auto* item = Current();
  auto* tag = item->Data();
  auto before = tag->bytes;
  auto text = tag->text;
  if (EditValue(this, *tag) && (tag->bytes != before || tag->text != text)) {
    item->Update();
    item->MarkDirty();
    UpdateActions();
  }
}

void Explorer::Rename() {
  auto* item = Current();
  auto* tag = item->Data();
  auto before = tag->name;
  auto* parent = item->kind == Kind::kTag ? item->Parent()->Data() : nullptr;
  if (EditName(this, *tag, parent) && tag->name != before) {
    item->Update();
    item->MarkDirty();
  }
}

void Explorer::Add(Type type) {
  auto* parent = Current()->Data();
  Tag tag;
  tag.type = type;
  if (parent->type == Type::kCompound && !EditName(this, tag, parent)) return;
  if (!tag.IsContainer() && !EditValue(this, tag)) return;
  Insert({tag});
}

void Explorer::Insert(std::vector<Tag> tags) {
  auto* item = Current();
  item->Load();
  auto* parent = item->Data();
  if (tags.empty()) return;
  QSet<QString> names;
  for (const auto& tag : parent->children) names.insert(tag.name);
  int depth = 0;
  for (auto* p = item; p->kind == Kind::kTag; p = p->Parent()) ++depth;
  for (auto& tag : tags) {
    if (!Accepts(*parent, tag.type) ||
        (parent->type == Type::kList && tag.type != tags.front().type))
      throw std::runtime_error(
          "Every element in a list must have the same type.");
    if (parent->type == Type::kList) {
      tag.name.clear();
    } else {
      auto base = tag.name;
      for (int i = 1; names.contains(tag.name); ++i)
        tag.name = base + QString(" (Copy %1)").arg(i);
      names.insert(tag.name);
    }
    CheckString(tag.name);
    if (!FitsDepth(tag, depth + 1))
      throw std::runtime_error("Tag nesting limit reached.");
  }
  scope_ = last_ = nullptr;
  int first = item->childCount();
  for (auto& tag : tags) {
    if (parent->type == Type::kList) parent->element = tag.type;
    parent->children.push_back(std::move(tag));
    auto* child = new Item(Kind::kTag, item->childCount());
    item->addChild(child);
    child->Update();
  }
  item->MarkDirty();
  item->Update();
  item->setExpanded(true);
  Select(item->Child(first));
}

void Explorer::Copy() {
  auto selected = tree_->selectedItems();
  std::sort(selected.begin(), selected.end(), [](auto* a, auto* b) {
    return static_cast<Item*>(a)->index < static_cast<Item*>(b)->index;
  });
  QByteArray data;
  for (auto* item : selected) {
    auto bytes = Encode(*static_cast<Item*>(item)->Data());
    if (bytes.size() + data.size() > kMaxBytes)
      throw std::runtime_error("Selection is too large.");
    quint32 size = qToBigEndian(quint32(bytes.size()));
    data.append(reinterpret_cast<const char*>(&size), 4);
    data.append(bytes);
  }
  auto* mime = new QMimeData;
  mime->setData(kClipboard, data);
  auto* tag = Current()->Data();
  if (selected.size() == 1 && !tag->IsContainer()) mime->setText(tag->Value());
  QApplication::clipboard()->setMimeData(mime);
}

void Explorer::Paste() {
  auto* mime = QApplication::clipboard()->mimeData();
  if (!mime) return;
  auto data = mime->data(kClipboard);
  if (data.size() > kMaxBytes)
    throw std::runtime_error("Clipboard data is too large.");
  std::vector<Tag> tags;
  int pos = 0;
  while (pos < data.size()) {
    if (data.size() - pos < 4)
      throw std::runtime_error("Truncated clipboard data.");
    quint32 size = qFromBigEndian<quint32>(data.constData() + pos);
    pos += 4;
    if (size > quint32(data.size() - pos))
      throw std::runtime_error("Invalid clipboard data.");
    tags.push_back(Decode(data.mid(pos, size)));
    pos += size;
  }
  Insert(std::move(tags));
}

void Explorer::Remove(bool cut) {
  auto selection = tree_->selectedItems();
  auto* parent = Current()->Parent();
  if (cut)
    Copy();
  else if (QMessageBox::question(
               this, "Delete selection",
               QString("Delete %1 selected item(s)?").arg(selection.size()),
               QMessageBox::Yes | QMessageBox::No,
               QMessageBox::No) != QMessageBox::Yes)
    return;
  scope_ = last_ = nullptr;
  Select(parent);
  std::sort(selection.begin(), selection.end(), [](auto* a, auto* b) {
    return static_cast<Item*>(a)->index > static_cast<Item*>(b)->index;
  });
  for (auto* node : selection) {
    auto* item = static_cast<Item*>(node);
    if (item->kind == Kind::kChunk)
      parent->DeleteChunk(item->index);
    else {
      auto& children = parent->Data()->children;
      children.erase(children.begin() + item->index);
    }
    delete item;
  }
  if (parent->kind != Kind::kRegion) {
    for (int i = 0; i < parent->childCount(); ++i) {
      parent->Child(i)->index = i;
      parent->Child(i)->Update();
    }
  }
  parent->MarkDirty();
  parent->Update();
}

void Explorer::Move(int delta) {
  auto* item = Current();
  auto* parent = item->Parent();
  int from = item->index;
  int to = from + delta;
  auto& children = parent->Data()->children;
  std::swap(children[from], children[to]);
  item->index = to;
  parent->Child(to)->index = from;
  parent->insertChild(to, parent->takeChild(from));
  parent->Child(from)->Update();
  item->Update();
  item->MarkDirty();
  Select(item);
}

void Explorer::Find(bool replace) {
  if (!FindDialog(this, query_, replace)) return;
  scope_ = Current();
  last_ = nullptr;
  FindNext();
}

void Explorer::FindNext() {
  QProgressDialog progress("Searching…", "Cancel", 0, 0, this);
  progress.setWindowModality(Qt::WindowModal);
  progress.setMinimumDuration(350);
  QElapsedTimer timer;
  timer.start();
  int skipped = 0;
  Item* node = last_ ? last_ : scope_;
  while (node) {
    if (timer.elapsed() >= (progress.isVisible() ? 40 : 350)) {
      progress.show();
      QApplication::processEvents();
      timer.restart();
      if (progress.wasCanceled()) return;
    }
    bool descend = node->kind != Kind::kTag || node->childCount() ||
                   query_.MatchesBelow(*node->Data());
    try {
      if (descend) node->Load();
    } catch (const std::exception&) {
      ++skipped;
      descend = false;
    }
    auto* data = node->Data();
    if (node != last_ && data && query_.Matches(*data)) {
      progress.reset();
      last_ = node;
      Select(node);
      if (query_.replacement) {
        auto result = QMessageBox::question(
            this, "Replace value", "Replace the value of the selected tag?",
            QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
        if (result == QMessageBox::Cancel) return;
        if (result == QMessageBox::Yes) {
          data->SetValue(*query_.replacement);
          node->MarkDirty();
          node->Update();
          UpdateActions();
        }
      } else {
        return;
      }
    }
    if (descend && node->childCount()) {
      node = node->Child(0);
      continue;
    }
    while (node != scope_) {
      auto* parent = node->Parent();
      int row =
          node->kind == Kind::kTag ? node->index : parent->indexOfChild(node);
      if (node->kind != Kind::kTag && !node->isExpanded() &&
          !node->HasChanges()) {
        bool keep = false;
        for (auto* p = last_; p; p = p->Parent()) {
          if (p == node) keep = true;
        }
        if (!keep) node->Unload();
      }
      if (row + 1 < parent->childCount()) {
        node = parent->Child(row + 1);
        break;
      }
      node = parent;
    }
    if (node == scope_) break;
  }
  last_ = nullptr;
  progress.reset();
  QString message = "No more matches.";
  if (skipped)
    message += QString("\nSkipped %1 unreadable sources.").arg(skipped);
  QMessageBox::information(this, "Find", message);
}

void Explorer::FindChunk() {
  auto target = ChunkDialog(this);
  if (!target) return;
  auto* source = Current()->Source();
  QList<Item*> pending{source};
  while (!pending.isEmpty()) {
    auto* node = pending.takeFirst();
    if (node->kind == Kind::kFolder) {
      node->Load();
      for (int i = 0; i < node->childCount(); ++i)
        pending.append(node->Child(i));
    } else if (node->kind == Kind::kRegion) {
      auto coords = Coordinates(node->path);
      if (!coords || coords->x() != std::floor(target->x() / 32.0) ||
          coords->y() != std::floor(target->y() / 32.0))
        continue;
      node->Load();
      for (int i = 0; i < node->childCount(); ++i) {
        auto* chunk = node->Child(i);
        if (chunk->WorldChunk() == target) {
          Select(chunk);
          chunk->setExpanded(true);
          return;
        }
      }
    }
  }
  QMessageBox::information(
      this, "Chunk finder",
      "Chunk not found under the selected folder or region.");
}

}
