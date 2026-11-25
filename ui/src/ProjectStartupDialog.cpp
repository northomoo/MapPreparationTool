#include <MapPreparationUi/ProjectStartupDialog.h>

#include <MapPreparationCore/ProjectFile.h>
#include <MapPreparationUi/RecentProjects.h>

#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>
#include <QVBoxLayout>

ProjectStartupDialog::ProjectStartupDialog(QWidget *parent)
  : QDialog(parent)
{
  setWindowTitle(tr("Map Preparation Project"));
  setModal(true);
  resize(560, 420);

  auto *layout = new QVBoxLayout(this);
  layout->addWidget(new QLabel(
    tr("Open a recent project, browse for an existing .mpt, or create a new one.\n"
       "A new project creates a folder with the .mpt file and an export/ directory."),
    this));

  layout->addWidget(new QLabel(tr("Recent projects"), this));
  m_recentList = new QListWidget(this);
  m_recentList->setMinimumHeight(140);
  layout->addWidget(m_recentList);
  refreshRecentList();

  auto *recentBtnRow = new QHBoxLayout();
  auto *openRecentBtn = new QPushButton(tr("Open selected recent"), this);
  recentBtnRow->addWidget(openRecentBtn);
  recentBtnRow->addStretch(1);
  layout->addLayout(recentBtnRow);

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
  connect(openRecentBtn, &QPushButton::clicked, this, &ProjectStartupDialog::onOpenRecent);
  connect(m_recentList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *)
  {
    onOpenRecent();
  });
  connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
  connect(m_recentList, &QListWidget::itemActivated, this, &ProjectStartupDialog::onRecentActivated);
}

void ProjectStartupDialog::refreshRecentList()
{
  RecentProjects::removeMissing();
  m_recentList->clear();
  const QStringList recent = RecentProjects::load();
  for (const QString &path : recent)
  {
    auto *item = new QListWidgetItem(path, m_recentList);
    item->setData(Qt::UserRole, path);
    item->setToolTip(path);
  }
  if (m_recentList->count() == 0)
  {
    auto *empty = new QListWidgetItem(tr("(No recent projects yet)"), m_recentList);
    empty->setFlags(Qt::NoItemFlags);
  }
  else
  {
    m_recentList->setCurrentRow(0);
  }
}

void ProjectStartupDialog::acceptPath(const QString &path, Result kind)
{
  m_mptPath = path;
  m_result = kind;
  RecentProjects::add(path);
  accept();
}

void ProjectStartupDialog::onCreate()
{
  using MapPreparationCore::ProjectFile;
  using MapPreparationCore::ProjectState;

  ProjectState initial;
  initial.name = m_nameEdit->text().trimmed();
  initial.exportName = initial.name; // export Name defaults to project name
  QString err;
  QString mpt;
  if (!ProjectFile::createNew(m_folderEdit->text().trimmed(), initial.name, initial, &mpt, &err))
  {
    QMessageBox::critical(this, tr("Create project"), err);
    return;
  }
  acceptPath(mpt, Result::Created);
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
  acceptPath(path, Result::Opened);
}

void ProjectStartupDialog::onOpenRecent()
{
  QListWidgetItem *item = m_recentList->currentItem();
  if (!item || !(item->flags() & Qt::ItemIsEnabled))
  {
    QMessageBox::information(this, tr("Recent projects"), tr("Select a recent project first."));
    return;
  }
  const QString path = item->data(Qt::UserRole).toString();
  if (path.isEmpty() || !QFileInfo::exists(path))
  {
    QMessageBox::warning(this, tr("Recent projects"), tr("That project file no longer exists."));
    refreshRecentList();
    return;
  }
  acceptPath(path, Result::Opened);
}

void ProjectStartupDialog::onRecentActivated()
{
  onOpenRecent();
}
