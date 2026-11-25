#include <MapPreparationUi/ProjectStartupDialog.h>

#include <MapPreparationCore/ProjectFile.h>

#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>
#include <QVBoxLayout>

ProjectStartupDialog::ProjectStartupDialog(QWidget *parent)
  : QDialog(parent)
{
  setWindowTitle(tr("Map Preparation Project"));
  setModal(true);
  resize(520, 220);

  auto *layout = new QVBoxLayout(this);
  layout->addWidget(new QLabel(
    tr("Open an existing project (.mpt) or create a new one.\n"
       "A new project creates a folder with the .mpt file and an export/ directory."),
    this));

  auto *form = new QFormLayout();
  m_nameEdit = new QLineEdit(QStringLiteral("MyMapProject"), this);
  m_folderEdit = new QLineEdit(
    QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
      + QStringLiteral("/MapPreparationTool"),
    this);
  auto *folderRow = new QHBoxLayout();
  folderRow->addWidget(m_folderEdit);
  auto *browseBtn = new QPushButton(tr("…"), this);
  browseBtn->setMaximumWidth(32);
  folderRow->addWidget(browseBtn);
  form->addRow(tr("Project name"), m_nameEdit);
  form->addRow(tr("Parent folder"), folderRow);
  layout->addLayout(form);

  connect(browseBtn, &QPushButton::clicked, this, [this]()
  {
    const QString dir = QFileDialog::getExistingDirectory(
      this, tr("Parent folder for new project"), m_folderEdit->text());
    if (!dir.isEmpty())
    {
      m_folderEdit->setText(dir);
    }
  });

  auto *buttons = new QDialogButtonBox(this);
  QPushButton *createBtn = buttons->addButton(tr("Create new project"), QDialogButtonBox::AcceptRole);
  QPushButton *openBtn = buttons->addButton(tr("Open existing…"), QDialogButtonBox::ActionRole);
  QPushButton *cancelBtn = buttons->addButton(QDialogButtonBox::Cancel);
  layout->addWidget(buttons);

  connect(createBtn, &QPushButton::clicked, this, &ProjectStartupDialog::onCreate);
  connect(openBtn, &QPushButton::clicked, this, &ProjectStartupDialog::onOpen);
  connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
}

void ProjectStartupDialog::onCreate()
{
  using MapPreparationCore::ProjectFile;
  using MapPreparationCore::ProjectState;

  ProjectState initial;
  initial.name = m_nameEdit->text().trimmed();
  QString err;
  QString mpt;
  if (!ProjectFile::createNew(m_folderEdit->text().trimmed(), initial.name, initial, &mpt, &err))
  {
    QMessageBox::critical(this, tr("Create project"), err);
    return;
  }
  m_mptPath = mpt;
  m_result = Result::Created;
  accept();
}

void ProjectStartupDialog::onOpen()
{
  const QString path = QFileDialog::getOpenFileName(
    this,
    tr("Open project"),
    m_folderEdit->text(),
    tr("Map Preparation Project (*.mpt);;All files (*.*)"));
  if (path.isEmpty())
  {
    return;
  }
  m_mptPath = path;
  m_result = Result::Opened;
  accept();
}
