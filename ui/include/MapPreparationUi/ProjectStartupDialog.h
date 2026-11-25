#pragma once

#include <QDialog>
#include <QString>

class QLineEdit;

// Startup: create a new .mpt project or open an existing one.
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

private:
  Result m_result = Result::Cancelled;
  QString m_mptPath;
  QLineEdit *m_nameEdit = nullptr;
  QLineEdit *m_folderEdit = nullptr;
};
