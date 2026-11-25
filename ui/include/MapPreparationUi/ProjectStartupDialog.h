#pragma once

#include <QDialog>
#include <QString>

class QLineEdit;
class QListWidget;

// Startup: create a new .mpt project, open existing, or pick a recent one.
class ProjectStartupDialog : public QDialog
{
  Q_OBJECT
public:
  enum class Result
  {
    Cancelled,
    Created,
    Opened
  };

  explicit ProjectStartupDialog(QWidget *parent = nullptr);

  Result resultKind() const
  {
    return m_result;
  }
  QString mptPath() const
  {
    return m_mptPath;
  }

private slots:
  void onCreate();
  void onOpen();
  void onOpenRecent();
  void onRecentActivated();

private:
  void refreshRecentList();
  void acceptPath(const QString &path, Result kind);

  Result m_result = Result::Cancelled;
  QString m_mptPath;
  QLineEdit *m_nameEdit = nullptr;
  QLineEdit *m_folderEdit = nullptr;
  QListWidget *m_recentList = nullptr;
};
