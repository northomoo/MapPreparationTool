#pragma once

#include <QFileInfo>
#include <QSettings>
#include <QString>
#include <QStringList>

// Recently opened *.mpt paths (most recent first) via QSettings.
namespace RecentProjects
{

inline constexpr int kMaxEntries = 12;
inline constexpr const char *kSettingsKey = "recentProjects";

inline QStringList load()
{
  QSettings settings;
  return settings.value(QLatin1String(kSettingsKey)).toStringList();
}

inline void save(const QStringList &paths)
{
  QSettings settings;
  settings.setValue(QLatin1String(kSettingsKey), paths);
}

inline void add(const QString &mptPath)
{
  if (mptPath.trimmed().isEmpty())
  {
    return;
  }
  const QString abs = QFileInfo(mptPath).absoluteFilePath();
  QStringList list = load();
  list.removeAll(abs);
  list.prepend(abs);
  while (list.size() > kMaxEntries)
  {
    list.removeLast();
  }
  save(list);
}

inline void removeMissing()
{
  QStringList list = load();
  QStringList kept;
  for (const QString &p : list)
  {
    if (QFileInfo::exists(p))
    {
      kept.push_back(p);
    }
  }
  if (kept.size() != list.size())
  {
    save(kept);
  }
}

} // namespace RecentProjects
