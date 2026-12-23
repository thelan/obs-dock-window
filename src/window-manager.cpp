#include "window-manager.hpp"

#include "base-dock.hpp"
#include "dock-window.hpp"

#include <obs-module.h>
#include <plugin-support.h>
#include <util/platform.h>
#include <util/util.hpp>

#include <QAction>
#include <QInputDialog>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QUuid>

#include <string>

static std::string ConfigFile(const char *name)
{
	BPtr<char> dir = obs_module_config_path("");
	if (dir)
		os_mkdirs(dir);
	BPtr<char> path = obs_module_config_path(name);
	return path ? std::string(path.Get()) : std::string();
}

DockWindowManager::DockWindowManager(QMainWindow *main_, QMenu *toolsMenu_)
	: QObject(main_),
	  main(main_),
	  toolsMenu(toolsMenu_)
{
	if (toolsMenu)
		connect(toolsMenu, &QMenu::aboutToShow, this, &DockWindowManager::FillToolsMenu);
}

DockWindowManager::~DockWindowManager()
{
	Shutdown();
}

DockWindow *DockWindowManager::MakeWindow(const QString &id, const QString &name)
{
	auto *window = new DockWindow(this, id, name, main);
	windows.append(window);
	return window;
}

QString DockWindowManager::UniqueName(const QString &base) const
{
	auto exists = [this](const QString &name) {
		for (DockWindow *w : windows)
			if (w->Name() == name)
				return true;
		return false;
	};
	if (!exists(base))
		return base;
	for (int i = 2;; i++) {
		QString name = QStringLiteral("%1 %2").arg(base).arg(i);
		if (!exists(name))
			return name;
	}
}

/* ------------------------------------------------------------------------ */
/* Persistence                                                                */

void DockWindowManager::Load()
{
	std::string path = ConfigFile("dock-windows.json");
	OBSDataAutoRelease data = path.empty() ? nullptr : obs_data_create_from_json_file_safe(path.c_str(), "bak");

	if (data) {
		OBSDataArrayAutoRelease array = obs_data_get_array(data, "windows");
		size_t count = array ? obs_data_array_count(array) : 0;
		for (size_t i = 0; i < count; i++) {
			OBSDataAutoRelease item = obs_data_array_item(array, i);
			QString id = QString::fromUtf8(obs_data_get_string(item, "id"));
			if (id.isEmpty())
				id = QUuid::createUuid().toString(QUuid::WithoutBraces);
			QString name = QString::fromUtf8(obs_data_get_string(item, "name"));
			if (name.isEmpty())
				name = UniqueName(QStringLiteral("Dock Window"));
			MakeWindow(id, name)->Load(item);
		}
	} else {
		/* migrate the single-window config of v0.1 */
		std::string legacy = ConfigFile("dock-window.json");
		OBSDataAutoRelease old = legacy.empty() ? nullptr
							: obs_data_create_from_json_file_safe(legacy.c_str(), "bak");
		if (old) {
			obs_log(LOG_INFO, "migrating %s", legacy.c_str());
			MakeWindow(QUuid::createUuid().toString(QUuid::WithoutBraces), QStringLiteral("Dock Window"))
				->Load(old);
		}
	}

	loaded = true;
	if (!windows.isEmpty())
		Save();
}

void DockWindowManager::Save()
{
	if (!loaded || shutdown)
		return;

	std::string path = ConfigFile("dock-windows.json");
	if (path.empty())
		return;

	OBSDataAutoRelease data = obs_data_create();
	OBSDataArrayAutoRelease array = obs_data_array_create();
	for (DockWindow *window : windows) {
		OBSDataAutoRelease item = obs_data_create();
		window->Serialize(item);
		obs_data_array_push_back(array, item);
	}
	obs_data_set_array(data, "windows", array);
	obs_data_set_int(data, "version", 2);

	if (!obs_data_save_json_safe(data, path.c_str(), "tmp", "bak"))
		obs_log(LOG_WARNING, "failed to save %s", path.c_str());
}

void DockWindowManager::Shutdown()
{
	if (shutdown)
		return;
	Save();
	shutdown = true;
	for (DockWindow *window : windows) {
		window->Shutdown();
		delete window;
	}
	windows.clear();
}

/* ------------------------------------------------------------------------ */
/* Window operations                                                          */

