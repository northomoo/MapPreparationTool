#include <MapPreparationCore/OpenSslPreload.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLibrary>
#include <QString>
#include <QStringList>

namespace MapPreparationCore
{

void preloadOpenSsl()
{
  const QString appDir = QCoreApplication::applicationDirPath();
  const QStringList search = {
  appDir,
  appDir + QStringLiteral("/../third_party/openssl-1.1/bin"),
  appDir + QStringLiteral("/../../third_party/openssl-1.1/bin"),
  QStringLiteral("C:/Users/Norbert/MapPreparationTool/third_party/openssl-1.1/bin"),
  };
  for (const QString &dir : search)
 
 {
  const QString crypto = QDir(dir).filePath(QStringLiteral("libcrypto-1_1-x64.dll"));
  const QString ssl = QDir(dir).filePath(QStringLiteral("libssl-1_1-x64.dll"));
  if (!QFile::exists(crypto) || !QFile::exists(ssl))
 
 {
    continue;
  }
  QLibrary libCrypto(crypto);
  QLibrary libSsl(ssl);
  if (libCrypto.load() && libSsl.load())
 
 {
    return;
  }
  }
  QLibrary(QStringLiteral("libcrypto-1_1-x64")).load();
  QLibrary(QStringLiteral("libssl-1_1-x64")).load();
}

} // namespace MapPreparationCore
