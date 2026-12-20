#include <QApplication>
#include <QDir>

#include "explorer.h"

int main(int argc, char* argv[]) {
  QApplication app(argc, argv);
  app.setApplicationName("NBTExplorer");
  app.setOrganizationName("NBTExplorer");
  app.setWindowIcon(nbt::Icon("Dead_Bush_256"));
  nbt::Explorer explorer;
  explorer.show();
  auto paths = app.arguments().mid(1);
  auto saves = QDir::home().filePath(".minecraft/saves");
  if (paths.isEmpty() && QDir(saves).exists()) paths.append(saves);
  if (!paths.isEmpty()) explorer.Open(paths);
  return app.exec();
}