DockWindow *DockWindowManager::NewWindow(const QString &name)
{
	DockWindow *window = MakeWindow(QUuid::createUuid().toString(QUuid::WithoutBraces), UniqueName(name));
	window->Load(nullptr);
	window->show();
	window->raise();
	window->activateWindow();
	Save();
	return window;
}

DockWindow *DockWindowManager::NewWindowPrompt(QWidget *parent)
{
	bool ok = false;
	QString name = QInputDialog::getText(parent ? parent : main, QStringLiteral("New dock window"),
					     QStringLiteral("Window name:"), QLineEdit::Normal,
					     UniqueName(QStringLiteral("Dock Window")), &ok);
	if (!ok)
		return nullptr;
	name = name.trimmed();
	return NewWindow(name.isEmpty() ? QStringLiteral("Dock Window") : name);
}

void DockWindowManager::RenameWindowPrompt(DockWindow *window)
{
	bool ok = false;
	QString name = QInputDialog::getText(window, QStringLiteral("Rename dock window"),
					     QStringLiteral("Window name:"), QLineEdit::Normal, window->Name(), &ok);
	name = name.trimmed();
	if (!ok || name.isEmpty() || name == window->Name())
		return;
	window->SetName(UniqueName(name));
	Save();
}

void DockWindowManager::DeleteWindowPrompt(DockWindow *window)
{
	auto answer = QMessageBox::question(
		window->isVisible() ? static_cast<QWidget *>(window) : main, QStringLiteral("Delete dock window"),
		QStringLiteral("Delete \"%1\" and its %2 dock(s)?").arg(window->Name()).arg(window->Docks().size()));
	if (answer != QMessageBox::Yes)
		return;

	windows.removeOne(window);
	window->Shutdown();
	window->hide();
	window->deleteLater(); /* may be called from the window's own menu */
	Save();
}

void DockWindowManager::SetWindowVisible(DockWindow *window, bool visible)
{
	if (visible) {
		window->show();
		window->raise();
		window->activateWindow();
	} else {
		window->hide();
	}
}

void DockWindowManager::MoveDock(DockWindow *from, BaseDock *dock, DockWindow *to)
{
	if (!from || !dock || !to || from == to)
		return;

	QString kind = dock->Kind();
	QString id = dock->Id();
	QString title = dock->windowTitle();
	OBSDataAutoRelease params = obs_data_create();
	dock->SaveParams(params);

	/* release the old one first (sources, displays, browser) */
	from->DetachDock(dock);

	BaseDock *moved = to->CreateDock(kind, id, title, params);
	if (moved)
		to->PlaceNewDock(moved);
	SetWindowVisible(to, true);
	Save();
}

/* ------------------------------------------------------------------------ */
/* Tools > Dock Windows                                                       */

void DockWindowManager::FillToolsMenu()
{
	toolsMenu->clear();

	for (DockWindow *window : windows) {
		QAction *action = toolsMenu->addAction(window->Name());
		action->setCheckable(true);
		action->setChecked(window->isVisible());
		QPointer<DockWindow> ptr(window);
		connect(action, &QAction::toggled, this, [this, ptr](bool checked) {
			if (ptr)
				SetWindowVisible(ptr, checked);
		});
	}
	if (!windows.isEmpty())
		toolsMenu->addSeparator();

	connect(toolsMenu->addAction(QStringLiteral("New window...")), &QAction::triggered, this,
		[this]() { NewWindowPrompt(main); });

	QMenu *rename = toolsMenu->addMenu(QStringLiteral("Rename"));
	QMenu *remove = toolsMenu->addMenu(QStringLiteral("Delete"));
	for (DockWindow *window : windows) {
		QPointer<DockWindow> ptr(window);
		connect(rename->addAction(window->Name()), &QAction::triggered, this, [this, ptr]() {
			if (ptr)
				RenameWindowPrompt(ptr);
		});
		connect(remove->addAction(window->Name()), &QAction::triggered, this, [this, ptr]() {
			if (ptr)
				DeleteWindowPrompt(ptr);
		});
	}
	rename->setEnabled(!windows.isEmpty());
	remove->setEnabled(!windows.isEmpty());

	/* per-window display options, also reachable when a window has its
	 * menu bar hidden */
	QMenu *display = toolsMenu->addMenu(QStringLiteral("Display options"));
	for (DockWindow *window : windows)
		window->AddOptionActions(display->addMenu(window->Name()));
	display->setEnabled(!windows.isEmpty());
}
