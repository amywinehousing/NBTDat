#ifndef NBTEXPLORER_EXPLORER_H_
#define NBTEXPLORER_EXPLORER_H_

#include <QMainWindow>
#include <QTreeWidget>

#include "dialogs.h"
#include "item.h"

class QStackedWidget;

namespace nbt {

class Explorer : public QMainWindow {
 public:
  Explorer();
  void Open(QStringList paths);

 protected:
  void closeEvent(QCloseEvent* event) override;
  void dragEnterEvent(QDragEnterEvent* event) override;
  void dropEvent(QDropEvent* event) override;

 private:
  void BuildMenus();
  void UpdateActions();
  void UpdateRecent();
  void ChooseFiles();
  void ChooseFolder();
  bool Save();
  bool Confirm(bool modified);
  void Refresh();
  void Expand(Item* item);
  void Select(Item* item);
  Item* Current() const;
  Item* Root(int index) const;
  void Edit();
  void Rename();
  void Add(Type type);
  void Insert(std::vector<Tag> tags);
  void Remove(bool cut);
  void Move(int delta);
  void Copy();
  void Paste();
  void Find(bool replace);
  void FindNext();
  void FindChunk();

  QStackedWidget* pages_;
  QTreeWidget* tree_;
  QMenu* recent_;
  QMenu* edit_menu_;
  QMenu* add_menu_;
  QAction* save_;
  QAction* refresh_;
  QAction* reveal_;
  QAction* edit_;
  QAction* rename_;
  QAction* cut_;
  QAction* copy_;
  QAction* paste_;
  QAction* remove_;
  QAction* up_;
  QAction* down_;
  QAction* find_;
  QAction* next_;
  QAction* replace_;
  QAction* chunk_;
  Query query_;
  Item* scope_ = nullptr;
  Item* last_ = nullptr;
};

}

#endif
