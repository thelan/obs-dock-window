#include "base-dock.hpp"

BaseDock::BaseDock(const QString &kind_, const QString &id_, const QString &title, QWidget *parent)
	: QDockWidget(title, parent),
	  kind(kind_),
	  id(id_)
{
	setObjectName(QStringLiteral("dockwin-") + id);
	setAllowedAreas(Qt::AllDockWidgetAreas);
	SetLocked(false);
}

void BaseDock::SetLocked(bool locked)
{
	if (locked)
		setFeatures(QDockWidget::NoDockWidgetFeatures);
	else
		setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable |
			    QDockWidget::DockWidgetFloatable);
}

void BaseDock::SetTitleBarHidden(bool hidden)
{
	QWidget *current = titleBarWidget();
	if (hidden == (current != nullptr))
		return;

	if (hidden) {
		setTitleBarWidget(new QWidget(this));
	} else {
		setTitleBarWidget(nullptr);
		delete current;
	}
}
