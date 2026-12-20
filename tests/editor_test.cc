#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QFile>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTimer>
#include <QtEndian>

#include "explorer.h"

namespace {

void Check(bool valid, const char* message) {
  if (!valid) qFatal("%s", message);
}

void Enter(const QString& text) {
  QTimer::singleShot(0, [text] {
    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
    Check(dialog != nullptr, "Dialog not visible");
    auto* field = dialog->findChild<QLineEdit*>();
    Check(field != nullptr, "Input field missing");
    field->setText(text);
    dialog->accept();
  });
}

}

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  QTemporaryDir dir;
  Check(dir.isValid(), "Temporary directory");
  qputenv("XDG_CONFIG_HOME", dir.filePath(".config").toUtf8());
  app.setOrganizationName("NBTExplorerTest");
  auto path = dir.filePath("level.dat");
  QFile file(path);
  Check(file.open(QIODevice::WriteOnly), "Create file");
  file.write(QByteArray::fromHex(
      "0a000003000341676500000022090003506f730300000002000000050000000700"));
  file.close();
  nbt::Explorer editor;
  editor.show();
  auto trigger = [&](const char* shortcut) {
    for (auto* action : editor.findChildren<QAction*>()) {
      if (action->shortcuts().contains(QKeySequence(shortcut))) {
        Check(action->isEnabled(), shortcut);
        action->trigger();
        return;
      }
    }
    qFatal("No action for %s", shortcut);
  };
  editor.Open({dir.path()});
  auto* tree = editor.findChild<QTreeWidget*>();
  auto* root = tree->topLevelItem(0)->child(0);
  root->setExpanded(true);
  Check(root->childCount() == 2 && !root->icon(0).isNull(), "Browse folder");
  tree->setCurrentItem(root->child(0));
  Enter("-47");
  trigger("Ctrl+E");
  Check(editor.isWindowModified(), "Edit value");
  trigger("Ctrl+C");
  tree->setCurrentItem(root);
  trigger("Ctrl+V");
  Check(root->childCount() == 3, "Paste");
  Enter("Time");
  trigger("F2");
  auto* list = root->child(1);
  list->setExpanded(true);
  tree->setCurrentItem(list->child(1));
  trigger("Ctrl+Up");
  Check(list->child(0)->text(2) == "7", "Reorder list");
  trigger("Ctrl+X");
  Check(list->childCount() == 1, "Cut");
  trigger("Ctrl+V");
  tree->setCurrentItem(root);
  Enter("time");
  trigger("Ctrl+F");
  Check(tree->currentItem() == root->child(2), "Find tag");
  trigger("Ctrl+S");
  Check(!editor.isWindowModified(), "Save");
  auto doc = nbt::File(path).Read();
  Check(doc.root.children[2].name == "Time" &&
            doc.root.children[2].Value() == "-47",
        "Persisted value");
  Check(doc.root.children[1].children[1].Value() == "7", "Persisted list");
  tree->setCurrentItem(root);
  for (auto* menu : editor.findChildren<QMenu*>()) {
    if (menu->title() != "Add tag") continue;
    for (auto* action : menu->actions()) {
      if (action->text() != "Compound") continue;
      Enter("Data");
      action->trigger();
    }
  }
  Check(root->childCount() == 4 && root->child(3)->text(0) == "Data",
        "Add compound");
  trigger("Ctrl+S");
  trigger("F5");
  tree->setCurrentItem(root->child(0));
  trigger("Ctrl+X");
  QTimer::singleShot(0, [] {
    auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
    Check(box != nullptr, "Missing save prompt");
    box->done(QMessageBox::Cancel);
  });
  Check(!editor.close(), "Cancel close");
  trigger("Ctrl+S");
  QByteArray region(12288, char(0));
  qToBigEndian(quint32(513), region.data() + 4092);
  auto payload = nbt::Encode(doc.root);
  qToBigEndian(quint32(payload.size() + 1), region.data() + 8192);
  region[8196] = 3;
  region.replace(8197, payload.size(), payload);
  auto region_path = dir.filePath("r.-1.-1.mca");
  QFile out(region_path);
  Check(out.open(QIODevice::WriteOnly) && out.write(region) == region.size(),
        "Region fixture");
  out.close();
  editor.Open({dir.path()});
  QTimer::singleShot(0, [] {
    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
    Check(dialog != nullptr, "Chunk finder");
    for (auto* box : dialog->findChildren<QSpinBox*>()) box->setValue(-1);
    dialog->accept();
  });
  trigger("Ctrl+G");
  auto* chunk = tree->currentItem();
  Check(chunk->text(0) == "Chunk [31, 31]" && chunk->childCount() == 3,
        "Negative block coordinates");
  tree->setCurrentItem(chunk->child(0));
  Enter("123");
  trigger("Ctrl+E");
  trigger("Ctrl+S");
  nbt::File saved(region_path);
  saved.ReadHeader();
  Check(saved.ReadChunk(1023).root.children.front().Value() == "123",
        "Save chunk");
  Check(editor.close(), "Close");
}
